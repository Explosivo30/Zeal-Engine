#include "ZealConstants.h"
#include "NavMeshWorld.h"

#include "Assets.h"
#include "Debug.h"
#include "Platform.h"
#include "Scene.h"
#include "ZealTime.h"

#include <DetourCrowd.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace {

constexpr char kNavMagic[4] = {'Z', 'N', 'A', 'V'};
constexpr std::uint32_t kNavVersion = 1;
constexpr unsigned short kPolyFlagWalk = 0x01;
constexpr int kMaxCrowdAgents = 128;
constexpr int kMaxPathPolys = 256;

NavMeshWorld* g_boundWorld = nullptr;
Scene* g_boundScene = nullptr;

// Emits a unit or custom axis-aligned box as 12 world-space triangles with outward winding
void AppendBoxTriangles(const glm::mat4& worldMatrix,
                        const glm::vec3& localCenter,
                        const glm::vec3& localSize,
                        std::vector<glm::vec3>& outVerts,
                        std::vector<int>& outIndices) {
    const glm::vec3 half = localSize * 0.5f;
    static constexpr glm::vec3 kCorners[8] = {
        {-1.0f, -1.0f, -1.0f}, { 1.0f, -1.0f, -1.0f},
        { 1.0f,  1.0f, -1.0f}, {-1.0f,  1.0f, -1.0f},
        {-1.0f, -1.0f,  1.0f}, { 1.0f, -1.0f,  1.0f},
        { 1.0f,  1.0f,  1.0f}, {-1.0f,  1.0f,  1.0f}
    };
    static constexpr int kBoxTris[36] = {
        // +Y top (CCW looking from +Y -> outward +Y normal)
        3, 7, 6,  3, 6, 2,
        // -Y bottom
        0, 1, 5,  0, 5, 4,
        // +Z front
        4, 5, 6,  4, 6, 7,
        // -Z back
        1, 0, 3,  1, 3, 2,
        // +X right
        5, 1, 2,  5, 2, 6,
        // -X left
        0, 4, 7,  0, 7, 3
    };

    const int base = static_cast<int>(outVerts.size());
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 localPos = localCenter + kCorners[i] * half;
        outVerts.push_back(glm::vec3(worldMatrix * glm::vec4(localPos, 1.0f)));
    }

    const bool flipWinding = (glm::determinant(glm::mat3(worldMatrix)) < 0.0f);
    for (int t = 0; t < 36; t += 3) {
        outIndices.push_back(base + kBoxTris[t]);
        if (flipWinding) {
            outIndices.push_back(base + kBoxTris[t + 2]);
            outIndices.push_back(base + kBoxTris[t + 1]);
        } else {
            outIndices.push_back(base + kBoxTris[t + 1]);
            outIndices.push_back(base + kBoxTris[t + 2]);
        }
    }
}

bool HasExcludedNavAncestor(const Scene& scene, uint32_t parentId) {
    int depth = 0;
    while (parentId != 0 && depth < 64) {
        const GameObject* parent = scene.Find(parentId);
        if (!parent) break;
        if (!parent->includeInNavMesh) return true;
        if (parent->player || parent->navMeshAgent || parent->uiCanvas || parent->rectTransform) return true;
        if (parent->rigidBody && parent->rigidBody->enabled && parent->rigidBody->bodyType == BodyType::Dynamic) {
            return true;
        }
        parentId = parent->parent;
        ++depth;
    }
    return false;
}

bool ShouldIncludeInNavBake(const Scene& scene, const GameObject& obj) {
    if (!scene.IsVisible(obj.id)) return false;
    if (!obj.includeInNavMesh) return false;
    if (obj.player || obj.characterController || obj.navMeshAgent || obj.uiCanvas || obj.rectTransform) return false;
    if (obj.rigidBody && obj.rigidBody->enabled && obj.rigidBody->bodyType == BodyType::Dynamic) return false;
    if (obj.collider && obj.collider->isTrigger) return false;
    if (HasExcludedNavAncestor(scene, obj.parent)) return false;
    const bool hasVisibleMesh = obj.meshVisible && !obj.mesh.empty();
    const bool hasSolidCollider = obj.collider && obj.collider->enabled;
    return hasVisibleMesh || hasSolidCollider;
}

void CollectStaticSceneGeometry(const Scene& scene,
                                AssetManager* assets,
                                std::vector<glm::vec3>& outVerts,
                                std::vector<int>& outIndices) {
    for (const GameObject& obj : scene.objects) {
        if (!ShouldIncludeInNavBake(scene, obj)) {
            continue;
        }

        const glm::mat4 world = scene.WorldMatrix(obj.id);
        bool addedMesh = false;
        const bool preferExplicitCollider =
            obj.collider && obj.collider->enabled && (!obj.collider->useMeshBounds || !obj.meshVisible);

        if (!preferExplicitCollider && obj.meshVisible && obj.mesh == "builtin:cube") {
            AppendBoxTriangles(world, glm::vec3(0.0f), glm::vec3(1.0f), outVerts, outIndices);
            addedMesh = true;
        } else if (!preferExplicitCollider && obj.meshVisible && !obj.mesh.empty() && assets != nullptr) {
            if (const MeshAsset* meshAsset = assets->GetMeshAsset(obj.mesh)) {
                if (!meshAsset->vertices.empty() && !meshAsset->indices.empty()) {
                    const int base = static_cast<int>(outVerts.size());
                    outVerts.reserve(outVerts.size() + meshAsset->vertices.size());
                    for (const MeshVertex& v : meshAsset->vertices) {
                        outVerts.push_back(glm::vec3(world * glm::vec4(v.position, 1.0f)));
                    }
                    const bool flipWinding = (glm::determinant(glm::mat3(world)) < 0.0f);
                    const std::size_t idxCount = meshAsset->indices.size();
                    outIndices.reserve(outIndices.size() + idxCount);
                    for (std::size_t i = 0; i + 2 < idxCount; i += 3) {
                        outIndices.push_back(base + static_cast<int>(meshAsset->indices[i]));
                        if (flipWinding) {
                            outIndices.push_back(base + static_cast<int>(meshAsset->indices[i + 2]));
                            outIndices.push_back(base + static_cast<int>(meshAsset->indices[i + 1]));
                        } else {
                            outIndices.push_back(base + static_cast<int>(meshAsset->indices[i + 1]));
                            outIndices.push_back(base + static_cast<int>(meshAsset->indices[i + 2]));
                        }
                    }
                    addedMesh = true;
                }
            }
        }

        if (!addedMesh && obj.collider && obj.collider->enabled) {
            const ColliderComponent& col = *obj.collider;
            glm::vec3 boxSize = col.size;
            if (col.type == ColliderType::Sphere) {
                boxSize = glm::vec3(col.radius * 2.0f);
            } else if (col.type == ColliderType::Capsule) {
                boxSize = glm::vec3(col.radius * 2.0f, col.height, col.radius * 2.0f);
            }
            AppendBoxTriangles(world, col.center, glm::max(boxSize, glm::vec3(0.05f)), outVerts, outIndices);
        }
    }
}

float WrapAngleDegrees(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

} // namespace

struct NavMeshWorld::Impl {
    struct AgentRecord {
        int crowdIndex = -1;
        bool hasTarget = false;
        glm::vec3 targetPos{0.0f};
        bool frozen = false;
        glm::vec3 frozenPos{0.0f};
    };

    dtNavMesh* navMesh = nullptr;
    dtNavMeshQuery* navQuery = nullptr;
    dtCrowd* crowd = nullptr;
    dtQueryFilter filter;

    std::vector<unsigned char> rawTileBlob;
    float bakedAgentRadius = 0.4f;
    float bakedAgentHeight = 1.8f;
    NavMeshBakeStats stats{};
    std::vector<std::pair<glm::vec3, glm::vec3>> debugEdges;
    std::unordered_map<std::uint32_t, AgentRecord> agents;

    Impl() {
        filter.setIncludeFlags(kPolyFlagWalk);
        filter.setExcludeFlags(0);
    }

    ~Impl() {
        Clear();
    }

    void Clear() {
        agents.clear();
        if (crowd) {
            dtFreeCrowd(crowd);
            crowd = nullptr;
        }
        if (navQuery) {
            dtFreeNavMeshQuery(navQuery);
            navQuery = nullptr;
        }
        if (navMesh) {
            dtFreeNavMesh(navMesh);
            navMesh = nullptr;
        }
        rawTileBlob.clear();
        debugEdges.clear();
        stats = {};
    }

    bool InitDetourFromBlob(const unsigned char* data, int dataSize, float agentRadius, float agentHeight) {
        Clear();
        if (!data || dataSize <= 0) {
            return false;
        }

        // dtNavMesh takes ownership of a dtAlloc buffer when DT_TILE_FREE_DATA is set
        unsigned char* owned = static_cast<unsigned char*>(dtAlloc(static_cast<std::size_t>(dataSize), DT_ALLOC_PERM));
        if (!owned) {
            return false;
        }
        std::memcpy(owned, data, static_cast<std::size_t>(dataSize));

        navMesh = dtAllocNavMesh();
        if (!navMesh || dtStatusFailed(navMesh->init(owned, dataSize, DT_TILE_FREE_DATA))) {
            dtFree(owned);
            Clear();
            return false;
        }

        navQuery = dtAllocNavMeshQuery();
        if (!navQuery || dtStatusFailed(navQuery->init(navMesh, 2048))) {
            Clear();
            return false;
        }

        crowd = dtAllocCrowd();
        const float maxCrowdRadius = std::max(agentRadius * 2.0f, 1.0f);
        if (!crowd || !crowd->init(kMaxCrowdAgents, maxCrowdRadius, navMesh)) {
            Clear();
            return false;
        }

        // Configure 4 RVO obstacle avoidance quality presets matching NavMeshAgentComponent::avoidanceQuality
        dtObstacleAvoidanceParams params{};
        std::memcpy(&params, crowd->getObstacleAvoidanceParams(0), sizeof(dtObstacleAvoidanceParams));
        params.velBias = 0.5f;
        params.adaptiveDivs = 5;
        params.adaptiveRings = 2;
        params.adaptiveDepth = 1;
        crowd->setObstacleAvoidanceParams(0, &params);

        params.velBias = 0.5f;
        params.adaptiveDivs = 5;
        params.adaptiveRings = 2;
        params.adaptiveDepth = 2;
        crowd->setObstacleAvoidanceParams(1, &params);

        params.velBias = 0.5f;
        params.adaptiveDivs = 7;
        params.adaptiveRings = 2;
        params.adaptiveDepth = 3;
        crowd->setObstacleAvoidanceParams(2, &params);

        params.velBias = 0.5f;
        params.adaptiveDivs = 7;
        params.adaptiveRings = 3;
        params.adaptiveDepth = 3;
        crowd->setObstacleAvoidanceParams(3, &params);

        rawTileBlob.assign(data, data + dataSize);
        bakedAgentRadius = agentRadius;
        bakedAgentHeight = agentHeight;

        RebuildDebugEdgesAndStats();
        return true;
    }

    void RebuildDebugEdgesAndStats() {
        debugEdges.clear();
        stats.polygonCount = 0;
        stats.vertexCount = 0;
        stats.valid = false;
        if (!navMesh) {
            return;
        }

        const dtMeshTile* tile = static_cast<const dtNavMesh*>(navMesh)->getTile(0);
        if (!tile || !tile->header) {
            return;
        }

        stats.polygonCount = tile->header->polyCount;
        stats.vertexCount = tile->header->vertCount;
        stats.valid = (stats.polygonCount > 0);

        constexpr float kLiftY = 0.03f;
        for (int i = 0; i < tile->header->polyCount; ++i) {
            const dtPoly& poly = tile->polys[i];
            for (unsigned char j = 0; j < poly.vertCount; ++j) {
                const unsigned short v0 = poly.verts[j];
                const unsigned short v1 = poly.verts[(j + 1) % poly.vertCount];
                const float* p0 = &tile->verts[v0 * 3];
                const float* p1 = &tile->verts[v1 * 3];
                debugEdges.emplace_back(
                    glm::vec3(p0[0], p0[1] + kLiftY, p0[2]),
                    glm::vec3(p1[0], p1[1] + kLiftY, p1[2]));
            }
        }
    }

    dtCrowdAgentParams BuildCrowdParams(const NavMeshAgentComponent& comp, float timeScale) const {
        dtCrowdAgentParams ap{};
        ap.radius = std::max(0.05f, comp.radius);
        ap.height = std::max(0.2f, comp.height);
        ap.maxSpeed = std::max(0.0f, comp.speed * timeScale);
        ap.maxAcceleration = std::max(0.01f, comp.acceleration * std::max(timeScale, 0.05f));
        ap.collisionQueryRange = ap.radius * 12.0f;
        ap.pathOptimizationRange = ap.radius * 30.0f;
        ap.separationWeight = 2.0f;
        ap.obstacleAvoidanceType = static_cast<unsigned char>(std::clamp(comp.avoidanceQuality, 0, 3));
        ap.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO |
                         DT_CROWD_SEPARATION;
        if (comp.avoidanceQuality > 0) {
            ap.updateFlags |= DT_CROWD_OBSTACLE_AVOIDANCE;
        }
        return ap;
    }

    int EnsureCrowdAgent(std::uint32_t objectId, const glm::vec3& worldPos, const NavMeshAgentComponent& comp) {
        if (!crowd || !navQuery) {
            return -1;
        }
        auto it = agents.find(objectId);
        if (it != agents.end() && it->second.crowdIndex >= 0) {
            return it->second.crowdIndex;
        }

        const float scale = Time::EffectiveScale(comp.timeChannel);
        const dtCrowdAgentParams ap = BuildCrowdParams(comp, scale);
        float pos[3] = {worldPos.x, worldPos.y, worldPos.z};
        const int idx = crowd->addAgent(pos, &ap);
        if (idx < 0) {
            return -1;
        }
        AgentRecord& rec = agents[objectId];
        rec.crowdIndex = idx;
        rec.frozenPos = worldPos;
        return idx;
    }

    bool SetCrowdTarget(int crowdIdx, const glm::vec3& target) {
        if (!crowd || !navQuery || crowdIdx < 0) {
            return false;
        }
        const float queryPos[3] = {target.x, target.y, target.z};
        const float halfExtents[3] = {4.0f, 6.0f, 4.0f};
        dtPolyRef targetRef = 0;
        float nearest[3] = {target.x, target.y, target.z};
        if (dtStatusFailed(navQuery->findNearestPoly(queryPos, halfExtents, &filter, &targetRef, nearest)) ||
            targetRef == 0) {
            return false;
        }
        return crowd->requestMoveTarget(crowdIdx, targetRef, nearest);
    }
};

NavMeshWorld::NavMeshWorld()
    : impl(std::make_unique<Impl>()) {}

NavMeshWorld::~NavMeshWorld() = default;

bool NavMeshWorld::BakeFromScene(const Scene& scene, AssetManager* assets, const NavMeshSurfaceComponent& settings) {
    std::vector<glm::vec3> vertices;
    std::vector<int> indices;
    CollectStaticSceneGeometry(scene, assets, vertices, indices);
    return BakeFromTriangles(vertices, indices, settings);
}

bool NavMeshWorld::BakeFromTriangles(const std::vector<glm::vec3>& vertices,
                                     const std::vector<int>& indices,
                                     const NavMeshSurfaceComponent& settings) {
    impl->Clear();
    if (vertices.empty() || indices.size() < 3) {
        return false;
    }

    const int nverts = static_cast<int>(vertices.size());
    const int ntris = static_cast<int>(indices.size() / 3);
    std::vector<float> flatVerts(static_cast<std::size_t>(nverts) * 3);
    for (int i = 0; i < nverts; ++i) {
        flatVerts[static_cast<std::size_t>(i) * 3 + 0] = vertices[static_cast<std::size_t>(i)].x;
        flatVerts[static_cast<std::size_t>(i) * 3 + 1] = vertices[static_cast<std::size_t>(i)].y;
        flatVerts[static_cast<std::size_t>(i) * 3 + 2] = vertices[static_cast<std::size_t>(i)].z;
    }

    rcConfig cfg{};
    cfg.cs = std::clamp(settings.cellSize, 0.05f, 2.0f);
    cfg.ch = std::clamp(settings.cellHeight, 0.05f, 2.0f);
    cfg.walkableSlopeAngle = std::clamp(settings.maxSlope, 5.0f, 85.0f);
    cfg.walkableHeight = static_cast<int>(std::ceil(std::max(0.2f, settings.agentHeight) / cfg.ch));
    cfg.walkableClimb = static_cast<int>(std::floor(std::max(0.05f, settings.maxClimb) / cfg.ch));
    cfg.walkableRadius = static_cast<int>(std::ceil(std::max(0.05f, settings.agentRadius) / cfg.cs));
    cfg.maxEdgeLen = static_cast<int>(12.0f / cfg.cs);
    cfg.maxSimplificationError = 1.3f;
    cfg.minRegionArea = 8 * 8;
    cfg.mergeRegionArea = 20 * 20;
    cfg.maxVertsPerPoly = 6;
    cfg.detailSampleDist = cfg.cs * 6.0f;
    cfg.detailSampleMaxError = cfg.ch * 1.0f;

    if (settings.useBounds) {
        const glm::vec3 half = glm::max(settings.boundsSize, glm::vec3(1.0f)) * 0.5f;
        const glm::vec3 bmin = settings.boundsCenter - half;
        const glm::vec3 bmax = settings.boundsCenter + half;
        cfg.bmin[0] = bmin.x; cfg.bmin[1] = bmin.y; cfg.bmin[2] = bmin.z;
        cfg.bmax[0] = bmax.x; cfg.bmax[1] = bmax.y; cfg.bmax[2] = bmax.z;
    } else {
        rcCalcBounds(flatVerts.data(), nverts, cfg.bmin, cfg.bmax);
        cfg.bmin[0] -= cfg.cs * 2.0f; cfg.bmin[2] -= cfg.cs * 2.0f;
        cfg.bmax[0] += cfg.cs * 2.0f; cfg.bmax[2] += cfg.cs * 2.0f;
        cfg.bmax[1] += std::max(2.0f, settings.agentHeight);
    }

    rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);
    if (cfg.width <= 0 || cfg.height <= 0 || cfg.width > 4096 || cfg.height > 4096) {
        return false;
    }

    rcContext ctx(false);

    struct RecastCleanup {
        rcHeightfield* solid = nullptr;
        rcCompactHeightfield* chf = nullptr;
        rcContourSet* cset = nullptr;
        rcPolyMesh* pmesh = nullptr;
        rcPolyMeshDetail* dmesh = nullptr;
        ~RecastCleanup() {
            rcFreeHeightField(solid);
            rcFreeCompactHeightfield(chf);
            rcFreeContourSet(cset);
            rcFreePolyMesh(pmesh);
            rcFreePolyMeshDetail(dmesh);
        }
    } rc;

    rc.solid = rcAllocHeightfield();
    if (!rc.solid || !rcCreateHeightfield(&ctx, *rc.solid, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch)) {
        return false;
    }

    std::vector<unsigned char> triAreas(static_cast<std::size_t>(ntris), 0);
    rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, flatVerts.data(), nverts, indices.data(), ntris, triAreas.data());
    if (!rcRasterizeTriangles(&ctx, flatVerts.data(), nverts, indices.data(), triAreas.data(), ntris, *rc.solid, cfg.walkableClimb)) {
        return false;
    }

    rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *rc.solid);
    rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *rc.solid);
    rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *rc.solid);

    rc.chf = rcAllocCompactHeightfield();
    if (!rc.chf || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *rc.solid, *rc.chf)) {
        return false;
    }
    if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *rc.chf)) {
        return false;
    }
    if (!rcBuildDistanceField(&ctx, *rc.chf)) {
        return false;
    }
    if (!rcBuildRegions(&ctx, *rc.chf, 0, cfg.minRegionArea, cfg.mergeRegionArea)) {
        return false;
    }

    rc.cset = rcAllocContourSet();
    if (!rc.cset || !rcBuildContours(&ctx, *rc.chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *rc.cset)) {
        return false;
    }

    rc.pmesh = rcAllocPolyMesh();
    if (!rc.pmesh || !rcBuildPolyMesh(&ctx, *rc.cset, cfg.maxVertsPerPoly, *rc.pmesh) || rc.pmesh->npolys == 0) {
        return false;
    }

    rc.dmesh = rcAllocPolyMeshDetail();
    if (!rc.dmesh || !rcBuildPolyMeshDetail(&ctx, *rc.pmesh, *rc.chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *rc.dmesh)) {
        return false;
    }

    for (int i = 0; i < rc.pmesh->npolys; ++i) {
        if (rc.pmesh->areas[i] == RC_WALKABLE_AREA) {
            rc.pmesh->flags[i] = kPolyFlagWalk;
        }
    }

    dtNavMeshCreateParams params{};
    params.verts = rc.pmesh->verts;
    params.vertCount = rc.pmesh->nverts;
    params.polys = rc.pmesh->polys;
    params.polyAreas = rc.pmesh->areas;
    params.polyFlags = rc.pmesh->flags;
    params.polyCount = rc.pmesh->npolys;
    params.nvp = rc.pmesh->nvp;
    params.detailMeshes = rc.dmesh->meshes;
    params.detailVerts = rc.dmesh->verts;
    params.detailVertsCount = rc.dmesh->nverts;
    params.detailTris = rc.dmesh->tris;
    params.detailTriCount = rc.dmesh->ntris;
    params.walkableHeight = settings.agentHeight;
    params.walkableRadius = settings.agentRadius;
    params.walkableClimb = settings.maxClimb;
    rcVcopy(params.bmin, rc.pmesh->bmin);
    rcVcopy(params.bmax, rc.pmesh->bmax);
    params.cs = cfg.cs;
    params.ch = cfg.ch;
    params.buildBvTree = true;

    unsigned char* navData = nullptr;
    int navDataSize = 0;
    if (!dtCreateNavMeshData(&params, &navData, &navDataSize)) {
        return false;
    }

    const bool ok = impl->InitDetourFromBlob(navData, navDataSize, settings.agentRadius, settings.agentHeight);
    dtFree(navData);
    if (ok) {
        impl->stats.triangleInputCount = ntris;
    }
    return ok;
}

void NavMeshWorld::Clear() {
    impl->Clear();
}

bool NavMeshWorld::HasNavMesh() const {
    return impl->navMesh != nullptr && impl->stats.valid;
}

NavMeshBakeStats NavMeshWorld::Stats() const {
    return impl->stats;
}

bool NavMeshWorld::SaveToFile(const std::filesystem::path& path) const {
    if (impl->rawTileBlob.empty()) {
        return false;
    }

    struct Header {
        char magic[4];
        std::uint32_t version;
        float agentRadius;
        float agentHeight;
        std::uint32_t blobSize;
    };

    Header hdr{};
    std::memcpy(hdr.magic, kNavMagic, 4);
    hdr.version = kNavVersion;
    hdr.agentRadius = impl->bakedAgentRadius;
    hdr.agentHeight = impl->bakedAgentHeight;
    hdr.blobSize = static_cast<std::uint32_t>(impl->rawTileBlob.size());

    std::string payload(sizeof(Header) + impl->rawTileBlob.size(), '\0');
    std::memcpy(payload.data(), &hdr, sizeof(Header));
    std::memcpy(payload.data() + sizeof(Header), impl->rawTileBlob.data(), impl->rawTileBlob.size());

    try {
        Zeal::Platform::WriteFileAtomic(path, payload);
        return true;
    } catch (...) {
        return false;
    }
}

bool NavMeshWorld::LoadFromFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return false;
    }
    const std::streamsize totalSize = in.tellg();
    struct Header {
        char magic[4];
        std::uint32_t version;
        float agentRadius;
        float agentHeight;
        std::uint32_t blobSize;
    };
    if (totalSize < static_cast<std::streamsize>(sizeof(Header))) {
        return false;
    }

    in.seekg(0, std::ios::beg);
    Header hdr{};
    if (!in.read(reinterpret_cast<char*>(&hdr), sizeof(Header))) {
        return false;
    }
    if (std::memcmp(hdr.magic, kNavMagic, 4) != 0 || hdr.version != kNavVersion || hdr.blobSize == 0) {
        return false;
    }
    if (totalSize < static_cast<std::streamsize>(sizeof(Header) + hdr.blobSize)) {
        return false;
    }

    std::vector<unsigned char> blob(hdr.blobSize);
    if (!in.read(reinterpret_cast<char*>(blob.data()), static_cast<std::streamsize>(hdr.blobSize))) {
        return false;
    }

    return impl->InitDetourFromBlob(blob.data(), static_cast<int>(blob.size()), hdr.agentRadius, hdr.agentHeight);
}

std::optional<glm::vec3> NavMeshWorld::SamplePosition(const glm::vec3& position, float searchRadius) const {
    if (!impl->navQuery) {
        return std::nullopt;
    }
    const float pos[3] = {position.x, position.y, position.z};
    const float ext[3] = {std::max(0.2f, searchRadius), std::max(1.0f, searchRadius * 2.0f), std::max(0.2f, searchRadius)};
    dtPolyRef ref = 0;
    float nearest[3] = {};
    if (dtStatusFailed(impl->navQuery->findNearestPoly(pos, ext, &impl->filter, &ref, nearest)) || ref == 0) {
        return std::nullopt;
    }
    return glm::vec3(nearest[0], nearest[1], nearest[2]);
}

bool NavMeshWorld::FindPath(const glm::vec3& start, const glm::vec3& end, std::vector<glm::vec3>& outWaypoints) const {
    outWaypoints.clear();
    if (!impl->navQuery) {
        return false;
    }

    const float startPos[3] = {start.x, start.y, start.z};
    const float endPos[3] = {end.x, end.y, end.z};
    const float ext[3] = {4.0f, 6.0f, 4.0f};

    dtPolyRef startRef = 0, endRef = 0;
    float nearestStart[3] = {}, nearestEnd[3] = {};
    if (dtStatusFailed(impl->navQuery->findNearestPoly(startPos, ext, &impl->filter, &startRef, nearestStart)) ||
        startRef == 0) {
        return false;
    }
    if (dtStatusFailed(impl->navQuery->findNearestPoly(endPos, ext, &impl->filter, &endRef, nearestEnd)) ||
        endRef == 0) {
        return false;
    }

    dtPolyRef polys[kMaxPathPolys];
    int polyCount = 0;
    if (dtStatusFailed(impl->navQuery->findPath(startRef, endRef, nearestStart, nearestEnd,
                                                &impl->filter, polys, &polyCount, kMaxPathPolys)) ||
        polyCount <= 0) {
        return false;
    }

    float straightPath[kMaxPathPolys * 3];
    unsigned char straightFlags[kMaxPathPolys];
    dtPolyRef straightPolys[kMaxPathPolys];
    int straightCount = 0;
    if (dtStatusFailed(impl->navQuery->findStraightPath(nearestStart, nearestEnd, polys, polyCount,
                                                        straightPath, straightFlags, straightPolys,
                                                        &straightCount, kMaxPathPolys)) ||
        straightCount <= 0) {
        return false;
    }

    outWaypoints.reserve(static_cast<std::size_t>(straightCount));
    for (int i = 0; i < straightCount; ++i) {
        outWaypoints.emplace_back(straightPath[i * 3 + 0], straightPath[i * 3 + 1], straightPath[i * 3 + 2]);
    }
    return true;
}

bool NavMeshWorld::Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHitPoint) const {
    if (!impl->navQuery) {
        return false;
    }

    const float startPos[3] = {start.x, start.y, start.z};
    const float endPos[3] = {end.x, end.y, end.z};
    const float ext[3] = {2.0f, 4.0f, 2.0f};

    dtPolyRef startRef = 0;
    float nearestStart[3] = {};
    if (dtStatusFailed(impl->navQuery->findNearestPoly(startPos, ext, &impl->filter, &startRef, nearestStart)) ||
        startRef == 0) {
        return false;
    }

    float t = 0.0f;
    float hitNormal[3] = {};
    dtPolyRef path[64];
    int pathCount = 0;
    if (dtStatusFailed(impl->navQuery->raycast(startRef, nearestStart, endPos, &impl->filter,
                                               &t, hitNormal, path, &pathCount, 64))) {
        return false;
    }

    if (t <= 1.0f) {
        if (outHitPoint) {
            *outHitPoint = glm::mix(glm::vec3(nearestStart[0], nearestStart[1], nearestStart[2]), end, std::clamp(t, 0.0f, 1.0f));
        }
        return true;
    }
    return false;
}

void NavMeshWorld::ResetAgents() {
    if (impl->crowd) {
        for (const auto& [objId, rec] : impl->agents) {
            (void)objId;
            if (rec.crowdIndex >= 0) {
                impl->crowd->removeAgent(rec.crowdIndex);
            }
        }
    }
    impl->agents.clear();
}

void NavMeshWorld::UpdateAgents(Scene& scene, float rawDeltaTime) {
    if (!impl->crowd || !impl->navQuery || rawDeltaTime <= 0.0f) {
        return;
    }

    std::unordered_set<std::uint32_t> aliveAgents;

    // Register active agents and synchronize per-agent speed/acceleration with selective TimeChannel scaling
    for (const GameObject& obj : scene.objects) {
        if (!obj.navMeshAgent || !obj.navMeshAgent->enabled || !scene.IsVisible(obj.id)) {
            continue;
        }
        aliveAgents.insert(obj.id);
        const NavMeshAgentComponent& comp = *obj.navMeshAgent;
        const glm::vec3 worldPos = glm::vec3(scene.WorldMatrix(obj.id)[3]);
        int idx = impl->EnsureCrowdAgent(obj.id, worldPos, comp);
        if (idx < 0) {
            continue;
        }

        Impl::AgentRecord& rec = impl->agents[obj.id];
        const float timeScale = Time::EffectiveScale(comp.timeChannel);
        const bool isFrozen = (timeScale <= 0.0001f);

        const dtCrowdAgent* existing = impl->crowd->getAgent(idx);
        if (isFrozen) {
            if (!rec.frozen && existing) {
                rec.frozenPos = glm::vec3(existing->npos[0], existing->npos[1], existing->npos[2]);
                rec.frozen = true;
            }
            const dtCrowdAgentParams frozenParams = impl->BuildCrowdParams(comp, 0.0f);
            impl->crowd->updateAgentParameters(idx, &frozenParams);
            impl->crowd->resetMoveTarget(idx);
        } else {
            const bool justUnfroze = rec.frozen;
            rec.frozen = false;
            if (justUnfroze && existing) {
                const glm::vec3 curPos(existing->npos[0], existing->npos[1], existing->npos[2]);
                if (glm::distance(curPos, rec.frozenPos) > 0.05f) {
                    const glm::vec3 savedTarget = rec.targetPos;
                    const bool hadTarget = rec.hasTarget;
                    impl->crowd->removeAgent(idx);
                    impl->agents.erase(obj.id);
                    idx = impl->EnsureCrowdAgent(obj.id, rec.frozenPos, comp);
                    if (idx < 0) continue;
                    Impl::AgentRecord& rebuilt = impl->agents[obj.id];
                    rebuilt.targetPos = savedTarget;
                    rebuilt.hasTarget = hadTarget;
                }
            }
            Impl::AgentRecord& liveRec = impl->agents[obj.id];
            const dtCrowdAgentParams liveParams = impl->BuildCrowdParams(comp, timeScale);
            impl->crowd->updateAgentParameters(idx, &liveParams);
            if (justUnfroze && liveRec.hasTarget) {
                impl->SetCrowdTarget(idx, liveRec.targetPos);
            }
        }
    }

    // Remove crowd entries for destroyed or disabled agents
    for (auto it = impl->agents.begin(); it != impl->agents.end();) {
        if (aliveAgents.count(it->first) == 0) {
            if (it->second.crowdIndex >= 0) {
                impl->crowd->removeAgent(it->second.crowdIndex);
            }
            it = impl->agents.erase(it);
        } else {
            ++it;
        }
    }

    if (impl->agents.empty()) {
        return;
    }

    const float clampedDt = std::min(rawDeltaTime, ZealConstants::Time::MaxDeltaSeconds);
    impl->crowd->update(clampedDt, nullptr);

    // Apply steered positions, stoppingDistance braking, and smooth yaw rotation back to Scene
    for (auto& [objId, rec] : impl->agents) {
        if (rec.crowdIndex < 0) continue;
        GameObject* obj = scene.Find(objId);
        if (!obj || !obj->navMeshAgent) continue;

        const NavMeshAgentComponent& comp = *obj->navMeshAgent;
        const dtCrowdAgent* ag = impl->crowd->getAgent(rec.crowdIndex);
        if (!ag || !ag->active) continue;

        glm::vec3 nextWorldPos(ag->npos[0], ag->npos[1], ag->npos[2]);
        if (rec.frozen) {
            nextWorldPos = rec.frozenPos;
        } else if (rec.hasTarget && comp.autoBraking) {
            const float distToTarget = glm::length(glm::vec2(rec.targetPos.x - nextWorldPos.x,
                                                             rec.targetPos.z - nextWorldPos.z));
            const float verticalDiff = std::abs(rec.targetPos.y - nextWorldPos.y);
            if (distToTarget <= std::max(0.05f, comp.stoppingDistance) &&
                verticalDiff <= std::max(1.0f, comp.height)) {
                impl->crowd->resetMoveTarget(rec.crowdIndex);
                rec.hasTarget = false;
            }
        }

        glm::mat4 world = scene.WorldMatrix(objId);
        world[3] = glm::vec4(nextWorldPos, 1.0f);
        if (const auto local = scene.LocalTransformFromWorld(*obj, world)) {
            obj->transform.position = local->position;
        } else {
            obj->transform.position = nextWorldPos;
        }

        if (!rec.frozen && comp.updateRotation && comp.angularSpeed > 0.0f) {
            const glm::vec2 velXZ(ag->vel[0], ag->vel[2]);
            if (glm::length(velXZ) > 0.08f) {
                // Zeal Engine forward axis is -Z (matching DirectionToRotation in Scene.cpp).
                const float desiredWorldYaw = glm::degrees(std::atan2(-velXZ.x, -velXZ.y));
                float parentWorldYaw = 0.0f;
                if (obj->parent != 0) {
                    const glm::mat4 parentW = scene.WorldMatrix(obj->parent);
                    const glm::vec3 pf = glm::mat3(parentW) * glm::vec3(0.0f, 0.0f, -1.0f);
                    if (glm::length(glm::vec2(pf.x, pf.z)) > 1e-4f) {
                        parentWorldYaw = glm::degrees(std::atan2(-pf.x, -pf.z));
                    }
                }
                const float desiredLocalYaw = WrapAngleDegrees(desiredWorldYaw - parentWorldYaw);
                const float diff = WrapAngleDegrees(desiredLocalYaw - obj->transform.rotation.y);
                const float agentDt = clampedDt * Time::EffectiveScale(comp.timeChannel);
                const float maxStep = comp.angularSpeed * agentDt;
                obj->transform.rotation.y += std::clamp(diff, -maxStep, maxStep);
            }
        }
        scene.MarkTransformDirty(objId);
    }
}

bool NavMeshWorld::SetDestination(std::uint32_t objectId, const glm::vec3& target) {
    if (!impl->crowd || !impl->navQuery) {
        return false;
    }

    int crowdIdx = -1;
    auto it = impl->agents.find(objectId);
    if (it != impl->agents.end()) {
        crowdIdx = it->second.crowdIndex;
    } else if (g_boundScene) {
        if (const GameObject* obj = g_boundScene->Find(objectId); obj && obj->navMeshAgent) {
            const glm::vec3 worldPos = glm::vec3(g_boundScene->WorldMatrix(objectId)[3]);
            crowdIdx = impl->EnsureCrowdAgent(objectId, worldPos, *obj->navMeshAgent);
        }
    }

    if (crowdIdx < 0) {
        return false;
    }

    Impl::AgentRecord& rec = impl->agents[objectId];
    if (rec.frozen) {
        rec.targetPos = target;
        rec.hasTarget = true;
        return true;
    }
    if (!impl->SetCrowdTarget(crowdIdx, target)) {
        return false;
    }
    rec.targetPos = target;
    rec.hasTarget = true;
    return true;
}

void NavMeshWorld::StopAgent(std::uint32_t objectId) {
    auto it = impl->agents.find(objectId);
    if (it == impl->agents.end()) {
        return;
    }
    it->second.hasTarget = false;
    if (impl->crowd && it->second.crowdIndex >= 0) {
        impl->crowd->resetMoveTarget(it->second.crowdIndex);
    }
}

bool NavMeshWorld::WarpAgent(std::uint32_t objectId, Scene& scene, const glm::vec3& position) {
    GameObject* obj = scene.Find(objectId);
    if (!obj || !obj->navMeshAgent || !impl->crowd) {
        return false;
    }

    const std::optional<glm::vec3> sampled = SamplePosition(position, 4.0f);
    if (!sampled) {
        return false;
    }
    const glm::vec3 snapped = *sampled;
    bool wasFrozen = false;
    auto it = impl->agents.find(objectId);
    if (it != impl->agents.end()) {
        wasFrozen = it->second.frozen;
        if (it->second.crowdIndex >= 0) {
            impl->crowd->removeAgent(it->second.crowdIndex);
        }
        impl->agents.erase(it);
    }

    glm::mat4 world = scene.WorldMatrix(objectId);
    world[3] = glm::vec4(snapped, 1.0f);
    if (const auto local = scene.LocalTransformFromWorld(*obj, world)) {
        obj->transform.position = local->position;
    } else {
        obj->transform.position = snapped;
    }
    scene.MarkTransformDirty(objectId);

    const int newIdx = impl->EnsureCrowdAgent(objectId, snapped, *obj->navMeshAgent);
    if (newIdx >= 0 && wasFrozen) {
        impl->agents[objectId].frozen = true;
        impl->agents[objectId].frozenPos = snapped;
    }
    return newIdx >= 0;
}

bool NavMeshWorld::HasPath(std::uint32_t objectId) const {
    const auto it = impl->agents.find(objectId);
    return it != impl->agents.end() && it->second.hasTarget;
}

float NavMeshWorld::RemainingDistance(std::uint32_t objectId) const {
    if (!impl->crowd) return 0.0f;
    const auto it = impl->agents.find(objectId);
    if (it == impl->agents.end() || !it->second.hasTarget || it->second.crowdIndex < 0) {
        return 0.0f;
    }
    const dtCrowdAgent* ag = impl->crowd->getAgent(it->second.crowdIndex);
    if (!ag || !ag->active) {
        return 0.0f;
    }
    const glm::vec3 cur(ag->npos[0], ag->npos[1], ag->npos[2]);
    std::vector<glm::vec3> waypoints;
    if (FindPath(cur, it->second.targetPos, waypoints) && waypoints.size() >= 2) {
        float total = 0.0f;
        for (std::size_t i = 1; i < waypoints.size(); ++i) {
            total += glm::length(waypoints[i] - waypoints[i - 1]);
        }
        return total;
    }
    return glm::length(it->second.targetPos - cur);
}

glm::vec3 NavMeshWorld::AgentVelocity(std::uint32_t objectId) const {
    if (!impl->crowd) return glm::vec3(0.0f);
    const auto it = impl->agents.find(objectId);
    if (it == impl->agents.end() || it->second.crowdIndex < 0 || it->second.frozen) {
        return glm::vec3(0.0f);
    }
    const dtCrowdAgent* ag = impl->crowd->getAgent(it->second.crowdIndex);
    if (!ag || !ag->active) {
        return glm::vec3(0.0f);
    }
    return glm::vec3(ag->vel[0], ag->vel[1], ag->vel[2]);
}

const std::vector<std::pair<glm::vec3, glm::vec3>>& NavMeshWorld::DebugEdges() const {
    return impl->debugEdges;
}

void NavMeshWorld::DrawDebugOverlay(const glm::vec3& color) const {
    const Color c{color.x, color.y, color.z, 1.0f};
    for (const auto& edge : impl->debugEdges) {
        Debug::DrawLine(Vector3(edge.first), Vector3(edge.second), c, 0.0f, true);
    }
}

namespace NavMesh {

void Bind(NavMeshWorld* world, Scene* scene) {
    g_boundWorld = world;
    g_boundScene = scene;
}

void Unbind() {
    g_boundWorld = nullptr;
    g_boundScene = nullptr;
}

bool HasNavMesh() {
    return g_boundWorld ? g_boundWorld->HasNavMesh() : false;
}

std::optional<glm::vec3> SamplePosition(const glm::vec3& position, float searchRadius) {
    return g_boundWorld ? g_boundWorld->SamplePosition(position, searchRadius) : std::nullopt;
}

bool FindPath(const glm::vec3& start, const glm::vec3& end, std::vector<glm::vec3>& outWaypoints) {
    return g_boundWorld ? g_boundWorld->FindPath(start, end, outWaypoints) : false;
}

bool Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHitPoint) {
    return g_boundWorld ? g_boundWorld->Raycast(start, end, outHitPoint) : false;
}

bool SetDestination(std::uint32_t objectId, const glm::vec3& target) {
    return g_boundWorld ? g_boundWorld->SetDestination(objectId, target) : false;
}

void Stop(std::uint32_t objectId) {
    if (g_boundWorld) {
        g_boundWorld->StopAgent(objectId);
    }
}

bool Warp(std::uint32_t objectId, const glm::vec3& position) {
    return (g_boundWorld && g_boundScene) ? g_boundWorld->WarpAgent(objectId, *g_boundScene, position) : false;
}

bool HasPath(std::uint32_t objectId) {
    return g_boundWorld ? g_boundWorld->HasPath(objectId) : false;
}

float RemainingDistance(std::uint32_t objectId) {
    return g_boundWorld ? g_boundWorld->RemainingDistance(objectId) : 0.0f;
}

glm::vec3 Velocity(std::uint32_t objectId) {
    return g_boundWorld ? g_boundWorld->AgentVelocity(objectId) : glm::vec3(0.0f);
}

} // namespace NavMesh
