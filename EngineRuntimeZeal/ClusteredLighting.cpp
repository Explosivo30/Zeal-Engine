#include "ClusteredLighting.h"

#include <algorithm>
#include <cmath>

namespace
{
    glm::vec3 ScreenNdcToView(const glm::vec2& ndc, const glm::mat4& invProj)
    {
        const glm::vec4 clip(ndc.x, ndc.y, -1.0f, 1.0f);
        glm::vec4 view = invProj * clip;
        if (std::fabs(view.w) > 1e-6f)
            view /= view.w;
        return glm::vec3(view);
    }

    // Intersects ray from origin through viewDir with plane z = -sliceDepth (OpenGL view space looks along -Z)
    glm::vec3 IntersectViewPlaneZ(const glm::vec3& viewPoint, float sliceDepth)
    {
        const float denom = std::fabs(viewPoint.z) > 1e-6f ? (-viewPoint.z) : 1e-6f;
        const float t = sliceDepth / denom;
        return viewPoint * t;
    }
}

glm::vec2 ComputeClusterZParams(float nearPlane, float farPlane, std::uint32_t gridZ)
{
    const float zNear = std::max(nearPlane, 0.001f);
    const float zFar = std::max(farPlane, zNear + 0.01f);
    const float slices = static_cast<float>(std::max(gridZ, 1u));
    const float invLogRange = slices / std::log(zFar / zNear);
    const float bias = -std::log(zNear) * invLogRange;
    return glm::vec2(invLogRange, bias);
}

std::uint32_t ComputeClusterSlice(float viewDepth, float nearPlane, float farPlane, std::uint32_t gridZ)
{
    const std::uint32_t maxSlice = std::max(gridZ, 1u) - 1u;
    const float zNear = std::max(nearPlane, 0.001f);
    const float d = std::max(viewDepth, zNear);
    const glm::vec2 params = ComputeClusterZParams(zNear, farPlane, gridZ);
    const float raw = std::floor(std::log(d) * params.x + params.y);
    return static_cast<std::uint32_t>(std::clamp(raw, 0.0f, static_cast<float>(maxSlice)));
}

ClusterAabb ComputeClusterAabb(std::uint32_t cx,
    std::uint32_t cy,
    std::uint32_t cz,
    const glm::mat4& invProjection,
    float nearPlane,
    float farPlane,
    std::uint32_t gridX,
    std::uint32_t gridY,
    std::uint32_t gridZ)
{
    const float zNear = std::max(nearPlane, 0.001f);
    const float zFar = std::max(farPlane, zNear + 0.01f);
    const float gx = static_cast<float>(std::max(gridX, 1u));
    const float gy = static_cast<float>(std::max(gridY, 1u));
    const float gz = static_cast<float>(std::max(gridZ, 1u));

    const glm::vec2 ndcMin(
        (static_cast<float>(cx) / gx) * 2.0f - 1.0f,
        (static_cast<float>(cy) / gy) * 2.0f - 1.0f);
    const glm::vec2 ndcMax(
        (static_cast<float>(cx + 1u) / gx) * 2.0f - 1.0f,
        (static_cast<float>(cy + 1u) / gy) * 2.0f - 1.0f);

    const float ratio = zFar / zNear;
    const float tileNear = zNear * std::pow(ratio, static_cast<float>(cz) / gz);
    const float tileFar = zNear * std::pow(ratio, static_cast<float>(cz + 1u) / gz);

    const glm::vec3 pMin = ScreenNdcToView(ndcMin, invProjection);
    const glm::vec3 pMax = ScreenNdcToView(ndcMax, invProjection);

    const glm::vec3 minNear = IntersectViewPlaneZ(pMin, tileNear);
    const glm::vec3 minFar = IntersectViewPlaneZ(pMin, tileFar);
    const glm::vec3 maxNear = IntersectViewPlaneZ(pMax, tileNear);
    const glm::vec3 maxFar = IntersectViewPlaneZ(pMax, tileFar);

    const glm::vec3 aabbMin = glm::min(glm::min(minNear, minFar), glm::min(maxNear, maxFar));
    const glm::vec3 aabbMax = glm::max(glm::max(minNear, minFar), glm::max(maxNear, maxFar));

    ClusterAabb box;
    box.minPoint = glm::vec4(aabbMin, 0.0f);
    box.maxPoint = glm::vec4(aabbMax, 0.0f);
    return box;
}

bool SphereIntersectsClusterAabb(const glm::vec3& center, float radius, const ClusterAabb& box)
{
    const glm::vec3 closest = glm::clamp(center, glm::vec3(box.minPoint), glm::vec3(box.maxPoint));
    const glm::vec3 delta = closest - center;
    const float r = std::max(radius, 0.0f);
    return glm::dot(delta, delta) <= (r * r);
}
