#include "NavMeshSerialization.h"

#include "Scene.h"

#include <algorithm>
#include <cmath>

namespace {

using Json = nlohmann::json;

Json Vec3Json(const glm::vec3& v) {
    return Json::array({v.x, v.y, v.z});
}

glm::vec3 ReadVec3(const Json& data, const char* key, const glm::vec3& fallback) {
    if (!data.contains(key) || !data.at(key).is_array() || data.at(key).size() < 3) {
        return fallback;
    }
    const Json& arr = data.at(key);
    glm::vec3 out = fallback;
    for (int i = 0; i < 3; ++i) {
        const float val = arr.at(static_cast<std::size_t>(i)).get<float>();
        if (!std::isfinite(val)) {
            return fallback;
        }
        out[i] = val;
    }
    return out;
}

float ReadFloat(const Json& data, const char* key, float fallback, float minVal, float maxVal) {
    if (!data.contains(key) || !data.at(key).is_number()) {
        return fallback;
    }
    const float v = data.at(key).get<float>();
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, minVal, maxVal);
}

} // namespace

void EncodeNavMeshComponents(const GameObject& object, Json& data) {
    if (object.navMeshSurface) {
        const NavMeshSurfaceComponent& s = *object.navMeshSurface;
        data["navMeshSurface"] = {
            {"enabled", s.enabled},
            {"agentRadius", s.agentRadius},
            {"agentHeight", s.agentHeight},
            {"maxSlope", s.maxSlope},
            {"maxClimb", s.maxClimb},
            {"cellSize", s.cellSize},
            {"cellHeight", s.cellHeight},
            {"useBounds", s.useBounds},
            {"boundsCenter", Vec3Json(s.boundsCenter)},
            {"boundsSize", Vec3Json(s.boundsSize)},
            {"showDebugMesh", s.showDebugMesh},
            {"bakedAsset", s.bakedAsset}
        };
    }

    if (object.navMeshAgent) {
        const NavMeshAgentComponent& a = *object.navMeshAgent;
        data["navMeshAgent"] = {
            {"enabled", a.enabled},
            {"speed", a.speed},
            {"acceleration", a.acceleration},
            {"angularSpeed", a.angularSpeed},
            {"radius", a.radius},
            {"height", a.height},
            {"stoppingDistance", a.stoppingDistance},
            {"autoBraking", a.autoBraking},
            {"updateRotation", a.updateRotation},
            {"avoidanceQuality", a.avoidanceQuality},
            {"timeChannel", a.timeChannel}
        };
    }
}

void DecodeNavMeshComponents(const Json& data, GameObject& object) {
    if (data.contains("navMeshSurface") && data.at("navMeshSurface").is_object()) {
        const Json& d = data.at("navMeshSurface");
        NavMeshSurfaceComponent s;
        s.enabled = d.value("enabled", true);
        s.agentRadius = ReadFloat(d, "agentRadius", s.agentRadius, 0.05f, 10.0f);
        s.agentHeight = ReadFloat(d, "agentHeight", s.agentHeight, 0.2f, 20.0f);
        s.maxSlope = ReadFloat(d, "maxSlope", s.maxSlope, 5.0f, 85.0f);
        s.maxClimb = ReadFloat(d, "maxClimb", s.maxClimb, 0.05f, 5.0f);
        s.cellSize = ReadFloat(d, "cellSize", s.cellSize, 0.05f, 2.0f);
        s.cellHeight = ReadFloat(d, "cellHeight", s.cellHeight, 0.05f, 2.0f);
        s.useBounds = d.value("useBounds", false);
        s.boundsCenter = ReadVec3(d, "boundsCenter", s.boundsCenter);
        s.boundsSize = glm::max(glm::vec3(1.0f), ReadVec3(d, "boundsSize", s.boundsSize));
        s.showDebugMesh = d.value("showDebugMesh", true);
        s.bakedAsset = d.value("bakedAsset", std::string{});
        object.navMeshSurface = s;
    }

    if (data.contains("navMeshAgent") && data.at("navMeshAgent").is_object()) {
        const Json& d = data.at("navMeshAgent");
        NavMeshAgentComponent a;
        a.enabled = d.value("enabled", true);
        a.speed = ReadFloat(d, "speed", a.speed, 0.0f, 100.0f);
        a.acceleration = ReadFloat(d, "acceleration", a.acceleration, 0.1f, 200.0f);
        a.angularSpeed = ReadFloat(d, "angularSpeed", a.angularSpeed, 0.0f, 1440.0f);
        a.radius = ReadFloat(d, "radius", a.radius, 0.05f, 10.0f);
        a.height = ReadFloat(d, "height", a.height, 0.2f, 20.0f);
        a.stoppingDistance = ReadFloat(d, "stoppingDistance", a.stoppingDistance, 0.0f, 50.0f);
        a.autoBraking = d.value("autoBraking", true);
        a.updateRotation = d.value("updateRotation", true);
        a.avoidanceQuality = std::clamp(d.value("avoidanceQuality", 2), 0, 3);
        a.timeChannel = d.value("timeChannel", std::uint32_t{2});
        object.navMeshAgent = a;
    }
}
