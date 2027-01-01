#pragma once
#include "CollabCommand.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Non-blocking TCP Host server driven by Editor::Frame() via Poll().
// Authoritative for:
// - Scene state & automatic initial SceneSnapshot (chunked for large scenes) to new clients
// - Participant list (name, peerId, color) & protocol v2 capabilities
// - Authoritative object locks (single & multi-lock) + dedicated CSG group locks
// - Unified Host+Client versioned CSG group commits
// - Real-time 3D presence (cameras & pointers)
class CollabServer
{
public:
    struct CsgLockResult
    {
        bool granted = false;
        std::uint32_t ownerPeerId = 0;
        std::string ownerName;
        std::string reason;
    };

    struct CsgCommitResult
    {
        bool accepted = false;
        std::uint64_t version = 0;
        std::uint32_t ownerPeerId = 0;
        std::string ownerName;
        std::string reason;
        std::optional<GameObject> authoritativeObject;
    };

    struct MaterialDeltaEvent
    {
        std::string materialKey;
        std::string materialJson;
        std::uint32_t authorPeerId = 0;
    };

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
    std::uint64_t CurrentSequence() const;

    // Host selection lock management (0 releases Host's current locks).
    void SetHostSelectionLock(std::uint32_t objectId, bool multiLock = false, bool release = false);

    // Broadcast local Host edits & presence to every connected client.
    void BroadcastTransform(const SetTransformCommand& command);
    void BroadcastUpsertObject(const GameObject& object);
    void BroadcastDeleteObject(std::uint32_t objectId);
    void BroadcastSceneSnapshot(const Scene& scene);
    void BroadcastSceneSettings(const SceneLighting& lighting, const DayNightCycle& dayNight);
    void BroadcastMaterialDelta(const std::string& materialKey, const std::string& materialJson);
    void BroadcastHostPresence(const CollabPresence& presence);

    // Dedicated CSG group locks & unified Host+Client versioned commit validation.
    // Note: Host may pass peerId == 0 or LocalPeerId() (1); both map to the authoritative Host peer.
    CsgLockResult TryAcquireCsgGroupLock(std::uint32_t peerId, std::uint32_t groupId);
    void ReleaseCsgGroupLock(std::uint32_t peerId, std::uint32_t groupId);
    std::unordered_map<std::uint32_t, std::uint32_t> CsgGroupLocks() const;
    CsgCommitResult TryCommitCsgGroup(Scene& hostScene,
                                      std::uint32_t peerId,
                                      const GameObject& proposedGroup,
                                      std::uint64_t expectedVersion,
                                      const std::string& commitMode,
                                      bool releaseLockAfterApply,
                                      std::uint64_t requestId = 0);

    // Read-only state for Editor UI & 3D overlays.
    std::vector<CollabPeerInfo> Peers() const;
    const std::unordered_map<std::uint32_t, std::uint32_t>& Locks() const;
    const std::unordered_map<std::uint32_t, CollabPresence>& Presences() const;
    std::uint32_t LockOwner(std::uint32_t objectId) const;
    bool IsLockedByOther(std::uint32_t objectId) const;

    // Processes ready accepts/reads/writes without blocking the UI thread.
    void Poll(Scene& scene, bool applyToScene, double nowSeconds,
              bool& sceneModified, std::vector<std::string>& logs);

    // Drain incoming MaterialDelta events received from remote clients during Poll().
    std::vector<MaterialDeltaEvent> DrainMaterialDeltas();

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
