#pragma once
#include <imgui.h>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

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
    float rounding = 5.0f;                    // 2 .. 8 px
    float thumbnailSize = 96.0f;              // 64 .. 160 px
    bool loaded = false;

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

    static constexpr const wchar_t* RegPath = L"Software\\ZealEngine\\Preferences";

    void Load() {
        loaded = true;
        auto readDword = [](const wchar_t* name, DWORD fallback) -> DWORD {
            DWORD value = fallback;
            DWORD bytes = sizeof(value);
            if (RegGetValueW(HKEY_CURRENT_USER, RegPath, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes) == ERROR_SUCCESS) {
                return value;
            }
            return fallback;
        };

        const DWORD lang = readDword(L"UILanguage", 0);
        language = (lang == 1) ? EditorLanguage::Spanish : EditorLanguage::English;

        const DWORD preset = readDword(L"ThemePreset", 0);
        if (preset <= static_cast<DWORD>(ThemePreset::Custom)) {
            themePreset = static_cast<ThemePreset>(preset);
        }

        if (themePreset == ThemePreset::Custom) {
            const DWORD r = readDword(L"AccentR", 209);
            const DWORD g = readDword(L"AccentG", 26);
            const DWORD b = readDword(L"AccentB", 48);
            accent = {
                std::clamp(static_cast<float>(r) / 255.0f, 0.05f, 1.0f),
                std::clamp(static_cast<float>(g) / 255.0f, 0.05f, 1.0f),
                std::clamp(static_cast<float>(b) / 255.0f, 0.05f, 1.0f),
                1.0f
            };
        } else {
            accent = PresetAccent(themePreset);
        }

        const DWORD liftEncoded = readDword(L"SurfaceLift", 50); // 50 = 0.0f
        surfaceLift = std::clamp((static_cast<float>(liftEncoded) - 50.0f) * 0.001f, -0.025f, 0.055f);

        const DWORD roundEncoded = readDword(L"Rounding", 5);
        rounding = std::clamp(static_cast<float>(roundEncoded), 2.0f, 8.0f);

        const DWORD thumbEncoded = readDword(L"ThumbnailSize", 96);
        thumbnailSize = std::clamp(static_cast<float>(thumbEncoded), 64.0f, 160.0f);
    }

    void Save() const {
        auto writeDword = [](const wchar_t* name, DWORD value) {
            RegSetKeyValueW(HKEY_CURRENT_USER, RegPath, name, REG_DWORD, &value, sizeof(value));
        };
        writeDword(L"UILanguage", static_cast<DWORD>(language));
        writeDword(L"ThemePreset", static_cast<DWORD>(themePreset));
        writeDword(L"AccentR", static_cast<DWORD>(std::clamp(std::lround(accent.x * 255.0f), 0L, 255L)));
        writeDword(L"AccentG", static_cast<DWORD>(std::clamp(std::lround(accent.y * 255.0f), 0L, 255L)));
        writeDword(L"AccentB", static_cast<DWORD>(std::clamp(std::lround(accent.z * 255.0f), 0L, 255L)));
        writeDword(L"SurfaceLift", static_cast<DWORD>(std::clamp(std::lround(surfaceLift * 1000.0f + 50.0f), 0L, 200L)));
        writeDword(L"Rounding", static_cast<DWORD>(std::clamp(std::lround(rounding), 2L, 8L)));
        writeDword(L"ThumbnailSize", static_cast<DWORD>(std::clamp(std::lround(thumbnailSize), 64L, 160L)));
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
