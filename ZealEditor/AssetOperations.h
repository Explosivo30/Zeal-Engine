#pragma once

#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <filesystem>
#include <string>
#include <vector>

namespace AssetOperations {

struct ImportSummary {
    int importedCount = 0;
    int skippedCount = 0;
    std::vector<std::string> importedRelPaths;
    std::vector<std::string> errors;
};

// Routes external OS-dropped files into Assets/{Models,Textures,Materials,Prefabs,Scenes} or Scripts/
ImportSummary ImportExternalFiles(const std::filesystem::path& projectRoot,
                                  const std::vector<std::filesystem::path>& sourcePaths);

// Renames an asset on disk AND its .zref GUID sidecar so scene/material GUID references stay intact
bool RenameAssetPreservingGuid(const std::filesystem::path& projectRoot,
                               const std::string& oldKey,
                               const std::string& newStem,
                               std::string& outNewKey,
                               std::string& outError);

// Duplicates an asset file without copying its .zref sidecar so the copy receives a fresh GUID
bool DuplicateAssetFile(const std::filesystem::path& projectRoot,
                        const std::string& key,
                        std::string& outNewKey,
                        std::string& outError);

// Deletes an asset file and its .zref sidecar
bool DeleteAssetFile(const std::filesystem::path& projectRoot,
                     const std::string& key,
                     std::string& outError);

// Creates a new .zealmat material file with a unique filename inside Assets/Materials
bool CreateMaterialFile(const std::filesystem::path& projectRoot,
                        const std::string& baseName,
                        std::string& outRelKey,
                        std::string& outError);

// Creates a new starter scene (Directional Light + Ground + Main Camera) inside Assets/Scenes
bool CreateTemplateSceneFile(const std::filesystem::path& projectRoot,
                             const std::string& baseName,
                             std::string& outRelKey,
                             std::string& outError);

// Creates a new folder under Assets/
bool CreateAssetFolder(const std::filesystem::path& projectRoot,
                       const std::string& folderName,
                       std::string& outError);

// Matches Unity-style search queries supporting type tokens like "t:material", "t:mesh", "t:texture", "t:script"
bool MatchesAssetQuery(const AssetEntry& entry, const std::string& query);

// Builds a clean starter Scene with sun light, floor, and main camera
Scene CreateStarterScene();

} // namespace AssetOperations
