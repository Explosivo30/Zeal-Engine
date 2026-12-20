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

std::string TransformToJson(const SetTransformCommand& command)
{
    const Transform& transform = command.localTransform;

    const nlohmann::json message = {
        {"type", "setTransform"},
        {"objectId", command.objectId},
        {"position", {transform.position.x, transform.position.y, transform.position.z}},
        {"rotation", {transform.rotation.x, transform.rotation.y, transform.rotation.z}},
        {"scale", {transform.scale.x, transform.scale.y, transform.scale.z}}
    };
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
    default:
        return false;
    }
}

std::string UpsertObjectToJson(const GameObject& object)
{
    const nlohmann::json message = {
        {"type", "upsertObject"},
        {"object", nlohmann::json::parse(Scene::EncodeObjectJson(object))}
    };
    return message.dump();
}

std::string DeleteObjectToJson(std::uint32_t objectId)
{
    const nlohmann::json message = {
        {"type", "deleteObject"},
        {"objectId", objectId}
    };
    return message.dump();
}

std::string SceneSnapshotToJson(const Scene& scene, std::uint64_t revision)
{
    const nlohmann::json message = {
        {"type", "sceneSnapshot"},
        {"revision", revision},
        {"scene", nlohmann::json::parse(scene.ToJsonString())}
    };
    return message.dump();
}

std::string HelloToJson(const std::string& name)
{
    const nlohmann::json message = {
        {"type", "hello"},
        {"name", name.substr(0, 48)}
    };
    return message.dump();
}

std::string WelcomeToJson(std::uint32_t assignedPeerId,
                          const std::vector<CollabPeerInfo>& peers,
                          const std::unordered_map<std::uint32_t, std::uint32_t>& locks,
                          std::uint64_t revision)
{
    const nlohmann::json message = {
        {"type", "welcome"},
        {"peerId", assignedPeerId},
        {"revision", revision},
        {"peers", EncodePeersArray(peers)},
        {"locks", EncodeLocksArray(locks)}
    };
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

std::string LockRequestToJson(std::uint32_t objectId)
{
    const nlohmann::json message = {
        {"type", "lockRequest"},
        {"objectId", objectId}
    };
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
        {"hasPointer", presence.hasPointer},
        {"ptrPos", {presence.pointerPos.x, presence.pointerPos.y, presence.pointerPos.z}}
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
            return out;
        }

        if (type == "upsertObject")
        {
            const std::string objJson = doc.at("object").dump();
            CollabMessage out{};
            out.kind = CollabMessageKind::UpsertObject;
            out.object = Scene::DecodeObjectJson(objJson);
            if (out.object.id == 0) return std::nullopt;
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
            return out;
        }

        if (type == "sceneSnapshot")
        {
            const std::string sceneJson = doc.at("scene").dump();
            CollabMessage out{};
            out.kind = CollabMessageKind::SceneSnapshot;
            out.revision = doc.value("revision", std::uint64_t{0});
            out.scene = Scene::FromJsonString(sceneJson);
            return out;
        }

        if (type == "hello")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::Hello;
            out.peerName = doc.value("name", std::string("Guest")).substr(0, 48);
            return out;
        }

        if (type == "welcome")
        {
            CollabMessage out{};
            out.kind = CollabMessageKind::Welcome;
            out.peerId = doc.value("peerId", 0u);
            out.revision = doc.value("revision", std::uint64_t{0});
            if (out.peerId == 0) return std::nullopt;
            if (doc.contains("peers")) out.peers = DecodePeersArray(doc.at("peers"));
            if (doc.contains("locks")) out.locks = DecodeLocksArray(doc.at("locks"));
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
            out.presence.hasPointer = doc.value("hasPointer", false);
            if (doc.contains("ptrPos"))
            {
                if (const auto ptr = ReadTransformVector(doc.at("ptrPos"))) out.presence.pointerPos = *ptr;
                else out.presence.hasPointer = false;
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

        return std::nullopt;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}
