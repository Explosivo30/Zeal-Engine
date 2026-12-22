#include "ZealConstants.h"
#include "SaveSystem.h"

#include "Audio.h"
#include "InputState.h"
#include "Localization.h"
#include "Platform.h"
#include "PlayerPrefs.h"

#include <json.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

namespace {

using Json = nlohmann::json;

SaveStore* g_activeStore = nullptr;
AudioEngine* g_activeAudio = nullptr;
InputState* g_activeInput = nullptr;
VideoSettingsHandler g_videoApplyFn = nullptr;
ResolutionsQueryHandler g_resolutionsFn = nullptr;
void* g_videoUserData = nullptr;
GameSettings g_activeSettings{};

const char* WindowModeToString(WindowMode mode) {
    switch (mode) {
    case WindowMode::Borderless: return "borderless";
    case WindowMode::Fullscreen: return "fullscreen";
    case WindowMode::Windowed:   return "windowed";
    }
    return "windowed";
}

WindowMode ParseWindowMode(const std::string& text, bool legacyFullscreen) {
    if (text == "borderless") return WindowMode::Borderless;
    if (text == "fullscreen") return WindowMode::Fullscreen;
    if (text == "windowed") return WindowMode::Windowed;
    return legacyFullscreen ? WindowMode::Fullscreen : WindowMode::Windowed;
}

void ApplyRuntimeSideEffects(const GameSettings& settings) {
    if (g_activeStore != nullptr) {
        g_activeStore->ApplyAudioSettings(settings, g_activeAudio);
    } else if (g_activeAudio != nullptr) {
        g_activeAudio->SetBusVolume(AudioBus::Master, settings.masterVolume);
        g_activeAudio->SetBusVolume(AudioBus::SFX, settings.sfxVolume);
        g_activeAudio->SetBusVolume(AudioBus::Music, settings.musicVolume);
        g_activeAudio->SetBusVolume(AudioBus::Voice, settings.voiceVolume);
    }
    if (g_activeInput != nullptr && !settings.keyBindings.empty()) {
        g_activeInput->ApplyBindings(settings.keyBindings);
    }
    if (!settings.language.empty()) {
        Loc::SetLanguage(settings.language);
    }
    if (g_videoApplyFn != nullptr) {
        g_videoApplyFn(settings, g_videoUserData);
    }
}

std::string SanitizeSlotName(const std::string& slotName) {
    std::string clean;
    clean.reserve(slotName.size());
    for (unsigned char ch : slotName) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            clean.push_back(static_cast<char>(ch));
        }
    }
    return clean;
}

std::int64_t CurrentUnixSeconds() {
    const auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
}

Json EncodeSaveValue(const SaveValue& value) {
    if (std::holds_alternative<int>(value)) {
        return Json{{"type", "int"}, {"value", std::get<int>(value)}};
    }
    if (std::holds_alternative<float>(value)) {
        return Json{{"type", "float"}, {"value", std::get<float>(value)}};
    }
    if (std::holds_alternative<bool>(value)) {
        return Json{{"type", "bool"}, {"value", std::get<bool>(value)}};
    }
    if (std::holds_alternative<std::string>(value)) {
        return Json{{"type", "string"}, {"value", std::get<std::string>(value)}};
    }
    if (std::holds_alternative<Vector2>(value)) {
        const Vector2& v = std::get<Vector2>(value);
        return Json{{"type", "vec2"}, {"value", Json::array({v.x, v.y})}};
    }
    const Vector3& v = std::get<Vector3>(value);
    return Json{{"type", "vec3"}, {"value", Json::array({v.x, v.y, v.z})}};
}

std::optional<SaveValue> DecodeSaveValue(const Json& item) {
    if (!item.is_object() || !item.contains("type") || !item.contains("value")) {
        return std::nullopt;
    }
    try {
        const std::string type = item.value("type", std::string{});
        const Json& raw = item.at("value");
        if (type == "int" && raw.is_number_integer()) {
            return raw.get<int>();
        }
        if (type == "float" && raw.is_number()) {
            return raw.get<float>();
        }
        if (type == "bool" && raw.is_boolean()) {
            return raw.get<bool>();
        }
        if (type == "string" && raw.is_string()) {
            return raw.get<std::string>();
        }
        if (type == "vec2" && raw.is_array() && raw.size() >= 2 &&
            raw.at(0).is_number() && raw.at(1).is_number()) {
            return Vector2(raw.at(0).get<float>(), raw.at(1).get<float>());
        }
        if (type == "vec3" && raw.is_array() && raw.size() >= 3 &&
            raw.at(0).is_number() && raw.at(1).is_number() && raw.at(2).is_number()) {
            return Vector3(raw.at(0).get<float>(), raw.at(1).get<float>(), raw.at(2).get<float>());
        }
    } catch (...) {
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<Json> ReadJsonFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    try {
        Json parsed;
        in >> parsed;
        return parsed;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace

void SaveData::SetInt(const std::string& key, int value) {
    entries[key] = value;
}

void SaveData::SetFloat(const std::string& key, float value) {
    entries[key] = value;
}

void SaveData::SetBool(const std::string& key, bool value) {
    entries[key] = value;
}

void SaveData::SetString(const std::string& key, const std::string& value) {
    entries[key] = value;
}

void SaveData::SetVector2(const std::string& key, const Vector2& value) {
    entries[key] = value;
}

void SaveData::SetVector3(const std::string& key, const Vector3& value) {
    entries[key] = value;
}

int SaveData::GetInt(const std::string& key, int fallback) const {
    const auto it = entries.find(key);
    if (it != entries.end() && std::holds_alternative<int>(it->second)) {
        return std::get<int>(it->second);
    }
    return fallback;
}

float SaveData::GetFloat(const std::string& key, float fallback) const {
    const auto it = entries.find(key);
    if (it != entries.end() && std::holds_alternative<float>(it->second)) {
        return std::get<float>(it->second);
    }
    return fallback;
}

bool SaveData::GetBool(const std::string& key, bool fallback) const {
    const auto it = entries.find(key);
    if (it != entries.end() && std::holds_alternative<bool>(it->second)) {
        return std::get<bool>(it->second);
    }
    return fallback;
}

std::string SaveData::GetString(const std::string& key, const std::string& fallback) const {
    const auto it = entries.find(key);
    if (it != entries.end() && std::holds_alternative<std::string>(it->second)) {
        return std::get<std::string>(it->second);
    }
    return fallback;
}

Vector2 SaveData::GetVector2(const std::string& key, const Vector2& fallback) const {
    const auto it = entries.find(key);
    if (it != entries.end() && std::holds_alternative<Vector2>(it->second)) {
        return std::get<Vector2>(it->second);
    }
    return fallback;
}

Vector3 SaveData::GetVector3(const std::string& key, const Vector3& fallback) const {
    const auto it = entries.find(key);
    if (it != entries.end() && std::holds_alternative<Vector3>(it->second)) {
        return std::get<Vector3>(it->second);
    }
    return fallback;
}

bool SaveData::HasKey(const std::string& key) const {
    return entries.find(key) != entries.end();
}

void SaveData::Remove(const std::string& key) {
    entries.erase(key);
}

void SaveData::Clear() {
    entries.clear();
    sceneKey.clear();
    summary.clear();
    timestampUnix = 0;
}

SaveStore::SaveStore(std::filesystem::path rootDirectory)
    : rootDirectory(std::move(rootDirectory)) {}

std::filesystem::path SaveStore::SlotFilePath(const std::string& slotName) const {
    const std::string clean = SanitizeSlotName(slotName);
    if (clean.empty()) {
        return {};
    }
    return rootDirectory / "Saves" / (clean + ".zealsave");
}

std::filesystem::path SaveStore::SettingsFilePath() const {
    return rootDirectory / "settings.json";
}

bool SaveStore::SaveSlot(const std::string& slotName, const SaveData& data) const {
    const std::filesystem::path path = SlotFilePath(slotName);
    if (path.empty()) {
        return false;
    }

    Json entriesJson = Json::object();
    for (const auto& entry : data.Entries()) {
        entriesJson[entry.first] = EncodeSaveValue(entry.second);
    }

    const std::int64_t stamp = (data.timestampUnix > 0) ? data.timestampUnix : CurrentUnixSeconds();
    const Json payload = {
        {"format", "zeal-save"},
        {"version", data.version},
        {"slot", SanitizeSlotName(slotName)},
        {"sceneKey", data.sceneKey},
        {"summary", data.summary},
        {"timestampUnix", stamp},
        {"entries", entriesJson}
    };

    try {
        Zeal::Platform::WriteFileAtomic(path, payload.dump(2));
        return true;
    } catch (...) {
        return false;
    }
}

std::optional<SaveData> SaveStore::LoadSlot(const std::string& slotName) const {
    const std::filesystem::path path = SlotFilePath(slotName);
    if (path.empty() || !std::filesystem::is_regular_file(path)) {
        return std::nullopt;
    }

    const std::optional<Json> parsed = ReadJsonFile(path);
    try {
        if (!parsed || !parsed->is_object() || parsed->value("format", std::string{}) != "zeal-save") {
            return std::nullopt;
        }

        SaveData result;
        result.version = parsed->value("version", 1);
        result.sceneKey = parsed->value("sceneKey", std::string{});
        result.summary = parsed->value("summary", std::string{});
        result.timestampUnix = parsed->value("timestampUnix", std::int64_t{0});

        if (parsed->contains("entries") && parsed->at("entries").is_object()) {
            for (const auto& item : parsed->at("entries").items()) {
                const std::optional<SaveValue> value = DecodeSaveValue(item.value());
                if (!value) {
                    continue;
                }
                if (std::holds_alternative<int>(*value)) {
                    result.SetInt(item.key(), std::get<int>(*value));
                } else if (std::holds_alternative<float>(*value)) {
                    result.SetFloat(item.key(), std::get<float>(*value));
                } else if (std::holds_alternative<bool>(*value)) {
                    result.SetBool(item.key(), std::get<bool>(*value));
                } else if (std::holds_alternative<std::string>(*value)) {
                    result.SetString(item.key(), std::get<std::string>(*value));
                } else if (std::holds_alternative<Vector2>(*value)) {
                    result.SetVector2(item.key(), std::get<Vector2>(*value));
                } else if (std::holds_alternative<Vector3>(*value)) {
                    result.SetVector3(item.key(), std::get<Vector3>(*value));
                }
            }
        }

        return result;
    } catch (...) {
        return std::nullopt;
    }
}

bool SaveStore::HasSlot(const std::string& slotName) const {
    const std::filesystem::path path = SlotFilePath(slotName);
    return !path.empty() && std::filesystem::is_regular_file(path);
}

bool SaveStore::DeleteSlot(const std::string& slotName) const {
    const std::filesystem::path path = SlotFilePath(slotName);
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::remove(path, ec);
}

std::vector<SaveSlotInfo> SaveStore::ListSlots() const {
    std::vector<SaveSlotInfo> slots;
    const std::filesystem::path savesDir = rootDirectory / "Saves";
    std::error_code ec;
    if (!std::filesystem::is_directory(savesDir, ec)) {
        return slots;
    }

    for (const auto& entry : std::filesystem::directory_iterator(savesDir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".zealsave") {
            continue;
        }
        const std::optional<Json> parsed = ReadJsonFile(entry.path());
        try {
            if (!parsed || !parsed->is_object() || parsed->value("format", std::string{}) != "zeal-save") {
                continue;
            }
            SaveSlotInfo info;
            info.slotName = parsed->value("slot", entry.path().stem().u8string());
            info.sceneKey = parsed->value("sceneKey", std::string{});
            info.summary = parsed->value("summary", std::string{});
            info.timestampUnix = parsed->value("timestampUnix", std::int64_t{0});
            info.version = parsed->value("version", 1);
            slots.push_back(std::move(info));
        } catch (...) {
            continue;
        }
    }

    std::sort(slots.begin(), slots.end(), [](const SaveSlotInfo& a, const SaveSlotInfo& b) {
        if (a.timestampUnix != b.timestampUnix) {
            return a.timestampUnix > b.timestampUnix;
        }
        return a.slotName < b.slotName;
    });
    return slots;
}

bool SaveStore::SaveSettings(const GameSettings& settings) const {
    Json bindings = Json::object();
    for (const auto& pair : settings.keyBindings) {
        bindings[pair.first] = pair.second;
    }

    const Json payload = {
        {"format", "zeal-game-settings"},
        {"version", 1},
        {"video", {
            {"windowWidth", std::clamp(settings.windowWidth, ZealConstants::Display::MinWidth, ZealConstants::Display::MaxWidth)},
            {"windowHeight", std::clamp(settings.windowHeight, ZealConstants::Display::MinHeight, ZealConstants::Display::MaxHeight)},
            {"windowMode", WindowModeToString(settings.windowMode)},
            {"fullscreen", settings.windowMode == WindowMode::Fullscreen || settings.fullscreen},
            {"vsync", settings.vsync},
            {"fov", std::clamp(settings.fov, ZealConstants::Settings::MinFov, ZealConstants::Settings::MaxFov)},
            {"qualityPreset", std::clamp(settings.qualityPreset, ZealConstants::Settings::MinQualityPreset, ZealConstants::Settings::MaxQualityPreset)},
            {"renderScale", std::clamp(settings.renderScale, ZealConstants::Settings::MinRenderScale, ZealConstants::Settings::MaxRenderScale)}
        }},
        {"audio", {
            {"masterVolume", std::clamp(settings.masterVolume, ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume)},
            {"sfxVolume", std::clamp(settings.sfxVolume, ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume)},
            {"musicVolume", std::clamp(settings.musicVolume, ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume)},
            {"voiceVolume", std::clamp(settings.voiceVolume, ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume)}
        }},
        {"controls", {
            {"mouseSensitivity", std::clamp(settings.mouseSensitivity, ZealConstants::Settings::MinMouseSensitivity, ZealConstants::Settings::MaxMouseSensitivity)},
            {"invertY", settings.invertY},
            {"keyBindings", bindings}
        }},
        {"language", settings.language}
    };

    try {
        Zeal::Platform::WriteFileAtomic(SettingsFilePath(), payload.dump(2));
        return true;
    } catch (...) {
        return false;
    }
}

GameSettings SaveStore::LoadSettings() const {
    GameSettings result;
    const std::optional<Json> parsed = ReadJsonFile(SettingsFilePath());
    try {
        if (!parsed || !parsed->is_object() || parsed->value("format", std::string{}) != "zeal-game-settings") {
            return result;
        }

        if (parsed->contains("video") && parsed->at("video").is_object()) {
            const Json& v = parsed->at("video");
            result.windowWidth = std::clamp(v.value("windowWidth", result.windowWidth), ZealConstants::Display::MinWidth, ZealConstants::Display::MaxWidth);
            result.windowHeight = std::clamp(v.value("windowHeight", result.windowHeight), ZealConstants::Display::MinHeight, ZealConstants::Display::MaxHeight);
            const bool legacyFs = v.value("fullscreen", result.fullscreen);
            const std::string modeStr = v.value("windowMode", std::string{});
            result.windowMode = ParseWindowMode(modeStr, legacyFs);
            result.fullscreen = (result.windowMode == WindowMode::Fullscreen);
            result.vsync = v.value("vsync", result.vsync);
            result.fov = std::clamp(v.value("fov", result.fov), ZealConstants::Settings::MinFov, ZealConstants::Settings::MaxFov);
            result.qualityPreset = std::clamp(v.value("qualityPreset", result.qualityPreset), ZealConstants::Settings::MinQualityPreset, ZealConstants::Settings::MaxQualityPreset);
            result.renderScale = std::clamp(v.value("renderScale", result.renderScale), ZealConstants::Settings::MinRenderScale, ZealConstants::Settings::MaxRenderScale);
        }

        if (parsed->contains("audio") && parsed->at("audio").is_object()) {
            const Json& a = parsed->at("audio");
            result.masterVolume = std::clamp(a.value("masterVolume", result.masterVolume), ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume);
            result.sfxVolume = std::clamp(a.value("sfxVolume", result.sfxVolume), ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume);
            result.musicVolume = std::clamp(a.value("musicVolume", result.musicVolume), ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume);
            result.voiceVolume = std::clamp(a.value("voiceVolume", result.voiceVolume), ZealConstants::Settings::MinVolume, ZealConstants::Settings::MaxVolume);
        }

        if (parsed->contains("controls") && parsed->at("controls").is_object()) {
            const Json& c = parsed->at("controls");
            result.mouseSensitivity = std::clamp(c.value("mouseSensitivity", result.mouseSensitivity), ZealConstants::Settings::MinMouseSensitivity, ZealConstants::Settings::MaxMouseSensitivity);
            result.invertY = c.value("invertY", result.invertY);
            if (c.contains("keyBindings") && c.at("keyBindings").is_object()) {
                for (const auto& item : c.at("keyBindings").items()) {
                    if (item.value().is_string()) {
                        result.keyBindings[item.key()] = item.value().get<std::string>();
                    }
                }
            }
        }

        result.language = parsed->value("language", result.language);
    } catch (...) {
        return GameSettings{};
    }
    return result;
}

void SaveStore::ApplyAudioSettings(const GameSettings& settings, AudioEngine* audio) const {
    if (!audio) {
        return;
    }
    audio->SetBusVolume(AudioBus::Master, settings.masterVolume);
    audio->SetBusVolume(AudioBus::SFX, settings.sfxVolume);
    audio->SetBusVolume(AudioBus::Music, settings.musicVolume);
    audio->SetBusVolume(AudioBus::Voice, settings.voiceVolume);
}

namespace SaveSystem {

void Bind(SaveStore* store, AudioEngine* audio, InputState* input) {
    g_activeStore = store;
    g_activeAudio = audio;
    g_activeInput = input;
    if (g_activeStore) {
        g_activeSettings = g_activeStore->LoadSettings();
        ApplyRuntimeSideEffects(g_activeSettings);
        PlayerPrefs::Bind(g_activeStore->RootDirectory() / "playerprefs.json");
    } else {
        PlayerPrefs::Unbind();
    }
}

void SetVideoHandler(VideoSettingsHandler applyFn, ResolutionsQueryHandler resolutionsFn, void* userData) {
    g_videoApplyFn = applyFn;
    g_resolutionsFn = resolutionsFn;
    g_videoUserData = userData;
}

void Unbind() {
    PlayerPrefs::Unbind();
    g_activeStore = nullptr;
    g_activeAudio = nullptr;
    g_activeInput = nullptr;
    g_videoApplyFn = nullptr;
    g_resolutionsFn = nullptr;
    g_videoUserData = nullptr;
}

bool SaveSlot(const std::string& slotName, const SaveData& data) {
    return g_activeStore ? g_activeStore->SaveSlot(slotName, data) : false;
}

std::optional<SaveData> LoadSlot(const std::string& slotName) {
    return g_activeStore ? g_activeStore->LoadSlot(slotName) : std::nullopt;
}

bool HasSlot(const std::string& slotName) {
    return g_activeStore ? g_activeStore->HasSlot(slotName) : false;
}

bool DeleteSlot(const std::string& slotName) {
    return g_activeStore ? g_activeStore->DeleteSlot(slotName) : false;
}

std::vector<SaveSlotInfo> ListSlots() {
    return g_activeStore ? g_activeStore->ListSlots() : std::vector<SaveSlotInfo>{};
}

GameSettings LoadSettings() {
    if (g_activeStore) {
        g_activeSettings = g_activeStore->LoadSettings();
    }
    return g_activeSettings;
}

bool SaveSettings(const GameSettings& settings) {
    const bool wasFullscreen = g_activeSettings.fullscreen;
    const WindowMode prevMode = g_activeSettings.windowMode;
    g_activeSettings = settings;
    if (g_activeSettings.windowMode == prevMode && g_activeSettings.fullscreen != wasFullscreen) {
        g_activeSettings.windowMode = g_activeSettings.fullscreen ? WindowMode::Fullscreen : WindowMode::Windowed;
    } else if (g_activeSettings.fullscreen && g_activeSettings.windowMode == WindowMode::Windowed) {
        g_activeSettings.windowMode = WindowMode::Fullscreen;
    }
    g_activeSettings.fullscreen = (g_activeSettings.windowMode == WindowMode::Fullscreen);
    ApplyRuntimeSideEffects(g_activeSettings);
    if (g_activeStore) {
        return g_activeStore->SaveSettings(g_activeSettings);
    }
    return false;
}

const GameSettings& ActiveSettings() {
    return g_activeSettings;
}

void ApplySettings(const GameSettings& settings) {
    const bool wasFullscreen = g_activeSettings.fullscreen;
    const WindowMode prevMode = g_activeSettings.windowMode;
    g_activeSettings = settings;
    if (g_activeSettings.windowMode == prevMode && g_activeSettings.fullscreen != wasFullscreen) {
        g_activeSettings.windowMode = g_activeSettings.fullscreen ? WindowMode::Fullscreen : WindowMode::Windowed;
    } else if (g_activeSettings.fullscreen && g_activeSettings.windowMode == WindowMode::Windowed) {
        g_activeSettings.windowMode = WindowMode::Fullscreen;
    }
    g_activeSettings.fullscreen = (g_activeSettings.windowMode == WindowMode::Fullscreen);
    ApplyRuntimeSideEffects(g_activeSettings);
}

std::vector<DisplayResolution> GetAvailableResolutions() {
    if (g_resolutionsFn != nullptr) {
        return g_resolutionsFn(g_videoUserData);
    }
    return {
        {ZealConstants::Display::HdWidth, ZealConstants::Display::HdHeight, ZealConstants::Display::DefaultRefreshHz},
        {ZealConstants::Display::FullHdWidth, ZealConstants::Display::FullHdHeight, ZealConstants::Display::DefaultRefreshHz},
        {ZealConstants::Display::QhdWidth, ZealConstants::Display::QhdHeight, ZealConstants::Display::DefaultRefreshHz}
    };
}

} // namespace SaveSystem
