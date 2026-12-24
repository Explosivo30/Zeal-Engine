#pragma once

#include "EngineExport.h"
#include "Vector3.h"

#include <cstddef>
#include <cstdint>

class ClothWorld;

// Event payload delivered to Component::OnEvent("Cloth.Torn", const ClothTearEvent*)
struct ClothTearEvent
{
    std::uint32_t objectId = 0;
    int tearCount = 0;
    Vector3 worldPoint;
};

// Static C++ gameplay script facade bound during Play in ZealEditor and ZealPlayer.
namespace Cloth
{
    ENGINE_API void Bind(ClothWorld* world);
    ENGINE_API void Unbind();

    ENGINE_API bool TryBeginGrab(std::uint32_t objectId,
                                 const Vector3& rayOrigin,
                                 const Vector3& rayDirection,
                                 Vector3& outAnchor);
    ENGINE_API void MoveGrab(std::uint32_t objectId, const Vector3& worldTarget);
    ENGINE_API void EndGrab(std::uint32_t objectId);
    ENGINE_API void AddImpulse(std::uint32_t objectId,
                               const Vector3& worldPoint,
                               const Vector3& impulse,
                               float radius = 0.5f);
    ENGINE_API void SetWind(std::uint32_t objectId, const Vector3& wind, float turbulence = 0.35f);
    ENGINE_API int GetTearCount(std::uint32_t objectId);
}

#ifndef ZEAL_SCRIPT_MODULE
#include "Mesh.h"
#include "Scene.h"

#include <memory>

class AssetManager;
class ScriptRunner;

// Multithreaded PBD Cloth simulation world (§13 / PR06) with Graph Coloring, scene collisions,
// topological tearing, Selective Time integration, and double-buffered dynamic GPU mesh updates.
class ClothWorld
{
public:
    ENGINE_API ClothWorld();
    ENGINE_API ~ClothWorld();

    ClothWorld(const ClothWorld&) = delete;
    ClothWorld& operator=(const ClothWorld&) = delete;

    ENGINE_API void Clear(AssetManager* assets = nullptr);
    ENGINE_API void PrepareScene(Scene& scene, AssetManager& assets);
    ENGINE_API void Step(Scene& scene,
                         AssetManager& assets,
                         float dt,
                         ScriptRunner* runner = nullptr);

    ENGINE_API bool TryBeginGrab(std::uint32_t objectId,
                                 const Vector3& rayOrigin,
                                 const Vector3& rayDirection,
                                 Vector3& outAnchor);
    ENGINE_API void MoveGrab(std::uint32_t objectId, const Vector3& worldTarget);
    ENGINE_API void EndGrab(std::uint32_t objectId);
    ENGINE_API void AddImpulse(std::uint32_t objectId,
                               const Vector3& worldPoint,
                               const Vector3& impulse,
                               float radius = 0.5f);
    ENGINE_API void SetWind(std::uint32_t objectId, const Vector3& wind, float turbulence = 0.35f);

    ENGINE_API void SetSingleThreaded(bool singleThreaded);
    ENGINE_API bool IsSingleThreaded() const;

    ENGINE_API std::size_t InstanceCount() const;
    ENGINE_API int GetTearCount(std::uint32_t objectId) const;
    ENGINE_API std::size_t GetParticleCount(std::uint32_t objectId) const;
    ENGINE_API std::size_t GetSpringColorCount(std::uint32_t objectId) const;
    ENGINE_API bool ValidateColoring(std::uint32_t objectId) const;
    ENGINE_API Vector3 GetParticleWorldPosition(std::uint32_t objectId, std::size_t particleIndex) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
#endif // !ZEAL_SCRIPT_MODULE
