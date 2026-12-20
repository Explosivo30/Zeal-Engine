#pragma once

#include "EngineExport.h"

#include <glm.hpp>

#include <array>
#include <cstdint>

constexpr std::uint32_t kInvalidGpuBatch = 0xFFFFFFFFu;

// Six normalized frustum planes (xyz = inward normal, w = distance): Left, Right, Bottom, Top, Near, Far
struct FrustumPlanes
{
    std::array<glm::vec4, 6> planes{};
};

// Matches OpenGL glMultiDrawElementsIndirect command layout (20 bytes)
struct DrawElementsIndirectCommand
{
    std::uint32_t count = 0;
    std::uint32_t instanceCount = 0;
    std::uint32_t firstIndex = 0;
    std::int32_t baseVertex = 0;
    std::uint32_t baseInstance = 0;
};
static_assert(sizeof(DrawElementsIndirectCommand) == 20, "DrawElementsIndirectCommand must be 20 bytes");

// Matches OpenGL glDrawArraysIndirect command layout (16 bytes)
struct DrawArraysIndirectCommand
{
    std::uint32_t count = 0;
    std::uint32_t instanceCount = 0;
    std::uint32_t first = 0;
    std::uint32_t baseInstance = 0;
};
static_assert(sizeof(DrawArraysIndirectCommand) == 16, "DrawArraysIndirectCommand must be 16 bytes");

// Compacted visible instance entry written by GpuCull.comp (std430, 8 bytes)
struct GpuVisibleEntry
{
    std::uint32_t instanceIndex = 0;
    float lodFade = 0.0f;
};
static_assert(sizeof(GpuVisibleEntry) == 8, "GpuVisibleEntry must be 8 bytes");

// Per-instance culling and rendering payload uploaded to SSBO binding 4 (std430, 192 bytes)
struct alignas(16) GpuInstanceData
{
    glm::mat4 model{ 1.0f };
    glm::mat4 invModel{ 1.0f };
    glm::vec4 boundsSphere{ 0.0f };  // xyz = worldCenter, w = worldRadius
    glm::vec4 tint{ 1.0f };          // rgba tint/albedo multiplier
    glm::uvec4 meta{ 0u, 0u, 1u, kInvalidGpuBatch }; // x = objectId, y = firstCmdIndex, z = lodCount, w = impostorBatchIndex
    glm::vec4 lodThresholds{ 0.0f }; // x = lod1, y = lod2, z = impostorThreshold, w = hasImpostor (>0.5)
};
static_assert(sizeof(GpuInstanceData) == 192, "GpuInstanceData must be 192 bytes for std430");

// Atomic culling telemetry written by GpuCull.comp (std430, 32 bytes)
struct GpuCullStats
{
    std::uint32_t submitted = 0;
    std::uint32_t frustumCulled = 0;
    std::uint32_t hiZCulled = 0;
    std::uint32_t visibleGeometry = 0;
    std::uint32_t visibleImpostors = 0;
    std::uint32_t lod0Count = 0;
    std::uint32_t lod1Count = 0;
    std::uint32_t lod2Count = 0;
};
static_assert(sizeof(GpuCullStats) == 32, "GpuCullStats must be 32 bytes");

struct ProjectedSphereBounds
{
    glm::vec2 minUv{ 0.0f };
    glm::vec2 maxUv{ 1.0f };
    float nearestDepth = 0.0f;
    bool validForHiZ = false;
};

ENGINE_API FrustumPlanes ExtractFrustumPlanes(const glm::mat4& viewProjection);
ENGINE_API bool SphereInFrustum(const FrustumPlanes& frustum, const glm::vec3& center, float radius);

ENGINE_API int ComputeHiZMipCount(int width, int height);
ENGINE_API glm::ivec2 ComputeHiZMipSize(int baseWidth, int baseHeight, int mipLevel);
ENGINE_API ProjectedSphereBounds ProjectSphereForHiZ(const glm::vec3& worldCenter,
    float worldRadius,
    const glm::mat4& prevView,
    const glm::mat4& prevProjection,
    float nearPlane);
ENGINE_API int ComputeHiZSampleMip(const glm::vec2& minUv,
    const glm::vec2& maxUv,
    int hiZWidth,
    int hiZHeight,
    int maxMip);
