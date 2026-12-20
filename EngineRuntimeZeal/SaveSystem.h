#pragma once

#include "EngineExport.h"
#include "Vector2.h"
#include "Vector3.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

class AudioEngine;
class InputState;

enum class WindowMode : int {
    Windowed = 0,
    Borderless = 1,
    Fullscreen = 2
};

struct DisplayResolution {
    int width = 1280;
    int height = 720;
    int refreshRate = 60;
};

using VideoSettingsHandler = void (*)(const struct GameSettings& settings, void* userData);
using ResolutionsQueryHandler = std::vector<DisplayResolution> (*)(void* userData);

using SaveValue = std::variant<int, float, bool, std::string, Vector2, Vector3>;

// Portable user settings persisted independently from save slots
struct GameSettings {
    int windowWidth = 1920;
    int windowHeight = 1080;
    WindowMode windowMode = WindowMode::Windowed;
    bool fullscreen = false;
    bool vsync = true;
    float fov = 60.0f;
    int qualityPreset = 2; // 0 Low, 1 Medium, 2 High, 3 Ultra
    float renderScale = 1.0f;

    float masterVolume = 1.0f;
    float sfxVolume = 1.0f;
    float musicVolume = 0.8f;
    float voiceVolume = 1.0f;

    float mouseSensitivity = 0.16f;
    bool invertY = false;
    std::string language = "en";
    std::map<std::string, std::string> keyBindings;
};

struct SaveSlotInfo {
    std::string slotName;
    std::string sceneKey;
    std::string summary;
    std::int64_t timestampUnix = 0;
    int version = 1;
};

// Typed key-value payload stored in a save slot file
class SaveData {
public:
    std::string sceneKey;
    std::string summary;
    std::int64_t timestampUnix = 0;
    int version = 1;

    ENGINE_API void SetInt(const std::string& key, int value);
    ENGINE_API void SetFloat(const std::string& key, float value);
    ENGINE_API void SetBool(const std::string& key, bool value);
    ENGINE_API void SetString(const std::string& key, const std::string& value);
    ENGINE_API void SetVector2(const std::string& key, const Vector2& value);
    ENGINE_API void SetVector3(const std::string& key, const Vector3& value);

    ENGINE_API int GetInt(const std::string& key, int fallback = 0) const;
    ENGINE_API float GetFloat(const std::string& key, float fallback = 0.0f) const;
    ENGINE_API bool GetBool(const std::string& key, bool fallback = false) const;
    ENGINE_API std::string GetString(const std::string& key, const std::string& fallback = {}) const;
    ENGINE_API Vector2 GetVector2(const std::string& key, const Vector2& fallback = {}) const;
    ENGINE_API Vector3 GetVector3(const std::string& key, const Vector3& fallback = {}) const;

    ENGINE_API bool HasKey(const std::string& key) const;
    ENGINE_API void Remove(const std::string& key);
    ENGINE_API void Clear();

    const std::map<std::string, SaveValue>& Entries() const { return entries; }

private:
    std::map<std::string, SaveValue> entries;
};

// Manages atomic save slots and settings files under a root directory
class SaveStore {
public:
    ENGINE_API explicit SaveStore(std::filesystem::path rootDirectory);

    ENGINE_API bool SaveSlot(const std::string& slotName, const SaveData& data) const;
    ENGINE_API std::optional<SaveData> LoadSlot(const std::string& slotName) const;
    ENGINE_API bool HasSlot(const std::string& slotName) const;
    ENGINE_API bool DeleteSlot(const std::string& slotName) const;
    ENGINE_API std::vector<SaveSlotInfo> ListSlots() const;

    ENGINE_API bool SaveSettings(const GameSettings& settings) const;
    ENGINE_API GameSettings LoadSettings() const;
    ENGINE_API void ApplyAudioSettings(const GameSettings& settings, AudioEngine* audio) const;

    ENGINE_API std::filesystem::path SlotFilePath(const std::string& slotName) const;
    ENGINE_API std::filesystem::path SettingsFilePath() const;
    const std::filesystem::path& RootDirectory() const { return rootDirectory; }

private:
    std::filesystem::path rootDirectory;
};

// Runtime script facade bound to the active game save store and audio engine
namespace SaveSystem {
    ENGINE_API void Bind(SaveStore* store, AudioEngine* audio = nullptr, InputState* input = nullptr);
    ENGINE_API void SetVideoHandler(VideoSettingsHandler applyFn,
                                    ResolutionsQueryHandler resolutionsFn,
                                    void* userData = nullptr);
    ENGINE_API void Unbind();

    ENGINE_API bool SaveSlot(const std::string& slotName, const SaveData& data);
    ENGINE_API std::optional<SaveData> LoadSlot(const std::string& slotName);
    ENGINE_API bool HasSlot(const std::string& slotName);
    ENGINE_API bool DeleteSlot(const std::string& slotName);
    ENGINE_API std::vector<SaveSlotInfo> ListSlots();

    ENGINE_API GameSettings LoadSettings();
    ENGINE_API bool SaveSettings(const GameSettings& settings);
    ENGINE_API const GameSettings& ActiveSettings();
    ENGINE_API void ApplySettings(const GameSettings& settings);
    ENGINE_API std::vector<DisplayResolution> GetAvailableResolutions();
}
