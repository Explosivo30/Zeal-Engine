#include "CollabServer.h"
#include "CollabFrame.h"
#include <asio.hpp>
#include <deque>
#include <set>
#include <utility>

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
        void SetName(const std::string& n) { if (!n.empty()) peerName = n.substr(0, 48); }

        void Start() { ReadNext(); }

        void Send(std::string frame)
        {
            if (!socket.is_open()) return;

            constexpr std::size_t maxQueuedFrames = 128;
            if (writeQueue.size() >= maxQueuedFrames)
            {
                writeQueue.pop_back();
            }

            const bool writing = !writeQueue.empty();
            writeQueue.push_back(std::move(frame));
            if (!writing)
            {
                WriteNext();
            }
        }

        void Close()
        {
            asio::error_code ignored;
            if (socket.is_open())
            {
                socket.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
                socket.close(ignored);
            }
            writeQueue.clear();
        }

    private:
        asio::ip::tcp::socket socket;
        std::weak_ptr<Impl> owner;
        const std::uint32_t peerId;
        std::string peerName;
        std::string readBuffer;
        std::deque<std::string> writeQueue;

        void ReadNext()
        {
            constexpr std::size_t maxBufferBytes = 8 * 1024 * 1024;
            const std::shared_ptr<ClientSession> self = shared_from_this();

            asio::async_read_until(
                socket,
                asio::dynamic_buffer(readBuffer, maxBufferBytes),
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
                asio::buffer(writeQueue.front()),
                [self](const asio::error_code& error, std::size_t)
                {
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

    asio::io_context io;
    asio::ip::tcp::acceptor acceptor{io};
    bool running = false;
    std::uint16_t port = 0;
    std::string hostName = "Host";
    std::uint32_t nextPeerId = 2;

    std::set<std::shared_ptr<ClientSession>> sessions;
    std::vector<std::weak_ptr<ClientSession>> pendingInitialSnapshot;
    std::vector<IncomingEdit> pendingIncoming;
    std::vector<std::string> pendingLogs;

    std::unordered_map<std::uint32_t, std::uint32_t> locks; // objectId -> ownerPeerId
    std::unordered_map<std::uint32_t, CollabPresence> presences; // peerId -> presence

    std::vector<CollabPeerInfo> BuildPeerList() const
    {
        std::vector<CollabPeerInfo> list;
        list.push_back({1u, hostName, CollabPeerColorForId(1u), true});
        for (const std::shared_ptr<ClientSession>& s : sessions)
        {
            list.push_back({s->PeerId(), s->Name(), CollabPeerColorForId(s->PeerId()), false});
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

    bool SetPeerLock(std::uint32_t peerId, std::uint32_t objectId)
    {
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

    void BroadcastPeers()
    {
        BroadcastFrame(MakeCollabFrame(PeerListToJson(BuildPeerList())));
    }

    bool Start(std::uint16_t listenPort, bool loopbackOnly, const std::string& name)
    {
        Stop(false);
        io.restart();

        hostName = name.empty() ? "Host" : name.substr(0, 48);
        nextPeerId = 2;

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
        pendingInitialSnapshot.clear();
        pendingIncoming.clear();
        locks.clear();
        presences.clear();

        if (logStop && wasRunning)
        {
            pendingLogs.push_back("Collab Host stopped.");
        }
    }

    void AcceptNext()
    {
        if (!running) return;

        const std::shared_ptr<Impl> self = shared_from_this();
        acceptor.async_accept(
            [self](const asio::error_code& error, asio::ip::tcp::socket socket)
            {
                if (error)
                {
                    if (error != asio::error::operation_aborted && self->running)
                    {
                        self->pendingLogs.push_back("Collab Host accept error: " + error.message());
                    }
                    return;
                }

                const std::uint32_t peerId = self->nextPeerId++;
                const std::shared_ptr<ClientSession> session =
                    std::make_shared<ClientSession>(std::move(socket), self, peerId);
                self->sessions.insert(session);
                self->pendingInitialSnapshot.push_back(session);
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
            pendingLogs.push_back("Collab: " + peerName + " left. Active clients: " + std::to_string(sessions.size()));
            BroadcastPeers();
            if (locksChanged) BroadcastLocks();
        }
    }

    void BroadcastFrame(const std::string& frame, const std::shared_ptr<ClientSession>& excludeSender = nullptr)
    {
        for (const std::shared_ptr<ClientSession>& session : sessions)
        {
            if (excludeSender && session.get() == excludeSender.get())
            {
                continue;
            }
            session->Send(frame);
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

void CollabServer::SetHostSelectionLock(std::uint32_t objectId)
{
    if (!impl->running) return;
    if (impl->SetPeerLock(1u, objectId))
    {
        impl->BroadcastLocks();
    }
}

void CollabServer::BroadcastTransform(const SetTransformCommand& command)
{
    if (!impl->running || impl->sessions.empty()) return;
    impl->BroadcastFrame(MakeCollabFrame(TransformToJson(command)));
}

void CollabServer::BroadcastUpsertObject(const GameObject& object)
{
    if (!impl->running || impl->sessions.empty()) return;
    impl->BroadcastFrame(MakeCollabFrame(UpsertObjectToJson(object)));
}

void CollabServer::BroadcastDeleteObject(std::uint32_t objectId)
{
    if (!impl->running) return;
    if (impl->locks.erase(objectId) > 0)
    {
        impl->BroadcastLocks();
    }
    if (!impl->sessions.empty())
    {
        impl->BroadcastFrame(MakeCollabFrame(DeleteObjectToJson(objectId)));
    }
}

void CollabServer::BroadcastSceneSnapshot(const Scene& scene)
{
    if (!impl->running || impl->sessions.empty()) return;
    try
    {
        impl->BroadcastFrame(MakeCollabFrame(SceneSnapshotToJson(scene)));
    }
    catch (const std::exception& e)
    {
        impl->pendingLogs.push_back(std::string("Collab Host snapshot error: ") + e.what());
    }
}

void CollabServer::BroadcastHostPresence(const CollabPresence& presence)
{
    if (!impl->running || impl->sessions.empty()) return;
    CollabPresence stamped = presence;
    stamped.peerId = 1u;
    impl->BroadcastFrame(MakeCollabFrame(PresenceToJson(stamped)));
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
    if (impl->running)
    {
        impl->io.poll();
    }

    // Send Welcome + authoritative SceneSnapshot to any clients that just joined.
    if (!impl->pendingInitialSnapshot.empty())
    {
        std::vector<std::weak_ptr<Impl::ClientSession>> newClients;
        newClients.swap(impl->pendingInitialSnapshot);
        try
        {
            const std::vector<CollabPeerInfo> peers = impl->BuildPeerList();
            const std::string snapshotFrame = MakeCollabFrame(SceneSnapshotToJson(scene));
            for (const std::weak_ptr<Impl::ClientSession>& weakClient : newClients)
            {
                if (const std::shared_ptr<Impl::ClientSession> client = weakClient.lock())
                {
                    client->Send(MakeCollabFrame(WelcomeToJson(client->PeerId(), peers, impl->locks)));
                    client->Send(snapshotFrame);
                }
            }
            impl->BroadcastPeers();
        }
        catch (const std::exception& e)
        {
            impl->pendingLogs.push_back(std::string("Collab Host initial snapshot failed: ") + e.what());
        }
    }

    if (!impl->pendingIncoming.empty())
    {
        std::vector<Impl::IncomingEdit> edits;
        edits.swap(impl->pendingIncoming);

        for (const Impl::IncomingEdit& edit : edits)
        {
            const std::shared_ptr<Impl::ClientSession> sender = edit.sender.lock();
            const std::uint32_t senderId = edit.senderPeerId;

            if (edit.message.kind == CollabMessageKind::Hello)
            {
                if (sender)
                {
                    sender->SetName(edit.message.peerName);
                    impl->pendingLogs.push_back("Collab: " + sender->Name() + " identified.");
                    impl->BroadcastPeers();
                }
                continue;
            }

            if (edit.message.kind == CollabMessageKind::LockRequest)
            {
                if (impl->SetPeerLock(senderId, edit.message.objectId))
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
                impl->BroadcastFrame(MakeCollabFrame(PresenceToJson(p)), sender);
                continue;
            }

            // Authoritative lock check before applying scene mutations from a remote peer.
            if (applyToScene)
            {
                std::uint32_t targetObjId = 0;
                if (edit.message.kind == CollabMessageKind::SetTransform) targetObjId = edit.message.transform.objectId;
                else if (edit.message.kind == CollabMessageKind::UpsertObject) targetObjId = edit.message.object.id;
                else if (edit.message.kind == CollabMessageKind::DeleteObject) targetObjId = edit.message.objectId;

                if (targetObjId != 0)
                {
                    const auto lockIt = impl->locks.find(targetObjId);
                    if (lockIt != impl->locks.end() && lockIt->second != senderId)
                    {
                        // Rejected: another peer owns this object's lock. Restore authoritative state on sender.
                        if (sender)
                        {
                            if (const GameObject* authoritative = scene.Find(targetObjId))
                            {
                                sender->Send(MakeCollabFrame(UpsertObjectToJson(*authoritative)));
                            }
                            sender->Send(MakeCollabFrame(LockStateToJson(impl->locks)));
                        }
                        continue;
                    }
                }

                if (ApplyCollabMessage(scene, edit.message))
                {
                    sceneModified = true;
                    if (edit.message.kind == CollabMessageKind::DeleteObject)
                    {
                        if (impl->locks.erase(edit.message.objectId) > 0) impl->BroadcastLocks();
                    }
                    impl->BroadcastFrame(MakeCollabFrame(edit.rawJson), sender);
                }
                else
                {
                    impl->pendingLogs.push_back("Collab Host could not apply remote edit (out of sync).");
                }
            }
        }
    }

    if (!impl->pendingLogs.empty())
    {
        logs.insert(logs.end(), impl->pendingLogs.begin(), impl->pendingLogs.end());
        impl->pendingLogs.clear();
    }
}
