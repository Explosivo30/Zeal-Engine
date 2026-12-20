#pragma once
#include "CollabCommand.h"
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Non-blocking TCP collaboration client driven by Editor::Frame() via Poll().
// Supports:
// - Automatic Hello handshake, participant roster, authoritative locks, and 3D presence
// - Progressive automatic reconnect (up to 5 attempts) on unexpected connection drops
class CollabClient
{
public:
    CollabClient();
    ~CollabClient();
    CollabClient(const CollabClient&) = delete;
    CollabClient& operator=(const CollabClient&) = delete;

    bool Connect(const std::string& host, std::uint16_t port,
                 const std::string& localName = "Guest", bool autoReconnect = true);
    void Disconnect();
    bool IsConnected() const;
    bool IsConnecting() const;
    bool IsReconnecting() const;
    int ReconnectAttempt() const;
    int MaxReconnectAttempts() const { return 5; }
    std::string EndpointLabel() const;

    std::uint32_t LocalPeerId() const;
    std::uint64_t SceneRevision() const;
    double LastRttMs() const;
    bool ConsumeJustSynced();
    const std::vector<CollabPeerInfo>& Peers() const;
    const std::unordered_map<std::uint32_t, std::uint32_t>& Locks() const;
    const std::unordered_map<std::uint32_t, CollabPresence>& Presences() const;
    std::uint32_t LockOwner(std::uint32_t objectId) const;
    bool IsLockedByOther(std::uint32_t objectId) const;

    void SendTransform(const SetTransformCommand& command);
    void SendUpsertObject(const GameObject& object);
    void SendDeleteObject(std::uint32_t objectId);
    void SendSceneSnapshot(const Scene& scene);
    void SendLockRequest(std::uint32_t objectId);
    void SendPresence(const CollabPresence& presence);
    void RequestSnapshot();

    // Processes ready network events and reconnect timers without blocking the UI thread.
    void Poll(double nowSeconds, std::vector<CollabMessage>& incoming, std::vector<std::string>& logs);

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
