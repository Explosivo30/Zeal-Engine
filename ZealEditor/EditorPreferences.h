#pragma once
#include "../EngineRuntimeZeal/ZealConstants.h"
#include "../EngineRuntimeZeal/Platform.h"
#include <imgui.h>
#include <json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace ZealUI {

enum class EditorLanguage : int {
    English = 0,
    Spanish = 1
};

enum class ThemePreset : int {
    Crimson = 0,
    Cobalt = 1,
    Emerald = 2,
    Amber = 3,
    Violet = 4,
    Slate = 5,
    Custom = 6
};

struct EditorPreferences {
    EditorLanguage language = EditorLanguage::English;
    ThemePreset themePreset = ThemePreset::Crimson;
    ImVec4 accent{0.82f, 0.10f, 0.19f, 1.0f}; // Zeal signature crimson (#D11A30)
    float surfaceLift = 0.0f;                 // -0.025 .. +0.055 background brightness adjustment
    float rounding = ZealConstants::Editor::Preferences::DefaultRounding;                    // 2 .. 8 px
    float thumbnailSize = ZealConstants::Editor::Preferences::DefaultThumbnailSize;              // 64 .. 160 px
    std::string externalCodeEditor;           // Optional custom code editor executable path (UTF-8)
    bool playModeTintEnabled = true;
    ImVec4 playModeTint{0.14f, 0.36f, 0.24f, 1.0f};
    bool autosaveEnabled = true;
    int autosaveIntervalMinutes = ZealConstants::Editor::Preferences::DefaultAutosaveIntervalMinutes;
    bool consoleClearOnPlay = false;
    bool consoleCollapse = false;
    bool assetListView = false;
    std::vector<std::string> recentScenes;

    // Collaboration preferences (TURN credential/password is intentionally NEVER persisted)
    std::string collabUserName;
    std::string collabHostIp = "127.0.0.1";
    int collabPort = ZealConstants::Collaboration::DefaultCollabPort;
    int collabMode = 0; // 0 = IP / LAN, 1 = Session Code
    std::string collabSignalingHost;
    int collabSignalingPort = ZealConstants::Editor::CollabPeerSettings::DefaultSignalingPort;
    std::string collabSignalingPath = "/";
    bool collabSignalingSecure = true;
    std::string collabStunUrl;
    std::string collabTurnUrls;
    std::string collabTurnUser;
    bool collabRelayOnly = false;
    bool collabShowPointers = true;
    bool collabShowCameras = true;
    bool collabShowNames = true;
    bool collabUsePeerColors = true;

    bool loaded = false;

    void RecordRecentScene(const std::string& pathUtf8) {
        if (pathUtf8.empty()) return;
        recentScenes.erase(std::remove(recentScenes.begin(), recentScenes.end(), pathUtf8), recentScenes.end());
        recentScenes.insert(recentScenes.begin(), pathUtf8);
        if (recentScenes.size() > 8) {
            recentScenes.resize(8);
        }
        Save();
    }

    static ImVec4 PresetAccent(ThemePreset preset) {
        switch (preset) {
            case ThemePreset::Crimson: return {0.82f, 0.10f, 0.19f, 1.0f};
            case ThemePreset::Cobalt:  return {0.20f, 0.49f, 0.96f, 1.0f};
            case ThemePreset::Emerald: return {0.12f, 0.72f, 0.46f, 1.0f};
            case ThemePreset::Amber:   return {0.90f, 0.54f, 0.12f, 1.0f};
            case ThemePreset::Violet:  return {0.56f, 0.34f, 0.94f, 1.0f};
            case ThemePreset::Slate:   return {0.52f, 0.60f, 0.70f, 1.0f};
            default:                   return {0.82f, 0.10f, 0.19f, 1.0f};
        }
    }

    void ApplyPreset(ThemePreset preset) {
        themePreset = preset;
        if (preset != ThemePreset::Custom) {
            accent = PresetAccent(preset);
        }
    }

    void Load() {
        loaded = true;
        try {
            const auto path = Zeal::Platform::PreferencesFilePath();
            if (!std::filesystem::is_regular_file(path)) return;
            std::ifstream in(path);
            if (!in) return;
            const auto data = nlohmann::json::parse(in);
            if (!data.is_object()) return;

            const std::string lang = data.value("language", std::string("en"));
            language = (lang == "es") ? EditorLanguage::Spanish : EditorLanguage::English;

            const int preset = data.value("themePreset", 0);
            if (preset >= 0 && preset <= static_cast<int>(ThemePreset::Custom)) {
                themePreset = static_cast<ThemePreset>(preset);
            }

            if (themePreset == ThemePreset::Custom && data.contains("accent") &&
                data["accent"].is_array() && data["accent"].size() >= 3) {
                accent = {
                    std::clamp(data["accent"][0].get<float>(), 0.05f, 1.0f),
                    std::clamp(data["accent"][1].get<float>(), 0.05f, 1.0f),
                    std::clamp(data["accent"][2].get<float>(), 0.05f, 1.0f),
                    1.0f
                };
            } else {
                accent = PresetAccent(themePreset);
            }

            surfaceLift = std::clamp(data.value("surfaceLift", 0.0f), -0.025f, 0.055f);
            rounding = std::clamp(data.value("rounding", 5.0f), 2.0f, 8.0f);
            thumbnailSize = std::clamp(data.value("thumbnailSize", 96.0f), 64.0f, 160.0f);
            externalCodeEditor = data.value("externalCodeEditor", std::string());
            playModeTintEnabled = data.value("playModeTintEnabled", true);
            if (data.contains("playModeTint") && data["playModeTint"].is_array() && data["playModeTint"].size() >= 3) {
                playModeTint = {
                    std::clamp(data["playModeTint"][0].get<float>(), 0.0f, 1.0f),
                    std::clamp(data["playModeTint"][1].get<float>(), 0.0f, 1.0f),
                    std::clamp(data["playModeTint"][2].get<float>(), 0.0f, 1.0f),
                    1.0f
                };
            }
            autosaveEnabled = data.value("autosaveEnabled", true);
            autosaveIntervalMinutes = std::clamp(data.value("autosaveIntervalMinutes", 5), 1, 60);
            consoleClearOnPlay = data.value("consoleClearOnPlay", false);
            consoleCollapse = data.value("consoleCollapse", false);
            assetListView = data.value("assetListView", false);
            recentScenes.clear();
            if (data.contains("recentScenes") && data["recentScenes"].is_array()) {
                for (const auto& item : data["recentScenes"]) {
                    if (item.is_string() && recentScenes.size() < 8) {
                        recentScenes.push_back(item.get<std::string>());
                    }
                }
            }

            collabUserName = data.value("collabUserName", std::string());
            collabHostIp = data.value("collabHostIp", std::string("127.0.0.1"));
            collabPort = std::clamp(data.value("collabPort", ZealConstants::Collaboration::DefaultCollabPort),
                                    1, ZealConstants::Collaboration::MaxPort);
            collabMode = std::clamp(data.value("collabMode", 0), 0, 1);
            collabSignalingHost = data.value("collabSignalingHost", std::string());
            collabSignalingPort = std::clamp(
                data.value("collabSignalingPort", ZealConstants::Editor::CollabPeerSettings::DefaultSignalingPort),
                1, ZealConstants::Collaboration::MaxPort);
            collabSignalingPath = data.value("collabSignalingPath", std::string("/"));
            collabSignalingSecure = data.value("collabSignalingSecure", true);
            collabStunUrl = data.value("collabStunUrl", std::string());
            collabTurnUrls = data.value("collabTurnUrls", std::string());
            collabTurnUser = data.value("collabTurnUser", std::string());
            collabRelayOnly = data.value("collabRelayOnly", false);
            collabShowPointers = data.value("collabShowPointers", true);
            collabShowCameras = data.value("collabShowCameras", true);
            collabShowNames = data.value("collabShowNames", true);
            collabUsePeerColors = data.value("collabUsePeerColors", true);
        } catch (...) {
            // Fall back silently to defaults if the preferences file is corrupt or unreadable.
        }
    }

    bool Save() const {
        try {
            const nlohmann::json data = {
                {"format", "zeal-preferences"},
                {"version", 1},
                {"language", language == EditorLanguage::Spanish ? "es" : "en"},
                {"themePreset", static_cast<int>(themePreset)},
                {"accent", {accent.x, accent.y, accent.z}},
                {"surfaceLift", surfaceLift},
                {"rounding", rounding},
                {"thumbnailSize", thumbnailSize},
                {"externalCodeEditor", externalCodeEditor},
                {"playModeTintEnabled", playModeTintEnabled},
                {"playModeTint", {playModeTint.x, playModeTint.y, playModeTint.z}},
                {"autosaveEnabled", autosaveEnabled},
                {"autosaveIntervalMinutes", autosaveIntervalMinutes},
                {"consoleClearOnPlay", consoleClearOnPlay},
                {"consoleCollapse", consoleCollapse},
                {"assetListView", assetListView},
                {"recentScenes", recentScenes},
                {"collabUserName", collabUserName},
                {"collabHostIp", collabHostIp},
                {"collabPort", collabPort},
                {"collabMode", collabMode},
                {"collabSignalingHost", collabSignalingHost},
                {"collabSignalingPort", collabSignalingPort},
                {"collabSignalingPath", collabSignalingPath},
                {"collabSignalingSecure", collabSignalingSecure},
                {"collabStunUrl", collabStunUrl},
                {"collabTurnUrls", collabTurnUrls},
                {"collabTurnUser", collabTurnUser},
                {"collabRelayOnly", collabRelayOnly},
                {"collabShowPointers", collabShowPointers},
                {"collabShowCameras", collabShowCameras},
                {"collabShowNames", collabShowNames},
                {"collabUsePeerColors", collabUsePeerColors}
            };
            Zeal::Platform::WriteFileAtomic(Zeal::Platform::PreferencesFilePath(), data.dump(2) + "\n");
            return true;
        } catch (...) {
            return false;
        }
    }
};

inline EditorPreferences& Preferences() {
    static EditorPreferences prefs;
    if (!prefs.loaded) {
        prefs.Load();
    }
    return prefs;
}

inline const char* TR(const char* en, const char* es) {
    return Preferences().language == EditorLanguage::Spanish ? es : en;
}

inline std::string PanelTitle(const char* en, const char* es, const char* dockId) {
    return std::string(TR(en, es)) + "###" + dockId;
}

inline const char* PresetName(ThemePreset preset) {
    switch (preset) {
        case ThemePreset::Crimson: return TR("Crimson", "Carmesí");
        case ThemePreset::Cobalt:  return TR("Cobalt", "Cobalto");
        case ThemePreset::Emerald: return TR("Emerald", "Esmeralda");
        case ThemePreset::Amber:   return TR("Amber", "Ámbar");
        case ThemePreset::Violet:  return TR("Violet", "Violeta");
        case ThemePreset::Slate:   return TR("Slate", "Pizarra");
        case ThemePreset::Custom:  return TR("Custom", "Personalizado");
        default:                   return "Crimson";
    }
}

// Color derivation helpers so all UI elements harmonize automatically with any accent color.
inline ImVec4 ScaleColor(ImVec4 c, float factor, float alpha = -1.0f) {
    return {
        std::clamp(c.x * factor, 0.0f, 1.0f),
        std::clamp(c.y * factor, 0.0f, 1.0f),
        std::clamp(c.z * factor, 0.0f, 1.0f),
        alpha >= 0.0f ? alpha : c.w
    };
}

inline ImVec4 MixColor(ImVec4 a, ImVec4 b, float t, float alpha = -1.0f) {
    return {
        std::clamp(a.x + (b.x - a.x) * t, 0.0f, 1.0f),
        std::clamp(a.y + (b.y - a.y) * t, 0.0f, 1.0f),
        std::clamp(a.z + (b.z - a.z) * t, 0.0f, 1.0f),
        alpha >= 0.0f ? alpha : (a.w + (b.w - a.w) * t)
    };
}

inline ImVec4 LiftSurface(ImVec4 c, float lift) {
    return {
        std::clamp(c.x + lift, 0.02f, 0.95f),
        std::clamp(c.y + lift, 0.02f, 0.95f),
        std::clamp(c.z + lift, 0.02f, 0.95f),
        c.w
    };
}

struct ThemePalette {
    ImVec4 bgMenu;
    ImVec4 bgToolbar;
    ImVec4 bgWindow;
    ImVec4 bgCard;
    ImVec4 bgCardHeader;
    ImVec4 bgInput;
    ImVec4 bgInputHover;
    ImVec4 bgInputActive;
    ImVec4 bgButton;
    ImVec4 bgButtonHover;
    ImVec4 bgButtonActive;
    ImVec4 borderSubtle;
    ImVec4 borderStrong;
    ImVec4 textPrimary;
    ImVec4 textSecondary;
    ImVec4 textMuted;
    ImVec4 accent;
    ImVec4 accentHover;
    ImVec4 accentActive;
    ImVec4 accentSoft;
    ImVec4 accentSoftHover;
    ImVec4 accentBorder;
    ImVec4 playGreen;
    ImVec4 playGreenHover;
    ImVec4 playGreenActive;
    ImVec4 dangerFill;
    ImVec4 dangerHover;
    ImVec4 dangerBorder;
    ImVec4 dangerText;
    ImVec4 infoBlue;
    ImVec4 warnAmber;
    float rounding;
};

inline ThemePalette BuildPalette() {
    const auto& p = Preferences();
    const float l = p.surfaceLift;
    const ImVec4 ac = p.accent;
    const ImVec4 white{1.0f, 1.0f, 1.0f, 1.0f};
    const ImVec4 baseDark = LiftSurface({0.078f, 0.084f, 0.102f, 1.0f}, l);

    ThemePalette pal{};
    pal.bgMenu        = LiftSurface({0.047f, 0.052f, 0.065f, 1.0f}, l * 0.7f);
    pal.bgToolbar     = LiftSurface({0.068f, 0.074f, 0.090f, 1.0f}, l * 0.85f);
    pal.bgWindow      = baseDark;
    pal.bgCard        = LiftSurface({0.098f, 0.106f, 0.128f, 1.0f}, l);
    pal.bgCardHeader  = LiftSurface({0.118f, 0.128f, 0.155f, 1.0f}, l);
    pal.bgInput       = LiftSurface({0.058f, 0.063f, 0.078f, 1.0f}, l * 0.8f);
    pal.bgInputHover  = LiftSurface({0.088f, 0.095f, 0.116f, 1.0f}, l);
    pal.bgInputActive = LiftSurface({0.110f, 0.120f, 0.146f, 1.0f}, l);
    pal.bgButton      = LiftSurface({0.125f, 0.136f, 0.165f, 1.0f}, l);
    pal.bgButtonHover = LiftSurface({0.168f, 0.182f, 0.218f, 1.0f}, l);
    pal.bgButtonActive= LiftSurface({0.100f, 0.108f, 0.132f, 1.0f}, l);
    pal.borderSubtle  = LiftSurface({0.165f, 0.180f, 0.215f, 0.85f}, l * 0.5f);
    pal.borderStrong  = LiftSurface({0.245f, 0.268f, 0.318f, 1.0f}, l * 0.5f);
    pal.textPrimary   = {0.93f, 0.94f, 0.96f, 1.0f};
    pal.textSecondary = {0.72f, 0.75f, 0.81f, 1.0f};
    pal.textMuted     = {0.50f, 0.53f, 0.60f, 1.0f};

    pal.accent          = ac;
    pal.accentHover     = MixColor(ac, white, 0.16f, 1.0f);
    pal.accentActive    = ScaleColor(ac, 0.82f, 1.0f);
    pal.accentSoft      = MixColor(baseDark, ac, 0.24f, 1.0f);
    pal.accentSoftHover = MixColor(baseDark, ac, 0.34f, 1.0f);
    pal.accentBorder    = MixColor(ac, white, 0.12f, 0.88f);

    pal.playGreen       = {0.16f, 0.66f, 0.38f, 1.0f};
    pal.playGreenHover  = {0.20f, 0.76f, 0.45f, 1.0f};
    pal.playGreenActive = {0.12f, 0.54f, 0.30f, 1.0f};

    pal.dangerFill      = {0.24f, 0.07f, 0.10f, 1.0f};
    pal.dangerHover     = {0.36f, 0.10f, 0.14f, 1.0f};
    pal.dangerBorder    = {0.65f, 0.16f, 0.22f, 0.90f};
    pal.dangerText      = {0.99f, 0.76f, 0.79f, 1.0f};

    pal.infoBlue        = {0.35f, 0.68f, 0.98f, 1.0f};
    pal.warnAmber       = {0.96f, 0.72f, 0.26f, 1.0f};
    pal.rounding        = p.rounding;
    return pal;
}

} // namespace ZealUI
