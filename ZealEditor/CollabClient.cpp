#include "CollabClient.h"
#include "CollabFrame.h"
#include <asio.hpp>
#include <algorithm>
#include <chrono>
#include <deque>
#include <utility>

namespace {
constexpr int kMaxReconnectAttempts = 5;
constexpr double kReconnectDelaysSec[kMaxReconnectAttempts] = {0.5, 1.5, 3.0, 5.0, 8.0};
} // namespace

struct CollabClient::Impl : public std::enable_shared_from_this<CollabClient::Impl>
{
    asio::io_context io;
    asio::ip::tcp::resolver resolver{io};
    asio::ip::tcp::socket socket{io};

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
    bool justSynced = false;
    double lastReceiveTime = 0.0;
    double lastPingSentTime = 0.0;
    double lastRttMs = 0.0;
    std::uint64_t nextPingNonce = 1;
    std::uint64_t pendingPingNonce = 0;
    std::vector<CollabPeerInfo> peers;
    std::unordered_map<std::uint32_t, std::uint32_t> locks;
    std::unordered_map<std::uint32_t, CollabPresence> presences;

    struct QueuedFrame
    {
        std::string data;
        bool droppable = false;
    };

    std::string readBuffer;
    std::deque<QueuedFrame> writeQueue;
    std::vector<CollabMessage> pendingIncoming;
    std::vector<std::string> pendingLogs;

    void BeginNewConnection(const std::string& host, std::uint16_t port,
                            const std::string& name, bool allowAutoReconnect)
    {
        CloseSocketOnly();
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
        connecting = true;
        connected = false;

        const std::shared_ptr<Impl> self = shared_from_this();
        resolver.async_resolve(
            savedHost,
            std::to_string(savedPort),
            [self](const asio::error_code& resolveError,
                   const asio::ip::tcp::resolver::results_type& endpoints)
            {
                if (resolveError)
                {
                    if (resolveError != asio::error::operation_aborted)
                    {
                        self->HandleConnectionDrop("Collab resolve failed: " + resolveError.message());
                    }
                    return;
                }

                asio::async_connect(
                    self->socket,
                    endpoints,
                    [self](const asio::error_code& connectError, const asio::ip::tcp::endpoint&)
                    {
                        if (connectError)
                        {
                            if (connectError != asio::error::operation_aborted)
                            {
                                self->HandleConnectionDrop("Collab connect failed: " + connectError.message());
                            }
                            return;
                        }

                        const bool wasReconnecting = self->reconnecting;
                        self->connecting = false;
                        self->connected = true;
                        self->reconnecting = false;
                        self->reconnectAttempt = 0;
                        self->pendingLogs.push_back(
                            wasReconnecting
                                ? ("Collab reconnected to " + self->endpointLabel + ".")
                                : ("Collab connected to " + self->endpointLabel + "."));
                        self->EnqueueFrame(MakeCollabFrame(HelloToJson(self->localName)));
                        self->ReadNext();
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
        connecting = false;
        connected = false;
        asio::error_code ignored;
        resolver.cancel();
        if (socket.is_open())
        {
            socket.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
            socket.close(ignored);
        }
        readBuffer.clear();
        writeQueue.clear();
        pendingIncoming.clear();
        localPeerId = 0;
        sceneRevision = 0;
        justSynced = false;
        lastReceiveTime = 0.0;
        lastPingSentTime = 0.0;
        pendingPingNonce = 0;
        peers.clear();
        locks.clear();
        presences.clear();
    }

    void ManualDisconnect(bool logDisconnect)
    {
        const bool wasActive = connected || connecting || reconnecting;
        autoReconnect = false;
        reconnecting = false;
        reconnectAttempt = 0;
        CloseSocketOnly();
        if (logDisconnect && wasActive)
        {
            pendingLogs.push_back("Collab disconnected.");
        }
    }

    void EnqueueFrame(std::string frame, bool droppable = false)
    {
        if (!connected) return;

        constexpr std::size_t kSoftQueueLimit = 128;
        constexpr std::size_t kHardQueueLimit = 4096;
        if (droppable && writeQueue.size() >= kSoftQueueLimit)
        {
            return;
        }
        if (writeQueue.size() >= kHardQueueLimit)
        {
            auto it = std::find_if(writeQueue.begin() + 1, writeQueue.end(),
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
        writeQueue.push_back({std::move(frame), droppable});
        if (!writing)
        {
            WriteNext();
        }
    }

    void ReadNext()
    {
        constexpr std::size_t maxBufferBytes = 8 * 1024 * 1024;
        const std::shared_ptr<Impl> self = shared_from_this();

        asio::async_read_until(
            socket,
            asio::dynamic_buffer(readBuffer, maxBufferBytes),
            '\n',
            [self](const asio::error_code& error, std::size_t)
            {
                if (error == asio::error::eof && self->readBuffer.empty())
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

                const std::optional<std::string> raw = TryReadCollabFrame(self->readBuffer);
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
        if (!connected || writeQueue.empty()) return;

        const std::shared_ptr<Impl> self = shared_from_this();
        asio::async_write(
            socket,
            asio::buffer(writeQueue.front().data),
            [self](const asio::error_code& error, std::size_t)
            {
                if (error)
                {
                    if (error != asio::error::operation_aborted)
                    {
                        self->HandleConnectionDrop("Collab write error: " + error.message());
                    }
                    return;
                }

                if (!self->writeQueue.empty())
                {
                    self->writeQueue.pop_front();
                }
                if (!self->writeQueue.empty() && self->connected)
                {
                    self->WriteNext();
                }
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
double CollabClient::LastRttMs() const { return impl->lastRttMs; }
bool CollabClient::ConsumeJustSynced()
{
    const bool value = impl->justSynced;
    impl->justSynced = false;
    return value;
}
const std::vector<CollabPeerInfo>& CollabClient::Peers() const { return impl->peers; }
const std::unordered_map<std::uint32_t, std::uint32_t>& CollabClient::Locks() const { return impl->locks; }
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
    impl->EnqueueFrame(MakeCollabFrame(TransformToJson(command)));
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

void CollabClient::SendLockRequest(std::uint32_t objectId)
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(LockRequestToJson(objectId)));
}

void CollabClient::SendPresence(const CollabPresence& presence)
{
    if (!impl->connected) return;
    CollabPresence stamped = presence;
    stamped.peerId = impl->localPeerId;
    impl->EnqueueFrame(MakeCollabFrame(PresenceToJson(stamped)), true);
}

void CollabClient::RequestSnapshot()
{
    if (!impl->connected) return;
    impl->EnqueueFrame(MakeCollabFrame(RequestSnapshotToJson()));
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
        impl->io.poll();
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
                impl->justSynced = true;
                impl->peers = std::move(msg.peers);
                impl->locks = std::move(msg.locks);
                continue;
            }
            if (msg.kind == CollabMessageKind::SceneSnapshot)
            {
                if (msg.revision > 0)
                {
                    impl->sceneRevision = msg.revision;
                }
                incoming.push_back(std::move(msg));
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
