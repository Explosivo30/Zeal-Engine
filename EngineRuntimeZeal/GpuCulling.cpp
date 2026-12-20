#include "GpuCulling.h"

#include <algorithm>
#include <cmath>

namespace
{
    glm::vec4 NormalizePlane(const glm::vec4& p)
    {
        const float len = glm::length(glm::vec3(p));
        if (len > 1e-6f)
            return p / len;
        return glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    }
}

FrustumPlanes ExtractFrustumPlanes(const glm::mat4& vp)
{
    // Gribb-Hartmann extraction from rows of a column-major OpenGL ViewProjection matrix
    const glm::vec4 r0(vp[0][0], vp[1][0], vp[2][0], vp[3][0]);
    const glm::vec4 r1(vp[0][1], vp[1][1], vp[2][1], vp[3][1]);
    const glm::vec4 r2(vp[0][2], vp[1][2], vp[2][2], vp[3][2]);
    const glm::vec4 r3(vp[0][3], vp[1][3], vp[2][3], vp[3][3]);

    FrustumPlanes out;
    out.planes[0] = NormalizePlane(r3 + r0); // Left
    out.planes[1] = NormalizePlane(r3 - r0); // Right
    out.planes[2] = NormalizePlane(r3 + r1); // Bottom
    out.planes[3] = NormalizePlane(r3 - r1); // Top
    out.planes[4] = NormalizePlane(r3 + r2); // Near
    out.planes[5] = NormalizePlane(r3 - r2); // Far
    return out;
}

bool SphereInFrustum(const FrustumPlanes& frustum, const glm::vec3& center, float radius)
{
    const float r = std::max(radius, 0.0f);
    for (const glm::vec4& p : frustum.planes)
    {
        const float dist = glm::dot(glm::vec3(p), center) + p.w;
        if (dist < -r)
            return false;
    }
    return true;
}

int ComputeHiZMipCount(int width, int height)
{
    const int maxDim = std::max({ width, height, 1 });
    return 1 + static_cast<int>(std::floor(std::log2(static_cast<double>(maxDim))));
}

glm::ivec2 ComputeHiZMipSize(int baseWidth, int baseHeight, int mipLevel)
{
    const int shift = std::max(mipLevel, 0);
    return glm::ivec2(
        std::max(std::max(baseWidth, 1) >> shift, 1),
        std::max(std::max(baseHeight, 1) >> shift, 1));
}

ProjectedSphereBounds ProjectSphereForHiZ(const glm::vec3& worldCenter,
    float worldRadius,
    const glm::mat4& prevView,
    const glm::mat4& prevProjection,
    float nearPlane)
{
    ProjectedSphereBounds result;
    const float r = std::max(worldRadius, 0.001f);
    const glm::vec3 viewC = glm::vec3(prevView * glm::vec4(worldCenter, 1.0f));
    const float distFromCam = -viewC.z;

    // Never occlusion-cull spheres intersecting or behind the near plane
    if (distFromCam - r <= std::max(nearPlane, 0.001f) * 1.05f)
        return result;

    glm::vec2 minUv(1e9f);
    glm::vec2 maxUv(-1e9f);
    float minDepth = 1.0f;

    // Project all 8 corners of the view-space bounding cube for a conservative screen rect and nearest Z
    for (int i = 0; i < 8; ++i)
    {
        const glm::vec3 corner(
            viewC.x + ((i & 1) ? r : -r),
            viewC.y + ((i & 2) ? r : -r),
            viewC.z + ((i & 4) ? r : -r));
        const glm::vec4 clip = prevProjection * glm::vec4(corner, 1.0f);
        if (clip.w <= 1e-4f)
            return result;

        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        const glm::vec2 uv = glm::vec2(ndc.x, ndc.y) * 0.5f + 0.5f;
        const float depth = ndc.z * 0.5f + 0.5f;

        minUv = glm::min(minUv, uv);
        maxUv = glm::max(maxUv, uv);
        minDepth = std::min(minDepth, depth);
    }

    // Skip Hi-Z if the object touched or crossed any edge of the previous frame's viewport
    if (minUv.x <= 0.01f || maxUv.x >= 0.99f || minUv.y <= 0.01f || maxUv.y >= 0.99f)
        return result;

    result.minUv = glm::clamp(minUv - glm::vec2(0.005f), glm::vec2(0.0f), glm::vec2(1.0f));
    result.maxUv = glm::clamp(maxUv + glm::vec2(0.005f), glm::vec2(0.0f), glm::vec2(1.0f));
    result.nearestDepth = std::clamp(minDepth, 0.0f, 1.0f);
    result.validForHiZ = true;
    return result;
}

int ComputeHiZSampleMip(const glm::vec2& minUv,
    const glm::vec2& maxUv,
    int hiZWidth,
    int hiZHeight,
    int maxMip)
{
    const float rectW = std::max(maxUv.x - minUv.x, 0.0f) * static_cast<float>(std::max(hiZWidth, 1));
    const float rectH = std::max(maxUv.y - minUv.y, 0.0f) * static_cast<float>(std::max(hiZHeight, 1));
    const float maxDim = std::max({ rectW, rectH, 1.0f });
    const int mip = static_cast<int>(std::ceil(std::log2(maxDim)));
    return std::clamp(mip, 0, std::max(maxMip, 0));
}
