#pragma once
#include "CollabCommand.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Non-blocking TCP collaboration client driven by Editor::Frame() via Poll().
// Supports:
// - Protocol v2 handshake & capability negotiation, participant roster, locks, CSG group locks, and 3D presence
// - Chunked snapshot reassembly with SynchronizationReady acknowledgement
// - Progressive automatic reconnect (up to 5 attempts) on unexpected connection drops
class CollabClient
{
public:
    struct CsgLockResultEvent
    {
        std::uint32_t groupId = 0;
        bool granted = false;
        std::uint32_t ownerPeerId = 0;
        std::string ownerName;
        std::string reason;
    };

    struct CsgCommitEvent
    {
        std::uint32_t groupId = 0;
        std::uint64_t newVersion = 0;
        std::uint32_t authorPeerId = 0;
        std::string authorName;
        std::uint64_t requestId = 0;
        GameObject object;
        std::string commitMode;
    };

    struct CsgRejectEvent
    {
        std::uint32_t groupId = 0;
        std::uint64_t currentVersion = 0;
        std::uint32_t ownerPeerId = 0;
        std::string ownerName;
        std::uint64_t requestId = 0;
        std::string reason;
        std::optional<GameObject> authoritativeObject;
    };

    struct SceneSettingsDeltaEvent
    {
        SceneLighting lighting;
        DayNightCycle dayNight;
        std::uint64_t revision = 0;
    };

    struct MaterialDeltaEvent
    {
        std::string materialKey;
        std::string materialJson;
        std::uint32_t authorPeerId = 0;
    };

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
    std::uint64_t LastSequence() const;
    void SetLastSequenceForReconnect(std::uint64_t seq);
    std::uint32_t ServerProtocolVersion() const;
    std::uint32_t ServerCapabilities() const;
    const std::string& RejectionReason() const;
    double LastRttMs() const;
    bool ConsumeJustSynced();
    bool ConsumeRecoveredIncrementally();
    const std::vector<CollabPeerInfo>& Peers() const;
    const std::unordered_map<std::uint32_t, std::uint32_t>& Locks() const;
    std::unordered_map<std::uint32_t, std::uint32_t> CsgGroupLocks() const;
    const std::unordered_map<std::uint32_t, CollabPresence>& Presences() const;
    std::uint32_t LockOwner(std::uint32_t objectId) const;
    bool IsLockedByOther(std::uint32_t objectId) const;

    void SendTransform(const SetTransformCommand& command);
    void SendUpsertObject(const GameObject& object);
    void SendDeleteObject(std::uint32_t objectId);
    void SendSceneSnapshot(const Scene& scene);
    void SendSceneSettingsDelta(const SceneLighting& lighting, const DayNightCycle& dayNight);
    void SendMaterialDelta(const std::string& materialKey, const std::string& materialJson);
    void SendLockRequest(std::uint32_t objectId, bool multiLock = false, bool release = false);
    void SendCsgGroupLockRequest(std::uint32_t groupId, bool release = false);
    void SendCsgGroupCommit(const GameObject& proposedGroup,
                            std::uint64_t expectedVersion,
                            const std::string& commitMode,
                            bool releaseLockAfterApply,
                            std::uint64_t requestId);
    void SendPresence(const CollabPresence& presence);
    void RequestSnapshot();

    // Processes ready network events and reconnect timers without blocking the UI thread.
    void Poll(double nowSeconds, std::vector<CollabMessage>& incoming, std::vector<std::string>& logs);

    // Drain typed protocol v2 / CSG events accumulated during Poll().
    std::vector<CsgLockResultEvent> DrainCsgLockResults();
    std::vector<CsgCommitEvent> DrainCsgCommits();
    std::vector<CsgRejectEvent> DrainCsgRejects();
    std::vector<SceneSettingsDeltaEvent> DrainSceneSettingsDeltas();
    std::vector<MaterialDeltaEvent> DrainMaterialDeltas();

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
