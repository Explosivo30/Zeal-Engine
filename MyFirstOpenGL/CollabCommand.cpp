#include "CollabCommand.h"
#include <json.hpp>
#include <cmath>
#include <limits>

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
        {"position", {transform.position.x,transform.position.y,transform.position.z}},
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

