#pragma once

#include <cstdint>
#include <string>
#include <optional>
#include <unordered_map>
#include <vector>
#include "../EngineRuntimeZeal/Transform.h"
#include "Scene.h"

constexpr std::uint32_t kCollabProtocolVersion = 2;

enum CollabCapabilities : std::uint32_t
{
	CollabCap_None               = 0u,
	CollabCap_ChunkedSnapshot    = 1u << 0,
	CollabCap_SceneSettingsDelta = 1u << 1,
	CollabCap_MultiLock          = 1u << 2,
	CollabCap_CsgGroups          = 1u << 3,
	CollabCap_MaterialDelta      = 1u << 4,
	CollabCap_DeltaRecovery      = 1u << 5
};

constexpr std::uint32_t kCollabDefaultCapabilities =
	CollabCap_ChunkedSnapshot |
	CollabCap_SceneSettingsDelta |
	CollabCap_MultiLock |
	CollabCap_CsgGroups |
	CollabCap_MaterialDelta |
	CollabCap_DeltaRecovery;

struct SetTransformCommand
{
	std::uint32_t objectId = 0;
	Transform localTransform;
};

struct CollabPeerInfo
{
	std::uint32_t id = 0;
	std::string name;
	glm::vec3 color{0.30f, 0.76f, 0.98f};
	bool isHost = false;
};

struct CollabPresence
{
	std::uint32_t peerId = 0;
	glm::vec3 camPos{0.0f};
	glm::vec3 camForward{0.0f, 0.0f, -1.0f};
	glm::vec3 camUp{0.0f, 1.0f, 0.0f};
	float camFov = 60.0f;
	float camAspect = 16.0f / 9.0f;
	bool camOrtho = false;
	bool hasPointer = false;
	glm::vec3 pointerPos{0.0f};
	bool hasPointerNormal = false;
	glm::vec3 pointerNormal{0.0f, 1.0f, 0.0f};
	std::uint32_t pointerObjectId = 0;
	glm::vec3 pointerLocalPos{0.0f};
	glm::vec3 pointerLocalNormal{0.0f, 1.0f, 0.0f};
	double lastSeenTime = 0.0;
	double lastPointerTime = 0.0;
};

enum class CollabMessageKind
{
	SetTransform,
	UpsertObject,
	DeleteObject,
	SceneSnapshot,
	Hello,
	Welcome,
	PeerList,
	LockRequest,
	LockState,
	Presence,
	RequestSnapshot,
	Ping,
	Pong,
	ConnectionRejected,
	SceneSnapshotBegin,
	SceneSnapshotChunk,
	SceneSnapshotEnd,
	SynchronizationReady,
	SceneSettingsDelta,
	CsgGroupLockRequest,
	CsgGroupLockResult,
	CsgGroupLockState,
	CsgGroupCommit,
	CsgGroupCommitted,
	CsgGroupReject,
	MaterialDelta,
	RecoveryComplete
};

struct CollabMessage
{
	CollabMessageKind kind = CollabMessageKind::SetTransform;
	SetTransformCommand transform;
	GameObject object;
	std::uint32_t objectId = 0;
	Scene scene;
	std::uint32_t peerId = 0;
	std::string peerName;
	std::vector<CollabPeerInfo> peers;
	std::unordered_map<std::uint32_t, std::uint32_t> locks; // objectId -> ownerPeerId
	CollabPresence presence;
	std::uint64_t revision = 0;
	std::uint64_t sequence = 0;
	std::uint64_t sessionId = 0;
	std::uint64_t nonce = 0;

	// Protocol v2 handshake & capabilities
	std::uint32_t protocolVersion = 1;
	std::uint32_t capabilities = CollabCap_None;
	std::string reason;

	// Multi-lock & CSG lock flags
	bool multiLock = false;
	bool release = false;

	// Chunked snapshot transfer
	std::uint64_t snapshotId = 0;
	std::uint32_t chunkIndex = 0;
	std::uint32_t totalChunks = 0;
	std::uint64_t totalBytes = 0;
	std::string payloadChunk;

	// Scene settings delta
	SceneLighting lighting;
	DayNightCycle dayNight;

	// CSG group locks & versioned commits
	bool granted = false;
	std::uint32_t ownerPeerId = 0;
	std::string ownerName;
	std::unordered_map<std::uint32_t, std::uint32_t> csgLocks; // groupId -> ownerPeerId
	std::uint64_t expectedVersion = 0;
	std::uint64_t newVersion = 0;
	std::uint64_t currentVersion = 0;
	std::uint64_t requestId = 0;
	std::uint32_t authorPeerId = 0;
	std::string authorName;
	std::string commitMode;
	bool releaseLockAfterApply = false;
	bool hasAuthoritativeObject = false;

	// Material delta & incremental recovery
	std::string materialKey;
	std::string materialJson;
	bool incremental = false;
};

glm::vec3 CollabPeerColorForId(std::uint32_t peerId);

bool ApplySetTransform(Scene& scene, const SetTransformCommand& command);
bool ApplyCollabMessage(Scene& scene, const CollabMessage& message);

std::string TransformToJson(const SetTransformCommand& command, std::uint64_t sequence = 0);
std::optional<SetTransformCommand> TransformFromJson(const std::string& text);

std::string UpsertObjectToJson(const GameObject& object, std::uint64_t sequence = 0);
std::string DeleteObjectToJson(std::uint32_t objectId, std::uint64_t sequence = 0);
std::string SceneSnapshotToJson(const Scene& scene, std::uint64_t revision = 0, std::uint64_t sequence = 0);
std::string HelloToJson(const std::string& name,
                        std::uint32_t protocolVersion = kCollabProtocolVersion,
                        std::uint32_t capabilities = kCollabDefaultCapabilities,
                        std::uint64_t lastSequence = 0,
                        std::uint64_t sessionId = 0);
std::string WelcomeToJson(std::uint32_t assignedPeerId,
                          const std::vector<CollabPeerInfo>& peers,
                          const std::unordered_map<std::uint32_t, std::uint32_t>& locks,
                          std::uint64_t revision = 0,
                          std::uint32_t protocolVersion = kCollabProtocolVersion,
                          std::uint32_t capabilities = kCollabDefaultCapabilities,
                          const std::unordered_map<std::uint32_t, std::uint32_t>& csgLocks = {},
                          std::uint64_t sequence = 0,
                          std::uint64_t sessionId = 0);
std::string PeerListToJson(const std::vector<CollabPeerInfo>& peers);
std::string LockRequestToJson(std::uint32_t objectId, bool multiLock = false, bool release = false);
std::string LockStateToJson(const std::unordered_map<std::uint32_t, std::uint32_t>& locks);
std::string PresenceToJson(const CollabPresence& presence);
std::string RequestSnapshotToJson();
std::string PingToJson(std::uint64_t nonce);
std::string PongToJson(std::uint64_t nonce);

// Protocol v2 serializers
std::string ConnectionRejectedToJson(const std::string& reason);
std::string SceneSnapshotBeginToJson(std::uint64_t snapshotId,
                                     std::uint64_t revision,
                                     std::uint32_t totalChunks,
                                     std::uint64_t totalBytes);
std::string SceneSnapshotChunkToJson(std::uint64_t snapshotId,
                                     std::uint32_t chunkIndex,
                                     const std::string& payloadChunk);
std::string SceneSnapshotEndToJson(std::uint64_t snapshotId, std::uint64_t revision, std::uint64_t sequence = 0);
std::string SynchronizationReadyToJson();
std::string SceneSettingsDeltaToJson(const SceneLighting& lighting,
                                     const DayNightCycle& dayNight,
                                     std::uint64_t revision = 0,
                                     std::uint64_t sequence = 0);
std::string CsgGroupLockRequestToJson(std::uint32_t groupId, bool release = false);
std::string CsgGroupLockResultToJson(std::uint32_t groupId,
                                     bool granted,
                                     std::uint32_t ownerPeerId,
                                     const std::string& ownerName,
                                     const std::string& reason = "");
std::string CsgGroupLockStateToJson(const std::unordered_map<std::uint32_t, std::uint32_t>& csgLocks);
std::string CsgGroupCommitToJson(std::uint32_t groupId,
                                 std::uint64_t expectedVersion,
                                 std::uint64_t requestId,
                                 const GameObject& object,
                                 const std::string& commitMode,
                                 bool releaseLockAfterApply);
std::string CsgGroupCommittedToJson(std::uint32_t groupId,
                                    std::uint64_t newVersion,
                                    std::uint32_t authorPeerId,
                                    const std::string& authorName,
                                    std::uint64_t requestId,
                                    const GameObject& object,
                                    const std::string& commitMode,
                                    std::uint64_t revision = 0,
                                    std::uint64_t sequence = 0);
std::string CsgGroupRejectToJson(std::uint32_t groupId,
                                 std::uint64_t currentVersion,
                                 std::uint32_t ownerPeerId,
                                 const std::string& ownerName,
                                 std::uint64_t requestId,
                                 const std::string& reason,
                                 const std::optional<GameObject>& authoritativeObject = std::nullopt);
std::string MaterialDeltaToJson(const std::string& materialKey,
                                const std::string& materialJson,
                                std::uint32_t authorPeerId = 0,
                                std::uint64_t sequence = 0);
std::string RecoveryCompleteToJson(std::uint64_t sequence, bool incremental);

std::optional<CollabMessage> CollabMessageFromJson(const std::string& text);
