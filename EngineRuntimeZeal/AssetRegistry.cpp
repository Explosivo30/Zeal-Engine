#include "AssetRegistry.h"
#include "Platform.h"
#include "Debug.h"
#include <json.hpp>

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>

std::string AssetRegistry::GenerateGuid()
{
    static std::mt19937_64 rng(std::random_device{}());

    const std::uint64_t high = rng();
    const std::uint64_t low = rng();

    std::ostringstream out;
    out << std::hex << std::nouppercase << std::setfill('0')
        << std::setw(16) << high
        << std::setw(16) << low;

    return out.str();
}

bool AssetRegistry::IsValidGuid(const std::string& text)
{
    if (text.size() != 32)
    {
        return false;
    }

    for (std::size_t i = 0; i < text.size(); i++)
    {
        const char c = text[i];
        const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!isHex)
        {
            return false;
        }
    }

    return true;
}

std::filesystem::path AssetRegistry::MetaPathFor(const std::filesystem::path& assetPath)
{
    std::filesystem::path sidecar = assetPath;
    sidecar += ".zref";
    return sidecar;
}

std::string AssetRegistry::EnsureMetaAndRegister(const std::string& key, const std::filesystem::path& fullPath)
{
    const std::filesystem::path metaPath = MetaPathFor(fullPath);
    std::string guid;

    // Try reading existing .zref sidecar
    if (std::filesystem::is_regular_file(metaPath))
    {
        try
        {
            std::ifstream in(metaPath);
            if (in)
            {
                const nlohmann::json data = nlohmann::json::parse(in);
                const std::string candidate = data.value("guid", std::string());
                const std::unordered_map<std::string, std::string>::const_iterator existing = guidToKey.find(candidate);

                // Ignore duplicate GUIDs if a file and its .zref were copy-pasted
                if (IsValidGuid(candidate) && (existing == guidToKey.end() || existing->second == key))
                {
                    guid = candidate;
                }
            }
        }
        catch(const std::exception & e)
        {
            guid.clear();
           Debug::LogWarning((std::string("Corrupt .zref file, regenerating GUID: ") + e.what()).c_str());
        }
    }

    // Generate a fresh GUID if missing, corrupt, or duplicated
    if (guid.empty())
    {
        do
        {
            guid = GenerateGuid();
        }
        while (guidToKey.find(guid) != guidToKey.end());

        const nlohmann::json data = {
            { "version", 1 },
            { "guid", guid }
        };
        try
        {
            Zeal::Platform::WriteFileAtomic(metaPath, data.dump(2) + "\n");
        }
        catch (const std::exception& e)
        {
            // Packaged games in read-only directories (e.g. Program Files / Steam) must still start.
            Debug::LogWarning((std::string("AssetRegistry: could not write .zref (read-only?): ") + e.what()).c_str());
        }
    }

    guidToKey[guid] = key;
    keyToGuid[key] = guid;
    return guid;
}

std::string AssetRegistry::FindKey(const std::string& guid) const
{
    const std::unordered_map<std::string, std::string>::const_iterator it = guidToKey.find(guid);
    if (it == guidToKey.end())
    {
        return std::string();
    }
    return it->second;
}

std::string AssetRegistry::FindGuid(const std::string& key) const
{
    const std::unordered_map<std::string, std::string>::const_iterator it = keyToGuid.find(key);
    if (it == keyToGuid.end())
    {
        return std::string();
    }
    return it->second;
}

std::string AssetRegistry::ResolveKey(const std::string& keyOrGuid) const
{
    // Support explicit "guid:<32hex>" prefix
    if (keyOrGuid.rfind("guid:", 0) == 0)
    {
        const std::string resolved = FindKey(keyOrGuid.substr(5));
        if (!resolved.empty())
        {
            return resolved;
        }
        return keyOrGuid;
    }

    // Support raw 32-char hex GUID
    if (IsValidGuid(keyOrGuid))
    {
        const std::string resolved = FindKey(keyOrGuid);
        if (!resolved.empty())
        {
            return resolved;
        }
    }

    // Legacy relative path or builtin key
    return keyOrGuid;
}

void AssetRegistry::Clear()
{
    guidToKey.clear();
    keyToGuid.clear();
}
