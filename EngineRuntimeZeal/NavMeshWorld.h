#pragma once

#include "EngineExport.h"
#include "NavMeshComponents.h"

#include <glm.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class AssetManager;
class Scene;

struct NavMeshBakeStats {
    int polygonCount = 0;
    int vertexCount = 0;
    int triangleInputCount = 0;
    bool valid = false;
};

// Encapsulates Recast/Detour/DetourCrowd navigation, pathfinding, and agent steering
class NavMeshWorld {
public:
    ENGINE_API NavMeshWorld();
    ENGINE_API ~NavMeshWorld();

    NavMeshWorld(const NavMeshWorld&) = delete;
    NavMeshWorld& operator=(const NavMeshWorld&) = delete;

    // Bakes a walkable NavMesh from all static scene meshes/colliders
    ENGINE_API bool BakeFromScene(const Scene& scene, AssetManager* assets, const NavMeshSurfaceComponent& settings);

    // Low-level bake from raw world-space triangles (useful for procedural geometry and tests)
    ENGINE_API bool BakeFromTriangles(const std::vector<glm::vec3>& vertices,
                                      const std::vector<int>& indices,
                                      const NavMeshSurfaceComponent& settings);

    ENGINE_API void Clear();
    ENGINE_API bool HasNavMesh() const;
    ENGINE_API NavMeshBakeStats Stats() const;

    // Atomic binary persistence (.zealnav) so Play and ZealPlayer load without re-baking
    ENGINE_API bool SaveToFile(const std::filesystem::path& path) const;
    ENGINE_API bool LoadFromFile(const std::filesystem::path& path);

    // Pathfinding and spatial queries on the baked NavMesh
    ENGINE_API std::optional<glm::vec3> SamplePosition(const glm::vec3& position, float searchRadius = 2.0f) const;
    ENGINE_API bool FindPath(const glm::vec3& start, const glm::vec3& end, std::vector<glm::vec3>& outWaypoints) const;
    ENGINE_API bool Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHitPoint = nullptr) const;

    // Runtime agent simulation and DetourCrowd steering (respects per-agent TimeChannel)
    ENGINE_API void ResetAgents();
    ENGINE_API void UpdateAgents(Scene& scene, float rawDeltaTime);

    ENGINE_API bool SetDestination(std::uint32_t objectId, const glm::vec3& target);
    ENGINE_API void StopAgent(std::uint32_t objectId);
    ENGINE_API bool WarpAgent(std::uint32_t objectId, Scene& scene, const glm::vec3& position);
    ENGINE_API bool HasPath(std::uint32_t objectId) const;
    ENGINE_API float RemainingDistance(std::uint32_t objectId) const;
    ENGINE_API glm::vec3 AgentVelocity(std::uint32_t objectId) const;

    // Cached NavMesh polygon edges for viewport visualization via Debug::DrawLine
    ENGINE_API const std::vector<std::pair<glm::vec3, glm::vec3>>& DebugEdges() const;
    ENGINE_API void DrawDebugOverlay(const glm::vec3& color = {0.18f, 0.78f, 0.96f}) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Runtime script facade bound to the active Play scene and NavMeshWorld
namespace NavMesh {
    ENGINE_API void Bind(NavMeshWorld* world, Scene* scene);
    ENGINE_API void Unbind();

    ENGINE_API bool HasNavMesh();
    ENGINE_API std::optional<glm::vec3> SamplePosition(const glm::vec3& position, float searchRadius = 2.0f);
    ENGINE_API bool FindPath(const glm::vec3& start, const glm::vec3& end, std::vector<glm::vec3>& outWaypoints);
    ENGINE_API bool Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHitPoint = nullptr);

    ENGINE_API bool SetDestination(std::uint32_t objectId, const glm::vec3& target);
    ENGINE_API void Stop(std::uint32_t objectId);
    ENGINE_API bool Warp(std::uint32_t objectId, const glm::vec3& position);
    ENGINE_API bool HasPath(std::uint32_t objectId);
    ENGINE_API float RemainingDistance(std::uint32_t objectId);
    ENGINE_API glm::vec3 Velocity(std::uint32_t objectId);
}
