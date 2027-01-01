#include "CollabClient.h"
#include "CollabFrame.h"
#include <asio.hpp>
#include <algorithm>
#include <chrono>
#include <iterator>
#include <list>
#include <utility>

namespace {
constexpr int kMaxReconnectAttempts = 5;
constexpr double kReconnectDelaysSec[kMaxReconnectAttempts] = {0.5, 1.5, 3.0, 5.0, 8.0};
constexpr std::size_t kCollabMaxReadBufferBytes = 64 * 1024 * 1024;
constexpr std::uint32_t kMaxSnapshotChunks = 65536;
constexpr std::uint8_t kCoalesceNone = 0;
constexpr std::uint8_t kCoalesceTransform = 1;
constexpr std::uint8_t kCoalescePresence = 2;
} // namespace

struct CollabClient::Impl : public std::enable_shared_from_this<CollabClient::Impl>
{
    asio::io_context io;
    asio::ip::tcp::resolver resolver{io};

    bool connecting = false;
    bool connected = false;
    bool autoReconnect = true;
    bool reconnecting = false;
    int reconnectAttempt = 0;
    std::chrono::steady_clock::time_point nextReconnectAt{};

    std::string savedHost;
    std::uint16_t savedPort = 0;
    std::string localName = "Guest";
    std::string endpointLabel;

    std::uint32_t localPeerId = 0;
    std::uint64_t sceneRevision = 0;
    std::uint64_t lastSequence = 0;
    std::uint64_t serverSessionId = 0;
    std::uint64_t connectionGeneration = 0;
    std::uint32_t serverProtocolVersion = 1;
    std::uint32_t serverCapabilities = CollabCap_None;
    std::string rejectionReason;
    bool justSynced = false;
    bool recoveredIncrementally = false;
    double lastReceiveTime = 0.0;
    double lastPingSentTime = 0.0;
    double lastRttMs = 0.0;
    std::uint64_t nextPingNonce = 1;
    std::uint64_t pendingPingNonce = 0;
    std::vector<CollabPeerInfo> peers;
    std::unordered_map<std::uint32_t, std::uint32_t> locks;
    std::unordered_map<std::uint32_t, std::uint32_t> csgLocks;
    std::unordered_map<std::uint32_t, CollabPresence> presences;

    struct PendingChunkedSnapshot
    {
        bool active = false;
        std::uint64_t snapshotId = 0;
        std::uint64_t revision = 0;
        std::uint32_t totalChunks = 0;
        std::uint64_t totalBytes = 0;
        std::vector<std::string> chunks;
        std::vector<bool> received;
        std::uint32_t receivedCount = 0;
    };
    PendingChunkedSnapshot chunkedSnapshot;

    struct QueuedFrame
    {
        std::string data;
        bool droppable = false;
        std::uint8_t coalesceKind = kCoalesceNone;
        std::uint32_t coalesceKey = 0;
    };

    struct Connection
    {
        explicit Connection(asio::io_context& io) : socket(io) {}

        asio::ip::tcp::socket socket;
        std::string readBuffer;
        std::list<QueuedFrame> writeQueue;
    };
    std::shared_ptr<Connection> connection;
    std::vector<CollabMessage> pendingIncoming;
    std::vector<std::string> pendingLogs;

    std::vector<CsgLockResultEvent> pendingCsgLockResults;
    std::vector<CsgCommitEvent> pendingCsgCommits;
    std::vector<CsgRejectEvent> pendingCsgRejects;
    std::vector<SceneSettingsDeltaEvent> pendingSceneSettingsDeltas;
    std::vector<MaterialDeltaEvent> pendingMaterialDeltas;

    void UpdateSequence(std::uint64_t seq)
    {
        if (seq > lastSequence)
        {
            lastSequence = seq;
        }
    }

    void BeginNewConnection(const std::string& host, std::uint16_t port,
                            const std::string& name, bool allowAutoReconnect)
    {
        if (!savedHost.empty() && (host != savedHost || port != savedPort))
        {
            lastSequence = 0;
            serverSessionId = 0;
        }
        rejectionReason.clear();
        savedHost = host;
        savedPort = port;
        localName = name.empty() ? "Guest" : name.substr(0, 48);
        autoReconnect = allowAutoReconnect;
        reconnecting = false;
        reconnectAttempt = 0;
        endpointLabel = host + ":" + std::to_string(port);
        pendingLogs.push_back("Collab: connecting to " + endpointLabel + "...");
        StartAsyncConnect();
    }

    void StartAsyncConnect()
    {
        CloseSocketOnly();
        io.restart();
        connection = std::make_shared<Connection>(io);
        connecting = true;
        connected = false;

        const std::uint64_t gen = ++connectionGeneration;
        const std::weak_ptr<Impl> weakSelf = weak_from_this();
        resolver.async_resolve(
            savedHost,
            std::to_string(savedPort),
            [weakSelf, gen](const asio::error_code& resolveError,
                        const asio::ip::tcp::resolver::results_type& endpoints)
            {
                const std::shared_ptr<Impl> self = weakSelf.lock();
                if (!self || self->connectionGeneration != gen) return;
                if (resolveError)
                {
                    if (resolveError != asio::error::operation_aborted)
                    {
                        self->HandleConnectionDrop("Collab resolve failed: " + resolveError.message());
                    }
                    return;
                }

                const std::shared_ptr<Connection> current = self->connection;
                asio::async_connect(
                    current->socket,
                    endpoints,
                    [weakSelf, current, gen](const asio::error_code& connectError, const asio::ip::tcp::endpoint&)
                    {
                        const std::shared_ptr<Impl> client = weakSelf.lock();
                        if (!client || client->connectionGeneration != gen) return;
                        if (connectError)
                        {
                            if (connectError != asio::error::operation_aborted)
                            {
                                client->HandleConnectionDrop("Collab connect failed: " + connectError.message());
                            }
                            return;
                        }

                        asio::error_code noDelayErr;
                        current->socket.set_option(asio::ip::tcp::no_delay(true), noDelayErr);

                        const bool wasReconnecting = client->reconnecting;
                        client->connecting = false;
                        client->connected = true;
                        client->reconnecting = false;
                        client->reconnectAttempt = 0;
                        client->pendingLogs.push_back(
                            wasReconnecting
                                ? ("Collab reconnected to " + client->endpointLabel + ".")
                                : ("Collab connected to " + client->endpointLabel + "."));
                        client->EnqueueFrame(MakeCollabFrame(
                            HelloToJson(client->localName, kCollabProtocolVersion, kCollabDefaultCapabilities,
                                        client->lastSequence, client->serverSessionId)));
                        client->ReadNext();
                    });
            });
    }

    void HandleConnectionDrop(const std::string& reason)
    {
        CloseSocketOnly();
        if (!reason.empty())
        {
            pendingLogs.push_back(reason);
        }

        if (autoReconnect && !savedHost.empty() && savedPort != 0 && reconnectAttempt < kMaxReconnectAttempts)
        {
            const double delay = kReconnectDelaysSec[reconnectAttempt];
            ++reconnectAttempt;
            reconnecting = true;
            nextReconnectAt = std::chrono::steady_clock::now() +
                std::chrono::milliseconds(static_cast<int>(delay * 1000.0));
            pendingLogs.push_back("Collab: reconnecting (" + std::to_string(reconnectAttempt) +
                                  "/" + std::to_string(kMaxReconnectAttempts) + ")...");
        }
        else
        {
            if (reconnecting)
            {
                pendingLogs.push_back("Collab: reconnect failed after " + std::to_string(kMaxReconnectAttempts) + " attempts.");
            }
            reconnecting = false;
            autoReconnect = false;
        }
    }

    void CloseSocketOnly()
    {
        ++connectionGeneration;
        connecting = false;
        connected = false;
        asio::error_code ignored;
        resolver.cancel();
        if (connection && connection->socket.is_open())
        {
            connection->socket.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
            connection->socket.close(ignored);
        }
        // Cancelled IO can still complete on a later poll. Its handlers own the old connection.
        connection.reset();
        pendingIncoming.clear();
        pendingCsgLockResults.clear();
        pendingCsgCommits.clear();
        pendingCsgRejects.clear();
        pendingSceneSettingsDeltas.clear();
        pendingMaterialDeltas.clear();
        chunkedSnapshot = PendingChunkedSnapshot{};
        localPeerId = 0;
        sceneRevision = 0;
        serverProtocolVersion = 1;
        serverCapabilities = CollabCap_None;
        justSynced = false;
        recoveredIncrementally = false;
        lastReceiveTime = 0.0;
        lastPingSentTime = 0.0;
        pendingPingNonce = 0;
        peers.clear();
        locks.clear();
        csgLocks.clear();
        presences.clear();
    }

    void ManualDisconnect(bool logDisconnect)
    {
        const bool wasActive = connected || connecting || reconnecting;
        autoReconnect = false;
        reconnecting = false;
        reconnectAttempt = 0;
        lastSequence = 0;
        serverSessionId = 0;
        savedHost.clear();
        savedPort = 0;
        CloseSocketOnly();
        if (logDisconnect && wasActive)
        {
            pendingLogs.push_back("Collab disconnected.");
        }
    }

    void EnqueueFrame(std::string frame, bool droppable = false,
                      std::uint8_t coalesceKind = kCoalesceNone, std::uint32_t coalesceKey = 0)
    {
        if (!connected) return;
        std::list<QueuedFrame>& writeQueue = connection->writeQueue;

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
            auto it = std::find_if(std::next(writeQueue.begin()), writeQueue.end(),
                                   [](const QueuedFrame& q) { return q.droppable; });
            if (it != writeQueue.end())
            {
                writeQueue.erase(it);
            }
            else
            {
                HandleConnectionDrop("Collab write queue overflow.");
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

    void ReadNext()
    {
        if (!connected) return;
        const std::uint64_t gen = connectionGeneration;
        const std::weak_ptr<Impl> weakSelf = weak_from_this();
        const std::shared_ptr<Connection> current = connection;

        asio::async_read_until(
            current->socket,
            asio::dynamic_buffer(current->readBuffer, kCollabMaxReadBufferBytes),
            '\n',
            [weakSelf, current, gen](const asio::error_code& error, std::size_t)
            {
                const std::shared_ptr<Impl> self = weakSelf.lock();
                if (!self || self->connectionGeneration != gen || !self->connected) return;
                if (error == asio::error::eof && current->readBuffer.empty())
                {
                    self->HandleConnectionDrop("Collab server closed the connection.");
                    return;
                }

                if (error)
                {
                    if (error != asio::error::operation_aborted)
                    {
                        self->HandleConnectionDrop("Collab read error: " + error.message());
                    }
                    return;
                }

                const std::optional<std::string> raw = TryReadCollabFrame(current->readBuffer);
                if (raw)
                {
                    std::optional<CollabMessage> msg = CollabMessageFromJson(*raw);
                    if (msg)
                    {
                        self->pendingIncoming.push_back(std::move(*msg));
                    }
                    else
                    {
                        self->pendingLogs.push_back("Collab ignored invalid message from server.");
                    }
                }

                self->ReadNext();
            });
    }

    void WriteNext()
    {
        if (!connected || connection->writeQueue.empty()) return;

        const std::uint64_t gen = connectionGeneration;
        const std::weak_ptr<Impl> weakSelf = weak_from_this();
        const std::shared_ptr<Connection> current = connection;
        asio::async_write(
            current->socket,
            asio::buffer(current->writeQueue.front().data),
            [weakSelf, current, gen](const asio::error_code& error, std::size_t)
            {
                const std::shared_ptr<Impl> self = weakSelf.lock();
                if (!self || self->connectionGeneration != gen || !self->connected) return;
                if (error)
                {
                    if (error != asio::error::operation_aborted)
                    {
                        self->HandleConnectionDrop("Collab write error: " + error.message());
                    }
                    return;
                }

                current->writeQueue.pop_front();
                self->WriteNext();
            });
    }
};

CollabClient::CollabClient()
    : impl(std::make_shared<Impl>())
{
}

CollabClient::~CollabClient()
{
    if (impl) impl->ManualDisconnect(false);
}

bool CollabClient::Connect(const std::string& host, std::uint16_t port,
                           const std::string& localName, bool autoReconnect)
{
    if (host.empty() || port == 0) return false;
    impl->BeginNewConnection(host, port, localName, autoReconnect);
    return true;
}

void CollabClient::Disconnect() { impl->ManualDisconnect(true); }
bool CollabClient::IsConnected() const { return impl->connected; }
bool CollabClient::IsConnecting() const { return impl->connecting; }
bool CollabClient::IsReconnecting() const { return impl->reconnecting; }
int CollabClient::ReconnectAttempt() const { return impl->reconnectAttempt; }
std::string CollabClient::EndpointLabel() const { return impl->endpointLabel; }
std::uint32_t CollabClient::LocalPeerId() const { return impl->localPeerId; }
std::uint64_t CollabClient::SceneRevision() const { return impl->sceneRevision; }
std::uint64_t CollabClient::LastSequence() const { return impl->lastSequence; }
void CollabClient::SetLastSequenceForReconnect(std::uint64_t seq)
{
    impl->lastSequence = seq;
    impl->serverSessionId = 0;
}
std::uint32_t CollabClient::ServerProtocolVersion() const { return impl->serverProtocolVersion; }
std::uint32_t CollabClient::ServerCapabilities() const { return impl->serverCapabilities; }
const std::string& CollabClient::RejectionReason() const { return impl->rejectionReason; }
double CollabClient::LastRttMs() const { return impl->lastRttMs; }
bool CollabClient::ConsumeJustSynced()
{
    const bool value = impl->justSynced;
    impl->justSynced = false;
    return value;
}
bool CollabClient::ConsumeRecoveredIncrementally()
{
    const bool value = impl->recoveredIncrementally;
    impl->recoveredIncrementally = false;
    return value;
}
const std::vector<CollabPeerInfo>& CollabClient::Peers() const { return impl->peers; }
const std::unordered_map<std::uint32_t, std::uint32_t>& CollabClient::Locks() const { return impl->locks; }
std::unordered_map<std::uint32_t, std::uint32_t> CollabClient::CsgGroupLocks() const { return impl->csgLocks; }
const std::unordered_map<std::uint32_t, CollabPresence>& CollabClient::Presences() const { return impl->presences; }

std::uint32_t CollabClient::LockOwner(std::uint32_t objectId) const
{
    const auto it = impl->locks.find(objectId);
    return it != impl->locks.end() ? it->second : 0u;
}

bool CollabClient::IsLockedByOther(std::uint32_t objectId) const
{
    const std::uint32_t owner = LockOwner(objectId);
    return owner != 0u && owner != impl->localPeerId;
}

void CollabClient::SendTransform(const SetTransformCommand& command)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(TransformToJson(command)), false,
                       kCoalesceTransform, command.objectId);
}

void CollabClient::SendUpsertObject(const GameObject& object)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(UpsertObjectToJson(object)));
}

void CollabClient::SendDeleteObject(std::uint32_t objectId)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(DeleteObjectToJson(objectId)));
}

void CollabClient::SendSceneSnapshot(const Scene& scene)
{
    if (!impl->connected) return;
    try
    {
        impl->EnqueueFrame(MakeCollabFrame(SceneSnapshotToJson(scene)));
    }
    catch (const std::exception& e)
    {
        impl->pendingLogs.push_back(std::string("Collab snapshot error: ") + e.what());
    }
}

void CollabClient::SendSceneSettingsDelta(const SceneLighting& lighting, const DayNightCycle& dayNight)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(SceneSettingsDeltaToJson(lighting, dayNight, impl->sceneRevision)));
}

void CollabClient::SendMaterialDelta(const std::string& materialKey, const std::string& materialJson)
{
    if (!impl->connected || materialKey.empty()) return;
    impl->EnqueueFrame(MakeCollabFrame(MaterialDeltaToJson(materialKey, materialJson, impl->localPeerId, 0u)));
}

void CollabClient::SendLockRequest(std::uint32_t objectId, bool multiLock, bool release)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(LockRequestToJson(objectId, multiLock, release)));
}

void CollabClient::SendCsgGroupLockRequest(std::uint32_t groupId, bool release)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(CsgGroupLockRequestToJson(groupId, release)));
}

void CollabClient::SendCsgGroupCommit(const GameObject& proposedGroup,
                                      std::uint64_t expectedVersion,
                                      const std::string& commitMode,
                                      bool releaseLockAfterApply,
                                      std::uint64_t requestId)
{
    if (!impl->connected) return;
    try
    {
        impl->EnqueueFrame(MakeCollabFrame(CsgGroupCommitToJson(
            proposedGroup.id, expectedVersion, requestId, proposedGroup, commitMode, releaseLockAfterApply)));
    }
    catch (const std::exception& e)
    {
        impl->pendingLogs.push_back(std::string("Collab CSG commit encode error: ") + e.what());
    }
}

void CollabClient::SendPresence(const CollabPresence& presence)
{
    if (!impl->connected) return;
    CollabPresence stamped = presence;
    stamped.peerId = impl->localPeerId;
    impl->EnqueueFrame(MakeCollabFrame(PresenceToJson(stamped)), true,
                       kCoalescePresence, impl->localPeerId);
}

void CollabClient::RequestSnapshot()
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(RequestSnapshotToJson()));
}

std::vector<CollabClient::CsgLockResultEvent> CollabClient::DrainCsgLockResults()
{
    std::vector<CsgLockResultEvent> out;
    out.swap(impl->pendingCsgLockResults);
    return out;
}

std::vector<CollabClient::CsgCommitEvent> CollabClient::DrainCsgCommits()
{
    std::vector<CsgCommitEvent> out;
    out.swap(impl->pendingCsgCommits);
    return out;
}

std::vector<CollabClient::CsgRejectEvent> CollabClient::DrainCsgRejects()
{
    std::vector<CsgRejectEvent> out;
    out.swap(impl->pendingCsgRejects);
    return out;
}

std::vector<CollabClient::SceneSettingsDeltaEvent> CollabClient::DrainSceneSettingsDeltas()
{
    std::vector<SceneSettingsDeltaEvent> out;
    out.swap(impl->pendingSceneSettingsDeltas);
    return out;
}

std::vector<CollabClient::MaterialDeltaEvent> CollabClient::DrainMaterialDeltas()
{
    std::vector<MaterialDeltaEvent> out;
    out.swap(impl->pendingMaterialDeltas);
    return out;
}

void CollabClient::Poll(double nowSeconds, std::vector<CollabMessage>& incoming, std::vector<std::string>& logs)
{
    // Trigger scheduled auto-reconnect attempt if timer elapsed.
    if (impl->reconnecting && !impl->connecting && !impl->connected)
    {
        if (std::chrono::steady_clock::now() >= impl->nextReconnectAt)
        {
            impl->StartAsyncConnect();
        }
    }

    if (impl->connected || impl->connecting)
    {
        for (int i = 0; i < 256 && impl->io.poll_one() > 0; ++i) {}
    }

    if (!impl->pendingIncoming.empty())
    {
        if (nowSeconds > 0.0)
        {
            impl->lastReceiveTime = nowSeconds;
        }
        std::vector<CollabMessage> batch;
        batch.swap(impl->pendingIncoming);
        for (CollabMessage& msg : batch)
        {
            if (msg.kind == CollabMessageKind::ConnectionRejected)
            {
                impl->rejectionReason = msg.reason;
                impl->autoReconnect = false;
                impl->reconnecting = false;
                impl->pendingLogs.push_back("Collab connection rejected: " + msg.reason);
                impl->CloseSocketOnly();
                break;
            }
            if (msg.kind == CollabMessageKind::Ping)
            {
                impl->EnqueueFrame(MakeCollabFrame(PongToJson(msg.nonce)));
                continue;
            }
            if (msg.kind == CollabMessageKind::Pong)
            {
                if (msg.nonce == impl->pendingPingNonce && nowSeconds > 0.0 && impl->lastPingSentTime > 0.0)
                {
                    impl->lastRttMs = std::max(0.0, (nowSeconds - impl->lastPingSentTime) * 1000.0);
                    impl->pendingPingNonce = 0;
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::Welcome)
            {
                impl->localPeerId = msg.peerId;
                impl->sceneRevision = msg.revision;
                impl->serverProtocolVersion = msg.protocolVersion;
                impl->serverCapabilities = msg.capabilities;
                const bool sessionChanged = (msg.sessionId != 0u && msg.sessionId != impl->serverSessionId);
                if (sessionChanged)
                {
                    impl->serverSessionId = msg.sessionId;
                }
                if (msg.sequence > 0 && (impl->lastSequence == 0u || sessionChanged))
                {
                    impl->lastSequence = msg.sequence;
                }
                if ((msg.capabilities & CollabCap_DeltaRecovery) == 0u)
                {
                    impl->justSynced = true;
                }
                impl->peers = std::move(msg.peers);
                impl->locks = std::move(msg.locks);
                if (!msg.csgLocks.empty())
                {
                    impl->csgLocks = std::move(msg.csgLocks);
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::SceneSnapshot)
            {
                if (msg.revision > 0)
                {
                    impl->sceneRevision = msg.revision;
                }
                if (msg.sequence > 0)
                {
                    impl->lastSequence = msg.sequence;
                }
                impl->justSynced = true;
                if (impl->serverProtocolVersion >= 2u)
                {
                    impl->EnqueueFrame(MakeCollabFrame(SynchronizationReadyToJson()));
                }
                incoming.push_back(std::move(msg));
                continue;
            }
            if (msg.kind == CollabMessageKind::SceneSnapshotBegin)
            {
                impl->chunkedSnapshot = Impl::PendingChunkedSnapshot{};
                if (msg.totalChunks > 0 && msg.totalChunks <= kMaxSnapshotChunks)
                {
                    impl->chunkedSnapshot.active = true;
                    impl->chunkedSnapshot.snapshotId = msg.snapshotId;
                    impl->chunkedSnapshot.revision = msg.revision;
                    impl->chunkedSnapshot.totalChunks = msg.totalChunks;
                    impl->chunkedSnapshot.totalBytes = msg.totalBytes;
                    impl->chunkedSnapshot.chunks.resize(msg.totalChunks);
                    impl->chunkedSnapshot.received.assign(msg.totalChunks, false);
                    impl->chunkedSnapshot.receivedCount = 0;
                }
                else
                {
                    impl->pendingLogs.push_back("Collab rejected invalid chunked snapshot header.");
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::SceneSnapshotChunk)
            {
                auto& pending = impl->chunkedSnapshot;
                if (pending.active &&
                    msg.snapshotId == pending.snapshotId &&
                    msg.chunkIndex < pending.totalChunks)
                {
                    if (!pending.received[msg.chunkIndex])
                    {
                        pending.received[msg.chunkIndex] = true;
                        ++pending.receivedCount;
                    }
                    pending.chunks[msg.chunkIndex] = std::move(msg.payloadChunk);
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::SceneSnapshotEnd)
            {
                auto& pending = impl->chunkedSnapshot;
                if (pending.active && msg.snapshotId == pending.snapshotId)
                {
                    if (pending.receivedCount == pending.totalChunks)
                    {
                        std::string fullJson;
                        if (pending.totalBytes > 0 && pending.totalBytes <= kCollabMaxReadBufferBytes)
                        {
                            fullJson.reserve(static_cast<std::size_t>(pending.totalBytes));
                        }
                        for (const std::string& chunk : pending.chunks)
                        {
                            fullJson.append(chunk);
                        }
                        try
                        {
                            CollabMessage snapshotMsg{};
                            snapshotMsg.kind = CollabMessageKind::SceneSnapshot;
                            snapshotMsg.revision = msg.revision > 0 ? msg.revision : pending.revision;
                            snapshotMsg.sequence = msg.sequence;
                            snapshotMsg.scene = Scene::FromJsonString(fullJson);
                            if (snapshotMsg.revision > 0)
                            {
                                impl->sceneRevision = snapshotMsg.revision;
                            }
                            if (snapshotMsg.sequence > 0)
                            {
                                impl->lastSequence = snapshotMsg.sequence;
                            }
                            impl->justSynced = true;
                            incoming.push_back(std::move(snapshotMsg));
                            impl->EnqueueFrame(MakeCollabFrame(SynchronizationReadyToJson()));
                        }
                        catch (const std::exception& e)
                        {
                            impl->pendingLogs.push_back(std::string("Collab chunked snapshot parse error: ") + e.what());
                            impl->EnqueueFrame(MakeCollabFrame(RequestSnapshotToJson()));
                        }
                    }
                    else
                    {
                        impl->pendingLogs.push_back("Collab chunked snapshot incomplete; requesting resync.");
                        impl->EnqueueFrame(MakeCollabFrame(RequestSnapshotToJson()));
                    }
                    pending = Impl::PendingChunkedSnapshot{};
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::RecoveryComplete)
            {
                if (msg.sequence > 0)
                {
                    if (msg.incremental)
                    {
                        impl->UpdateSequence(msg.sequence);
                    }
                    else
                    {
                        impl->lastSequence = msg.sequence;
                    }
                }
                if (msg.incremental)
                {
                    impl->recoveredIncrementally = true;
                }
                else
                {
                    impl->justSynced = true;
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::SceneSettingsDelta)
            {
                if (msg.revision > 0)
                {
                    impl->sceneRevision = msg.revision;
                }
                impl->UpdateSequence(msg.sequence);
                impl->pendingSceneSettingsDeltas.push_back({msg.lighting, msg.dayNight, msg.revision});
                continue;
            }
            if (msg.kind == CollabMessageKind::MaterialDelta)
            {
                impl->UpdateSequence(msg.sequence);
                impl->pendingMaterialDeltas.push_back({
                    std::move(msg.materialKey),
                    std::move(msg.materialJson),
                    msg.authorPeerId
                });
                continue;
            }
            if (msg.kind == CollabMessageKind::PeerList)
            {
                impl->peers = std::move(msg.peers);
                // Prune presences of peers who left
                for (auto it = impl->presences.begin(); it != impl->presences.end(); )
                {
                    const bool stillHere = std::any_of(impl->peers.begin(), impl->peers.end(),
                        [&](const CollabPeerInfo& p) { return p.id == it->first; });
                    if (!stillHere) it = impl->presences.erase(it);
                    else ++it;
                }
                continue;
            }
            if (msg.kind == CollabMessageKind::LockState)
            {
                impl->locks = std::move(msg.locks);
                continue;
            }
            if (msg.kind == CollabMessageKind::CsgGroupLockState)
            {
                impl->csgLocks = std::move(msg.csgLocks);
                continue;
            }
            if (msg.kind == CollabMessageKind::CsgGroupLockResult)
            {
                impl->pendingCsgLockResults.push_back({
                    msg.objectId,
                    msg.granted,
                    msg.ownerPeerId,
                    std::move(msg.ownerName),
                    std::move(msg.reason)
                });
                continue;
            }
            if (msg.kind == CollabMessageKind::CsgGroupCommitted)
            {
                if (msg.revision > 0)
                {
                    impl->sceneRevision = msg.revision;
                }
                impl->UpdateSequence(msg.sequence);
                impl->pendingCsgCommits.push_back({
                    msg.objectId,
                    msg.newVersion,
                    msg.authorPeerId,
                    std::move(msg.authorName),
                    msg.requestId,
                    std::move(msg.object),
                    std::move(msg.commitMode)
                });
                continue;
            }
            if (msg.kind == CollabMessageKind::CsgGroupReject)
            {
                std::optional<GameObject> authObj;
                if (msg.hasAuthoritativeObject)
                {
                    authObj = std::move(msg.object);
                }
                impl->pendingCsgRejects.push_back({
                    msg.objectId,
                    msg.currentVersion,
                    msg.ownerPeerId,
                    std::move(msg.ownerName),
                    msg.requestId,
                    std::move(msg.reason),
                    std::move(authObj)
                });
                continue;
            }
            if (msg.kind == CollabMessageKind::Presence)
            {
                CollabPresence p = msg.presence;
                if (p.peerId != 0 && p.peerId != impl->localPeerId)
                {
                    p.lastSeenTime = nowSeconds;
                    if (p.hasPointer) p.lastPointerTime = nowSeconds;
                    else if (const auto prev = impl->presences.find(p.peerId); prev != impl->presences.end())
                    {
                        p.lastPointerTime = prev->second.lastPointerTime;
                    }
                    impl->presences[p.peerId] = p;
                }
                continue;
            }
            impl->UpdateSequence(msg.sequence);
            incoming.push_back(std::move(msg));
        }
    }

    // Send periodic heartbeat ping and detect silent disconnects across physical PCs
    if (impl->connected && nowSeconds > 0.0)
    {
        if (impl->lastReceiveTime <= 0.0)
        {
            impl->lastReceiveTime = nowSeconds;
        }
        constexpr double kPingIntervalSec = 3.0;
        constexpr double kHeartbeatTimeoutSec = 12.0;
        if ((nowSeconds - impl->lastReceiveTime) > kHeartbeatTimeoutSec)
        {
            impl->HandleConnectionDrop("Collab heartbeat timed out.");
        }
        else if (impl->lastPingSentTime <= 0.0 || (nowSeconds - impl->lastPingSentTime) >= kPingIntervalSec)
        {
            impl->lastPingSentTime = nowSeconds;
            impl->pendingPingNonce = impl->nextPingNonce++;
            impl->EnqueueFrame(MakeCollabFrame(PingToJson(impl->pendingPingNonce)));
        }
    }

    if (!impl->pendingLogs.empty())
    {
        logs.insert(logs.end(), impl->pendingLogs.begin(), impl->pendingLogs.end());
        impl->pendingLogs.clear();
    }
}
