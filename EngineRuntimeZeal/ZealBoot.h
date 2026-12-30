#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"
#include "EngineAPI.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

namespace Zeal {

enum class BuildPlatform {
    WindowsX64 = 0,
    LinuxX64 = 1
};

ENGINE_API BuildPlatform CurrentHostPlatform() noexcept;
ENGINE_API const char* BuildPlatformId(BuildPlatform platform) noexcept;
ENGINE_API const char* BuildPlatformDisplayName(BuildPlatform platform) noexcept;
ENGINE_API const char* BuildPlatformFolderName(BuildPlatform platform) noexcept;
ENGINE_API BuildPlatform BuildPlatformFromId(const std::string& id) noexcept;
ENGINE_API std::string SanitizeExecutableName(const std::string& rawName);

// Application identity descriptor saved alongside exported builds as game.zapp.
struct ZealApp {
    int schemaVersion = 1;
    std::string appName = "Zeal Game";
    std::string executableName = "ZealGame";
    std::string version = "0.1.0";
    std::string company = "Zeal Studio";
    std::string iconAsset;
    std::uint32_t steamAppId = 0;

    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static ZealApp Load(const std::filesystem::path& path);
};

enum class SplashScaleMode {
    Contain = 0,
    Cover = 1,
    Stretch = 2,
    Native = 3
};

enum class SplashSpinnerStyle {
    Ring = 0,
    Dots = 1,
    Pulse = 2
};

ENGINE_API const char* SplashScaleModeId(SplashScaleMode mode) noexcept;
ENGINE_API SplashScaleMode SplashScaleModeFromId(const std::string& id) noexcept;
ENGINE_API const char* SplashSpinnerStyleId(SplashSpinnerStyle style) noexcept;
ENGINE_API SplashSpinnerStyle SplashSpinnerStyleFromId(const std::string& id) noexcept;

// Configurable startup loading / splash screen persisted in game.zbuild and game.zboot.
struct SplashScreenConfig {
    bool enabled = true;

    std::string backgroundImage;
    SplashScaleMode backgroundScaleMode = SplashScaleMode::Cover;
    std::array<float, 4> backgroundColor{ 0.06f, 0.07f, 0.09f, 1.0f };

    std::string logoImage;
    std::array<float, 2> logoPosition{ 0.50f, 0.40f }; // Normalized viewport coordinates (0..1)
    std::array<float, 2> logoSize{ 0.28f, 0.28f };     // Normalized viewport fraction (0..1)
    SplashScaleMode logoScaleMode = SplashScaleMode::Contain;

    std::string loadingText = "Loading...";
    bool showPhaseText = true;
    float textSize = 22.0f;
    std::array<float, 4> textColor{ 0.92f, 0.94f, 0.97f, 1.0f };

    bool showSpinner = true;
    SplashSpinnerStyle spinnerStyle = SplashSpinnerStyle::Ring;
    std::array<float, 4> spinnerColor{ 0.35f, 0.72f, 1.0f, 1.0f };

    bool showProgressBar = true;
    std::array<float, 2> progressBarPosition{ 0.50f, 0.80f }; // Normalized center (0..1)
    std::array<float, 2> progressBarSize{ 0.42f, 0.016f };    // Normalized width/height (0..1)
    std::array<float, 4> progressTrackColor{ 0.16f, 0.18f, 0.23f, 0.92f };
    std::array<float, 4> progressFillColor{ 0.35f, 0.72f, 1.0f, 1.0f };

    float fadeInDuration = 0.25f;
    float fadeOutDuration = 0.35f;
    float minDisplayDuration = 0.0f;
};

// Runtime boot manifest read by ZealPlayer on startup (game.zboot).
struct ZealBoot {
    int schemaVersion = 1;
    int runtimeApiVersion = kRuntimeApiVersion;
    std::string startupScene = "Assets/Scenes/Principal.zealscene";
    std::string gameModule;
    int windowWidth = ZealConstants::Display::HdWidth;
    int windowHeight = ZealConstants::Display::HdHeight;
    bool fullscreen = false;
    bool vsync = true;
    bool resizable = true;
    SplashScreenConfig splash;

    ENGINE_API bool IsCompatibleWithCurrentRuntime() const noexcept;
    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static ZealBoot Load(const std::filesystem::path& path);
};

// Editor build recipe saved at the project root as game.zbuild.
struct BuildSpec {
    int schemaVersion = 1;
    ZealApp app;
    std::string startupScene = "Assets/Scenes/Principal.zealscene";
    std::string outputRoot = "Builds";
    BuildPlatform platform = CurrentHostPlatform();
    int windowWidth = ZealConstants::Display::HdWidth;
    int windowHeight = ZealConstants::Display::HdHeight;
    bool fullscreen = false;
    bool vsync = true;
    bool resizable = true;
    bool compileScripts = true;
    bool openOutputFolder = true;
    SplashScreenConfig splash;

    ENGINE_API ZealBoot ToBootManifest(const std::string& packagedGameModule) const;
    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static BuildSpec Load(const std::filesystem::path& path);
};

} // namespace Zeal
