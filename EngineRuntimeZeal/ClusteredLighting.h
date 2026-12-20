#pragma once

#include "EngineExport.h"

#include <glm.hpp>

#include <cstdint>

constexpr std::uint32_t kClusterGridX = 16u;
constexpr std::uint32_t kClusterGridY = 9u;
constexpr std::uint32_t kClusterGridZ = 24u;
constexpr std::uint32_t kClusterCount = kClusterGridX * kClusterGridY * kClusterGridZ;
constexpr std::uint32_t kMaxLightsPerCluster = 64u;
constexpr std::uint32_t kMaxClusterLightIndices = kClusterCount * kMaxLightsPerCluster;

// View-space cluster AABB (std430, 32 bytes)
struct alignas(16) ClusterAabb
{
    glm::vec4 minPoint{ 0.0f };
    glm::vec4 maxPoint{ 0.0f };
};
static_assert(sizeof(ClusterAabb) == 32, "ClusterAabb must be 32 bytes for std430");

// Per-cluster light slice header (std430, 8 bytes)
struct ClusterLightGridEntry
{
    std::uint32_t offset = 0;
    std::uint32_t count = 0;
};
static_assert(sizeof(ClusterLightGridEntry) == 8, "ClusterLightGridEntry must be 8 bytes");

// Computes logarithmic depth slice index in [0, gridZ - 1] matching ZealLighting.glsl
ENGINE_API std::uint32_t ComputeClusterSlice(float viewDepth,
    float nearPlane,
    float farPlane,
    std::uint32_t gridZ = kClusterGridZ);

// Computes pre-multiplied (scale, bias) so slice = floor(log(viewDepth) * scale + bias)
ENGINE_API glm::vec2 ComputeClusterZParams(float nearPlane,
    float farPlane,
    std::uint32_t gridZ = kClusterGridZ);

// Computes view-space AABB for cluster (cx, cy, cz) using inverse projection matrix
ENGINE_API ClusterAabb ComputeClusterAabb(std::uint32_t cx,
    std::uint32_t cy,
    std::uint32_t cz,
    const glm::mat4& invProjection,
    float nearPlane,
    float farPlane,
    std::uint32_t gridX = kClusterGridX,
    std::uint32_t gridY = kClusterGridY,
    std::uint32_t gridZ = kClusterGridZ);

// Exact sphere-vs-AABB intersection test matching ClusterCullLights.comp
ENGINE_API bool SphereIntersectsClusterAabb(const glm::vec3& center, float radius, const ClusterAabb& box);
