#pragma once
#include "CollabCommand.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Non-blocking TCP Host server driven by Editor::Frame() via Poll().
// Authoritative for:
// - Scene state & automatic initial SceneSnapshot to new clients
// - Participant list (name, peerId, color)
// - Authoritative object locks (prevents concurrent conflicting edits)
// - Real-time 3D presence (cameras & pointers)
class CollabServer
{
public:
    CollabServer();
    ~CollabServer();
    CollabServer(const CollabServer&) = delete;
    CollabServer& operator=(const CollabServer&) = delete;

    bool Start(std::uint16_t port, bool loopbackOnly = false, const std::string& hostName = "Host");
    void Stop();
    bool IsRunning() const;
    std::uint16_t Port() const;
    std::size_t ClientCount() const;
    std::uint32_t LocalPeerId() const { return 1; }
    std::uint64_t SceneRevision() const;

    // Host selection lock management (0 releases Host's current lock).
    void SetHostSelectionLock(std::uint32_t objectId);

    // Broadcast local Host edits & presence to every connected client.
    void BroadcastTransform(const SetTransformCommand& command);
    void BroadcastUpsertObject(const GameObject& object);
    void BroadcastDeleteObject(std::uint32_t objectId);
    void BroadcastSceneSnapshot(const Scene& scene);
    void BroadcastHostPresence(const CollabPresence& presence);

    // Read-only state for Editor UI & 3D overlays.
    std::vector<CollabPeerInfo> Peers() const;
    const std::unordered_map<std::uint32_t, std::uint32_t>& Locks() const;
    const std::unordered_map<std::uint32_t, CollabPresence>& Presences() const;
    std::uint32_t LockOwner(std::uint32_t objectId) const;
    bool IsLockedByOther(std::uint32_t objectId) const;

    // Processes ready accepts/reads/writes without blocking the UI thread.
    void Poll(Scene& scene, bool applyToScene, double nowSeconds,
              bool& sceneModified, std::vector<std::string>& logs);

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
