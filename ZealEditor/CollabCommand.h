#pragma once

#include <cstdint>
#include <string>
#include <optional>
#include <unordered_map>
#include <vector>
#include "../EngineRuntimeZeal/Transform.h"
#include "Scene.h"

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
	bool hasPointer = false;
	glm::vec3 pointerPos{0.0f};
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
	Pong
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
	std::uint64_t nonce = 0;
};

glm::vec3 CollabPeerColorForId(std::uint32_t peerId);

bool ApplySetTransform(Scene& scene, const SetTransformCommand& command);
bool ApplyCollabMessage(Scene& scene, const CollabMessage& message);

std::string TransformToJson(const SetTransformCommand& command);
std::optional<SetTransformCommand> TransformFromJson(const std::string& text);

std::string UpsertObjectToJson(const GameObject& object);
std::string DeleteObjectToJson(std::uint32_t objectId);
std::string SceneSnapshotToJson(const Scene& scene, std::uint64_t revision = 0);
std::string HelloToJson(const std::string& name);
std::string WelcomeToJson(std::uint32_t assignedPeerId,
                          const std::vector<CollabPeerInfo>& peers,
                          const std::unordered_map<std::uint32_t, std::uint32_t>& locks,
                          std::uint64_t revision = 0);
std::string PeerListToJson(const std::vector<CollabPeerInfo>& peers);
std::string LockRequestToJson(std::uint32_t objectId);
std::string LockStateToJson(const std::unordered_map<std::uint32_t, std::uint32_t>& locks);
std::string PresenceToJson(const CollabPresence& presence);
std::string RequestSnapshotToJson();
std::string PingToJson(std::uint64_t nonce);
std::string PongToJson(std::uint64_t nonce);

std::optional<CollabMessage> CollabMessageFromJson(const std::string& text);
