#pragma once

#include "EngineExport.h"

#include <filesystem>
#include <string>
#include <vector>

// Unity-style persistent key-value preferences and quick game progress storage (atomic JSON)
class PlayerPrefs {
public:
    PlayerPrefs() = delete;

    // Binds backing file (called automatically by SaveSystem::Bind) and loads existing keys
    ENGINE_API static void Bind(const std::filesystem::path& filePath);
    ENGINE_API static void Unbind();
    ENGINE_API static std::filesystem::path FilePath();

    ENGINE_API static void SetInt(const std::string& key, int value);
    ENGINE_API static void SetFloat(const std::string& key, float value);
    ENGINE_API static void SetBool(const std::string& key, bool value);
    ENGINE_API static void SetString(const std::string& key, const std::string& value);

    ENGINE_API static int GetInt(const std::string& key, int defaultValue = 0);
    ENGINE_API static float GetFloat(const std::string& key, float defaultValue = 0.0f);
    ENGINE_API static bool GetBool(const std::string& key, bool defaultValue = false);
    ENGINE_API static std::string GetString(const std::string& key, const std::string& defaultValue = {});

    ENGINE_API static bool HasKey(const std::string& key);
    ENGINE_API static void DeleteKey(const std::string& key);
    ENGINE_API static void DeleteAll();
    ENGINE_API static std::vector<std::string> Keys();

    ENGINE_API static bool Save();
    ENGINE_API static bool Reload();
};
