#include "../EngineRuntimeZeal/ZealConstants.h"
#include "CollabServer.h"
#include "CollabFrame.h"
#include <asio.hpp>
#include <algorithm>
#include <atomic>
#include <deque>
#include <iterator>
#include <list>
#include <set>
#include <unordered_set>
#include <utility>

namespace
{
constexpr std::size_t kCollabMaxReadBufferBytes = 64 * 1024 * 1024;
constexpr std::size_t kCollabChunkThresholdBytes = 200 * 1024;
constexpr std::size_t kMaxHistoryEntries = 4096;
constexpr std::size_t kMaxHistoryBytes = 32 * 1024 * 1024;
constexpr std::uint8_t kCoalesceNone = 0;
constexpr std::uint8_t kCoalesceTransform = 1;
constexpr std::uint8_t kCoalescePresence = 2;
} // namespace

struct CollabServer::Impl : public std::enable_shared_from_this<CollabServer::Impl>
{
    class ClientSession;

    struct IncomingEdit
    {
        std::weak_ptr<ClientSession> sender;
        std::uint32_t senderPeerId = 0;
        std::string rawJson;
        CollabMessage message;
    };

    class ClientSession : public std::enable_shared_from_this<ClientSession>
    {
    public:
        ClientSession(asio::ip::tcp::socket socket, std::weak_ptr<Impl> owner, std::uint32_t assignedPeerId)
            : socket(std::move(socket)), owner(std::move(owner)), peerId(assignedPeerId),
              peerName("Guest " + std::to_string(assignedPeerId))
        {
        }

        std::uint32_t PeerId() const { return peerId; }
        const std::string& Name() const { return peerName; }
        void SetName(const std::string& n) { if (!n.empty()) peerName = n.substr(0, ZealConstants::Collaboration::MaxPeerNameLength); }
        std::uint32_t ProtocolVersion() const { return protocolVersion; }
        std::uint32_t Capabilities() const { return capabilities; }
        bool HasCapability(std::uint32_t cap) const { return (capabilities & cap) != 0u; }
        void SetProtocolInfo(std::uint32_t version, std::uint32_t caps)
        {
            protocolVersion = version;
            capabilities = caps;
        }
        double LastActivityTime() const { return lastActivityTime; }
        void Touch(double nowSeconds) { lastActivityTime = nowSeconds; }
        bool IsClosing() const { return closing; }
        bool IsHandshakeComplete() const { return handshakeComplete; }
        void SetHandshakeComplete(bool complete) { handshakeComplete = complete; }

        void Start() { ReadNext(); }

        void Send(std::string frame, bool droppable = false,
                  std::uint8_t coalesceKind = kCoalesceNone, std::uint32_t coalesceKey = 0)
        {
            if (!socket.is_open() || closing) return;

            // Latest-wins coalescing for queued transforms & presence (never mutate index 0 in-flight write).
            if (coalesceKind != kCoalesceNone && writeQueue.size() > 1)
            {
                for (auto it = std::prev(writeQueue.end()); it != writeQueue.begin(); --it)
                {
                    if (coalesceKind == kCoalesceTransform && it->coalesceKind == kCoalesceNone) break;
                    if (it->coalesceKind == coalesceKind && it->coalesceKey == coalesceKey)
                    {
                        it->data = std::move(frame);
                        writeQueue.splice(writeQueue.end(), writeQueue, it);
                        return;
                    }
                }
            }

            constexpr std::size_t kSoftQueueLimit = 128;
            constexpr std::size_t kHardQueueLimit = 4096;
            if (droppable && writeQueue.size() >= kSoftQueueLimit)
            {
                return;
            }
            if (writeQueue.size() >= kHardQueueLimit)
            {
                // Drop only droppable frames first so authoritative edits are preserved
                auto it = std::find_if(std::next(writeQueue.begin()), writeQueue.end(),
                                       [](const QueuedFrame& q) { return q.droppable; });
                if (it != writeQueue.end())
                {
                    writeQueue.erase(it);
                }
                else
                {
                    NotifyDisconnect("Collab Host client write queue overflow.");
                    return;
                }
            }

            const bool writing = !writeQueue.empty();
            writeQueue.push_back({std::move(frame), droppable, coalesceKind, coalesceKey});
            if (!writing)
            {
                WriteNext();
            }
        }

        void SendAndClose(std::string frame, std::string reason)
        {
            if (!socket.is_open()) return;
            closing = true;
            closeReason = std::move(reason);
            const bool writing = !writeQueue.empty();
            writeQueue.push_back({std::move(frame), false, kCoalesceNone, 0});
            if (!writing)
            {
                WriteNext();
            }
        }

        void Close()
        {
            closing = true;
            asio::error_code ignored;
            if (socket.is_open())
            {
                socket.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
                socket.close(ignored);
            }
            // The async write handler owns this session until its buffer is released.
        }

    private:
        struct QueuedFrame
        {
            std::string data;
            bool droppable = false;
            std::uint8_t coalesceKind = kCoalesceNone;
            std::uint32_t coalesceKey = 0;
        };

        asio::ip::tcp::socket socket;
        std::weak_ptr<Impl> owner;
        const std::uint32_t peerId;
        std::string peerName;
        std::uint32_t protocolVersion = 1;
        std::uint32_t capabilities = CollabCap_None;
        double lastActivityTime = 0.0;
        bool closing = false;
        bool handshakeComplete = false;
        std::string closeReason;
        std::string readBuffer;
        std::list<QueuedFrame> writeQueue;

        void ReadNext()
        {
            if (closing || !socket.is_open()) return;
            const std::shared_ptr<ClientSession> self = shared_from_this();

            asio::async_read_until(
                socket,
                asio::dynamic_buffer(readBuffer, kCollabMaxReadBufferBytes),
                '\n',
                [self](const asio::error_code& error, std::size_t)
                {
                    self->OnRead(error);
                });
        }

        void WriteNext()
        {
            if (!socket.is_open() || writeQueue.empty()) return;

            const std::shared_ptr<ClientSession> self = shared_from_this();
            asio::async_write(
                socket,
                asio::buffer(writeQueue.front().data),
                [self](const asio::error_code& error, std::size_t)
                {
                    if (!self->socket.is_open()) return;
                    if (error)
                    {
                        if (error != asio::error::operation_aborted)
                        {
                            self->NotifyDisconnect("Collab Host write error: " + error.message());
                        }
                        return;
                    }

                    if (!self->writeQueue.empty())
                    {
                        self->writeQueue.pop_front();
                    }
                    if (!self->writeQueue.empty() && self->socket.is_open())
                    {
                        self->WriteNext();
                    }
                    else if (self->closing)
                    {
                        self->NotifyDisconnect(self->closeReason);
                    }
                });
        }

        void NotifyDisconnect(const std::string& reason)
        {
            Close();
            if (const std::shared_ptr<Impl> server = owner.lock())
            {
                server->RemoveSession(shared_from_this(), reason);
            }
        }

        void OnRead(const asio::error_code& error)
        {
            if (closing)
            {
                return;
            }

            if (error == asio::error::eof && readBuffer.empty())
            {
                NotifyDisconnect("");
                return;
            }

            if (error)
            {
                if (error != asio::error::operation_aborted)
                {
                    NotifyDisconnect("Collab Host client read error: " + error.message());
                }
                return;
            }

            const std::optional<std::string> raw = TryReadCollabFrame(readBuffer);
            if (!raw)
            {
                NotifyDisconnect("Collab Host received malformed frame.");
                return;
            }

            std::optional<CollabMessage> parsed = CollabMessageFromJson(*raw);
            if (!parsed)
            {
                if (const std::shared_ptr<Impl> server = owner.lock())
                {
                    server->pendingLogs.push_back("Collab Host ignored invalid message.");
                }
                ReadNext();
                return;
            }

            if (const std::shared_ptr<Impl> server = owner.lock())
            {
                server->pendingIncoming.push_back({shared_from_this(), peerId, *raw, std::move(*parsed)});
            }

            ReadNext();
        }
    };

    struct HistoryEntry
    {
        std::uint64_t sequence = 0;
        CollabMessageKind kind = CollabMessageKind::SetTransform;
        std::uint32_t objectId = 0;
        std::string frame;
    };

    asio::io_context io;
    asio::ip::tcp::acceptor acceptor{io};
    bool running = false;
    std::uint16_t port = 0;
    std::string hostName = "Host";
    std::uint32_t nextPeerId = 2;
    std::uint64_t sceneRevision = 1;
    std::uint64_t nextSequence = 1;
    std::uint64_t historyFloorSequence = 1;
    std::uint64_t sessionId = 0;
    std::uint64_t nextSnapshotId = 1;
    double lastPollTime = 0.0;

    std::set<std::shared_ptr<ClientSession>> sessions;
    std::vector<IncomingEdit> pendingIncoming;
    std::vector<std::string> pendingLogs;
    std::deque<HistoryEntry> stateHistory;
    std::size_t stateHistoryBytes = 0;
    std::vector<MaterialDeltaEvent> incomingMaterialDeltas;

    std::unordered_map<std::uint32_t, std::uint32_t> locks;         // objectId -> ownerPeerId
    std::unordered_map<std::uint32_t, std::uint32_t> csgGroupLocks; // groupId -> ownerPeerId
    std::unordered_map<std::uint32_t, CollabPresence> presences;    // peerId -> presence

    void RecordHistory(std::uint64_t seq, CollabMessageKind kind, std::uint32_t objectId, const std::string& frame)
    {
        // Compaction: evict older SetTransform entries for the same objectId when superseded.
        if (objectId != 0 &&
            (kind == CollabMessageKind::SetTransform ||
             kind == CollabMessageKind::UpsertObject ||
             kind == CollabMessageKind::DeleteObject))
        {
            for (auto it = stateHistory.begin(); it != stateHistory.end(); )
            {
                if (it->kind == CollabMessageKind::SetTransform && it->objectId == objectId)
                {
                    stateHistoryBytes -= it->frame.size();
                    it = stateHistory.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }

        stateHistoryBytes += frame.size();
        stateHistory.push_back({seq, kind, objectId, frame});

        while (!stateHistory.empty() &&
               (stateHistory.size() > kMaxHistoryEntries || stateHistoryBytes > kMaxHistoryBytes))
        {
            const HistoryEntry& oldest = stateHistory.front();
            if (oldest.sequence > historyFloorSequence)
            {
                historyFloorSequence = oldest.sequence;
            }
            stateHistoryBytes -= oldest.frame.size();
            stateHistory.pop_front();
        }
    }

    void ResetHistoryToCurrentSequence()
    {
        stateHistory.clear();
        stateHistoryBytes = 0;
        historyFloorSequence = nextSequence;
    }

    static std::uint32_t NormalizePeerId(std::uint32_t peerId)
    {
        return (peerId == 0u) ? 1u : peerId;
    }

    std::string PeerNameForId(std::uint32_t peerId) const
    {
        const std::uint32_t normalized = NormalizePeerId(peerId);
        if (normalized == 1u)
        {
            return hostName;
        }
        for (const std::shared_ptr<ClientSession>& s : sessions)
        {
            if (s->PeerId() == normalized)
            {
                return s->Name();
            }
        }
        return "Peer #" + std::to_string(normalized);
    }

    std::vector<CollabPeerInfo> BuildPeerList() const
    {
        std::vector<CollabPeerInfo> list;
        list.push_back({1u, hostName, CollabPeerColorForId(1u), true});
        for (const std::shared_ptr<ClientSession>& s : sessions)
        {
            if (!s->IsClosing())
            {
                list.push_back({s->PeerId(), s->Name(), CollabPeerColorForId(s->PeerId()), false});
            }
        }
        return list;
    }

    bool ReleaseLocksForPeer(std::uint32_t peerId)
    {
        bool changed = false;
        for (auto it = locks.begin(); it != locks.end(); )
        {
            if (it->second == peerId)
            {
                it = locks.erase(it);
                changed = true;
            }
            else ++it;
        }
        return changed;
    }

    bool ReleaseCsgLocksForPeer(std::uint32_t peerId)
    {
        const std::uint32_t normalized = NormalizePeerId(peerId);
        bool changed = false;
        for (auto it = csgGroupLocks.begin(); it != csgGroupLocks.end(); )
        {
            if (it->second == normalized)
            {
                it = csgGroupLocks.erase(it);
                changed = true;
            }
            else ++it;
        }
        return changed;
    }

    bool SetPeerLock(std::uint32_t peerId, std::uint32_t objectId, bool multiLock = false, bool release = false)
    {
        if (multiLock)
        {
            if (objectId == 0)
            {
                return ReleaseLocksForPeer(peerId);
            }
            if (release)
            {
                const auto found = locks.find(objectId);
                if (found != locks.end() && found->second == peerId)
                {
                    locks.erase(found);
                    return true;
                }
                return false;
            }
            const auto found = locks.find(objectId);
            if (found == locks.end())
            {
                locks[objectId] = peerId;
                return true;
            }
            return false;
        }

        bool changed = false;
        // Release any previous locks owned by this peer (other than objectId)
        for (auto it = locks.begin(); it != locks.end(); )
        {
            if (it->second == peerId && it->first != objectId)
            {
                it = locks.erase(it);
                changed = true;
            }
            else ++it;
        }

        if (objectId != 0)
        {
            const auto found = locks.find(objectId);
            if (found == locks.end())
            {
                locks[objectId] = peerId;
                changed = true;
            }
        }
        return changed;
    }

    void BroadcastLocks()
    {
        BroadcastFrame(MakeCollabFrame(LockStateToJson(locks)));
    }

    void BroadcastCsgLocks()
    {
        BroadcastFrame(MakeCollabFrame(CsgGroupLockStateToJson(csgGroupLocks)));
    }

    void BroadcastPeers()
    {
        BroadcastFrame(MakeCollabFrame(PeerListToJson(BuildPeerList())));
    }

    void SendSnapshotToSession(const std::shared_ptr<ClientSession>& session,
                               const std::string& sceneJson,
                               const std::string& standardSnapshotFrame,
                               std::uint64_t revision,
                               std::uint64_t sequence)
    {
        if (!session || session->IsClosing()) return;

        if (session->HasCapability(CollabCap_ChunkedSnapshot) && sceneJson.size() > kCollabChunkThresholdBytes)
        {
            const std::uint64_t snapshotId = nextSnapshotId++;
            const std::uint64_t totalBytes = static_cast<std::uint64_t>(sceneJson.size());
            const std::uint32_t totalChunks = static_cast<std::uint32_t>(
                (sceneJson.size() + kCollabChunkThresholdBytes - 1u) / kCollabChunkThresholdBytes);

            session->Send(MakeCollabFrame(SceneSnapshotBeginToJson(snapshotId, revision, totalChunks, totalBytes)));
            for (std::uint32_t chunkIdx = 0; chunkIdx < totalChunks; ++chunkIdx)
            {
                const std::size_t offset = static_cast<std::size_t>(chunkIdx) * kCollabChunkThresholdBytes;
                const std::size_t len = std::min(kCollabChunkThresholdBytes, sceneJson.size() - offset);
                session->Send(MakeCollabFrame(SceneSnapshotChunkToJson(snapshotId, chunkIdx, sceneJson.substr(offset, len))));
            }
            session->Send(MakeCollabFrame(SceneSnapshotEndToJson(snapshotId, revision, sequence)));
            return;
        }

        session->Send(standardSnapshotFrame);
    }

    void SendSnapshotToSession(const std::shared_ptr<ClientSession>& session,
                               const Scene& scene,
                               std::uint64_t revision,
                               std::uint64_t sequence)
    {
        if (!session || session->IsClosing()) return;
        const std::string sceneJson = scene.ToJsonString();
        if (session->HasCapability(CollabCap_ChunkedSnapshot) && sceneJson.size() > kCollabChunkThresholdBytes)
        {
            SendSnapshotToSession(session, sceneJson, std::string{}, revision, sequence);
            return;
        }
        const std::string standardFrame = MakeCollabFrame(SceneSnapshotToJson(scene, revision, sequence));
        session->Send(standardFrame);
    }

    void BroadcastSceneSnapshotImpl(const Scene& scene,
                                    const std::shared_ptr<ClientSession>& excludeSender = nullptr)
    {
        if (sessions.empty()) return;
        const std::string sceneJson = scene.ToJsonString();
        std::string standardFrame;
        for (const std::shared_ptr<ClientSession>& session : sessions)
        {
            if (!session->IsHandshakeComplete())
            {
                continue;
            }
            if (excludeSender && session.get() == excludeSender.get())
            {
                continue;
            }
            if (session->HasCapability(CollabCap_ChunkedSnapshot) && sceneJson.size() > kCollabChunkThresholdBytes)
            {
                SendSnapshotToSession(session, sceneJson, std::string{}, sceneRevision, nextSequence);
            }
            else
            {
                if (standardFrame.empty())
                {
                    standardFrame = MakeCollabFrame(SceneSnapshotToJson(scene, sceneRevision, nextSequence));
                }
                session->Send(standardFrame);
            }
        }
    }

    bool Start(std::uint16_t listenPort, bool loopbackOnly, const std::string& name)
    {
        Stop(false);
        io.restart();

        static std::atomic<std::uint64_t> sNextSessionId{1};
        hostName = name.empty() ? "Host" : name.substr(0, 48);
        nextPeerId = 2;
        sceneRevision = 1;
        nextSequence = 1;
        historyFloorSequence = 1;
        sessionId = sNextSessionId.fetch_add(1, std::memory_order_relaxed);
        nextSnapshotId = 1;
        lastPollTime = 0.0;

        asio::error_code error;
        const asio::ip::tcp::endpoint endpoint = loopbackOnly
            ? asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), listenPort)
            : asio::ip::tcp::endpoint(asio::ip::tcp::v4(), listenPort);

        acceptor.open(endpoint.protocol(), error);
        if (error)
        {
            pendingLogs.push_back("Collab Host could not open socket: " + error.message());
            return false;
        }

        acceptor.set_option(asio::socket_base::reuse_address(true), error);
        acceptor.bind(endpoint, error);
        if (error)
        {
            pendingLogs.push_back("Collab Host could not bind port " + std::to_string(listenPort) + ": " + error.message());
            asio::error_code ignored;
            acceptor.close(ignored);
            return false;
        }

        acceptor.listen(asio::socket_base::max_listen_connections, error);
        if (error)
        {
            pendingLogs.push_back("Collab Host could not listen: " + error.message());
            asio::error_code ignored;
            acceptor.close(ignored);
            return false;
        }

        running = true;
        port = acceptor.local_endpoint().port();
        pendingLogs.push_back("Collab Host (" + hostName + ") listening on port " + std::to_string(port) + ".");
        AcceptNext();
        return true;
    }

    void Stop(bool logStop)
    {
        const bool wasRunning = running;
        running = false;
        port = 0;

        asio::error_code ignored;
        if (acceptor.is_open())
        {
            acceptor.close(ignored);
        }

        for (const std::shared_ptr<ClientSession>& session : sessions)
        {
            session->Close();
        }
        sessions.clear();
        pendingIncoming.clear();
        stateHistory.clear();
        stateHistoryBytes = 0;
        nextSequence = 1;
        historyFloorSequence = 1;
        incomingMaterialDeltas.clear();
        locks.clear();
        csgGroupLocks.clear();
        presences.clear();

        if (logStop && wasRunning)
        {
            pendingLogs.push_back("Collab Host stopped.");
        }
    }

    void AcceptNext()
    {
        if (!running) return;

        const std::weak_ptr<Impl> weakSelf = weak_from_this();
        const std::uint64_t acceptingSessionId = sessionId;
        acceptor.async_accept(
            [weakSelf, acceptingSessionId](const asio::error_code& error, asio::ip::tcp::socket socket)
            {
                const std::shared_ptr<Impl> self = weakSelf.lock();
                if (!self || !self->running || self->sessionId != acceptingSessionId) return;
                if (error)
                {
                    if (error != asio::error::operation_aborted)
                    {
                        self->pendingLogs.push_back("Collab Host accept error: " + error.message());
                    }
                    return;
                }

                asio::error_code noDelayErr;
                socket.set_option(asio::ip::tcp::no_delay(true), noDelayErr);

                const std::uint32_t peerId = self->nextPeerId++;
                const std::shared_ptr<ClientSession> session =
                    std::make_shared<ClientSession>(std::move(socket), self, peerId);
                session->Touch(self->lastPollTime);
                self->sessions.insert(session);
                self->pendingLogs.push_back("Collab client joined (#" + std::to_string(peerId) + "). Active clients: " + std::to_string(self->sessions.size()));
                session->Start();

                self->AcceptNext();
            });
    }

    void RemoveSession(const std::shared_ptr<ClientSession>& session, const std::string& reason)
    {
        if (!reason.empty())
        {
            pendingLogs.push_back(reason);
        }
        const std::uint32_t peerId = session->PeerId();
        const std::string peerName = session->Name();
        if (sessions.erase(session) > 0)
        {
            presences.erase(peerId);
            const bool locksChanged = ReleaseLocksForPeer(peerId);
            const bool csgLocksChanged = ReleaseCsgLocksForPeer(peerId);
            pendingLogs.push_back("Collab: " + peerName + " left. Active clients: " + std::to_string(sessions.size()));
            BroadcastPeers();
            if (locksChanged) BroadcastLocks();
            if (csgLocksChanged) BroadcastCsgLocks();
        }
    }

    void BroadcastFrame(const std::string& frame,
                        const std::shared_ptr<ClientSession>& excludeSender = nullptr,
                        bool droppable = false,
                        std::uint8_t coalesceKind = kCoalesceNone,
                        std::uint32_t coalesceKey = 0)
    {
        for (const std::shared_ptr<ClientSession>& session : sessions)
        {
            if (!session->IsHandshakeComplete())
            {
                continue;
            }
            if (excludeSender && session.get() == excludeSender.get())
            {
                continue;
            }
            session->Send(frame, droppable, coalesceKind, coalesceKey);
        }
    }
};

CollabServer::CollabServer()
    : impl(std::make_shared<Impl>())
{
}

CollabServer::~CollabServer()
{
    if (impl) impl->Stop(false);
}

bool CollabServer::Start(std::uint16_t port, bool loopbackOnly, const std::string& hostName)
{
    if (!loopbackOnly && port == 0) return false;
    return impl->Start(port, loopbackOnly, hostName);
}

void CollabServer::Stop() { impl->Stop(true); }
bool CollabServer::IsRunning() const { return impl->running; }
std::uint16_t CollabServer::Port() const { return impl->port; }
std::size_t CollabServer::ClientCount() const { return impl->sessions.size(); }
std::uint64_t CollabServer::SceneRevision() const { return impl->sceneRevision; }
std::uint64_t CollabServer::CurrentSequence() const { return impl->nextSequence; }

void CollabServer::SetHostSelectionLock(std::uint32_t objectId, bool multiLock, bool release)
{
    if (!impl->running) return;
    if (impl->SetPeerLock(1u, objectId, multiLock, release))
    {
        impl->BroadcastLocks();
    }
}

void CollabServer::BroadcastTransform(const SetTransformCommand& command)
{
    if (!impl->running) return;
    ++impl->sceneRevision;
    const std::uint64_t seq = ++impl->nextSequence;
    const std::string frame = MakeCollabFrame(TransformToJson(command, seq));
    impl->RecordHistory(seq, CollabMessageKind::SetTransform, command.objectId, frame);
    if (impl->sessions.empty()) return;
    impl->BroadcastFrame(frame, nullptr, false, kCoalesceTransform, command.objectId);
}

void CollabServer::BroadcastUpsertObject(const GameObject& object)
{
    if (!impl->running) return;
    ++impl->sceneRevision;
    const std::uint64_t seq = ++impl->nextSequence;
    const std::string frame = MakeCollabFrame(UpsertObjectToJson(object, seq));
    impl->RecordHistory(seq, CollabMessageKind::UpsertObject, object.id, frame);
    if (impl->sessions.empty()) return;
    impl->BroadcastFrame(frame);
}

void CollabServer::BroadcastDeleteObject(std::uint32_t objectId)
{
    if (!impl->running) return;
    ++impl->sceneRevision;
    const std::uint64_t seq = ++impl->nextSequence;
    const std::string frame = MakeCollabFrame(DeleteObjectToJson(objectId, seq));
    impl->RecordHistory(seq, CollabMessageKind::DeleteObject, objectId, frame);
    if (impl->locks.erase(objectId) > 0)
    {
        impl->BroadcastLocks();
    }
    if (impl->csgGroupLocks.erase(objectId) > 0)
    {
        impl->BroadcastCsgLocks();
    }
    if (!impl->sessions.empty())
    {
        impl->BroadcastFrame(frame);
    }
}

void CollabServer::BroadcastSceneSnapshot(const Scene& scene)
{
    if (!impl->running) return;
    ++impl->sceneRevision;
    ++impl->nextSequence;
    impl->ResetHistoryToCurrentSequence();
    if (impl->sessions.empty()) return;
    try
    {
        impl->BroadcastSceneSnapshotImpl(scene);
    }
    catch (const std::exception& e)
    {
        impl->pendingLogs.push_back(std::string("Collab Host snapshot error: ") + e.what());
    }
}

void CollabServer::BroadcastSceneSettings(const SceneLighting& lighting, const DayNightCycle& dayNight)
{
    if (!impl->running) return;
    ++impl->sceneRevision;
    const std::uint64_t seq = ++impl->nextSequence;
    const std::string frame = MakeCollabFrame(SceneSettingsDeltaToJson(lighting, dayNight, impl->sceneRevision, seq));
    impl->RecordHistory(seq, CollabMessageKind::SceneSettingsDelta, 0u, frame);
    if (impl->sessions.empty()) return;
    impl->BroadcastFrame(frame);
}

void CollabServer::BroadcastMaterialDelta(const std::string& materialKey, const std::string& materialJson)
{
    if (!impl->running || materialKey.empty()) return;
    ++impl->sceneRevision;
    const std::uint64_t seq = ++impl->nextSequence;
    const std::string frame = MakeCollabFrame(MaterialDeltaToJson(materialKey, materialJson, 1u, seq));
    impl->RecordHistory(seq, CollabMessageKind::MaterialDelta, 0u, frame);
    if (impl->sessions.empty()) return;
    impl->BroadcastFrame(frame);
}

void CollabServer::BroadcastHostPresence(const CollabPresence& presence)
{
    if (!impl->running || impl->sessions.empty()) return;
    CollabPresence stamped = presence;
    stamped.peerId = 1u;
    impl->BroadcastFrame(MakeCollabFrame(PresenceToJson(stamped)), nullptr, true,
                         kCoalescePresence, 1u);
}

CollabServer::CsgLockResult CollabServer::TryAcquireCsgGroupLock(std::uint32_t peerId, std::uint32_t groupId)
{
    CsgLockResult result{};
    if (groupId == 0)
    {
        result.granted = false;
        result.reason = "ID de grupo CSG invalido";
        return result;
    }

    const std::uint32_t effectivePeerId = Impl::NormalizePeerId(peerId);
    const auto it = impl->csgGroupLocks.find(groupId);
    if (it == impl->csgGroupLocks.end())
    {
        impl->csgGroupLocks[groupId] = effectivePeerId;
        result.granted = true;
        result.ownerPeerId = effectivePeerId;
        result.ownerName = impl->PeerNameForId(effectivePeerId);
        if (impl->running)
        {
            impl->BroadcastCsgLocks();
        }
        return result;
    }

    if (it->second == effectivePeerId)
    {
        result.granted = true;
        result.ownerPeerId = effectivePeerId;
        result.ownerName = impl->PeerNameForId(effectivePeerId);
        return result;
    }

    result.granted = false;
    result.ownerPeerId = it->second;
    result.ownerName = impl->PeerNameForId(it->second);
    result.reason = "Grupo bloqueado por " + result.ownerName;
    return result;
}

void CollabServer::ReleaseCsgGroupLock(std::uint32_t peerId, std::uint32_t groupId)
{
    const std::uint32_t effectivePeerId = Impl::NormalizePeerId(peerId);
    bool changed = false;
    if (groupId == 0)
    {
        changed = impl->ReleaseCsgLocksForPeer(effectivePeerId);
    }
    else
    {
        const auto it = impl->csgGroupLocks.find(groupId);
        if (it != impl->csgGroupLocks.end() && it->second == effectivePeerId)
        {
            impl->csgGroupLocks.erase(it);
            changed = true;
        }
    }

    if (changed && impl->running)
    {
        impl->BroadcastCsgLocks();
    }
}

std::unordered_map<std::uint32_t, std::uint32_t> CollabServer::CsgGroupLocks() const
{
    return impl->csgGroupLocks;
}

CollabServer::CsgCommitResult CollabServer::TryCommitCsgGroup(Scene& hostScene,
                                                              std::uint32_t peerId,
                                                              const GameObject& proposedGroup,
                                                              std::uint64_t expectedVersion,
                                                              const std::string& commitMode,
                                                              bool releaseLockAfterApply,
                                                              std::uint64_t requestId)
{
    CsgCommitResult result{};
    const std::uint32_t effectivePeerId = Impl::NormalizePeerId(peerId);
    const std::uint32_t groupId = proposedGroup.id;

    if (groupId == 0 || !proposedGroup.csgGroup.has_value())
    {
        result.accepted = false;
        result.reason = "Grupo CSG invalido";
        return result;
    }

    const GameObject* existing = hostScene.Find(groupId);
    const std::uint64_t currentVersion =
        (existing != nullptr && existing->csgGroup.has_value()) ? existing->csgGroup->version : 0u;

    // 1. Check dedicated CSG group lock ownership
    const auto lockIt = impl->csgGroupLocks.find(groupId);
    if (lockIt != impl->csgGroupLocks.end() && lockIt->second != effectivePeerId)
    {
        result.accepted = false;
        result.version = currentVersion;
        result.ownerPeerId = lockIt->second;
        result.ownerName = impl->PeerNameForId(lockIt->second);
        result.reason = "Grupo bloqueado por " + result.ownerName;
        if (existing != nullptr)
        {
            result.authoritativeObject = *existing;
        }
        return result;
    }

    // 2. Optimistic version check against authoritative hostScene
    if (existing != nullptr && existing->csgGroup.has_value())
    {
        if (existing->csgGroup->version != expectedVersion)
        {
            result.accepted = false;
            result.version = existing->csgGroup->version;
            if (lockIt != impl->csgGroupLocks.end())
            {
                result.ownerPeerId = lockIt->second;
                result.ownerName = impl->PeerNameForId(lockIt->second);
            }
            result.reason = "Conflicto de version: otro participante modifico este grupo";
            result.authoritativeObject = *existing;
            return result;
        }
    }
    else if (expectedVersion != 0)
    {
        result.accepted = false;
        result.version = 0;
        result.reason = "Conflicto de version: otro participante modifico este grupo";
        if (existing != nullptr)
        {
            result.authoritativeObject = *existing;
        }
        return result;
    }

    // 3. Apply proposed group with incremented authoritative version
    GameObject applied = proposedGroup;
    const std::uint64_t newVersion = currentVersion + 1u;
    applied.csgGroup->version = newVersion;

    if (!hostScene.Upsert(applied))
    {
        result.accepted = false;
        result.version = currentVersion;
        result.reason = "No se pudo aplicar el grupo CSG";
        if (existing != nullptr)
        {
            result.authoritativeObject = *existing;
        }
        return result;
    }

    // 4. Increment scene revision and broadcast CsgGroupCommitted BEFORE releasing lock (flush-before-release)
    ++impl->sceneRevision;
    const std::uint64_t seq = ++impl->nextSequence;
    const std::string authorName = impl->PeerNameForId(effectivePeerId);
    const std::string mode = commitMode.empty() ? std::string("edit") : commitMode;
    const std::string committedFrame = MakeCollabFrame(
        CsgGroupCommittedToJson(groupId, newVersion, effectivePeerId, authorName,
                                requestId, applied, mode, impl->sceneRevision, seq));
    impl->RecordHistory(seq, CollabMessageKind::CsgGroupCommitted, groupId, committedFrame);

    if (impl->running && !impl->sessions.empty())
    {
        impl->BroadcastFrame(committedFrame);
    }

    // 5. Release lock after flush if requested and owned by this peer
    if (releaseLockAfterApply)
    {
        const auto ownedIt = impl->csgGroupLocks.find(groupId);
        if (ownedIt != impl->csgGroupLocks.end() && ownedIt->second == effectivePeerId)
        {
            impl->csgGroupLocks.erase(ownedIt);
            if (impl->running)
            {
                impl->BroadcastCsgLocks();
            }
        }
    }

    result.accepted = true;
    result.version = newVersion;
    result.ownerPeerId = effectivePeerId;
    result.ownerName = authorName;
    result.authoritativeObject = std::move(applied);
    return result;
}

std::vector<CollabPeerInfo> CollabServer::Peers() const
{
    if (!impl->running) return {};
    return impl->BuildPeerList();
}

const std::unordered_map<std::uint32_t, std::uint32_t>& CollabServer::Locks() const
{
    return impl->locks;
}

const std::unordered_map<std::uint32_t, CollabPresence>& CollabServer::Presences() const
{
    return impl->presences;
}

std::uint32_t CollabServer::LockOwner(std::uint32_t objectId) const
{
    const auto it = impl->locks.find(objectId);
    return it != impl->locks.end() ? it->second : 0u;
}

bool CollabServer::IsLockedByOther(std::uint32_t objectId) const
{
    const std::uint32_t owner = LockOwner(objectId);
    return owner != 0u && owner != 1u;
}

void CollabServer::Poll(Scene& scene, bool applyToScene, double nowSeconds,
                        bool& sceneModified, std::vector<std::string>& logs)
{
    impl->lastPollTime = nowSeconds;
    if (impl->running)
    {
        impl->io.poll();
    }

    if (!impl->pendingIncoming.empty())
    {
        std::vector<Impl::IncomingEdit> edits;
        edits.swap(impl->pendingIncoming);

        for (const Impl::IncomingEdit& edit : edits)
        {
            const std::shared_ptr<Impl::ClientSession> sender = edit.sender.lock();
            const std::uint32_t senderId = edit.senderPeerId;
            if (sender)
            {
                if (sender->IsClosing()) continue;
                sender->Touch(nowSeconds);
            }

            if (edit.message.kind == CollabMessageKind::Ping)
            {
                if (sender)
                {
                    sender->Send(MakeCollabFrame(PongToJson(edit.message.nonce)));
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::Pong ||
                edit.message.kind == CollabMessageKind::SynchronizationReady)
            {
                continue;
            }

            if (edit.message.kind == CollabMessageKind::RequestSnapshot)
            {
                if (sender)
                {
                    try
                    {
                        sender->Send(MakeCollabFrame(LockStateToJson(impl->locks)));
                        if (!impl->csgGroupLocks.empty())
                        {
                            sender->Send(MakeCollabFrame(CsgGroupLockStateToJson(impl->csgGroupLocks)));
                        }
                        impl->SendSnapshotToSession(sender, scene, impl->sceneRevision, impl->nextSequence);
                        sender->Send(MakeCollabFrame(RecoveryCompleteToJson(impl->nextSequence, false)));
                    }
                    catch (const std::exception& e)
                    {
                        impl->pendingLogs.push_back(std::string("Collab Host resync snapshot failed: ") + e.what());
                    }
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::Hello)
            {
                if (sender)
                {
                    const std::uint32_t ver = edit.message.protocolVersion;
                    if (ver > 0 && ver != kCollabProtocolVersion && ver != 1u)
                    {
                        const std::string reason =
                            "Unsupported protocol version " + std::to_string(ver) +
                            " (server expects " + std::to_string(kCollabProtocolVersion) + ").";
                        impl->pendingLogs.push_back("Collab Host rejected client #" + std::to_string(senderId) + ": " + reason);
                        sender->SendAndClose(MakeCollabFrame(ConnectionRejectedToJson(reason)),
                                             "Collab Host rejected incompatible peer #" + std::to_string(senderId) + ".");
                        continue;
                    }

                    sender->SetName(edit.message.peerName);
                    sender->SetProtocolInfo(ver == 0 ? 1u : ver, edit.message.capabilities);
                    impl->pendingLogs.push_back("Collab: " + sender->Name() + " identified.");

                    if (!sender->IsHandshakeComplete())
                    {
                        try
                        {
                            const std::vector<CollabPeerInfo> peers = impl->BuildPeerList();
                            sender->Send(MakeCollabFrame(WelcomeToJson(
                                sender->PeerId(), peers, impl->locks, impl->sceneRevision,
                                kCollabProtocolVersion, kCollabDefaultCapabilities, impl->csgGroupLocks,
                                impl->nextSequence, impl->sessionId)));

                            const std::uint64_t lastSeq = edit.message.sequence;
                            const bool sessionMatches = (edit.message.sessionId == 0u || edit.message.sessionId == impl->sessionId);
                            const bool canDeltaRecover =
                                sessionMatches &&
                                lastSeq > 0u &&
                                lastSeq >= impl->historyFloorSequence &&
                                lastSeq <= impl->nextSequence &&
                                sender->HasCapability(CollabCap_DeltaRecovery);

                            if (canDeltaRecover)
                            {
                                for (const Impl::HistoryEntry& entry : impl->stateHistory)
                                {
                                    if (entry.sequence > lastSeq)
                                    {
                                        sender->Send(entry.frame);
                                    }
                                }
                                sender->Send(MakeCollabFrame(RecoveryCompleteToJson(impl->nextSequence, true)));
                            }
                            else
                            {
                                impl->SendSnapshotToSession(sender, scene, impl->sceneRevision, impl->nextSequence);
                                sender->Send(MakeCollabFrame(RecoveryCompleteToJson(impl->nextSequence, false)));
                            }

                            sender->SetHandshakeComplete(true);
                        }
                        catch (const std::exception& e)
                        {
                            impl->pendingLogs.push_back(std::string("Collab Host initial sync failed: ") + e.what());
                        }
                    }

                    impl->BroadcastPeers();
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::LockRequest)
            {
                if (impl->SetPeerLock(senderId, edit.message.objectId, edit.message.multiLock, edit.message.release))
                {
                    impl->BroadcastLocks();
                }
                else if (sender)
                {
                    // Send authoritative lock state back if request was denied (already locked by someone else).
                    sender->Send(MakeCollabFrame(LockStateToJson(impl->locks)));
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::CsgGroupLockRequest)
            {
                if (edit.message.release || edit.message.objectId == 0)
                {
                    ReleaseCsgGroupLock(senderId, edit.message.objectId);
                    if (sender)
                    {
                        sender->Send(MakeCollabFrame(CsgGroupLockStateToJson(impl->csgGroupLocks)));
                    }
                }
                else
                {
                    const CsgLockResult res = TryAcquireCsgGroupLock(senderId, edit.message.objectId);
                    if (sender)
                    {
                        sender->Send(MakeCollabFrame(CsgGroupLockResultToJson(
                            edit.message.objectId, res.granted, res.ownerPeerId, res.ownerName, res.reason)));
                    }
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::CsgGroupCommit)
            {
                if (applyToScene)
                {
                    const CsgCommitResult res = TryCommitCsgGroup(
                        scene, senderId, edit.message.object, edit.message.expectedVersion,
                        edit.message.commitMode, edit.message.releaseLockAfterApply, edit.message.requestId);
                    if (res.accepted)
                    {
                        sceneModified = true;
                    }
                    else if (sender)
                    {
                        sender->Send(MakeCollabFrame(CsgGroupRejectToJson(
                            edit.message.objectId, res.version, res.ownerPeerId, res.ownerName,
                            edit.message.requestId, res.reason, res.authoritativeObject)));
                    }
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::SceneSettingsDelta)
            {
                if (applyToScene)
                {
                    scene.lighting = edit.message.lighting;
                    scene.dayNight = edit.message.dayNight;
                    ++impl->sceneRevision;
                    const std::uint64_t seq = ++impl->nextSequence;
                    sceneModified = true;
                    const std::string frame = MakeCollabFrame(
                        SceneSettingsDeltaToJson(scene.lighting, scene.dayNight, impl->sceneRevision, seq));
                    impl->RecordHistory(seq, CollabMessageKind::SceneSettingsDelta, 0u, frame);
                    impl->BroadcastFrame(frame, sender);
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::MaterialDelta)
            {
                if (!edit.message.materialKey.empty())
                {
                    ++impl->sceneRevision;
                    const std::uint64_t seq = ++impl->nextSequence;
                    const std::string frame = MakeCollabFrame(
                        MaterialDeltaToJson(edit.message.materialKey, edit.message.materialJson, senderId, seq));
                    impl->RecordHistory(seq, CollabMessageKind::MaterialDelta, 0u, frame);
                    impl->BroadcastFrame(frame, sender);
                    impl->incomingMaterialDeltas.push_back({
                        edit.message.materialKey,
                        edit.message.materialJson,
                        senderId
                    });
                    sceneModified = true;
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::Presence)
            {
                CollabPresence p = edit.message.presence;
                p.peerId = senderId;
                p.lastSeenTime = nowSeconds;
                if (p.hasPointer) p.lastPointerTime = nowSeconds;
                else if (const auto prev = impl->presences.find(senderId); prev != impl->presences.end())
                {
                    p.lastPointerTime = prev->second.lastPointerTime;
                }
                impl->presences[senderId] = p;
                impl->BroadcastFrame(MakeCollabFrame(PresenceToJson(p)), sender, true,
                                     kCoalescePresence, senderId);
                continue;
            }

            // Authoritative lock check before applying scene mutations from a remote peer.
            if (applyToScene)
            {
                if (edit.message.kind == CollabMessageKind::SceneSnapshot)
                {
                    // Protect any objects or CSG groups currently locked by other peers from being overwritten.
                    std::unordered_set<std::uint32_t> protectedIds;
                    for (const auto& [objId, ownerId] : impl->locks)
                    {
                        if (ownerId != senderId) protectedIds.insert(objId);
                    }
                    for (const auto& [groupId, ownerId] : impl->csgGroupLocks)
                    {
                        if (ownerId != senderId) protectedIds.insert(groupId);
                    }

                    std::vector<GameObject> preservedObjects;
                    preservedObjects.reserve(protectedIds.size());
                    for (std::uint32_t objId : protectedIds)
                    {
                        if (const GameObject* authoritative = scene.Find(objId))
                        {
                            preservedObjects.push_back(*authoritative);
                        }
                    }

                    scene = edit.message.scene;
                    for (const GameObject& preserved : preservedObjects)
                    {
                        scene.Upsert(preserved);
                    }

                    ++impl->sceneRevision;
                    ++impl->nextSequence;
                    impl->ResetHistoryToCurrentSequence();
                    sceneModified = true;
                    try
                    {
                        // If locked objects were preserved, resync sender too so everyone converges.
                        impl->BroadcastSceneSnapshotImpl(scene, preservedObjects.empty() ? sender : nullptr);
                    }
                    catch (const std::exception& e)
                    {
                        impl->pendingLogs.push_back(std::string("Collab Host snapshot broadcast error: ") + e.what());
                    }
                    continue;
                }

                std::uint32_t targetObjId = 0;
                if (edit.message.kind == CollabMessageKind::SetTransform) targetObjId = edit.message.transform.objectId;
                else if (edit.message.kind == CollabMessageKind::UpsertObject) targetObjId = edit.message.object.id;
                else if (edit.message.kind == CollabMessageKind::DeleteObject) targetObjId = edit.message.objectId;

                if (targetObjId != 0)
                {
                    const auto lockIt = impl->locks.find(targetObjId);
                    const auto csgLockIt = impl->csgGroupLocks.find(targetObjId);
                    const bool lockedByOther =
                        (lockIt != impl->locks.end() && lockIt->second != senderId) ||
                        (csgLockIt != impl->csgGroupLocks.end() && csgLockIt->second != senderId);
                    if (lockedByOther)
                    {
                        // Rejected: another peer owns this object's lock. Restore authoritative state on sender.
                        if (sender)
                        {
                            if (const GameObject* authoritative = scene.Find(targetObjId))
                            {
                                sender->Send(MakeCollabFrame(UpsertObjectToJson(*authoritative)));
                            }
                            sender->Send(MakeCollabFrame(LockStateToJson(impl->locks)));
                            if (!impl->csgGroupLocks.empty())
                            {
                                sender->Send(MakeCollabFrame(CsgGroupLockStateToJson(impl->csgGroupLocks)));
                            }
                        }
                        continue;
                    }
                }

                if (ApplyCollabMessage(scene, edit.message))
                {
                    ++impl->sceneRevision;
                    const std::uint64_t seq = ++impl->nextSequence;
                    sceneModified = true;
                    if (edit.message.kind == CollabMessageKind::DeleteObject)
                    {
                        if (impl->locks.erase(edit.message.objectId) > 0) impl->BroadcastLocks();
                        if (impl->csgGroupLocks.erase(edit.message.objectId) > 0) impl->BroadcastCsgLocks();
                    }

                    std::string sequencedFrame;
                    if (edit.message.kind == CollabMessageKind::SetTransform)
                    {
                        sequencedFrame = MakeCollabFrame(TransformToJson(edit.message.transform, seq));
                        impl->RecordHistory(seq, CollabMessageKind::SetTransform, targetObjId, sequencedFrame);
                        impl->BroadcastFrame(sequencedFrame, sender, false,
                                             kCoalesceTransform, edit.message.transform.objectId);
                    }
                    else if (edit.message.kind == CollabMessageKind::UpsertObject)
                    {
                        sequencedFrame = MakeCollabFrame(UpsertObjectToJson(edit.message.object, seq));
                        impl->RecordHistory(seq, CollabMessageKind::UpsertObject, targetObjId, sequencedFrame);
                        impl->BroadcastFrame(sequencedFrame, sender);
                    }
                    else if (edit.message.kind == CollabMessageKind::DeleteObject)
                    {
                        sequencedFrame = MakeCollabFrame(DeleteObjectToJson(edit.message.objectId, seq));
                        impl->RecordHistory(seq, CollabMessageKind::DeleteObject, targetObjId, sequencedFrame);
                        impl->BroadcastFrame(sequencedFrame, sender);
                    }
                    else
                    {
                        impl->BroadcastFrame(MakeCollabFrame(edit.rawJson), sender);
                    }
                }
                else
                {
                    impl->pendingLogs.push_back("Collab Host could not apply remote edit; resyncing client.");
                    if (sender)
                    {
                        try
                        {
                            sender->Send(MakeCollabFrame(LockStateToJson(impl->locks)));
                            impl->SendSnapshotToSession(sender, scene, impl->sceneRevision, impl->nextSequence);
                            sender->Send(MakeCollabFrame(RecoveryCompleteToJson(impl->nextSequence, false)));
                        }
                        catch (const std::exception&)
                        {
                        }
                    }
                }
            }
        }
    }

    // Reap silent peers after heartbeat timeout so dropped PCs release locks promptly
    constexpr double kPeerIdleTimeoutSec = 15.0;
    if (impl->running && nowSeconds > 0.0 && !impl->sessions.empty())
    {
        std::vector<std::shared_ptr<Impl::ClientSession>> timedOut;
        for (const std::shared_ptr<Impl::ClientSession>& session : impl->sessions)
        {
            if (session->LastActivityTime() > 0.0 && (nowSeconds - session->LastActivityTime()) > kPeerIdleTimeoutSec)
            {
                timedOut.push_back(session);
            }
        }
        for (const std::shared_ptr<Impl::ClientSession>& session : timedOut)
        {
            session->Close();
            impl->RemoveSession(session, "Collab: " + session->Name() + " timed out.");
        }
    }

    if (!impl->pendingLogs.empty())
    {
        logs.insert(logs.end(), impl->pendingLogs.begin(), impl->pendingLogs.end());
        impl->pendingLogs.clear();
    }
}

std::vector<CollabServer::MaterialDeltaEvent> CollabServer::DrainMaterialDeltas()
{
    std::vector<MaterialDeltaEvent> out;
    out.swap(impl->incomingMaterialDeltas);
    return out;
}
