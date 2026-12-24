#pragma once

#include "EngineExport.h"
#include "Vector3.h"

#include <cstddef>
#include <cstdint>

class DestructionWorld;

// Event payloads delivered to Component::OnEvent("Destruction.Fractured" / "Destruction.ChunkDetached")
struct DestructionFractureEvent
{
    std::uint32_t sourceObjectId = 0;
    std::uint32_t chunkCount = 0;
    std::uint32_t detachedCount = 0;
    Vector3 impactPoint;
};

struct DestructionChunkDetachedEvent
{
    std::uint32_t sourceObjectId = 0;
    std::uint32_t chunkObjectId = 0;
    std::uint32_t chunkIndex = 0;
};

// Static C++ gameplay script facade bound during Play in ZealEditor and ZealPlayer.
namespace Destruction
{
    ENGINE_API void Bind(DestructionWorld* world);
    ENGINE_API void Unbind();

    ENGINE_API void ApplyImpact(std::uint32_t objectId, const Vector3& worldPoint,
                                const Vector3& impulse, float radius = 0.75f);
    ENGINE_API void ApplyExplosion(const Vector3& center, float radius, float impulse);
    ENGINE_API void FractureObject(std::uint32_t objectId);
    ENGINE_API bool IsFractured(std::uint32_t objectId);
    ENGINE_API std::size_t ActiveDebrisCount();
    ENGINE_API void SetMaxActiveDebris(int maxDebris);
    ENGINE_API int GetMaxActiveDebris();
}

#ifndef ZEAL_SCRIPT_MODULE
#include "Mesh.h"
#include "Scene.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class AssetManager;
class PhysicsWorld;
class ScriptRunner;

struct VoronoiFractureSettings
{
    int chunks = 24;
    int seed = 1337;
    std::uint32_t anchor = AnchorBottom;
    float density = 50.0f;
    float internalStrength = 100.0f;
    float colliderShrink = 0.99f;

    // Optional impact clustering in local mesh space (produces finer shards around impact)
    bool useImpactCluster = false;
    glm::vec3 impactPointLocal{ 0.0f };
    float impactClusterRadius = 0.0f;
};

struct FractureSupportEdge
{
    std::uint32_t chunkA = 0;
    std::uint32_t chunkB = 0;
    float sharedArea = 0.0f;
    glm::vec3 contactCenter{ 0.0f };
    float strength = 100.0f;
};

struct FractureChunkData
{
    std::uint32_t chunkIndex = 0;
    glm::vec3 centroid{ 0.0f }; // Local-space center of mass relative to source object
    float volume = 0.0f;
    float mass = 1.0f;
    bool anchored = false;
    MeshAsset mesh; // Recentered at (0,0,0); submesh 0 = Outside, submesh 1 = Inside
    std::vector<glm::vec3> colliderPoints; // Shrunken by colliderShrink around (0,0,0)
};

// Pre-computed or runtime Voronoi fracture asset (.zealfracture)
struct FractureAsset
{
    // Zero for native boxes and legacy assets. Mesh bakes include geometry and settings.
    std::uint64_t meshSignature = 0;
    std::uint32_t insideSlot = 1;
    glm::vec3 sourceBoundsMin{ -0.5f };
    glm::vec3 sourceBoundsMax{ 0.5f };
    std::vector<FractureChunkData> chunks;
    std::vector<FractureSupportEdge> supportEdges;

    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static FractureAsset Load(const std::filesystem::path& path);
};

// Native C++17 3D Voronoi half-space clipper (parallelized via Zeal::JobSystem::ParallelFor).
class VoronoiFracturer
{
public:
    VoronoiFracturer() = delete;

    // Fractures an axis-aligned box [boundsMin, boundsMax] in local space into N convex Voronoi cells.
    ENGINE_API static FractureAsset FractureBox(const glm::vec3& boundsMin,
                                                const glm::vec3& boundsMax,
                                                const VoronoiFractureSettings& settings);

    // NVIDIA Blast authoring on the closed LOD0 surface. Invalid input returns an empty asset.
    ENGINE_API static FractureAsset FractureMesh(const MeshAsset& sourceMesh,
                                                 const VoronoiFractureSettings& settings);
    static std::uint64_t MeshSignature(const MeshAsset& mesh, const VoronoiFractureSettings& settings);
};

// Runtime Support Graph + Atomic Swap + Debris Manager (DEC03: pure Support Graph, zero FixedJoints).
class DestructionWorld
{
public:
    ENGINE_API DestructionWorld();
    ENGINE_API ~DestructionWorld();

    DestructionWorld(const DestructionWorld&) = delete;
    DestructionWorld& operator=(const DestructionWorld&) = delete;

    ENGINE_API void BindPhysics(PhysicsWorld* physicsWorld);
    ENGINE_API void Clear(AssetManager* assets = nullptr);

    // Pre-warms baked or procedural fracture caches for active DestructibleComponents in the scene.
    ENGINE_API void PrepareScene(const Scene& scene, AssetManager& assets);

    // Queues an impact/explosion or immediate fracture to be swapped atomically at the physics step boundary.
    ENGINE_API void QueueImpact(std::uint32_t objectId, const Vector3& worldPoint,
                                const Vector3& impulse, float radius = 0.75f);
    ENGINE_API void QueueExplosion(const Vector3& center, float radius, float impulse);
    ENGINE_API void QueueFracture(std::uint32_t objectId);

    // Executes queued atomic swaps, updates Support Graph BFS, and enforces debris lifetime/budget.
    ENGINE_API void Step(Scene& scene,
                         PhysicsWorld& physicsWorld,
                         AssetManager& assets,
                         float dt,
                         ScriptRunner* runner = nullptr);

    ENGINE_API bool IsFractured(std::uint32_t objectId) const;
    ENGINE_API std::size_t ActiveFractureCount() const;
    ENGINE_API std::size_t ActiveDebrisCount() const;
    ENGINE_API void SetMaxActiveDebris(int maxDebris);
    ENGINE_API int GetMaxActiveDebris() const;
    ENGINE_API std::size_t SupportedChunkCount(std::uint32_t sourceObjectId) const;
    ENGINE_API std::size_t DetachedChunkCount(std::uint32_t sourceObjectId) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
#endif // !ZEAL_SCRIPT_MODULE
