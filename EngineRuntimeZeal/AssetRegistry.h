#pragma once

#include "EngineExport.h"

#include <filesystem>
#include <string>
#include <unordered_map>

//Maps 128 bit asset GUID (strored in .meta file)

class AssetRegistry
{
public:
    ENGINE_API static std::string GenerateGuid();
    ENGINE_API static bool IsValidGuid(const std::string& text);
    ENGINE_API static std::filesystem::path MetaPathFor(const std::filesystem::path& assetPath);

    // Loads or creates <asset>.meta and registers the guid <-> key mapping
    ENGINE_API std::string EnsureMetaAndRegister(const std::string& key, const std::filesystem::path& fullPath);

    ENGINE_API std::string FindKey(const std::string& guid) const;
    ENGINE_API std::string FindGuid(const std::string& key) const;

    // Accepts either a GUID ("<32hex>" or "guid:<32hex>") or a legacy relative key
    ENGINE_API std::string ResolveKey(const std::string& keyOrGuid) const;

    ENGINE_API void Clear();

private:
    std::unordered_map<std::string, std::string> guidToKey;
    std::unordered_map<std::string, std::string> keyToGuid;
};