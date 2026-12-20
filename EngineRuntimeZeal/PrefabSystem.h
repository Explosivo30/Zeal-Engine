#pragma once

#include "EngineExport.h"
#include "PrefabData.h"

#include <glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

class AssetManager;
class Scene;
struct GameObject;

struct PrefabFieldOverride {
    std::uint32_t objectId = 0;
    std::string objectName;
    std::string fieldKey;
    std::string prefabValueJson;
    std::string instanceValueJson;
};

// Manages linked prefab instances, field overrides, Apply/Revert/Unpack, and nested prefabs
class PrefabSystem {
public:
    // Instantiates a prefab as a linked instance, recursively resolving any nested prefabs
    ENGINE_API static std::uint32_t InstantiateLinked(Scene& scene,
                                                      const AssetManager& assets,
                                                      const std::string& prefabKeyOrGuid,
                                                      const glm::vec3& position,
                                                      std::uint32_t parentId = 0);

    // Saves a scene subtree as a .prefab asset and links the live subtree to that asset GUID
    ENGINE_API static bool SaveAndLinkPrefab(Scene& scene,
                                             AssetManager& assets,
                                             std::uint32_t rootId,
                                             const std::filesystem::path& path);

    // Returns the owning prefab instance root for any object in a linked subtree (or 0 if plain)
    ENGINE_API static std::uint32_t FindInstanceRoot(const Scene& scene, std::uint32_t objectId);

    // Computes live per-field diffs against the source .prefab asset and syncs each node's override map
    ENGINE_API static std::vector<PrefabFieldOverride> ComputeOverrides(Scene& scene,
                                                                        const AssetManager& assets,
                                                                        std::uint32_t instanceRootId);

    // Writes live instance edits back to the .prefab file and propagates updates to sibling instances
    ENGINE_API static bool ApplyInstance(Scene& scene,
                                         const AssetManager& assets,
                                         std::uint32_t instanceRootId,
                                         std::vector<std::uint32_t>* outAffectedIds = nullptr);

    // Reverts all overrides on a linked prefab instance back to its source .prefab values
    ENGINE_API static bool RevertInstance(Scene& scene,
                                          const AssetManager& assets,
                                          std::uint32_t instanceRootId,
                                          std::vector<std::uint32_t>* outAffectedIds = nullptr);

    // Reverts a single overridden field key on a linked instance node
    ENGINE_API static bool RevertField(Scene& scene,
                                       const AssetManager& assets,
                                       std::uint32_t objectId,
                                       const std::string& fieldKey);

    // Breaks the prefab link (completely=false promotes nested prefabs; completely=true strips all links)
    ENGINE_API static bool UnpackInstance(Scene& scene,
                                          std::uint32_t instanceRootId,
                                          bool completely = false,
                                          std::vector<std::uint32_t>* outAffectedIds = nullptr);

    // Refreshes all linked instances of prefabKeyOrGuid in scene while preserving each instance's overrides
    ENGINE_API static std::size_t PropagatePrefabChanges(Scene& scene,
                                                         const AssetManager& assets,
                                                         const std::string& prefabKeyOrGuid,
                                                         std::uint32_t skipInstanceRootId = 0,
                                                         std::vector<std::uint32_t>* outAffectedIds = nullptr);
};
