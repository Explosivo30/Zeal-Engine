#include "GamePackager.h"
#include "AnimationStudio.h"
#include "Assets.h"
#include "Scene.h"
#include <NvBlastNotice.h>
#include "LiveScripts.h"
#include "../EngineRuntimeZeal/Platform.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

bool HasSkippedExtensionOrName(const fs::path& path) {
    std::string ext = path.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".tmp" || ext == ".bak" || ext == ".autosave" || ext == ".log" || ext == ".pdb") {
        return true;
    }
    const std::string name = path.filename().u8string();
    return name == ".DS_Store" || name == "Thumbs.db";
}

void CopyFileOverwrite(const fs::path& src, const fs::path& dst) {
    if (!dst.parent_path().empty()) {
        fs::create_directories(dst.parent_path());
    }
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing);
}

std::size_t CopyDirectoryFiltered(const fs::path& srcDir, const fs::path& dstDir) {
    std::size_t copied = 0;
    if (!fs::is_directory(srcDir)) return 0;

    fs::create_directories(dstDir);
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(srcDir)) {
        const fs::path rel = fs::relative(entry.path(), srcDir);
        if (rel.empty()) continue;

        bool skip = false;
        for (const fs::path& part : rel) {
            const std::string token = part.u8string();
            if (token == ".git" || token == ".autosave") {
                skip = true;
                break;
            }
        }
        if (skip) continue;

        const fs::path target = dstDir / rel;
        if (entry.is_directory()) {
            fs::create_directories(target);
        } else if (entry.is_regular_file() && !HasSkippedExtensionOrName(entry.path())) {
            CopyFileOverwrite(entry.path(), target);
            ++copied;
        }
    }
    return copied;
}

fs::path ResolveShadersDirectory(const fs::path& engineRoot) {
    if (fs::is_directory(engineRoot / "Shaders")) {
        return engineRoot / "Shaders";
    }
    const fs::path exeShaders = Zeal::Platform::ExecutableDirectory() / "Shaders";
    if (fs::is_directory(exeShaders)) {
        return exeShaders;
    }
    return {};
}

std::string BuildLgplComplianceNotice(const Zeal::ZealApp& app, Zeal::BuildPlatform platform) {
    const std::string runtimeLib = (platform == Zeal::BuildPlatform::WindowsX64)
        ? "EngineRuntimeZeal.dll"
        : "libEngineRuntimeZeal.so";
    std::ostringstream out;
    out << "ZEAL ENGINE RUNTIME — GNU LGPL v2.1 COMPLIANCE NOTICE\n\n"
        << "Application: " << app.appName << " (" << app.version << ")\n"
        << "Publisher:   " << app.company << "\n\n"
        << "This distribution dynamically links against Zeal Engine Runtime (" << runtimeLib << ").\n"
        << "In accordance with GNU Lesser General Public License v2.1 (LGPL-2.1) Section 6:\n"
        << "  1. " << runtimeLib << " is provided as a separate dynamically linked shared library.\n"
        << "  2. End users may replace " << runtimeLib << " with a modified, ABI-compatible version\n"
        << "     matching the runtime API contract declared in game.zboot.\n"
        << "  3. Game assets, scenes, and GameModule scripts remain the intellectual property of\n"
        << "     their respective copyright holders and are not covered by LGPL-2.1.\n\n"
        << "Full text of GNU LGPL v2.1: https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html\n";
    return out.str();
}

std::string BuildThirdPartyNotices(const Zeal::ZealApp& app) {
    std::ostringstream out;
    out << "THIRD-PARTY SOFTWARE NOTICES — " << app.appName << "\n"
        << "Built with Zeal Engine (Standalone ZealPlayer — zero ImGui/Editor code linked)\n\n"
        << "1. JoltPhysics — MIT License\n"
        << "   Copyright (c) Jorrit Rouwe\n"
        << "   https://github.com/jrouwe/JoltPhysics\n\n"
        << "2. GLFW — zlib/libpng License\n"
        << "   Copyright (c) 2002-2006 Marcus Geelnard, 2006-2019 Camilla Lowy\n"
        << "   https://www.glfw.org/\n\n"
        << "3. GLEW — Modified BSD / MIT License\n"
        << "   Copyright (c) 2002-2007 Milan Ikits, Marcelo E. Magallon\n"
        << "   https://glew.sourceforge.net/\n\n"
        << "4. GLM (OpenGL Mathematics) — MIT License\n"
        << "   Copyright (c) 2005-2024 G-Truc Creation\n"
        << "   https://github.com/g-truc/glm\n\n"
        << "5. cgltf — MIT License\n"
        << "   Copyright (c) 2018-2024 Johannes Kuhlmann\n"
        << "   https://github.com/jkuhlmann/cgltf\n\n"
        << "6. stb (stb_image, stb_truetype, stb_vorbis) — MIT / Public Domain\n"
        << "   Copyright (c) Sean Barrett\n"
        << "   https://github.com/nothings/stb\n\n"
        << "7. meshoptimizer — MIT License\n"
        << "   Copyright (c) 2016-2024 Arseny Kapoulkine\n"
        << "   https://github.com/zeux/meshoptimizer\n\n"
        << "8. miniaudio — MIT No Attribution / Public Domain\n"
        << "   Copyright (c) David Reid\n"
        << "   https://miniaud.io/\n\n"
        << "9. RecastNavigation — zlib License\n"
        << "   Copyright (c) 2009 Mikko Mononen\n"
        << "   https://github.com/recastnavigation/recastnavigation\n\n"
        << "10. nlohmann/json — MIT License\n"
        << "    Copyright (c) 2013-2024 Niels Lohmann\n"
        << "    https://github.com/nlohmann/json\n\n"
        << "11. NVIDIA Blast Authoring — BSD 3-Clause\n" << kBlastNotice;
    return out.str();
}

std::string BuildLinuxSteamLaunchScript(const std::string& safeExeName) {
    std::ostringstream out;
    out << "#!/usr/bin/env bash\n"
        << "set -euo pipefail\n"
        << "DIR=\"$(cd \"$(dirname \"${BASH_SOURCE[0]}\")\" && pwd)\"\n"
        << "export LD_LIBRARY_PATH=\"${DIR}:${LD_LIBRARY_PATH:-}\"\n"
        << "cd \"${DIR}\"\n"
        << "exec \"${DIR}/" << safeExeName << "\" \"$@\"\n";
    return out.str();
}

void MakeExecutableIfPossible(const fs::path& filePath) {
    std::error_code ec;
    fs::permissions(
        filePath,
        fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
        fs::perm_options::add,
        ec);
}

fs::path ResolveIconSourcePath(const fs::path& projectRoot, const std::string& iconAsset) {
    if (iconAsset.empty()) return {};
    const fs::path raw = fs::u8path(iconAsset);
    if (raw.is_absolute()) {
        return fs::is_regular_file(raw) ? raw : fs::path{};
    }
    const fs::path direct = projectRoot / raw;
    if (fs::is_regular_file(direct)) return direct;
    const fs::path underAssets = projectRoot / "Assets" / raw;
    if (fs::is_regular_file(underAssets)) return underAssets;
    return {};
}

} // namespace

PlatformTemplateStatus GamePackager::InspectPlatformAvailability(
    const fs::path& engineRoot,
    Zeal::BuildPlatform platform) {
    PlatformTemplateStatus status;
    status.platform = platform;

    const fs::path exeDir = Zeal::Platform::ExecutableDirectory();
    const fs::path repoRoot = engineRoot.has_parent_path() ? engineRoot.parent_path() : engineRoot;

    std::vector<fs::path> searchDirs;
    if (platform == Zeal::BuildPlatform::WindowsX64) {
        if (Zeal::CurrentHostPlatform() == Zeal::BuildPlatform::WindowsX64) {
            searchDirs.push_back(exeDir);
        }
        searchDirs.push_back(repoRoot / "Templates/win-x64");
        searchDirs.push_back(engineRoot / "Templates/win-x64");
        searchDirs.push_back(exeDir / "Templates/win-x64");

        for (const fs::path& dir : searchDirs) {
            const fs::path player = dir / "ZealPlayer.exe";
            const fs::path runtime = dir / "EngineRuntimeZeal.dll";
            if (fs::is_regular_file(player) && fs::is_regular_file(runtime)) {
                status.available = true;
                status.playerBinary = player;
                status.runtimeLibrary = runtime;
                status.templateDirectory = dir;
                if (fs::is_regular_file(dir / "glew32.dll")) {
                    status.glewLibrary = dir / "glew32.dll";
                } else if (fs::is_regular_file(engineRoot / "glew32.dll")) {
                    status.glewLibrary = engineRoot / "glew32.dll";
                }
                status.statusMessage = "Ready (" + dir.u8string() + ")";
                return status;
            }
        }
        status.statusMessage = "Template missing: build ZealPlayer target or place win-x64 binaries in Templates/win-x64/.";
        return status;
    }

    if (Zeal::CurrentHostPlatform() == Zeal::BuildPlatform::LinuxX64) {
        searchDirs.push_back(exeDir);
    }
    searchDirs.push_back(repoRoot / "Templates/linux-x64");
    searchDirs.push_back(engineRoot / "Templates/linux-x64");
    searchDirs.push_back(exeDir / "Templates/linux-x64");

    for (const fs::path& dir : searchDirs) {
        const fs::path player = dir / "ZealPlayer";
        const fs::path runtime = dir / "libEngineRuntimeZeal.so";
        if (fs::is_regular_file(player) && fs::is_regular_file(runtime)) {
            status.available = true;
            status.playerBinary = player;
            status.runtimeLibrary = runtime;
            status.templateDirectory = dir;
            status.statusMessage = "Ready (" + dir.u8string() + ")";
            return status;
        }
    }
    status.statusMessage =
        "Template missing: run Scripts/build_linux_wsl.sh or place GitHub Actions linux-x64 artifact in Templates/linux-x64/.";
    return status;
}

bool GamePackager::ProjectHasCppScripts(const fs::path& projectRoot) {
    const fs::path scriptsDir = projectRoot / "Scripts";
    if (!fs::is_directory(scriptsDir)) return false;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(scriptsDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".cpp") {
            return true;
        }
    }
    return false;
}

Zeal::BuildSpec GamePackager::LoadOrDefaultSpec(
    const fs::path& projectRoot,
    const std::string& fallbackAppName,
    const std::string& fallbackStartupScene) {
    const fs::path specPath = projectRoot / "game.zbuild";
    if (fs::is_regular_file(specPath)) {
        try {
            return Zeal::BuildSpec::Load(specPath);
        } catch (...) {
        }
    }

    Zeal::BuildSpec spec;
    spec.app.appName = fallbackAppName.empty() ? projectRoot.filename().u8string() : fallbackAppName;
    if (spec.app.appName.empty()) {
        spec.app.appName = "Zeal Game";
    }
    spec.app.executableName = Zeal::SanitizeExecutableName(spec.app.appName);
    spec.startupScene = fallbackStartupScene.empty()
        ? std::string("Assets/Scenes/Principal.zealscene")
        : fallbackStartupScene;
    spec.platform = Zeal::CurrentHostPlatform();
    return spec;
}

BuildPackageResult GamePackager::Package(
    const Zeal::BuildSpec& inputSpec,
    const fs::path& projectRoot,
    const fs::path& engineRoot,
    bool allowOpenFolder) {
    BuildPackageResult result;

    try {
        Zeal::BuildSpec spec = inputSpec;
        if (spec.app.appName.empty()) {
            result.error = "App name cannot be empty.";
            return result;
        }
        spec.app.executableName = Zeal::SanitizeExecutableName(
            spec.app.executableName.empty() ? spec.app.appName : spec.app.executableName);

        if (spec.startupScene.empty()) {
            result.error = "Select a startup scene before building.";
            return result;
        }
        const fs::path startupSceneFile = projectRoot / fs::u8path(spec.startupScene);
        if (!fs::is_regular_file(startupSceneFile)) {
            result.error = "Startup scene does not exist: " + startupSceneFile.u8string();
            return result;
        }

        // Resolve animation references before replacing any files in an existing build.
        const Scene startup = Scene::Load(startupSceneFile);
        std::unique_ptr<AssetManager> animationAssets;
        for (const GameObject& actor : startup.objects) {
            if (!actor.animator || actor.animator->animationAsset.empty()) continue;
            if (!animationAssets) animationAssets = std::make_unique<AssetManager>(projectRoot);
            AssetManager& assets = *animationAssets;
            const SkinnedModelAsset* model = actor.skinnedMesh ? assets.GetSkinnedAsset(actor.skinnedMesh->modelAsset) : nullptr;
            if (!model) throw std::runtime_error(actor.name + ": missing animated model");
            const AnimationDocument document = AnimationDocument::Load(assets.Path(actor.animator->animationAsset));
            AnimationPlayback playback;
            playback.Initialize(document, *model, &assets, &*actor.animator);
            for (const LayerPlayback& layer : playback.layers) {
                for (const AnimationDocument& state : layer.clips) {
                    if (!state.clip.voice.empty() && !fs::is_regular_file(assets.Path(state.clip.voice)))
                        throw std::runtime_error(actor.name + ": missing voice " + state.clip.voice);
                    if (!state.model.empty() && assets.ResolveKey(state.model) != assets.ResolveKey(actor.skinnedMesh->modelAsset))
                        throw std::runtime_error(actor.name + ": clip belongs to a different character");
                }
            }
        }

        const PlatformTemplateStatus tmpl = InspectPlatformAvailability(engineRoot, spec.platform);
        if (!tmpl.available) {
            result.error = tmpl.statusMessage;
            return result;
        }

        const fs::path shadersDir = ResolveShadersDirectory(engineRoot);
        if (shadersDir.empty()) {
            result.error = "Engine Shaders directory not found.";
            return result;
        }

        // Persist the project's BuildSpec recipe (game.zbuild).
        spec.Save(projectRoot / "game.zbuild");

        const fs::path outBase = spec.outputRoot.empty()
            ? (projectRoot / "Builds")
            : (fs::u8path(spec.outputRoot).is_absolute()
                ? fs::u8path(spec.outputRoot)
                : (projectRoot / fs::u8path(spec.outputRoot)));

        const fs::path outDir = outBase / spec.app.executableName / Zeal::BuildPlatformFolderName(spec.platform);
        fs::create_directories(outDir);

        const std::string exeFileName = (spec.platform == Zeal::BuildPlatform::WindowsX64)
            ? (spec.app.executableName + ".exe")
            : spec.app.executableName;
        const fs::path packagedExe = outDir / exeFileName;
        CopyFileOverwrite(tmpl.playerBinary, packagedExe);
        if (spec.platform == Zeal::BuildPlatform::LinuxX64) {
            MakeExecutableIfPossible(packagedExe);
        }

        const std::string runtimeFileName = (spec.platform == Zeal::BuildPlatform::WindowsX64)
            ? "EngineRuntimeZeal.dll"
            : "libEngineRuntimeZeal.so";
        CopyFileOverwrite(tmpl.runtimeLibrary, outDir / runtimeFileName);

        if (spec.platform == Zeal::BuildPlatform::WindowsX64) {
            if (!tmpl.glewLibrary.empty() && fs::is_regular_file(tmpl.glewLibrary)) {
                CopyFileOverwrite(tmpl.glewLibrary, outDir / "glew32.dll");
            } else {
                result.error = "Missing glew32.dll in template or engine directory; packaged Windows executable cannot start without it.";
                return result;
            }
        }

        std::string packagedGameModule;
        const bool hasScripts = ProjectHasCppScripts(projectRoot);
        const std::string hostModName = (spec.platform == Zeal::BuildPlatform::WindowsX64)
            ? "GameModule.dll"
            : "libGameModule.so";
        if (spec.compileScripts && hasScripts) {
            if (spec.platform == Zeal::CurrentHostPlatform()) {
                const fs::path builtModule = LiveScripts::Build(engineRoot, projectRoot / "Scripts");
                const std::string modName = builtModule.filename().u8string();
                CopyFileOverwrite(builtModule, outDir / modName);
                packagedGameModule = modName;
                result.includedGameModule = true;

                std::error_code ignored;
                fs::remove_all(builtModule.parent_path(), ignored);
            } else {
                const fs::path prebuiltCrossMod = tmpl.templateDirectory / hostModName;
                if (fs::is_regular_file(prebuiltCrossMod)) {
                    CopyFileOverwrite(prebuiltCrossMod, outDir / hostModName);
                    packagedGameModule = hostModName;
                    result.includedGameModule = true;
                } else {
                    result.warnings.push_back(
                        "Project contains C++ scripts that cannot be cross-compiled from this OS; "
                        "build " + hostModName + " on the target platform (or via WSL2/CI) and place it next to the game.");
                }
            }
        } else {
            // Remove any stale GameModule left over from a previous script-enabled build.
            std::error_code ignored;
            fs::remove(outDir / hostModName, ignored);
        }

        CopyDirectoryFiltered(shadersDir, outDir / "Shaders");
        result.assetsCopied = CopyDirectoryFiltered(projectRoot / "Assets", outDir / "Assets");

        Zeal::ZealApp packagedApp = spec.app;
        if (!spec.app.iconAsset.empty()) {
            const fs::path iconSource = ResolveIconSourcePath(projectRoot, spec.app.iconAsset);
            if (!iconSource.empty()) {
                // Ensure the icon file is also available inside the packaged folder for runtime GLFW window icon.
                const fs::path rawIconRel = fs::u8path(spec.app.iconAsset);
                const bool alreadyInsideOut =
                    !rawIconRel.is_absolute() &&
                    (fs::is_regular_file(outDir / rawIconRel) || fs::is_regular_file(outDir / "Assets" / rawIconRel));
                if (!alreadyInsideOut) {
                    const std::string ext = iconSource.extension().u8string();
                    const std::string bundledRel = "Assets/AppIcon" + (ext.empty() ? std::string(".png") : ext);
                    CopyFileOverwrite(iconSource, outDir / fs::u8path(bundledRel));
                    packagedApp.iconAsset = bundledRel;
                }

                if (spec.platform == Zeal::BuildPlatform::WindowsX64) {
                    std::string iconErr;
                    if (!Zeal::Platform::EmbedWindowsExecutableIcon(packagedExe, iconSource, &iconErr)) {
                        result.warnings.push_back("Could not embed Windows executable icon: " + iconErr);
                    }
                }
            } else {
                result.warnings.push_back("Configured app icon was not found: " + spec.app.iconAsset);
            }
        }

        // Copy optional external platform service plugins (e.g. ZealPlatformSteam / ZealPlatformEOS) if relevant
        const char* const pluginNames[2] = { "ZealPlatformSteam", "ZealPlatformEOS" };
        for (int p = 0; p < 2; ++p) {
            const std::string pluginFile = (spec.platform == Zeal::BuildPlatform::WindowsX64)
                ? (std::string(pluginNames[p]) + ".dll")
                : (std::string("lib") + pluginNames[p] + ".so");
            const fs::path fromProject = projectRoot / "Plugins" / pluginFile;
            const fs::path fromTemplate = tmpl.templateDirectory / pluginFile;
            const bool allowTemplateFallback = (p != 0) || (spec.app.steamAppId > 0);
            if (fs::is_regular_file(fromProject)) {
                CopyFileOverwrite(fromProject, outDir / pluginFile);
            } else if (allowTemplateFallback && fs::is_regular_file(fromTemplate)) {
                CopyFileOverwrite(fromTemplate, outDir / pluginFile);
            }
        }

        if (spec.app.steamAppId > 0) {
            Zeal::Platform::WriteFileAtomic(outDir / "steam_appid.txt", std::to_string(spec.app.steamAppId) + "\n");
            const std::string steamApiLib = (spec.platform == Zeal::BuildPlatform::WindowsX64)
                ? "steam_api64.dll"
                : "libsteam_api.so";
            const fs::path apiFromProject = projectRoot / "Plugins" / steamApiLib;
            const fs::path apiFromTemplate = tmpl.templateDirectory / steamApiLib;
            if (fs::is_regular_file(apiFromProject)) {
                CopyFileOverwrite(apiFromProject, outDir / steamApiLib);
            } else if (fs::is_regular_file(apiFromTemplate)) {
                CopyFileOverwrite(apiFromTemplate, outDir / steamApiLib);
            }
        }

        packagedApp.Save(outDir / "game.zapp");
        Zeal::ZealBoot packagedBoot = spec.ToBootManifest(packagedGameModule);

        // Ensure referenced splash screen images are bundled in the exported build.
        auto bundleSplashImage = [&](std::string& field, const char* fallbackStem, const char* label) {
            if (field.empty()) return;
            const fs::path src = ResolveIconSourcePath(projectRoot, field);
            if (src.empty()) {
                result.warnings.push_back(std::string("Configured splash ") + label + " was not found: " + field);
                return;
            }
            const fs::path rawRel = fs::u8path(field);
            const bool alreadyInsideOut =
                !rawRel.is_absolute() &&
                (fs::is_regular_file(outDir / rawRel) || fs::is_regular_file(outDir / "Assets" / rawRel));
            if (!alreadyInsideOut) {
                const std::string ext = src.extension().u8string();
                const std::string bundledRel = std::string("Assets/Splash/") + fallbackStem + (ext.empty() ? ".png" : ext);
                CopyFileOverwrite(src, outDir / fs::u8path(bundledRel));
                field = bundledRel;
            }
        };
        bundleSplashImage(packagedBoot.splash.backgroundImage, "SplashBackground", "background image");
        bundleSplashImage(packagedBoot.splash.logoImage, "SplashLogo", "logo image");

        packagedBoot.Save(outDir / "game.zboot");

        if (spec.platform == Zeal::BuildPlatform::LinuxX64) {
            const fs::path launchScript = outDir / "launch.sh";
            Zeal::Platform::WriteFileAtomic(launchScript, BuildLinuxSteamLaunchScript(spec.app.executableName));
            MakeExecutableIfPossible(launchScript);
        }

        const fs::path licensesDir = outDir / "Licenses";
        fs::create_directories(licensesDir);
        Zeal::Platform::WriteFileAtomic(
            licensesDir / "LICENSE-LGPL-2.1.txt",
            BuildLgplComplianceNotice(spec.app, spec.platform));
        Zeal::Platform::WriteFileAtomic(
            licensesDir / "THIRD_PARTY_NOTICES.txt",
            BuildThirdPartyNotices(spec.app));

        result.success = true;
        result.outputDirectory = outDir;
        result.executablePath = packagedExe;

        if (allowOpenFolder && spec.openOutputFolder) {
            Zeal::Platform::OpenFolderInFileManager(outDir);
        }
    } catch (const std::exception& error) {
        result.success = false;
        result.error = error.what();
    }

    return result;
}
