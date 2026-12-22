#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"
#include "EngineAPI.h"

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

    ENGINE_API ZealBoot ToBootManifest(const std::string& packagedGameModule) const;
    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static BuildSpec Load(const std::filesystem::path& path);
};

} // namespace Zeal
