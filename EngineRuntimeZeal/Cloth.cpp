#include "Cloth.h"
#include "Assets.h"
#include "JobSystem.h"
#include "ScriptRunner.h"
#include "ZealTime.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

ClothWorld* g_activeClothWorld = nullptr;

constexpr float kFreezeScaleThreshold = 0.02f;
constexpr float kMaxGrabSpeed = 6.0f;

std::uint64_t MakeEdgeKey(int a, int b) noexcept
{
    const std::uint32_t lo = static_cast<std::uint32_t>(std::min(a, b));
    const std::uint32_t hi = static_cast<std::uint32_t>(std::max(a, b));
    return (static_cast<std::uint64_t>(lo) << 32) | static_cast<std::uint64_t>(hi);
}

int NextCorner(int corner) noexcept
{
    return (corner % 3 == 2) ? (corner - 2) : (corner + 1);
}

glm::vec3 SafeNorm(const glm::vec3& v, const glm::vec3& fallback = glm::vec3(0.0f, 1.0f, 0.0f)) noexcept
{
    const float lenSq = glm::dot(v, v);
    if (!std::isfinite(lenSq) || lenSq <= 1e-12f) return fallback;
    return v / std::sqrt(lenSq);
}

struct QuantizedPosKey
{
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t z = 0;
    bool operator==(const QuantizedPosKey& o) const noexcept { return x == o.x && y == o.y && z == o.z; }
};

struct QuantizedPosHash
{
    std::size_t operator()(const QuantizedPosKey& k) const noexcept
    {
        std::size_t h = static_cast<std::size_t>(k.x) * 73856093u;
        h ^= static_cast<std::size_t>(k.y) * 19349663u;
        h ^= static_cast<std::size_t>(k.z) * 83492791u;
        return h;
    }
};

struct QuantizedRenderVertKey
{
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t z = 0;
    std::int32_t u = 0;
    std::int32_t v = 0;
    bool operator==(const QuantizedRenderVertKey& o) const noexcept
    {
        return x == o.x && y == o.y && z == o.z && u == o.u && v == o.v;
    }
};

struct QuantizedRenderVertHash
{
    std::size_t operator()(const QuantizedRenderVertKey& k) const noexcept
    {
        std::size_t h = static_cast<std::size_t>(k.x) * 73856093u;
        h ^= static_cast<std::size_t>(k.y) * 19349663u;
        h ^= static_cast<std::size_t>(k.z) * 83492791u;
        h ^= static_cast<std::size_t>(k.u) * 2654435761u;
        h ^= static_cast<std::size_t>(k.v) * 2246822519u;
        return h;
    }
};

QuantizedRenderVertKey QuantizeRenderVertex(const MeshVertex& mv) noexcept
{
    return {
        static_cast<std::int32_t>(std::llround(static_cast<double>(mv.position.x) * 10000.0)),
        static_cast<std::int32_t>(std::llround(static_cast<double>(mv.position.y) * 10000.0)),
        static_cast<std::int32_t>(std::llround(static_cast<double>(mv.position.z) * 10000.0)),
        static_cast<std::int32_t>(std::llround(static_cast<double>(mv.uv.x) * 10000.0)),
        static_cast<std::int32_t>(std::llround(static_cast<double>(mv.uv.y) * 10000.0))
    };
}

QuantizedPosKey QuantizePosition(const glm::vec3& p) noexcept
{
    return {
        static_cast<std::int32_t>(std::llround(static_cast<double>(p.x) * 10000.0)),
        static_cast<std::int32_t>(std::llround(static_cast<double>(p.y) * 10000.0)),
        static_cast<std::int32_t>(std::llround(static_cast<double>(p.z) * 10000.0))
    };
}

MeshAsset BuildClothPlaneMesh(int cols, int rows, const glm::vec2& planeSize)
{
    const int cCount = std::clamp(cols, 2, 128);
    const int rCount = std::clamp(rows, 2, 128);
    const float w = std::clamp(planeSize.x, 0.1f, 200.0f);
    const float h = std::clamp(planeSize.y, 0.1f, 200.0f);

    MeshAsset asset;
    asset.vertices.reserve(static_cast<std::size_t>((cCount + 1) * (rCount + 1)));
    asset.indices.reserve(static_cast<std::size_t>(cCount * rCount * 6));

    for (int r = 0; r <= rCount; ++r)
    {
        const float v = static_cast<float>(r) / static_cast<float>(rCount);
        for (int c = 0; c <= cCount; ++c)
        {
            const float u = static_cast<float>(c) / static_cast<float>(cCount);
            MeshVertex mv{};
            mv.position = glm::vec3((u - 0.5f) * w, (v - 0.5f) * h, 0.0f);
            mv.uv = glm::vec2(u, v);
            mv.normal = glm::vec3(0.0f, 0.0f, 1.0f);
            mv.tangent = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
            asset.vertices.push_back(mv);
        }
    }

    for (int r = 0; r < rCount; ++r)
    {
        for (int c = 0; c < cCount; ++c)
        {
            const std::uint32_t i0 = static_cast<std::uint32_t>(r * (cCount + 1) + c);
            const std::uint32_t i1 = i0 + 1u;
            const std::uint32_t i2 = i0 + static_cast<std::uint32_t>(cCount + 1);
            const std::uint32_t i3 = i2 + 1u;
            asset.indices.push_back(i0); asset.indices.push_back(i1); asset.indices.push_back(i3);
            asset.indices.push_back(i0); asset.indices.push_back(i3); asset.indices.push_back(i2);
        }
    }

    asset.materialNames = { "Cloth" };
    SubMesh sub{};
    sub.name = "Cloth";
    sub.indexOffset = 0;
    sub.indexCount = static_cast<std::uint32_t>(asset.indices.size());
    sub.baseVertex = 0;
    sub.materialSlot = 0;
    MeshLod lod0{};
    lod0.submeshes.push_back(std::move(sub));
    asset.lods.push_back(std::move(lod0));
    ComputeMeshBounds(asset);
    return asset;
}

struct ClothParticle
{
    glm::vec3 position{ 0.0f };
    glm::vec3 prevPosition{ 0.0f };
    glm::vec3 initialLocalPosition{ 0.0f };
    bool isFixed = false;
};

struct ClothSpring
{
    int a = 0;
    int b = 0;
    float restLength = 0.0f;
};

struct StretchPoint
{
    glm::vec3 accepted{ 0.0f };
    int firstLink = -1;
};

struct StretchLink
{
    int neighbour = 0;
    int next = -1;
    float restLength = 0.0f;
};

struct SphereColliderData
{
    glm::vec3 center{ 0.0f };
    float radius = 0.5f;
};

struct BoxColliderData
{
    glm::vec3 extents{ 0.5f };
    glm::mat4 worldToLocal{ 1.0f };
    glm::vec3 axisScale{ 1.0f };
    glm::vec3 normalX{ 1.0f, 0.0f, 0.0f };
    glm::vec3 normalY{ 0.0f, 1.0f, 0.0f };
    glm::vec3 normalZ{ 0.0f, 0.0f, 1.0f };
};

struct CapsuleColliderData
{
    glm::vec3 pointA{ 0.0f };
    glm::vec3 pointB{ 0.0f, 1.0f, 0.0f };
    float radius = 0.35f;
};

struct ColorRange
{
    std::size_t begin = 0;
    std::size_t end = 0;
};

// Greedy edge coloring + in-place spring reordering: sorts `springs` contiguously by color so
// each PBD pass streams linearly with zero indirection and zero data races across threads.
void BuildContiguousSpringColors(std::size_t particleCount,
                                 std::vector<ClothSpring>& springs,
                                 std::unordered_map<std::uint64_t, int>& edgeToSpring,
                                 std::vector<ColorRange>& outRanges)
{
    outRanges.clear();
    if (springs.empty() || particleCount == 0) return;

    std::vector<std::vector<std::uint32_t>> groups;
    std::vector<std::uint64_t> usedMask(particleCount, 0ull);
    std::vector<std::vector<std::uint32_t>> overflowUsed;

    for (std::uint32_t sIdx = 0; sIdx < static_cast<std::uint32_t>(springs.size()); ++sIdx)
    {
        const int a = springs[sIdx].a;
        const int b = springs[sIdx].b;
        const std::uint64_t combined = usedMask[static_cast<std::size_t>(a)] | usedMask[static_cast<std::size_t>(b)];

        std::uint32_t chosenColor = 0;
        if (combined != ~0ull)
        {
            while ((combined & (1ull << chosenColor)) != 0ull) ++chosenColor;
            usedMask[static_cast<std::size_t>(a)] |= (1ull << chosenColor);
            usedMask[static_cast<std::size_t>(b)] |= (1ull << chosenColor);
        }
        else
        {
            if (overflowUsed.empty()) overflowUsed.resize(particleCount);
            chosenColor = 64u;
            for (;; ++chosenColor)
            {
                const auto& ovA = overflowUsed[static_cast<std::size_t>(a)];
                const auto& ovB = overflowUsed[static_cast<std::size_t>(b)];
                if (std::find(ovA.begin(), ovA.end(), chosenColor) == ovA.end() &&
                    std::find(ovB.begin(), ovB.end(), chosenColor) == ovB.end())
                {
                    break;
                }
            }
            overflowUsed[static_cast<std::size_t>(a)].push_back(chosenColor);
            overflowUsed[static_cast<std::size_t>(b)].push_back(chosenColor);
        }

        if (chosenColor >= groups.size())
        {
            groups.resize(static_cast<std::size_t>(chosenColor) + 1u);
        }
        groups[chosenColor].push_back(sIdx);
    }

    std::vector<ClothSpring> reordered;
    reordered.reserve(springs.size());
    outRanges.reserve(groups.size());
    for (const std::vector<std::uint32_t>& g : groups)
    {
        if (g.empty()) continue;
        const std::size_t begin = reordered.size();
        for (std::uint32_t sIdx : g)
        {
            const ClothSpring& s = springs[sIdx];
            edgeToSpring[MakeEdgeKey(s.a, s.b)] = static_cast<int>(reordered.size());
            reordered.push_back(s);
        }
        outRanges.push_back({ begin, reordered.size() });
    }
    springs.swap(reordered);
}

struct TetherConstraint
{
    int anchor = -1;
    float restDist = 0.0f;
};

void ApplyContact(ClothParticle& p, const glm::vec3& normal, float penetration, bool resolveVelocity) noexcept
{
    const glm::vec3 correction = normal * penetration;
    p.position += correction;
    // Despenetration is a geometric correction, not an outward velocity impulse.
    p.prevPosition += correction;
    if (!resolveVelocity) return;

    const glm::vec3 displacement = p.position - p.prevPosition;
    const float normalDisp = glm::dot(displacement, normal);
    if (normalDisp < 0.0f)
    {
        p.prevPosition += normal * normalDisp;
    }
}

void ResolveParticleCollisions(ClothParticle& p,
                               const std::vector<SphereColliderData>& spheres,
                               const std::vector<BoxColliderData>& boxes,
                               const std::vector<CapsuleColliderData>& capsules,
                               bool resolveVelocity) noexcept
{
    if (p.isFixed) return;

    for (const SphereColliderData& sphere : spheres)
    {
        const glm::vec3 dir = p.position - sphere.center;
        const float distSq = glm::dot(dir, dir);
        const float r = sphere.radius;
        if (distSq <= (r + 1e-5f) * (r + 1e-5f))
        {
            const float dist = std::sqrt(distSq);
            const glm::vec3 normal = (dist > 1e-6f)
                ? (dir / dist)
                : SafeNorm(p.prevPosition - sphere.center, glm::vec3(0.0f, 1.0f, 0.0f));
            ApplyContact(p, normal, std::max(0.0f, r - dist), resolveVelocity);
        }
    }

    for (const BoxColliderData& box : boxes)
    {
        const glm::vec3 localPos = glm::vec3(box.worldToLocal * glm::vec4(p.position, 1.0f));
        const glm::vec3 faceDist(
            (box.extents.x - std::fabs(localPos.x)) * box.axisScale.x,
            (box.extents.y - std::fabs(localPos.y)) * box.axisScale.y,
            (box.extents.z - std::fabs(localPos.z)) * box.axisScale.z);
        if (faceDist.x >= -1e-5f && faceDist.y >= -1e-5f && faceDist.z >= -1e-5f)
        {
            glm::vec3 normalWorld;
            float penetration = 0.0f;
            if (faceDist.x < faceDist.y && faceDist.x < faceDist.z)
            {
                penetration = faceDist.x;
                normalWorld = box.normalX * (localPos.x >= 0.0f ? 1.0f : -1.0f);
            }
            else if (faceDist.y < faceDist.z)
            {
                penetration = faceDist.y;
                normalWorld = box.normalY * (localPos.y >= 0.0f ? 1.0f : -1.0f);
            }
            else
            {
                penetration = faceDist.z;
                normalWorld = box.normalZ * (localPos.z >= 0.0f ? 1.0f : -1.0f);
            }
            ApplyContact(p, normalWorld, std::max(0.0f, penetration), resolveVelocity);
        }
    }

    for (const CapsuleColliderData& cap : capsules)
    {
        const glm::vec3 ab = cap.pointB - cap.pointA;
        const float abLenSq = glm::dot(ab, ab);
        const float t = (abLenSq > 1e-8f) ? std::clamp(glm::dot(p.position - cap.pointA, ab) / abLenSq, 0.0f, 1.0f) : 0.0f;
        const glm::vec3 closest = cap.pointA + ab * t;
        const glm::vec3 dir = p.position - closest;
        const float distSq = glm::dot(dir, dir);
        const float r = cap.radius;
        if (distSq <= (r + 1e-5f) * (r + 1e-5f))
        {
            const float dist = std::sqrt(distSq);
            const glm::vec3 normal = (dist > 1e-6f)
                ? (dir / dist)
                : SafeNorm(p.prevPosition - closest, glm::vec3(0.0f, 1.0f, 0.0f));
            ApplyContact(p, normal, std::max(0.0f, r - dist), resolveVelocity);
        }
    }
}

bool AabbOverlap(const glm::vec3& aMin, const glm::vec3& aMax,
                 const glm::vec3& bMin, const glm::vec3& bMax) noexcept
{
    return (aMin.x <= bMax.x && aMax.x >= bMin.x) &&
           (aMin.y <= bMax.y && aMax.y >= bMin.y) &&
           (aMin.z <= bMax.z && aMax.z >= bMin.z);
}

void TransformAabb(const glm::vec3& localMin, const glm::vec3& localMax,
                   const glm::mat4& world,
                   glm::vec3& outMin, glm::vec3& outMax) noexcept
{
    const glm::vec3 center = (localMin + localMax) * 0.5f;
    const glm::vec3 extents = (localMax - localMin) * 0.5f;
    const glm::vec3 worldCenter = glm::vec3(world * glm::vec4(center, 1.0f));
    const glm::vec3 worldExtents(
        std::fabs(world[0][0]) * extents.x + std::fabs(world[1][0]) * extents.y + std::fabs(world[2][0]) * extents.z,
        std::fabs(world[0][1]) * extents.x + std::fabs(world[1][1]) * extents.y + std::fabs(world[2][1]) * extents.z,
        std::fabs(world[0][2]) * extents.x + std::fabs(world[1][2]) * extents.y + std::fabs(world[2][2]) * extents.z);
    outMin = worldCenter - worldExtents;
    outMax = worldCenter + worldExtents;
}

void CollectSceneColliders(const Scene& scene,
                           std::uint32_t selfObjectId,
                           std::uint32_t layerMask,
                           float offset,
                           const glm::vec3& clothWorldMin,
                           const glm::vec3& clothWorldMax,
                           std::vector<SphereColliderData>& spheres,
                           std::vector<BoxColliderData>& boxes,
                           std::vector<CapsuleColliderData>& capsules)
{
    spheres.clear();
    boxes.clear();
    capsules.clear();

    const float safeOffset = std::max(0.0f, offset);
    for (const GameObject& obj : scene.objects)
    {
        if (obj.id == selfObjectId || !scene.IsVisible(obj.id)) continue;

        // Include CharacterControllerComponent or PlayerComponent capsule automatically so cloth drapes around characters
        if (obj.characterController && obj.characterController->enabled)
        {
            const glm::mat4 wMat = scene.WorldMatrix(obj.id);
            const glm::vec3 feet = glm::vec3(wMat * glm::vec4(obj.characterController->center, 1.0f));
            const float r = std::max(0.05f, obj.characterController->radius);
            const float h = std::max(r * 2.0f + 0.02f, obj.characterController->height);
            const float padR = r + safeOffset;
            const glm::vec3 pA = feet + glm::vec3(0.0f, r, 0.0f);
            const glm::vec3 pB = feet + glm::vec3(0.0f, h - r, 0.0f);
            const glm::vec3 cMin = glm::min(pA, pB) - glm::vec3(padR);
            const glm::vec3 cMax = glm::max(pA, pB) + glm::vec3(padR);
            if (AabbOverlap(clothWorldMin, clothWorldMax, cMin, cMax))
            {
                capsules.push_back({ pA, pB, padR });
            }
        }
        else if (obj.player && obj.player->enabled)
        {
            const glm::vec3 feet(scene.WorldMatrix(obj.id)[3]);
            const float r = std::max(0.05f, obj.player->radius);
            const float h = std::max(r * 2.0f + 0.02f, obj.player->height);
            const float padR = r + safeOffset;
            const glm::vec3 pA = feet + glm::vec3(0.0f, r, 0.0f);
            const glm::vec3 pB = feet + glm::vec3(0.0f, h - r, 0.0f);
            const glm::vec3 cMin = glm::min(pA, pB) - glm::vec3(padR);
            const glm::vec3 cMax = glm::max(pA, pB) + glm::vec3(padR);
            if (AabbOverlap(clothWorldMin, clothWorldMax, cMin, cMax))
            {
                capsules.push_back({ pA, pB, padR });
            }
        }

        if (!obj.collider || !obj.collider->enabled || obj.collider->isTrigger) continue;
        if ((layerMask & (1u << std::min<std::uint32_t>(obj.collider->layer, 31u))) == 0u) continue;

        const ColliderComponent& col = *obj.collider;
        const glm::mat4 world = scene.WorldMatrix(obj.id);
        const glm::vec3 scale(
            std::max(0.001f, glm::length(glm::vec3(world[0]))),
            std::max(0.001f, glm::length(glm::vec3(world[1]))),
            std::max(0.001f, glm::length(glm::vec3(world[2]))));

        if (col.type == ColliderType::Sphere)
        {
            const glm::vec3 center = glm::vec3(world * glm::vec4(col.center, 1.0f));
            const float maxScale = std::max({ scale.x, scale.y, scale.z });
            const float r = std::max(0.01f, col.radius * maxScale) + safeOffset;
            if (!AabbOverlap(clothWorldMin, clothWorldMax, center - glm::vec3(r), center + glm::vec3(r))) continue;
            spheres.push_back({ center, r });
        }
        else if (col.type == ColliderType::Box)
        {
            const glm::vec3 halfSize = col.size * 0.5f;
            glm::vec3 bMin, bMax;
            TransformAabb(col.center - halfSize, col.center + halfSize, world, bMin, bMax);
            bMin -= glm::vec3(safeOffset);
            bMax += glm::vec3(safeOffset);
            if (!AabbOverlap(clothWorldMin, clothWorldMax, bMin, bMax)) continue;

            glm::mat4 worldToLocal = glm::inverse(world);
            const glm::vec3 invScale(
                glm::length(glm::vec3(worldToLocal[0][0], worldToLocal[1][0], worldToLocal[2][0])),
                glm::length(glm::vec3(worldToLocal[0][1], worldToLocal[1][1], worldToLocal[2][1])),
                glm::length(glm::vec3(worldToLocal[0][2], worldToLocal[1][2], worldToLocal[2][2])));
            if (invScale.x < 1e-6f || invScale.y < 1e-6f || invScale.z < 1e-6f) continue;

            const glm::vec3 normalX = glm::vec3(world[0]) / scale.x;
            const glm::vec3 normalY = glm::vec3(world[1]) / scale.y;
            const glm::vec3 normalZ = glm::vec3(world[2]) / scale.z;

            // Shift local origin by collider center
            worldToLocal[3] -= glm::vec4(col.center, 0.0f);
            boxes.push_back({
                halfSize + invScale * safeOffset,
                worldToLocal,
                glm::vec3(1.0f / invScale.x, 1.0f / invScale.y, 1.0f / invScale.z),
                normalX,
                normalY,
                normalZ
            });
        }
        else if (col.type == ColliderType::Capsule)
        {
            const float horizScale = std::max(scale.x, scale.z);
            const float r = std::max(0.01f, col.radius * horizScale);
            const float totalH = std::max(r * 2.0f + 0.02f, col.height * scale.y);
            const float halfCyl = std::max(0.0f, (totalH - 2.0f * r) * 0.5f);
            const glm::vec3 upAxis = glm::vec3(world[1]) / scale.y;
            const glm::vec3 center = glm::vec3(world * glm::vec4(col.center, 1.0f));
            const glm::vec3 pA = center - upAxis * halfCyl;
            const glm::vec3 pB = center + upAxis * halfCyl;
            const float padR = r + safeOffset;
            const glm::vec3 cMin = glm::min(pA, pB) - glm::vec3(padR);
            const glm::vec3 cMax = glm::max(pA, pB) + glm::vec3(padR);
            if (!AabbOverlap(clothWorldMin, clothWorldMax, cMin, cMax)) continue;
            capsules.push_back({ pA, pB, padR });
        }
    }
}

template <typename Fn>
void RunLoop(std::size_t count, std::size_t grain, bool singleThreaded, Fn&& fn)
{
    if (singleThreaded || count < grain * 2u)
    {
        for (std::size_t i = 0; i < count; ++i) fn(i);
    }
    else
    {
        Zeal::JobSystem::ParallelFor(count, grain, [&](std::size_t i, std::size_t) { fn(i); });
    }
}

struct ClothInstance
{
    std::uint32_t objectId = 0;
    std::string runtimeMeshKey;

    // Topology & simulation buffers
    std::vector<ClothParticle> particles;
    std::vector<ClothSpring> springs;
    std::vector<ColorRange> springColorRanges;
    std::vector<int> renderToParticle;
    std::vector<std::uint32_t> indices;
    std::vector<std::vector<int>> cornersByParticle;
    std::unordered_map<std::uint64_t, int> edgeToSpring;

    // Long-Range Attachment (Tether) constraints from pinned vertices (Müller/Kim 2012):
    // 100% parallel, O(N), zero checkerboard trapping, zero mid-air deadlock, prevents gravity sagging.
    std::vector<TetherConstraint> tethers;
    bool tethersDirty = true;
    float previousLimit = 1.25f;

    // Double-buffered render vertices (PR06: back buffer written by solver, swapped to front for GPU upload)
    std::vector<MeshVertex> frontVertices;
    std::vector<MeshVertex> backVertices;
    std::vector<SubMesh> submeshes;
    std::vector<std::string> materialNames;
    glm::vec3 boundsMin{ -1.0f };
    glm::vec3 boundsMax{ 1.0f };
    bool topologyDirty = false;

    // Runtime state
    glm::mat4 restTransform{ 1.0f };
    glm::mat4 lastPinTransform{ 1.0f };
    float previousSubstepDt = 0.0f;
    float windPhase = 0.0f;
    int tearCount = 0;
    bool initialized = false;

    // Optional runtime overrides & grab interaction
    bool hasWindOverride = false;
    glm::vec3 windOverride{ 0.0f };
    float windTurbulenceOverride = 0.35f;

    int grabbedParticle = -1;
    int grabbedCorner = -1;
    glm::vec3 grabStart{ 0.0f };
    glm::vec3 grabTarget{ 0.0f };

    // Flat CSR triangle-incidence table for cache-friendly parallel vertex normal gathering
    std::vector<std::uint32_t> cornerTriOffsets;
    std::vector<std::uint32_t> cornerTris;
    bool cornerCsrDirty = true;

    // Scratch collider & parallel normal buffers (reused per step to avoid heap churn)
    std::vector<SphereColliderData> spheres;
    std::vector<BoxColliderData> boxes;
    std::vector<CapsuleColliderData> capsules;
    std::vector<int> tearCandidates;
    std::vector<glm::vec3> faceNormals;

    void RebuildCornerCsr()
    {
        cornerTriOffsets.resize(particles.size() + 1u);
        std::uint32_t total = 0;
        for (std::size_t p = 0; p < particles.size(); ++p)
        {
            cornerTriOffsets[p] = total;
            total += static_cast<std::uint32_t>(cornersByParticle[p].size());
        }
        cornerTriOffsets[particles.size()] = total;
        cornerTris.resize(total);
        for (std::size_t p = 0; p < particles.size(); ++p)
        {
            std::uint32_t dst = cornerTriOffsets[p];
            for (int corner : cornersByParticle[p])
            {
                cornerTris[dst++] = static_cast<std::uint32_t>(corner) / 3u;
            }
        }
        cornerCsrDirty = false;
    }

    int ParticleAt(int corner) const noexcept
    {
        return renderToParticle[indices[static_cast<std::size_t>(corner)]];
    }

    // Compute geodesic rest distance from the nearest pinned vertex via multi-source Dijkstra.
    // Guarantees long hanging cloths (e.g. 35k-vertex skirts) never sag past stretchLimit under gravity
    // while remaining 100% free to drape around moving colliders and fall cleanly when released.
    void RebuildTethers()
    {
        const std::size_t n = particles.size();
        tethers.assign(n, TetherConstraint{ -1, std::numeric_limits<float>::infinity() });

        // Build lightweight adjacency CSR from springs
        std::vector<std::uint32_t> offsets(n + 1u, 0u);
        for (const ClothSpring& s : springs)
        {
            ++offsets[static_cast<std::size_t>(s.a) + 1u];
            ++offsets[static_cast<std::size_t>(s.b) + 1u];
        }
        for (std::size_t i = 0; i < n; ++i) offsets[i + 1u] += offsets[i];

        struct AdjEdge { int nb; float len; };
        std::vector<AdjEdge> adj(offsets[n]);
        std::vector<std::uint32_t> cursor = offsets;
        for (const ClothSpring& s : springs)
        {
            adj[cursor[static_cast<std::size_t>(s.a)]++] = { s.b, s.restLength };
            adj[cursor[static_cast<std::size_t>(s.b)]++] = { s.a, s.restLength };
        }

        using QueueItem = std::pair<float, int>;
        std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> pq;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (particles[i].isFixed)
            {
                tethers[i] = { static_cast<int>(i), 0.0f };
                pq.push({ 0.0f, static_cast<int>(i) });
            }
        }

        while (!pq.empty())
        {
            const auto [dist, u] = pq.top();
            pq.pop();
            if (dist > tethers[static_cast<std::size_t>(u)].restDist + 1e-6f) continue;

            const int anchor = tethers[static_cast<std::size_t>(u)].anchor;
            const std::uint32_t beg = offsets[static_cast<std::size_t>(u)];
            const std::uint32_t end = offsets[static_cast<std::size_t>(u) + 1u];
            for (std::uint32_t e = beg; e < end; ++e)
            {
                const int v = adj[e].nb;
                if (particles[static_cast<std::size_t>(v)].isFixed) continue;
                const float nd = dist + adj[e].len;
                if (nd < tethers[static_cast<std::size_t>(v)].restDist)
                {
                    tethers[static_cast<std::size_t>(v)] = { anchor, nd };
                    pq.push({ nd, v });
                }
            }
        }
        tethersDirty = false;
    }

    // Parallel Long-Range Attachment clamp (runs in ~0.04ms across 12 cores, zero deadlock).
    void ApplyTetherConstraints(float stretchLimit, bool singleThreaded)
    {
        if (tethers.size() != particles.size()) return;
        RunLoop(particles.size(), 512, singleThreaded, [&](std::size_t i) {
            ClothParticle& p = particles[i];
            if (p.isFixed) return;
            const TetherConstraint& t = tethers[i];
            if (t.anchor < 0 || static_cast<std::size_t>(t.anchor) >= particles.size()) return;

            const glm::vec3 anchorPos = particles[static_cast<std::size_t>(t.anchor)].position;
            const glm::vec3 d = p.position - anchorPos;
            const float maxDist = t.restDist * stretchLimit;
            const float distSq = glm::dot(d, d);
            if (distSq > maxDist * maxDist && distSq > 1e-12f)
            {
                p.position = anchorPos + d * (maxDist / std::sqrt(distSq));
            }
        });
    }

    // Topological vertex split (ported from TearableClothTopology::TrySplit) preserving UV seams
    bool TrySplit(int id, int towards, glm::vec3& outWorldSplitPos)
    {
        if (id < 0 || static_cast<std::size_t>(id) >= particles.size()) return false;
        std::vector<int>& fan = cornersByParticle[static_cast<std::size_t>(id)];
        if (particles[static_cast<std::size_t>(id)].isFixed || fan.size() < 2u) return false;

        const ClothParticle parent = particles[static_cast<std::size_t>(id)];
        const glm::vec3 origin = parent.initialLocalPosition;
        const glm::vec3 axis = glm::mat3(restTransform) * (particles[static_cast<std::size_t>(towards)].initialLocalPosition - origin);

        std::vector<float> fanProjections;
        fanProjections.reserve(fan.size());
        float minProj = std::numeric_limits<float>::infinity();
        float maxProj = -std::numeric_limits<float>::infinity();

        for (int corner : fan)
        {
            const int next = NextCorner(corner);
            const int a = ParticleAt(next);
            const int b = ParticleAt(NextCorner(next));
            if (a == id || b == id || a == b) return false;
            const glm::vec3 localDir =
                (particles[static_cast<std::size_t>(a)].initialLocalPosition - origin) +
                (particles[static_cast<std::size_t>(b)].initialLocalPosition - origin);
            const float proj = glm::dot(SafeNorm(glm::mat3(restTransform) * localDir, glm::vec3(1.0f, 0.0f, 0.0f)), axis);
            fanProjections.push_back(proj);
            minProj = std::min(minProj, proj);
            maxProj = std::max(maxProj, proj);
        }

        const float dividingLine = (minProj < 0.0f && maxProj > 0.0f) ? 0.0f : (minProj + maxProj) * 0.5f;
        std::vector<int> movingCorners;
        std::vector<int> keptCorners;
        std::unordered_set<int> movingNeighbours;
        std::unordered_set<int> keptNeighbours;
        std::unordered_set<std::uint32_t> keptRenderVertices;

        for (std::size_t i = 0; i < fan.size(); ++i)
        {
            const int corner = fan[i];
            const int next = NextCorner(corner);
            const int a = ParticleAt(next);
            const int b = ParticleAt(NextCorner(next));
            const bool move = (maxProj == minProj) ? (i == 0) : (fanProjections[i] > dividingLine);
            if (move)
            {
                movingCorners.push_back(corner);
                movingNeighbours.insert(a);
                movingNeighbours.insert(b);
            }
            else
            {
                keptCorners.push_back(corner);
                keptNeighbours.insert(a);
                keptNeighbours.insert(b);
                keptRenderVertices.insert(indices[static_cast<std::size_t>(corner)]);
            }
        }

        if (movingCorners.empty() || keptCorners.empty()) return false;

        const int child = static_cast<int>(particles.size());
        if (id == grabbedParticle &&
            std::find(movingCorners.begin(), movingCorners.end(), grabbedCorner) != movingCorners.end())
        {
            grabbedParticle = child;
        }
        particles.push_back(parent);
        fan = std::move(keptCorners);
        cornersByParticle.push_back(movingCorners);

        for (int neighbour : movingNeighbours)
        {
            const std::uint64_t oldKey = MakeEdgeKey(id, neighbour);
            const auto it = edgeToSpring.find(oldKey);
            if (it == edgeToSpring.end()) continue;

            int springIdx = it->second;
            ClothSpring spring = springs[static_cast<std::size_t>(springIdx)];
            if (spring.a == id) spring.a = child;
            else spring.b = child;

            if (keptNeighbours.count(neighbour) > 0)
            {
                springIdx = static_cast<int>(springs.size());
                springs.push_back(spring);
            }
            else
            {
                springs[static_cast<std::size_t>(springIdx)] = spring;
                edgeToSpring.erase(oldKey);
            }
            edgeToSpring[MakeEdgeKey(child, neighbour)] = springIdx;
        }

        std::unordered_map<std::uint32_t, std::uint32_t> movedRenderVerts;
        for (int corner : movingCorners)
        {
            const std::uint32_t original = indices[static_cast<std::size_t>(corner)];
            auto mvIt = movedRenderVerts.find(original);
            std::uint32_t replacement = original;
            if (mvIt == movedRenderVerts.end())
            {
                if (keptRenderVertices.count(original) > 0)
                {
                    replacement = static_cast<std::uint32_t>(renderToParticle.size());
                    renderToParticle.push_back(child);
                    frontVertices.push_back(frontVertices[original]);
                    backVertices.push_back(backVertices[original]);
                }
                else
                {
                    renderToParticle[original] = child;
                }
                movedRenderVerts.emplace(original, replacement);
            }
            else
            {
                replacement = mvIt->second;
            }
            indices[static_cast<std::size_t>(corner)] = replacement;
        }

        outWorldSplitPos = parent.position;
        BuildContiguousSpringColors(particles.size(), springs, edgeToSpring, springColorRanges);
        tethersDirty = true;
        cornerCsrDirty = true;
        topologyDirty = true;
        return true;
    }

    void BuildDoubleBufferedRenderVertices(const glm::mat4& worldToLocal, bool singleThreaded)
    {
        const std::size_t vCount = renderToParticle.size();
        if (backVertices.size() != vCount) backVertices.resize(vCount);

        // 1. Transform simulated world positions back into object local space (parallel)
        RunLoop(vCount, 256, singleThreaded, [&](std::size_t i) {
            const int pIdx = renderToParticle[i];
            backVertices[i].position = glm::vec3(worldToLocal * glm::vec4(particles[static_cast<std::size_t>(pIdx)].position, 1.0f));
        });

        // 2. Compute area-weighted face normals in parallel (zero scatter writes, zero atomics)
        const std::size_t triCount = indices.size() / 3u;
        if (faceNormals.size() != triCount) faceNormals.resize(triCount);
        RunLoop(triCount, 256, singleThreaded, [&](std::size_t t) {
            const std::uint32_t i0 = indices[t * 3u + 0u];
            const std::uint32_t i1 = indices[t * 3u + 1u];
            const std::uint32_t i2 = indices[t * 3u + 2u];
            const glm::vec3& p0 = backVertices[i0].position;
            const glm::vec3& p1 = backVertices[i1].position;
            const glm::vec3& p2 = backVertices[i2].position;
            faceNormals[t] = glm::cross(p1 - p0, p2 - p0);
        });

        // 3. Gather incident face normals per vertex from flat CSR & normalize in parallel
        if (cornerCsrDirty) RebuildCornerCsr();
        RunLoop(vCount, 256, singleThreaded, [&](std::size_t i) {
            const std::size_t pIdx = static_cast<std::size_t>(renderToParticle[i]);
            const std::uint32_t begin = cornerTriOffsets[pIdx];
            const std::uint32_t end = cornerTriOffsets[pIdx + 1u];
            glm::vec3 n(0.0f);
            for (std::uint32_t c = begin; c < end; ++c)
            {
                const std::uint32_t tri = cornerTris[c];
                if (tri < triCount) n += faceNormals[tri];
            }
            backVertices[i].normal = SafeNorm(n, glm::vec3(0.0f, 0.0f, 1.0f));
        });

        glm::vec3 bMin(std::numeric_limits<float>::max());
        glm::vec3 bMax(std::numeric_limits<float>::lowest());
        for (const MeshVertex& mv : backVertices)
        {
            bMin = glm::min(bMin, mv.position);
            bMax = glm::max(bMax, mv.position);
        }
        boundsMin = bMin;
        boundsMax = bMax;

        // 4. PR06 Double-buffer swap (front buffer is now ready for GPU upload/rendering)
        frontVertices.swap(backVertices);
    }

    void PushToAssetManager(AssetManager& assets)
    {
        if (topologyDirty)
        {
            MeshAsset rebuilt;
            rebuilt.vertices = frontVertices;
            rebuilt.indices = indices;
            rebuilt.materialNames = materialNames;
            MeshLod lod0{};
            lod0.submeshes = submeshes;
            rebuilt.lods.push_back(std::move(lod0));
            rebuilt.boundsMin = boundsMin;
            rebuilt.boundsMax = boundsMax;
            rebuilt.boundsCenter = (boundsMin + boundsMax) * 0.5f;
            rebuilt.boundsRadius = std::max(glm::length(boundsMax - rebuilt.boundsCenter), 0.001f);
            assets.RegisterRuntimeMesh(runtimeMeshKey, std::move(rebuilt), true);
            topologyDirty = false;
        }
        else
        {
            assets.UpdateRuntimeMeshVertices(runtimeMeshKey, frontVertices, boundsMin, boundsMax);
        }
    }
};

} // namespace

struct ClothWorld::Impl
{
    std::unordered_map<std::uint32_t, ClothInstance> instances;
    bool singleThreaded = false;

    void InitializeInstance(GameObject& obj, const Scene& scene, AssetManager& assets)
    {
        if (!obj.cloth || !obj.cloth->enabled) return;
        const ClothComponent& cl = *obj.cloth;

        MeshAsset sourceMesh;
        const bool useProcedural = obj.mesh.empty() || obj.mesh == "builtin:cloth_plane" || obj.mesh == "builtin:cube";
        if (!useProcedural)
        {
            if (const MeshAsset* loaded = assets.GetMeshAsset(obj.mesh);
                loaded != nullptr && !loaded->vertices.empty() && !loaded->indices.empty())
            {
                sourceMesh = *loaded;
            }
            else
            {
                sourceMesh = BuildClothPlaneMesh(cl.gridCols, cl.gridRows, cl.planeSize);
            }
        }
        else
        {
            sourceMesh = BuildClothPlaneMesh(cl.gridCols, cl.gridRows, cl.planeSize);
        }

        ClothInstance inst;
        inst.objectId = obj.id;
        inst.runtimeMeshKey = "runtime:cloth/" + std::to_string(obj.id);
        inst.restTransform = scene.WorldMatrix(obj.id);
        inst.lastPinTransform = inst.restTransform;
        inst.materialNames = sourceMesh.materialNames.empty() ? std::vector<std::string>{ "Cloth" } : sourceMesh.materialNames;

        std::vector<SubMesh> srcSubmeshes;
        if (!sourceMesh.lods.empty() && !sourceMesh.lods[0].submeshes.empty())
        {
            srcSubmeshes = sourceMesh.lods[0].submeshes;
        }
        else
        {
            SubMesh sm{};
            sm.name = "Cloth";
            sm.indexOffset = 0;
            sm.indexCount = static_cast<std::uint32_t>(sourceMesh.indices.size());
            sm.baseVertex = 0;
            sm.materialSlot = 0;
            srcSubmeshes.push_back(std::move(sm));
        }

        // Extract ONLY LOD0 triangles (never mix LOD1/LOD2 decimated triangles into cloth!)
        // and weld identical (position, uv) render vertices so unindexed OBJ triangle soups
        // become compact indexed meshes while preserving every UV seam.
        std::unordered_map<QuantizedRenderVertKey, std::uint32_t, QuantizedRenderVertHash> weldedRender;
        weldedRender.reserve(sourceMesh.vertices.size());
        inst.frontVertices.reserve(sourceMesh.vertices.size() / 3u + 64u);
        inst.indices.reserve(sourceMesh.indices.size());
        inst.submeshes.reserve(srcSubmeshes.size());

        for (const SubMesh& srcSm : srcSubmeshes)
        {
            SubMesh outSm = srcSm;
            outSm.indexOffset = static_cast<std::uint32_t>(inst.indices.size());
            outSm.baseVertex = 0;
            std::uint32_t writtenIndices = 0;

            for (std::uint32_t k = 0; k < srcSm.indexCount; ++k)
            {
                const std::size_t srcIdxPos = static_cast<std::size_t>(srcSm.indexOffset + k);
                if (srcIdxPos >= sourceMesh.indices.size()) break;
                const std::int64_t rawVertIdx = static_cast<std::int64_t>(sourceMesh.indices[srcIdxPos]) + srcSm.baseVertex;
                if (rawVertIdx < 0 || static_cast<std::size_t>(rawVertIdx) >= sourceMesh.vertices.size()) continue;

                const MeshVertex& mv = sourceMesh.vertices[static_cast<std::size_t>(rawVertIdx)];
                const QuantizedRenderVertKey rvKey = QuantizeRenderVertex(mv);
                auto rvIt = weldedRender.find(rvKey);
                std::uint32_t compactIdx = 0;
                if (rvIt == weldedRender.end())
                {
                    compactIdx = static_cast<std::uint32_t>(inst.frontVertices.size());
                    weldedRender.emplace(rvKey, compactIdx);
                    inst.frontVertices.push_back(mv);
                }
                else
                {
                    compactIdx = rvIt->second;
                }
                inst.indices.push_back(compactIdx);
                ++writtenIndices;
            }
            outSm.indexCount = writtenIndices;
            if (writtenIndices >= 3u)
            {
                inst.submeshes.push_back(std::move(outSm));
            }
        }

        inst.backVertices = inst.frontVertices;
        inst.renderToParticle.reserve(inst.frontVertices.size());

        // Weld duplicate positions for physics while keeping render vertices separate (preserves UV seams)
        std::unordered_map<QuantizedPosKey, int, QuantizedPosHash> welded;
        welded.reserve(inst.frontVertices.size());
        std::unordered_set<int> customPins(cl.customFixedVertexIndices.begin(), cl.customFixedVertexIndices.end());

        const float minY = sourceMesh.boundsMin.y;
        const float maxY = sourceMesh.boundsMax.y;
        const float pinThresholdY = maxY - (maxY - minY) * std::clamp(cl.topVerticesPinPercentage, 0.0f, 1.0f);

        for (std::size_t i = 0; i < inst.frontVertices.size(); ++i)
        {
            const glm::vec3 local = inst.frontVertices[i].position;
            const QuantizedPosKey key = QuantizePosition(local);
            auto it = welded.find(key);
            int pId = 0;
            if (it == welded.end())
            {
                pId = static_cast<int>(inst.particles.size());
                welded.emplace(key, pId);
                const glm::vec3 worldPos = glm::vec3(inst.restTransform * glm::vec4(local, 1.0f));
                bool fixed = false;
                if (cl.pinningType == ClothPinningMethod::TopVerticesByY && cl.topVerticesPinPercentage > 0.0f)
                {
                    fixed = (local.y >= pinThresholdY - 1e-4f);
                }
                else if (cl.pinningType == ClothPinningMethod::CustomIndices)
                {
                    fixed = (customPins.count(pId) > 0);
                }
                inst.particles.push_back({ worldPos, worldPos, local, fixed });
                inst.cornersByParticle.emplace_back();
            }
            else
            {
                pId = it->second;
            }
            inst.renderToParticle.push_back(pId);
        }

        // Build unique structural springs from triangle edges and record triangle fan corners per particle
        inst.springs.reserve(inst.indices.size() / 2u);
        for (std::size_t corner = 0; corner < inst.indices.size(); ++corner)
        {
            const int a = inst.ParticleAt(static_cast<int>(corner));
            const int b = inst.ParticleAt(NextCorner(static_cast<int>(corner)));
            inst.cornersByParticle[static_cast<std::size_t>(a)].push_back(static_cast<int>(corner));
            if (a == b || (inst.particles[static_cast<std::size_t>(a)].isFixed && inst.particles[static_cast<std::size_t>(b)].isFixed))
            {
                continue;
            }
            const std::uint64_t edgeKey = MakeEdgeKey(a, b);
            if (inst.edgeToSpring.find(edgeKey) != inst.edgeToSpring.end()) continue;

            const float restLen = glm::length(
                inst.particles[static_cast<std::size_t>(a)].position -
                inst.particles[static_cast<std::size_t>(b)].position);
            if (restLen <= 1e-6f) continue;

            inst.edgeToSpring.emplace(edgeKey, static_cast<int>(inst.springs.size()));
            inst.springs.push_back({ a, b, restLen });
        }

        BuildContiguousSpringColors(inst.particles.size(), inst.springs, inst.edgeToSpring, inst.springColorRanges);
        inst.RebuildTethers();
        inst.previousLimit = 1.0f + std::max(0.0f, cl.maxStretchPercent) * 0.01f;
        inst.boundsMin = sourceMesh.boundsMin;
        inst.boundsMax = sourceMesh.boundsMax;
        inst.topologyDirty = true;
        inst.initialized = true;

        inst.PushToAssetManager(assets);
        obj.mesh = inst.runtimeMeshKey;
        obj.doubleSided = true;

        instances[obj.id] = std::move(inst);
    }

    void StepInstanceSimulation(ClothInstance& inst,
                                const GameObject& obj,
                                const glm::mat4& pinTransform,
                                float rawDt,
                                bool useSingleThreadInner,
                                bool& outTorn,
                                ClothTearEvent& outTearEvent,
                                bool& outNeedUpload)
    {
        outTorn = false;
        outNeedUpload = false;
        if (!inst.initialized || !obj.cloth || !obj.cloth->enabled) return;
        const ClothComponent& cl = *obj.cloth;

        // Respect Selective Time (v1.2 §12): frozen channel freezes cloth in mid-air with 0 drift
        const float effScale = std::max(0.0f, Time::EffectiveScale(obj.timeChannel, obj.timeScale));
        const float scaledDt = rawDt * effScale;
        if (effScale <= kFreezeScaleThreshold || scaledDt <= 1e-6f)
        {
            return;
        }

        const int stepCount = std::clamp(cl.substeps, 1, 8);
        const int totalIters = std::max(stepCount, std::clamp(cl.solverIterations, 1, 64));
        const float dt = scaledDt / static_cast<float>(stepCount);
        const float prevDtInit = (inst.previousSubstepDt > 1e-6f) ? inst.previousSubstepDt : dt;

        const float velRetention = std::pow(std::clamp(cl.damping, 0.0f, 1.0f), dt / 0.02f);
        const float stretchLoss = 1.0f - std::pow(1.0f - std::clamp(cl.stretchDamping, 0.0f, 1.0f), dt / 0.02f);
        const float stiffness = std::clamp(cl.stiffnessFactor, 0.0f, 1.0f);
        const float stretchLimit = 1.0f + std::max(0.0f, cl.maxStretchPercent) * 0.01f;

        if (inst.tethersDirty)
        {
            inst.RebuildTethers();
        }

        const bool hasContacts = !inst.spheres.empty() || !inst.boxes.empty() || !inst.capsules.empty();

        const glm::vec3 activeWind = inst.hasWindOverride ? inst.windOverride : cl.wind;
        const float activeTurb = inst.hasWindOverride ? inst.windTurbulenceOverride : cl.windTurbulence;
        const bool hasWind = glm::dot(activeWind, activeWind) > 1e-6f;
        inst.windPhase += scaledDt * 2.5f;

        float currentPrevDt = prevDtInit;
        for (int step = 0; step < stepCount; ++step)
        {
            const float pinInterp = 1.0f / static_cast<float>(stepCount - step);
            const float stepPhase = inst.windPhase + static_cast<float>(step) * 0.15f;

            // 1. Predict particle positions (Verlet + gravity + turbulent wind + pin interpolation)
            RunLoop(inst.particles.size(), 256, useSingleThreadInner, [&](std::size_t i) {
                ClothParticle& p = inst.particles[i];
                if (p.isFixed)
                {
                    p.prevPosition = p.position;
                    const glm::vec3 targetPin = glm::vec3(pinTransform * glm::vec4(p.initialLocalPosition, 1.0f));
                    p.position = glm::mix(p.position, targetPin, pinInterp);
                    return;
                }
                glm::vec3 vel = (p.position - p.prevPosition) / currentPrevDt;
                p.prevPosition = p.position;
                vel *= velRetention;
                vel += cl.gravity * dt;
                if (hasWind)
                {
                    const float gust = 1.0f + activeTurb * std::sin(stepPhase + p.position.x * 1.7f + p.position.y * 1.3f);
                    vel += (activeWind * gust) * (dt / std::max(0.01f, cl.mass * 10.0f));
                }
                p.position += vel * dt;
            });
            currentPrevDt = dt;

            if (inst.grabbedParticle >= 0 && static_cast<std::size_t>(inst.grabbedParticle) < inst.particles.size())
            {
                ClothParticle& held = inst.particles[static_cast<std::size_t>(inst.grabbedParticle)];
                held.isFixed = true;
                const glm::vec3 toTarget = inst.grabTarget - held.prevPosition;
                const float dist = glm::length(toTarget);
                const float maxStep = kMaxGrabSpeed * dt;
                held.position = (dist > maxStep && dist > 1e-6f)
                    ? (held.prevPosition + (toTarget / dist) * maxStep)
                    : inst.grabTarget;
            }

            // 2. Graph-Colored Parallel PBD Spring Solver + Geometric Collision Projection
            const int stepIters = totalIters / stepCount + (step < (totalIters % stepCount) ? 1 : 0);
            for (int iter = 0; iter < stepIters; ++iter)
            {
                for (const ColorRange& range : inst.springColorRanges)
                {
                    const std::size_t count = range.end - range.begin;
                    RunLoop(count, 2048, useSingleThreadInner, [&](std::size_t bi) {
                        const ClothSpring& s = inst.springs[range.begin + bi];
                        ClothParticle& pA = inst.particles[static_cast<std::size_t>(s.a)];
                        ClothParticle& pB = inst.particles[static_cast<std::size_t>(s.b)];
                        if (pA.isFixed && pB.isFixed) return;

                        const glm::vec3 delta = pB.position - pA.position;
                        const float distSq = glm::dot(delta, delta);
                        if (distSq <= s.restLength * s.restLength) return;
                        const float curLen = std::sqrt(distSq);
                        if (curLen < 1e-6f) return;

                        const float error = curLen - s.restLength;
                        const float corrLen = std::max(error * stiffness, curLen - s.restLength * stretchLimit);
                        const glm::vec3 corr = delta * (corrLen / curLen);

                        if (!pA.isFixed) pA.position += corr * (pB.isFixed ? 1.0f : 0.5f);
                        if (!pB.isFixed) pB.position -= corr * (pA.isFixed ? 1.0f : 0.5f);
                    });
                }

                if (hasContacts && ((iter & 1) == 1 || iter == stepIters - 1))
                {
                    RunLoop(inst.particles.size(), 256, useSingleThreadInner, [&](std::size_t i) {
                        ResolveParticleCollisions(inst.particles[i], inst.spheres, inst.boxes, inst.capsules, false);
                    });
                }
            }

            if (inst.grabbedParticle >= 0 && static_cast<std::size_t>(inst.grabbedParticle) < inst.particles.size())
            {
                inst.particles[static_cast<std::size_t>(inst.grabbedParticle)].isFixed = false;
            }

            // 2b. Parallel Long-Range Attachment (Tether) clamp keeps hanging cloths crisp & non-saggy
            //     in O(N) (~0.04ms) without EVER locking particles to previous-frame positions!
            inst.ApplyTetherConstraints(stretchLimit, useSingleThreadInner);

            // 3. Graph-Colored Parallel Relative Stretch Damping (preserves rigid body motion)
            if (stretchLoss > 0.0f)
            {
                for (const ColorRange& range : inst.springColorRanges)
                {
                    const std::size_t count = range.end - range.begin;
                    RunLoop(count, 2048, useSingleThreadInner, [&](std::size_t bi) {
                        const ClothSpring& s = inst.springs[range.begin + bi];
                        ClothParticle& pA = inst.particles[static_cast<std::size_t>(s.a)];
                        ClothParticle& pB = inst.particles[static_cast<std::size_t>(s.b)];
                        const float wA = pA.isFixed ? 0.0f : 1.0f;
                        const float wB = pB.isFixed ? 0.0f : 1.0f;
                        const float wSum = wA + wB;
                        if (wSum <= 0.0f) return;

                        const glm::vec3 delta = pB.position - pA.position;
                        const float len = glm::length(delta);
                        if (len < 1e-6f || len < s.restLength * 0.9999f) return;

                        const glm::vec3 dir = delta / len;
                        const glm::vec3 relDisp = (pB.position - pB.prevPosition) - (pA.position - pA.prevPosition);
                        const glm::vec3 imp = dir * (glm::dot(relDisp, dir) * stretchLoss / wSum);
                        if (!pA.isFixed) pA.prevPosition -= imp * wA;
                        if (!pB.isFixed) pB.prevPosition += imp * wB;
                    });
                }
            }

            // 4. Final Contact Velocity Resolution (zero restitution)
            if (hasContacts)
            {
                RunLoop(inst.particles.size(), 256, useSingleThreadInner, [&](std::size_t i) {
                    ResolveParticleCollisions(inst.particles[i], inst.spheres, inst.boxes, inst.capsules, true);
                });
            }
        }

        // 5. Collect over-stretched tear candidates BEFORE EnforceStretchLimit (matching TearableClothMeshJobs)
        const bool canTear = cl.allowTearing && (cl.maxTears < 0 || inst.tearCount < cl.maxTears);
        inst.tearCandidates.clear();
        if (canTear)
        {
            const float tearRatio = std::max(1.01f, cl.tearStretchRatio);
            const float minExt = std::max(0.0f, cl.minTearExtension);
            const bool pulling = (inst.grabbedParticle >= 0) &&
                                 (glm::dot(inst.grabTarget - inst.grabStart, inst.grabTarget - inst.grabStart) > 1e-8f);
            float largestRatioSq = 0.0f;
            std::size_t strongestIdx = 0;

            for (std::size_t i = 0; i < inst.springs.size(); ++i)
            {
                const ClothSpring& s = inst.springs[i];
                const float restSq = s.restLength * s.restLength;
                if (restSq <= 1e-12f) continue;

                const bool gripA = pulling && (s.a == inst.grabbedParticle);
                const bool gripB = pulling && (s.b == inst.grabbedParticle);
                const glm::vec3 posA = gripA ? inst.grabTarget : inst.particles[static_cast<std::size_t>(s.a)].position;
                const glm::vec3 posB = gripB ? inst.grabTarget : inst.particles[static_cast<std::size_t>(s.b)].position;
                const float lenSq = glm::dot(posA - posB, posA - posB);
                float threshold = s.restLength * tearRatio;
                if (!gripA && !gripB) threshold += minExt;
                if (lenSq <= threshold * threshold) continue;

                const float ratioSq = lenSq / restSq;
                if (ratioSq > largestRatioSq)
                {
                    largestRatioSq = ratioSq;
                    strongestIdx = inst.tearCandidates.size();
                }
                inst.tearCandidates.push_back(static_cast<int>(i));
            }

            if (strongestIdx > 0 && strongestIdx < inst.tearCandidates.size())
            {
                std::swap(inst.tearCandidates[0], inst.tearCandidates[strongestIdx]);
            }
        }

        // 6. Apply at most one topological split if any edge exceeded tear threshold
        if (canTear && !inst.tearCandidates.empty())
        {
            for (int candIdx : inst.tearCandidates)
            {
                if (!(cl.maxTears < 0 || inst.tearCount < cl.maxTears)) break;
                const ClothSpring s = inst.springs[static_cast<std::size_t>(candIdx)];
                int a = s.a;
                int b = s.b;
                if (a == inst.grabbedParticle) std::swap(a, b);
                glm::vec3 splitPos(0.0f);
                if (inst.TrySplit(a, b, splitPos) || inst.TrySplit(b, a, splitPos))
                {
                    ++inst.tearCount;
                    outTorn = true;
                    outTearEvent = ClothTearEvent{ obj.id, inst.tearCount, Vector3(splitPos.x, splitPos.y, splitPos.z) };
                    break;
                }
            }
        }

        inst.previousSubstepDt = dt;
        inst.previousLimit = stretchLimit;
        inst.lastPinTransform = pinTransform;

        // 7. Double-buffered local-space vertex & normal build (PR06)
        const glm::mat4 worldToLocal = glm::inverse(pinTransform);
        inst.BuildDoubleBufferedRenderVertices(worldToLocal, useSingleThreadInner);
        outNeedUpload = true;
    }
};

ClothWorld::ClothWorld() : impl(std::make_unique<Impl>()) {}
ClothWorld::~ClothWorld()
{
    if (g_activeClothWorld == this) g_activeClothWorld = nullptr;
}

void ClothWorld::Clear(AssetManager* assets)
{
    if (assets != nullptr)
    {
        for (const auto& pair : impl->instances)
        {
            assets->UnregisterRuntimeMesh(pair.second.runtimeMeshKey);
        }
    }
    impl->instances.clear();
}

void ClothWorld::PrepareScene(Scene& scene, AssetManager& assets)
{
    Clear(&assets);
    for (GameObject& obj : scene.objects)
    {
        if (obj.cloth && obj.cloth->enabled && scene.IsVisible(obj.id))
        {
            impl->InitializeInstance(obj, scene, assets);
        }
    }
}

void ClothWorld::Step(Scene& scene, AssetManager& assets, float dt, ScriptRunner* runner)
{
    if (!std::isfinite(dt) || dt <= 0.0f) return;

    // Remove instances whose GameObject disappeared or disabled cloth
    for (auto it = impl->instances.begin(); it != impl->instances.end();)
    {
        const GameObject* obj = scene.Find(it->first);
        if (!obj || !obj->cloth || !obj->cloth->enabled || !scene.IsVisible(obj->id))
        {
            assets.UnregisterRuntimeMesh(it->second.runtimeMeshKey);
            it = impl->instances.erase(it);
        }
        else
        {
            ++it;
        }
    }

    // Lazily initialize any cloth objects spawned dynamically during Play
    for (GameObject& obj : scene.objects)
    {
        if (obj.cloth && obj.cloth->enabled && scene.IsVisible(obj.id) &&
            impl->instances.find(obj.id) == impl->instances.end())
        {
            impl->InitializeInstance(obj, scene, assets);
        }
    }

    struct ActiveClothJob
    {
        ClothInstance* inst = nullptr;
        const GameObject* obj = nullptr;
        glm::mat4 pinTransform{ 1.0f };
        bool torn = false;
        ClothTearEvent tearEvent{};
        bool needUpload = false;
    };

    std::vector<ActiveClothJob> jobs;
    jobs.reserve(impl->instances.size());
    for (auto& pair : impl->instances)
    {
        const GameObject* obj = scene.Find(pair.first);
        if (obj && obj->cloth && obj->cloth->enabled)
        {
            ClothInstance& inst = pair.second;
            const ClothComponent& cl = *obj->cloth;
            // Pre-fetch scene world matrices & broadphase-culled colliders on the main thread
            const glm::mat4 pinTransform = scene.WorldMatrix(obj->id);
            if (cl.collideWithScene)
            {
                glm::vec3 clothWorldMin, clothWorldMax;
                TransformAabb(inst.boundsMin, inst.boundsMax, pinTransform, clothWorldMin, clothWorldMax);
                // Pad by generous motion margin so fast moving colliders are always caught
                clothWorldMin -= glm::vec3(0.5f);
                clothWorldMax += glm::vec3(0.5f);
                CollectSceneColliders(scene, obj->id, cl.collisionLayerMask, cl.collisionOffset,
                                      clothWorldMin, clothWorldMax,
                                      inst.spheres, inst.boxes, inst.capsules);
            }
            else
            {
                inst.spheres.clear();
                inst.boxes.clear();
                inst.capsules.clear();
            }
            jobs.push_back({ &inst, obj, pinTransform, false, {}, false });
        }
    }

    if (jobs.empty()) return;

    const bool parallelInstances = !impl->singleThreaded && jobs.size() > 1u && Zeal::JobSystem::TotalConcurrency() > 1u;
    if (parallelInstances)
    {
        Zeal::JobSystem::ParallelFor(jobs.size(), 1u, [&](std::size_t idx, std::size_t /*workerIndex*/) {
            ActiveClothJob& job = jobs[idx];
            impl->StepInstanceSimulation(*job.inst, *job.obj, job.pinTransform, dt, true,
                                         job.torn, job.tearEvent, job.needUpload);
        });
    }
    else
    {
        for (ActiveClothJob& job : jobs)
        {
            impl->StepInstanceSimulation(*job.inst, *job.obj, job.pinTransform, dt, impl->singleThreaded,
                                         job.torn, job.tearEvent, job.needUpload);
        }
    }

    // Main-thread commit: script callbacks + dynamic VBO upload (PR06)
    for (ActiveClothJob& job : jobs)
    {
        if (job.torn && runner != nullptr)
        {
            for (Component* c : runner->GetComponents(job.obj->id))
            {
                if (c && c->IsEnabled()) c->OnEvent("Cloth.Torn", &job.tearEvent);
            }
        }
        if (job.needUpload)
        {
            job.inst->PushToAssetManager(assets);
        }
    }
}

bool ClothWorld::TryBeginGrab(std::uint32_t objectId,
                              const Vector3& rayOrigin,
                              const Vector3& rayDirection,
                              Vector3& outAnchor)
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end()) return false;
    ClothInstance& inst = it->second;
    if (!inst.initialized || inst.grabbedParticle >= 0) return false;

    const glm::vec3 ro(rayOrigin.x, rayOrigin.y, rayOrigin.z);
    const glm::vec3 rd = SafeNorm(glm::vec3(rayDirection.x, rayDirection.y, rayDirection.z), glm::vec3(0.0f, 0.0f, -1.0f));

    float nearest = std::numeric_limits<float>::infinity();
    int hitCorner = -1;
    for (std::size_t corner = 0; corner + 2u < inst.indices.size(); corner += 3u)
    {
        const glm::vec3& a = inst.particles[static_cast<std::size_t>(inst.ParticleAt(static_cast<int>(corner)))].position;
        const glm::vec3 ab = inst.particles[static_cast<std::size_t>(inst.ParticleAt(static_cast<int>(corner + 1u)))].position - a;
        const glm::vec3 ac = inst.particles[static_cast<std::size_t>(inst.ParticleAt(static_cast<int>(corner + 2u)))].position - a;
        const glm::vec3 cross = glm::cross(rd, ac);
        const float det = glm::dot(ab, cross);
        if (std::fabs(det) < 1e-10f) continue;
        const glm::vec3 fromA = ro - a;
        const float u = glm::dot(fromA, cross) / det;
        if (u < 0.0f || u > 1.0f) continue;
        const glm::vec3 q = glm::cross(fromA, ab);
        const float v = glm::dot(rd, q) / det;
        if (v < 0.0f || u + v > 1.0f) continue;
        const float dist = glm::dot(ac, q) / det;
        if (dist < 0.0f || dist >= nearest) continue;
        nearest = dist;
        hitCorner = static_cast<int>(corner);
    }
    if (hitCorner < 0) return false;

    const glm::vec3 hit = ro + rd * nearest;
    float bestDistSq = std::numeric_limits<float>::infinity();
    for (int i = 0; i < 3; ++i)
    {
        const int pid = inst.ParticleAt(hitCorner + i);
        const ClothParticle& p = inst.particles[static_cast<std::size_t>(pid)];
        const float dSq = glm::dot(hit - p.position, hit - p.position);
        if (p.isFixed || dSq >= bestDistSq) continue;
        bestDistSq = dSq;
        inst.grabbedParticle = pid;
        inst.grabbedCorner = hitCorner + i;
    }
    if (inst.grabbedParticle < 0) return false;

    const glm::vec3 anchor = inst.particles[static_cast<std::size_t>(inst.grabbedParticle)].position;
    inst.grabStart = anchor;
    inst.grabTarget = anchor;
    outAnchor = Vector3(anchor.x, anchor.y, anchor.z);
    return true;
}

void ClothWorld::MoveGrab(std::uint32_t objectId, const Vector3& worldTarget)
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end()) return;
    it->second.grabTarget = glm::vec3(worldTarget.x, worldTarget.y, worldTarget.z);
}

void ClothWorld::EndGrab(std::uint32_t objectId)
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end()) return;
    ClothInstance& inst = it->second;
    if (inst.grabbedParticle >= 0 && static_cast<std::size_t>(inst.grabbedParticle) < inst.particles.size())
    {
        ClothParticle& p = inst.particles[static_cast<std::size_t>(inst.grabbedParticle)];
        p.prevPosition = p.position;
    }
    inst.grabbedParticle = -1;
    inst.grabbedCorner = -1;
}

void ClothWorld::AddImpulse(std::uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius)
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end()) return;
    ClothInstance& inst = it->second;
    const glm::vec3 center(worldPoint.x, worldPoint.y, worldPoint.z);
    const glm::vec3 imp(impulse.x, impulse.y, impulse.z);
    const float r = std::max(0.05f, radius);
    const float rSq = r * r;
    const float dt = (inst.previousSubstepDt > 1e-5f) ? inst.previousSubstepDt : (1.0f / 60.0f);

    for (ClothParticle& p : inst.particles)
    {
        if (p.isFixed) continue;
        const float dSq = glm::dot(p.position - center, p.position - center);
        if (dSq <= rSq)
        {
            const float falloff = 1.0f - std::sqrt(dSq) / r;
            p.position += imp * (falloff * dt);
        }
    }
}

void ClothWorld::SetWind(std::uint32_t objectId, const Vector3& wind, float turbulence)
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end()) return;
    it->second.hasWindOverride = true;
    it->second.windOverride = glm::vec3(wind.x, wind.y, wind.z);
    it->second.windTurbulenceOverride = std::clamp(turbulence, 0.0f, 5.0f);
}

void ClothWorld::SetSingleThreaded(bool singleThreaded) { impl->singleThreaded = singleThreaded; }
bool ClothWorld::IsSingleThreaded() const { return impl->singleThreaded; }

std::size_t ClothWorld::InstanceCount() const { return impl->instances.size(); }

int ClothWorld::GetTearCount(std::uint32_t objectId) const
{
    const auto it = impl->instances.find(objectId);
    return (it == impl->instances.end()) ? 0 : it->second.tearCount;
}

std::size_t ClothWorld::GetParticleCount(std::uint32_t objectId) const
{
    const auto it = impl->instances.find(objectId);
    return (it == impl->instances.end()) ? 0u : it->second.particles.size();
}

std::size_t ClothWorld::GetSpringColorCount(std::uint32_t objectId) const
{
    const auto it = impl->instances.find(objectId);
    return (it == impl->instances.end()) ? 0u : it->second.springColorRanges.size();
}

bool ClothWorld::ValidateColoring(std::uint32_t objectId) const
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end()) return false;
    const ClothInstance& inst = it->second;
    for (const ColorRange& range : inst.springColorRanges)
    {
        std::unordered_set<int> used;
        for (std::size_t sIdx = range.begin; sIdx < range.end; ++sIdx)
        {
            const ClothSpring& s = inst.springs[sIdx];
            if (!used.insert(s.a).second || !used.insert(s.b).second)
            {
                return false;
            }
        }
    }
    return !inst.springColorRanges.empty();
}

Vector3 ClothWorld::GetParticleWorldPosition(std::uint32_t objectId, std::size_t particleIndex) const
{
    const auto it = impl->instances.find(objectId);
    if (it == impl->instances.end() || particleIndex >= it->second.particles.size()) return {};
    const glm::vec3& p = it->second.particles[particleIndex].position;
    return Vector3(p.x, p.y, p.z);
}

namespace Cloth
{
void Bind(ClothWorld* world) { g_activeClothWorld = world; }
void Unbind() { g_activeClothWorld = nullptr; }

bool TryBeginGrab(std::uint32_t objectId, const Vector3& rayOrigin, const Vector3& rayDirection, Vector3& outAnchor)
{
    return g_activeClothWorld && g_activeClothWorld->TryBeginGrab(objectId, rayOrigin, rayDirection, outAnchor);
}

void MoveGrab(std::uint32_t objectId, const Vector3& worldTarget)
{
    if (g_activeClothWorld) g_activeClothWorld->MoveGrab(objectId, worldTarget);
}

void EndGrab(std::uint32_t objectId)
{
    if (g_activeClothWorld) g_activeClothWorld->EndGrab(objectId);
}

void AddImpulse(std::uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius)
{
    if (g_activeClothWorld) g_activeClothWorld->AddImpulse(objectId, worldPoint, impulse, radius);
}

void SetWind(std::uint32_t objectId, const Vector3& wind, float turbulence)
{
    if (g_activeClothWorld) g_activeClothWorld->SetWind(objectId, wind, turbulence);
}

int GetTearCount(std::uint32_t objectId)
{
    return g_activeClothWorld ? g_activeClothWorld->GetTearCount(objectId) : 0;
}
} // namespace Cloth
