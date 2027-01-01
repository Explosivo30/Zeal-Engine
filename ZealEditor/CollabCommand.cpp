#include "CollabCommand.h"
#include <json.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

glm::vec3 CollabPeerColorForId(std::uint32_t peerId)
{
    static constexpr glm::vec3 kPalette[] = {
        {0.22f, 0.84f, 0.56f}, // Emerald mint (Host)
        {0.30f, 0.76f, 0.98f}, // Sky cyan
        {0.98f, 0.72f, 0.24f}, // Warm amber
        {0.74f, 0.48f, 0.98f}, // Soft violet
        {0.98f, 0.44f, 0.54f}, // Coral rose
        {0.64f, 0.90f, 0.30f}, // Fresh lime
        {0.98f, 0.54f, 0.26f}, // Sunset orange
        {0.36f, 0.88f, 0.86f}  // Aqua
    };
    const std::size_t idx = peerId > 0 ? static_cast<std::size_t>((peerId - 1) % 8u) : 0u;
    return kPalette[idx];
}

bool ApplySetTransform(Scene& scene, const SetTransformCommand& command)
{
    GameObject* object = scene.Find(command.objectId);
    if (object == nullptr)
    {
        return false;
    }

    object->transform = command.localTransform;
    return true;
}

std::string TransformToJson(const SetTransformCommand& command, std::uint64_t sequence)
{
    const Transform& transform = command.localTransform;

    nlohmann::json message = {
        {"type", "setTransform"},
        {"objectId", command.objectId},
        {"position", {transform.position.x, transform.position.y, transform.position.z}},
        {"rotation", {transform.rotation.x, transform.rotation.y, transform.rotation.z}},
        {"scale", {transform.scale.x, transform.scale.y, transform.scale.z}}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

namespace
{
    std::optional<glm::vec3> ReadTransformVector(const nlohmann::json& value)
    {
        if (!value.is_array() || value.size() != 3)
        {
            return std::nullopt;
        }
        glm::vec3 result(0.0f);
        const double maxFloat = (std::numeric_limits<float>::max)();

        for (int axis = 0; axis < 3; ++axis)
        {
            if (!value[axis].is_number())
            {
                return std::nullopt;
            }

            const double number = value[axis].get<double>();
            if (!std::isfinite(number) || std::abs(number) > maxFloat)
            {
                return std::nullopt;
            }

            result[axis] = static_cast<float>(number);
        }

        return result;
    }

    nlohmann::json EncodePeersArray(const std::vector<CollabPeerInfo>& peers)
    {
        nlohmann::json arr = nlohmann::json::array();
        for (const CollabPeerInfo& p : peers)
        {
            arr.push_back({
                {"id", p.id},
                {"name", p.name},
                {"color", {p.color.x, p.color.y, p.color.z}},
                {"isHost", p.isHost}
            });
        }
        return arr;
    }

    std::vector<CollabPeerInfo> DecodePeersArray(const nlohmann::json& arr)
    {
        std::vector<CollabPeerInfo> out;
        if (!arr.is_array()) return out;
        for (const nlohmann::json& item : arr)
        {
            CollabPeerInfo info{};
            info.id = item.value("id", 0u);
            info.name = item.value("name", std::string("User")).substr(0, 48);
            info.isHost = item.value("isHost", false);
            if (item.contains("color"))
            {
                if (const auto c = ReadTransformVector(item.at("color")))
                {
                    info.color = glm::clamp(*c, glm::vec3(0.0f), glm::vec3(1.0f));
                }
                else info.color = CollabPeerColorForId(info.id);
            }
            else info.color = CollabPeerColorForId(info.id);
            if (info.id != 0) out.push_back(std::move(info));
        }
        return out;
    }

    nlohmann::json EncodeLocksArray(const std::unordered_map<std::uint32_t, std::uint32_t>& locks)
    {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& [objId, ownerId] : locks)
        {
            arr.push_back({{"objectId", objId}, {"peerId", ownerId}});
        }
        return arr;
    }

    std::unordered_map<std::uint32_t, std::uint32_t> DecodeLocksArray(const nlohmann::json& arr)
    {
        std::unordered_map<std::uint32_t, std::uint32_t> out;
        if (!arr.is_array()) return out;
        for (const nlohmann::json& item : arr)
        {
            const std::uint32_t objId = item.value("objectId", 0u);
            const std::uint32_t peerId = item.value("peerId", 0u);
            if (objId != 0 && peerId != 0) out[objId] = peerId;
        }
        return out;
    }

    float ReadFiniteFloat(const nlohmann::json& obj, const char* key, float fallback)
    {
        if (!obj.is_object() || !obj.contains(key) || !obj.at(key).is_number())
        {
            return fallback;
        }
        const double v = obj.at(key).get<double>();
        if (!std::isfinite(v))
        {
            return fallback;
        }
        return static_cast<float>(v);
    }

    nlohmann::json EncodeLighting(const SceneLighting& l)
    {
        return {
            {"position", {l.position.x, l.position.y, l.position.z}},
            {"background", {l.background.x, l.background.y, l.background.z}},
            {"ambientColor", {l.ambientColor.x, l.ambientColor.y, l.ambientColor.z}},
            {"ambientIntensity", l.ambientIntensity},
            {"fog", {
                {"enabled", l.fog.enabled},
                {"color", {l.fog.color.x, l.fog.color.y, l.fog.color.z}},
                {"sunScatterColor", {l.fog.sunScatterColor.x, l.fog.sunScatterColor.y, l.fog.sunScatterColor.z}},
                {"density", l.fog.density},
                {"startDistance", l.fog.startDistance},
                {"heightFalloff", l.fog.heightFalloff},
                {"baseHeight", l.fog.baseHeight},
                {"maxOpacity", l.fog.maxOpacity},
                {"sunScatterIntensity", l.fog.sunScatterIntensity},
                {"skyFogBlend", l.fog.skyFogBlend}
            }},
            {"shadowsEnabled", l.shadowsEnabled},
            {"ssaoEnabled", l.ssaoEnabled},
            {"skyboxEnabled", l.skyboxEnabled},
            {"bloomEnabled", l.bloomEnabled},
            {"fxaaEnabled", l.fxaaEnabled},
            {"exposure", l.exposure},
            {"bloomThreshold", l.bloomThreshold},
            {"bloomIntensity", l.bloomIntensity}
        };
    }

    SceneLighting DecodeLighting(const nlohmann::json& l)
    {
        SceneLighting out{};
        if (!l.is_object()) return out;
        if (l.contains("position"))
        {
            if (const auto v = ReadTransformVector(l.at("position"))) out.position = *v;
        }
        if (l.contains("background"))
        {
            if (const auto v = ReadTransformVector(l.at("background"))) out.background = glm::clamp(*v, glm::vec3(0.0f), glm::vec3(1.0f));
        }
        if (l.contains("ambientColor"))
        {
            if (const auto v = ReadTransformVector(l.at("ambientColor"))) out.ambientColor = glm::clamp(*v, glm::vec3(0.0f), glm::vec3(1.0f));
        }
        out.ambientIntensity = std::clamp(ReadFiniteFloat(l, "ambientIntensity", out.ambientIntensity), 0.0f, 1000.0f);

        if (l.contains("fog") && l.at("fog").is_object())
        {
            const nlohmann::json& f = l.at("fog");
            out.fog.enabled = f.value("enabled", out.fog.enabled);
            if (f.contains("color"))
            {
                if (const auto v = ReadTransformVector(f.at("color"))) out.fog.color = *v;
            }
            if (f.contains("sunScatterColor"))
            {
                if (const auto v = ReadTransformVector(f.at("sunScatterColor"))) out.fog.sunScatterColor = *v;
            }
            out.fog.density = ReadFiniteFloat(f, "density", out.fog.density);
            out.fog.startDistance = ReadFiniteFloat(f, "startDistance", out.fog.startDistance);
            out.fog.heightFalloff = ReadFiniteFloat(f, "heightFalloff", out.fog.heightFalloff);
            out.fog.baseHeight = ReadFiniteFloat(f, "baseHeight", out.fog.baseHeight);
            out.fog.maxOpacity = ReadFiniteFloat(f, "maxOpacity", out.fog.maxOpacity);
            out.fog.sunScatterIntensity = ReadFiniteFloat(f, "sunScatterIntensity", out.fog.sunScatterIntensity);
            out.fog.skyFogBlend = ReadFiniteFloat(f, "skyFogBlend", out.fog.skyFogBlend);
        }

        out.shadowsEnabled = l.value("shadowsEnabled", out.shadowsEnabled);
        out.ssaoEnabled = l.value("ssaoEnabled", out.ssaoEnabled);
        out.skyboxEnabled = l.value("skyboxEnabled", out.skyboxEnabled);
        out.bloomEnabled = l.value("bloomEnabled", out.bloomEnabled);
        out.fxaaEnabled = l.value("fxaaEnabled", out.fxaaEnabled);
        out.exposure = ReadFiniteFloat(l, "exposure", out.exposure);
        out.bloomThreshold = ReadFiniteFloat(l, "bloomThreshold", out.bloomThreshold);
        out.bloomIntensity = ReadFiniteFloat(l, "bloomIntensity", out.bloomIntensity);
        return out;
    }

    nlohmann::json EncodeDayNight(const DayNightCycle& d)
    {
        return {
            {"enabled", d.enabled},
            {"angle", d.angle},
            {"duration", d.duration},
            {"radius", d.radius},
            {"sun", d.sun},
            {"moon", d.moon},
            {"sunVisual", d.sunVisual},
            {"moonVisual", d.moonVisual}
        };
    }

    DayNightCycle DecodeDayNight(const nlohmann::json& d)
    {
        DayNightCycle out{};
        if (!d.is_object()) return out;
        out.enabled = d.value("enabled", out.enabled);
        out.angle = ReadFiniteFloat(d, "angle", out.angle);
        out.duration = ReadFiniteFloat(d, "duration", out.duration);
        out.radius = ReadFiniteFloat(d, "radius", out.radius);
        out.sun = d.value("sun", std::uint32_t{0});
        out.moon = d.value("moon", std::uint32_t{0});
        out.sunVisual = d.value("sunVisual", std::uint32_t{0});
        out.moonVisual = d.value("moonVisual", std::uint32_t{0});
        return out;
    }
}

std::optional<SetTransformCommand> TransformFromJson(const std::string& text)
{
    try
    {
        const nlohmann::json message = nlohmann::json::parse(text);

        if (message.at("type") != "setTransform")
        {
            return std::nullopt;
        }

        const nlohmann::json& id = message.at("objectId");
        if (!id.is_number_unsigned())
        {
            return std::nullopt;
        }

        const std::uint64_t objectId = id.get<std::uint64_t>();
        if (objectId == 0 || objectId > (std::numeric_limits<std::uint32_t>::max)())
        {
            return std::nullopt;
        }

        const std::optional<glm::vec3> position = ReadTransformVector(message.at("position"));
        const std::optional<glm::vec3> rotation = ReadTransformVector(message.at("rotation"));
        const std::optional<glm::vec3> scale = ReadTransformVector(message.at("scale"));

        if (!position || !rotation || !scale)
        {
            return std::nullopt;
        }

        for (int axis = 0; axis < 3; ++axis)
        {
            if ((*scale)[axis] < MinimumScale || (*scale)[axis] > 10000.0f)
            {
                return std::nullopt;
            }
        }

        SetTransformCommand command{};
        command.objectId = static_cast<std::uint32_t>(objectId);
        command.localTransform.position = *position;
        command.localTransform.rotation = *rotation;
        command.localTransform.scale = *scale;
        return command;
    }
    catch (const nlohmann::json::exception&)
    {
        return std::nullopt;
    }
}

bool ApplyCollabMessage(Scene& scene, const CollabMessage& message)
{
    switch (message.kind)
    {
    case CollabMessageKind::SetTransform:
        return ApplySetTransform(scene, message.transform);
    case CollabMessageKind::UpsertObject:
        return scene.Upsert(message.object);
    case CollabMessageKind::DeleteObject:
        return scene.Remove(message.objectId);
    case CollabMessageKind::SceneSnapshot:
        scene = message.scene;
        return true;
    case CollabMessageKind::SceneSettingsDelta:
        scene.lighting = message.lighting;
        scene.dayNight = message.dayNight;
        return true;
    case CollabMessageKind::CsgGroupCommitted:
        return scene.Upsert(message.object);
    default:
        return false;
    }
}

std::string UpsertObjectToJson(const GameObject& object, std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "upsertObject"},
        {"object", nlohmann::json::parse(Scene::EncodeObjectJson(object))}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string DeleteObjectToJson(std::uint32_t objectId, std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "deleteObject"},
        {"objectId", objectId}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string SceneSnapshotToJson(const Scene& scene, std::uint64_t revision, std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "sceneSnapshot"},
        {"revision", revision},
        {"scene", nlohmann::json::parse(scene.ToJsonString())}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string HelloToJson(const std::string& name,
                        std::uint32_t protocolVersion,
                        std::uint32_t capabilities,
                        std::uint64_t lastSequence,
                        std::uint64_t sessionId)
{
    nlohmann::json message = {
        {"type", "hello"},
        {"name", name.substr(0, 48)},
        {"protocolVersion", protocolVersion},
        {"capabilities", capabilities},
        {"lastSequence", lastSequence}
    };
    if (sessionId > 0)
    {
        message["sessionId"] = sessionId;
    }
    return message.dump();
}

std::string WelcomeToJson(std::uint32_t assignedPeerId,
                          const std::vector<CollabPeerInfo>& peers,
                          const std::unordered_map<std::uint32_t, std::uint32_t>& locks,
                          std::uint64_t revision,
                          std::uint32_t protocolVersion,
                          std::uint32_t capabilities,
                          const std::unordered_map<std::uint32_t, std::uint32_t>& csgLocks,
                          std::uint64_t sequence,
                          std::uint64_t sessionId)
{
    nlohmann::json message = {
        {"type", "welcome"},
        {"peerId", assignedPeerId},
        {"revision", revision},
        {"protocolVersion", protocolVersion},
        {"capabilities", capabilities},
        {"peers", EncodePeersArray(peers)},
        {"locks", EncodeLocksArray(locks)}
    };
    if (!csgLocks.empty())
    {
        message["csgLocks"] = EncodeLocksArray(csgLocks);
    }
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    if (sessionId > 0)
    {
        message["sessionId"] = sessionId;
    }
    return message.dump();
}

std::string PeerListToJson(const std::vector<CollabPeerInfo>& peers)
{
    const nlohmann::json message = {
        {"type", "peerList"},
        {"peers", EncodePeersArray(peers)}
    };
    return message.dump();
}

std::string LockRequestToJson(std::uint32_t objectId, bool multiLock, bool release)
{
    nlohmann::json message = {
        {"type", "lockRequest"},
        {"objectId", objectId}
    };
    if (multiLock)
    {
        message["multiLock"] = true;
    }
    if (release)
    {
        message["release"] = true;
    }
    return message.dump();
}

std::string LockStateToJson(const std::unordered_map<std::uint32_t, std::uint32_t>& locks)
{
    const nlohmann::json message = {
        {"type", "lockState"},
        {"locks", EncodeLocksArray(locks)}
    };
    return message.dump();
}

std::string PresenceToJson(const CollabPresence& presence)
{
    const nlohmann::json message = {
        {"type", "presence"},
        {"peerId", presence.peerId},
        {"camPos", {presence.camPos.x, presence.camPos.y, presence.camPos.z}},
        {"camForward", {presence.camForward.x, presence.camForward.y, presence.camForward.z}},
        {"camUp", {presence.camUp.x, presence.camUp.y, presence.camUp.z}},
        {"camFov", presence.camFov},
        {"camAspect", presence.camAspect},
        {"camOrtho", presence.camOrtho},
        {"hasPointer", presence.hasPointer},
        {"ptrPos", {presence.pointerPos.x, presence.pointerPos.y, presence.pointerPos.z}},
        {"hasPointerNormal", presence.hasPointerNormal},
        {"ptrNormal", {presence.pointerNormal.x, presence.pointerNormal.y, presence.pointerNormal.z}},
        {"ptrObjectId", presence.pointerObjectId},
        {"ptrLocalPos", {presence.pointerLocalPos.x, presence.pointerLocalPos.y, presence.pointerLocalPos.z}},
        {"ptrLocalNormal", {presence.pointerLocalNormal.x, presence.pointerLocalNormal.y, presence.pointerLocalNormal.z}}
    };
    return message.dump();
}

std::string RequestSnapshotToJson()
{
    return nlohmann::json{{"type", "requestSnapshot"}}.dump();
}

std::string PingToJson(std::uint64_t nonce)
{
    return nlohmann::json{{"type", "ping"}, {"nonce", nonce}}.dump();
}

std::string PongToJson(std::uint64_t nonce)
{
    return nlohmann::json{{"type", "pong"}, {"nonce", nonce}}.dump();
}

std::string ConnectionRejectedToJson(const std::string& reason)
{
    return nlohmann::json{
        {"type", "connectionRejected"},
        {"reason", reason}
    }.dump();
}

std::string SceneSnapshotBeginToJson(std::uint64_t snapshotId,
                                     std::uint64_t revision,
                                     std::uint32_t totalChunks,
                                     std::uint64_t totalBytes)
{
    return nlohmann::json{
        {"type", "sceneSnapshotBegin"},
        {"snapshotId", snapshotId},
        {"revision", revision},
        {"totalChunks", totalChunks},
        {"totalBytes", totalBytes}
    }.dump();
}

std::string SceneSnapshotChunkToJson(std::uint64_t snapshotId,
                                     std::uint32_t chunkIndex,
                                     const std::string& payloadChunk)
{
    return nlohmann::json{
        {"type", "sceneSnapshotChunk"},
        {"snapshotId", snapshotId},
        {"chunkIndex", chunkIndex},
        {"payloadChunk", payloadChunk}
    }.dump();
}

std::string SceneSnapshotEndToJson(std::uint64_t snapshotId, std::uint64_t revision, std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "sceneSnapshotEnd"},
        {"snapshotId", snapshotId},
        {"revision", revision}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string SynchronizationReadyToJson()
{
    return nlohmann::json{{"type", "synchronizationReady"}}.dump();
}

std::string SceneSettingsDeltaToJson(const SceneLighting& lighting,
                                     const DayNightCycle& dayNight,
                                     std::uint64_t revision,
                                     std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "sceneSettingsDelta"},
        {"revision", revision},
        {"lighting", EncodeLighting(lighting)},
        {"dayNight", EncodeDayNight(dayNight)}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string CsgGroupLockRequestToJson(std::uint32_t groupId, bool release)
{
    return nlohmann::json{
        {"type", "csgGroupLockRequest"},
        {"objectId", groupId},
        {"release", release}
    }.dump();
}

std::string CsgGroupLockResultToJson(std::uint32_t groupId,
                                     bool granted,
                                     std::uint32_t ownerPeerId,
                                     const std::string& ownerName,
                                     const std::string& reason)
{
    return nlohmann::json{
        {"type", "csgGroupLockResult"},
        {"objectId", groupId},
        {"granted", granted},
        {"ownerPeerId", ownerPeerId},
        {"ownerName", ownerName.substr(0, 48)},
        {"reason", reason}
    }.dump();
}

std::string CsgGroupLockStateToJson(const std::unordered_map<std::uint32_t, std::uint32_t>& csgLocks)
{
    return nlohmann::json{
        {"type", "csgGroupLockState"},
        {"csgLocks", EncodeLocksArray(csgLocks)}
    }.dump();
}

std::string CsgGroupCommitToJson(std::uint32_t groupId,
                                 std::uint64_t expectedVersion,
                                 std::uint64_t requestId,
                                 const GameObject& object,
                                 const std::string& commitMode,
                                 bool releaseLockAfterApply)
{
    return nlohmann::json{
        {"type", "csgGroupCommit"},
        {"objectId", groupId},
        {"expectedVersion", expectedVersion},
        {"requestId", requestId},
        {"object", nlohmann::json::parse(Scene::EncodeObjectJson(object))},
        {"commitMode", commitMode},
        {"releaseLockAfterApply", releaseLockAfterApply}
    }.dump();
}

std::string CsgGroupCommittedToJson(std::uint32_t groupId,
                                    std::uint64_t newVersion,
                                    std::uint32_t authorPeerId,
                                    const std::string& authorName,
                                    std::uint64_t requestId,
                                    const GameObject& object,
                                    const std::string& commitMode,
                                    std::uint64_t revision,
                                    std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "csgGroupCommitted"},
        {"objectId", groupId},
        {"newVersion", newVersion},
        {"authorPeerId", authorPeerId},
        {"authorName", authorName.substr(0, 48)},
        {"requestId", requestId},
        {"object", nlohmann::json::parse(Scene::EncodeObjectJson(object))},
        {"commitMode", commitMode},
        {"revision", revision}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string CsgGroupRejectToJson(std::uint32_t groupId,
                                 std::uint64_t currentVersion,
                                 std::uint32_t ownerPeerId,
                                 const std::string& ownerName,
                                 std::uint64_t requestId,
                                 const std::string& reason,
                                 const std::optional<GameObject>& authoritativeObject)
{
    nlohmann::json message = {
        {"type", "csgGroupReject"},
        {"objectId", groupId},
        {"currentVersion", currentVersion},
        {"ownerPeerId", ownerPeerId},
        {"ownerName", ownerName.substr(0, 48)},
        {"requestId", requestId},
        {"reason", reason},
        {"hasAuthoritativeObject", authoritativeObject.has_value()}
    };
    if (authoritativeObject.has_value())
    {
        message["object"] = nlohmann::json::parse(Scene::EncodeObjectJson(*authoritativeObject));
    }
    return message.dump();
}

std::string MaterialDeltaToJson(const std::string& materialKey,
                                const std::string& materialJson,
                                std::uint32_t authorPeerId,
                                std::uint64_t sequence)
{
    nlohmann::json message = {
        {"type", "materialDelta"},
        {"materialKey", materialKey},
        {"materialJson", materialJson},
        {"authorPeerId", authorPeerId}
    };
    if (sequence > 0)
    {
        message["seq"] = sequence;
    }
    return message.dump();
}

std::string RecoveryCompleteToJson(std::uint64_t sequence, bool incremental)
{
    return nlohmann::json{
        {"type", "recoveryComplete"},
        {"seq", sequence},
        {"incremental", incremental}
    }.dump();
}

std::optional<CollabMessage> CollabMessageFromJson(const std::string& text)
{
    try
    {
        const nlohmann::json doc = nlohmann::json::parse(text);
        const std::string type = doc.at("type").get<std::string>();

        if (type == "setTransform")
        {
            const std::optional<SetTransformCommand> cmd = TransformFromJson(text);
            if (!cmd) return std::nullopt;
            CollabMessage out{};
            out.kind = CollabMessageKind::SetTransform;
            out.transform = *cmd;
            out.sequence = doc.value("seq", std::uint64_t{0});
            return out;
        }

        if (type == "upsertObject")
        {
            const std::string objJson = doc.at("object").dump();
            CollabMessage out{};
            out.kind = CollabMessageKind::UpsertObject;
            out.object = Scene::DecodeObjectJson(objJson);
            if (out.object.id == 0) return std::nullopt;
            out.sequence = doc.value("seq", std::uint64_t{0});
            return out;
        }

        if (type == "deleteObject")
        {
            const nlohmann::json& id = doc.at("objectId");
            if (!id.is_number_unsigned()) return std::nullopt;
            const std::uint64_t raw = id.get<std::uint64_t>();
            if (raw == 0 || raw > (std::numeric_limits<std::uint32_t>::max)()) return std::nullopt;
            CollabMessage out{};
            out.kind = CollabMessageKind::DeleteObject;
            out.objectId = static_cast<std::uint32_t>(raw);
            out.sequence = doc.value("seq", std::uint64_t{0});
            return out;
        }

        if (type == "sceneSnapshot")
        {
            const std::string sceneJson = doc.at("scene").dump();
            CollabMessage out{};
            out.kind = CollabMessageKind::SceneSnapshot;
            out.revision = doc.value("revision", std::uint64_t{0});
            out.sequence = doc.value("seq", std::uint64_t{0});
            out.scene = Scene::FromJsonString(sceneJson);
            return out;
        }

        if (type == "hello")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::Hello;
            out.peerName = doc.value("name", std::string("Guest")).substr(0, 48);
            out.protocolVersion = doc.value("protocolVersion", std::uint32_t{1});
            out.capabilities = doc.value("capabilities", std::uint32_t{CollabCap_None});
            out.sequence = doc.value("lastSequence", std::uint64_t{0});
            out.sessionId = doc.value("sessionId", std::uint64_t{0});
            return out;
        }

        if (type == "welcome")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::Welcome;
            out.peerId = doc.value("peerId", 0u);
            out.revision = doc.value("revision", std::uint64_t{0});
            out.sequence = doc.value("seq", std::uint64_t{0});
            out.sessionId = doc.value("sessionId", std::uint64_t{0});
            out.protocolVersion = doc.value("protocolVersion", std::uint32_t{1});
            out.capabilities = doc.value("capabilities", std::uint32_t{CollabCap_None});
            if (out.peerId == 0) return std::nullopt;
            if (doc.contains("peers")) out.peers = DecodePeersArray(doc.at("peers"));
            if (doc.contains("locks")) out.locks = DecodeLocksArray(doc.at("locks"));
            if (doc.contains("csgLocks")) out.csgLocks = DecodeLocksArray(doc.at("csgLocks"));
            return out;
        }

        if (type == "peerList")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::PeerList;
            if (doc.contains("peers")) out.peers = DecodePeersArray(doc.at("peers"));
            return out;
        }

        if (type == "lockRequest")
        {
            const nlohmann::json& id = doc.at("objectId");
            if (!id.is_number_unsigned()) return std::nullopt;
            const std::uint64_t raw = id.get<std::uint64_t>();
            if (raw > (std::numeric_limits<std::uint32_t>::max)()) return std::nullopt;
            CollabMessage out{};
            out.kind = CollabMessageKind::LockRequest;
            out.objectId = static_cast<std::uint32_t>(raw);
            out.multiLock = doc.value("multiLock", false);
            out.release = doc.value("release", false);
            return out;
        }

        if (type == "lockState")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::LockState;
            if (doc.contains("locks")) out.locks = DecodeLocksArray(doc.at("locks"));
            return out;
        }

        if (type == "presence")
        {
            const auto camPos = ReadTransformVector(doc.at("camPos"));
            const auto camFwd = ReadTransformVector(doc.at("camForward"));
            if (!camPos || !camFwd) return std::nullopt;
            CollabMessage out{};
            out.kind = CollabMessageKind::Presence;
            out.presence.peerId = doc.value("peerId", 0u);
            out.presence.camPos = *camPos;
            const float len = glm::length(*camFwd);
            out.presence.camForward = len > 0.0001f ? (*camFwd / len) : glm::vec3(0.0f, 0.0f, -1.0f);
            if (doc.contains("camUp"))
            {
                if (const auto up = ReadTransformVector(doc.at("camUp")))
                {
                    const float upLen = glm::length(*up);
                    if (upLen > 0.0001f) out.presence.camUp = *up / upLen;
                }
            }
            out.presence.camFov = std::clamp(ReadFiniteFloat(doc, "camFov", out.presence.camFov), 1.0f, 179.0f);
            out.presence.camAspect = std::clamp(ReadFiniteFloat(doc, "camAspect", out.presence.camAspect), 0.1f, 10.0f);
            out.presence.camOrtho = doc.value("camOrtho", false);
            out.presence.hasPointer = doc.value("hasPointer", false);
            if (doc.contains("ptrPos"))
            {
                if (const auto ptr = ReadTransformVector(doc.at("ptrPos"))) out.presence.pointerPos = *ptr;
                else out.presence.hasPointer = false;
            }
            out.presence.hasPointerNormal = doc.value("hasPointerNormal", false);
            if (doc.contains("ptrNormal"))
            {
                if (const auto pn = ReadTransformVector(doc.at("ptrNormal")))
                {
                    const float pnLen = glm::length(*pn);
                    if (pnLen > 0.0001f) out.presence.pointerNormal = *pn / pnLen;
                    else out.presence.hasPointerNormal = false;
                }
                else
                {
                    out.presence.hasPointerNormal = false;
                }
            }
            out.presence.pointerObjectId = doc.value("ptrObjectId", std::uint32_t{0});
            if (doc.contains("ptrLocalPos"))
            {
                if (const auto lp = ReadTransformVector(doc.at("ptrLocalPos"))) out.presence.pointerLocalPos = *lp;
            }
            if (doc.contains("ptrLocalNormal"))
            {
                if (const auto ln = ReadTransformVector(doc.at("ptrLocalNormal")))
                {
                    const float lnLen = glm::length(*ln);
                    if (lnLen > 0.0001f) out.presence.pointerLocalNormal = *ln / lnLen;
                }
            }
            return out;
        }

        if (type == "requestSnapshot")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::RequestSnapshot;
            return out;
        }

        if (type == "ping")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::Ping;
            out.nonce = doc.value("nonce", std::uint64_t{0});
            return out;
        }

        if (type == "pong")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::Pong;
            out.nonce = doc.value("nonce", std::uint64_t{0});
            return out;
        }

        if (type == "connectionRejected")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::ConnectionRejected;
            out.reason = doc.value("reason", std::string("Connection rejected."));
            return out;
        }

        if (type == "sceneSnapshotBegin")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::SceneSnapshotBegin;
            out.snapshotId = doc.value("snapshotId", std::uint64_t{0});
            out.revision = doc.value("revision", std::uint64_t{0});
            out.totalChunks = doc.value("totalChunks", std::uint32_t{0});
            out.totalBytes = doc.value("totalBytes", std::uint64_t{0});
            if (out.snapshotId == 0 || out.totalChunks == 0) return std::nullopt;
            return out;
        }

        if (type == "sceneSnapshotChunk")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::SceneSnapshotChunk;
            out.snapshotId = doc.value("snapshotId", std::uint64_t{0});
            out.chunkIndex = doc.value("chunkIndex", std::uint32_t{0});
            out.payloadChunk = doc.at("payloadChunk").get<std::string>();
            if (out.snapshotId == 0) return std::nullopt;
            return out;
        }

        if (type == "sceneSnapshotEnd")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::SceneSnapshotEnd;
            out.snapshotId = doc.value("snapshotId", std::uint64_t{0});
            out.revision = doc.value("revision", std::uint64_t{0});
            out.sequence = doc.value("seq", std::uint64_t{0});
            if (out.snapshotId == 0) return std::nullopt;
            return out;
        }

        if (type == "synchronizationReady")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::SynchronizationReady;
            return out;
        }

        if (type == "sceneSettingsDelta")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::SceneSettingsDelta;
            out.revision = doc.value("revision", std::uint64_t{0});
            out.sequence = doc.value("seq", std::uint64_t{0});
            if (doc.contains("lighting")) out.lighting = DecodeLighting(doc.at("lighting"));
            if (doc.contains("dayNight")) out.dayNight = DecodeDayNight(doc.at("dayNight"));
            return out;
        }

        if (type == "csgGroupLockRequest")
        {
            const nlohmann::json& id = doc.at("objectId");
            if (!id.is_number_unsigned()) return std::nullopt;
            const std::uint64_t raw = id.get<std::uint64_t>();
            if (raw > (std::numeric_limits<std::uint32_t>::max)()) return std::nullopt;
            CollabMessage out{};
            out.kind = CollabMessageKind::CsgGroupLockRequest;
            out.objectId = static_cast<std::uint32_t>(raw);
            out.release = doc.value("release", false);
            return out;
        }

        if (type == "csgGroupLockResult")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::CsgGroupLockResult;
            out.objectId = doc.value("objectId", std::uint32_t{0});
            out.granted = doc.value("granted", false);
            out.ownerPeerId = doc.value("ownerPeerId", std::uint32_t{0});
            out.ownerName = doc.value("ownerName", std::string{}).substr(0, 48);
            out.reason = doc.value("reason", std::string{});
            return out;
        }

        if (type == "csgGroupLockState")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::CsgGroupLockState;
            if (doc.contains("csgLocks")) out.csgLocks = DecodeLocksArray(doc.at("csgLocks"));
            return out;
        }

        if (type == "csgGroupCommit")
        {
            const std::string objJson = doc.at("object").dump();
            CollabMessage out{};
            out.kind = CollabMessageKind::CsgGroupCommit;
            out.object = Scene::DecodeObjectJson(objJson);
            out.objectId = doc.value("objectId", out.object.id);
            if (out.objectId == 0 || out.object.id == 0) return std::nullopt;
            out.expectedVersion = doc.value("expectedVersion", std::uint64_t{0});
            out.requestId = doc.value("requestId", std::uint64_t{0});
            out.commitMode = doc.value("commitMode", std::string("edit"));
            out.releaseLockAfterApply = doc.value("releaseLockAfterApply", false);
            return out;
        }

        if (type == "csgGroupCommitted")
        {
            const std::string objJson = doc.at("object").dump();
            CollabMessage out{};
            out.kind = CollabMessageKind::CsgGroupCommitted;
            out.object = Scene::DecodeObjectJson(objJson);
            out.objectId = doc.value("objectId", out.object.id);
            if (out.objectId == 0 || out.object.id == 0) return std::nullopt;
            out.newVersion = doc.value("newVersion", std::uint64_t{0});
            out.authorPeerId = doc.value("authorPeerId", std::uint32_t{0});
            out.authorName = doc.value("authorName", std::string{}).substr(0, 48);
            out.requestId = doc.value("requestId", std::uint64_t{0});
            out.commitMode = doc.value("commitMode", std::string("edit"));
            out.revision = doc.value("revision", std::uint64_t{0});
            out.sequence = doc.value("seq", std::uint64_t{0});
            return out;
        }

        if (type == "csgGroupReject")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::CsgGroupReject;
            out.objectId = doc.value("objectId", std::uint32_t{0});
            out.currentVersion = doc.value("currentVersion", std::uint64_t{0});
            out.ownerPeerId = doc.value("ownerPeerId", std::uint32_t{0});
            out.ownerName = doc.value("ownerName", std::string{}).substr(0, 48);
            out.requestId = doc.value("requestId", std::uint64_t{0});
            out.reason = doc.value("reason", std::string{});
            out.hasAuthoritativeObject = doc.value("hasAuthoritativeObject", false);
            if (out.hasAuthoritativeObject && doc.contains("object"))
            {
                const std::string objJson = doc.at("object").dump();
                out.object = Scene::DecodeObjectJson(objJson);
            }
            return out;
        }

        if (type == "materialDelta")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::MaterialDelta;
            out.materialKey = doc.at("materialKey").get<std::string>();
            if (out.materialKey.empty()) return std::nullopt;
            out.materialJson = doc.at("materialJson").get<std::string>();
            out.authorPeerId = doc.value("authorPeerId", std::uint32_t{0});
            out.sequence = doc.value("seq", std::uint64_t{0});
            return out;
        }

        if (type == "recoveryComplete")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::RecoveryComplete;
            out.sequence = doc.value("seq", std::uint64_t{0});
            out.incremental = doc.value("incremental", false);
            return out;
        }

        return std::nullopt;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}
