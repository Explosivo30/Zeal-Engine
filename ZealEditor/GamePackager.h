#pragma once

#include "../EngineRuntimeZeal/ZealBoot.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

struct PlatformTemplateStatus {
    Zeal::BuildPlatform platform = Zeal::BuildPlatform::WindowsX64;
    bool available = false;
    std::filesystem::path playerBinary;
    std::filesystem::path runtimeLibrary;
    std::filesystem::path glewLibrary;
    std::filesystem::path templateDirectory;
    std::string statusMessage;
};

struct BuildPackageResult {
    bool success = false;
    std::filesystem::path outputDirectory;
    std::filesystem::path executablePath;
    std::size_t assetsCopied = 0;
    bool includedGameModule = false;
    std::vector<std::string> warnings;
    std::string error;
};

// Packages standalone ZealPlayer builds for Windows x64 and Linux x64 (Steam Runtime).
class GamePackager {
public:
    static PlatformTemplateStatus InspectPlatformAvailability(
        const std::filesystem::path& engineRoot,
        Zeal::BuildPlatform platform);

    static bool ProjectHasCppScripts(const std::filesystem::path& projectRoot);

    static Zeal::BuildSpec LoadOrDefaultSpec(
        const std::filesystem::path& projectRoot,
        const std::string& fallbackAppName,
        const std::string& fallbackStartupScene);

    static BuildPackageResult Package(
        const Zeal::BuildSpec& spec,
        const std::filesystem::path& projectRoot,
        const std::filesystem::path& engineRoot,
        bool allowOpenFolder = true);
};
