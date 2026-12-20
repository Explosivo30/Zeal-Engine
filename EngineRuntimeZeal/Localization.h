#pragma once

#include "EngineExport.h"

#include <filesystem>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <vector>

// UTF-8 string localization table supporting JSON (flat/nested) and multi-language CSV files
class LocalizationTable {
public:
    ENGINE_API bool LoadJsonFile(const std::string& languageCode, const std::filesystem::path& path);
    ENGINE_API bool LoadJsonString(const std::string& languageCode, const std::string& jsonText);

    // Loads a multi-language CSV with header row: key,en,es,... (RFC-4180 quoted fields supported)
    ENGINE_API bool LoadCsvFile(const std::filesystem::path& path);
    ENGINE_API bool LoadCsvString(const std::string& csvText);

    // Scans a folder (e.g. Assets/Localization) and loads every .json (<lang>.json) and .csv file
    ENGINE_API int LoadDirectory(const std::filesystem::path& directory);

    ENGINE_API void SetEntry(const std::string& languageCode, const std::string& key, const std::string& value);
    ENGINE_API void Clear();

    ENGINE_API void SetLanguage(const std::string& languageCode);
    ENGINE_API const std::string& GetLanguage() const { return activeLanguage; }
    ENGINE_API void SetFallbackLanguage(const std::string& languageCode);
    ENGINE_API const std::string& GetFallbackLanguage() const { return fallbackLanguage; }

    ENGINE_API std::vector<std::string> AvailableLanguages() const;
    ENGINE_API bool HasKey(const std::string& key) const;

    // Resolves active language -> fallback language -> raw key if missing
    ENGINE_API std::string Get(const std::string& key) const;
    ENGINE_API std::string Format(const std::string& key, const std::vector<std::string>& args) const;

private:
    static std::string NormalizeLanguageCode(std::string code);

    std::string activeLanguage = "en";
    std::string fallbackLanguage = "en";
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> tables;
};

// Runtime script facade bound to the active game LocalizationTable
namespace Loc {
    ENGINE_API void Bind(LocalizationTable* table);
    ENGINE_API void Unbind();
    ENGINE_API LocalizationTable* ActiveTable();

    ENGINE_API void SetLanguage(const std::string& languageCode);
    ENGINE_API std::string GetLanguage();
    ENGINE_API std::vector<std::string> AvailableLanguages();

    ENGINE_API std::string Get(const std::string& key);
    ENGINE_API std::string Format(const std::string& key, std::initializer_list<std::string> args);
}
