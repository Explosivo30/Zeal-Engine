#pragma once

#include <cstdint>
#include <map>
#include <string>

// Links a GameObject to its source .prefab asset and tracks per-field instance overrides
struct PrefabInstanceData {
    std::string prefabGuid;
    std::uint32_t sourceObjectId = 0;
    std::uint32_t instanceRootId = 0;
    bool isRoot = false;

    // Outer prefab ownership when this node belongs to a nested prefab inside a parent prefab
    std::string outerPrefabGuid;
    std::uint32_t outerSourceObjectId = 0;
    std::uint32_t outerInstanceRootId = 0;

    // Per-field JSON overrides captured on this node (field key -> JSON value)
    std::map<std::string, std::string> overrides;
};
