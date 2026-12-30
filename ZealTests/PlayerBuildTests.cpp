#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/LoadProfiler.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/SceneManager.h"
#include "../EngineRuntimeZeal/SplashScreen.h"
#include "../EngineRuntimeZeal/ZealBoot.h"
#include "GamePackager.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("PlayerBuildTest failed: ") + message);
    }
}

void WriteTextFile(const fs::path& path, const std::string& content) {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
    if (!out) throw std::runtime_error("Could not write test file: " + path.u8string());
}

std::string ReadTextFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Could not read test file: " + path.u8string());
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void TestManifestRoundTripAndSanitization() {
    Require(Zeal::SanitizeExecutableName("My Awesome Game!!") == "My_Awesome_Game",
            "SanitizeExecutableName normalizes spaces and strips punctuation");
    Require(Zeal::SanitizeExecutableName("   ") == "ZealGame",
            "SanitizeExecutableName falls back to ZealGame");

    Require(Zeal::BuildPlatformFromId("linux64") == Zeal::BuildPlatform::LinuxX64,
            "BuildPlatformFromId parses linux64");
    Require(Zeal::BuildPlatformFromId("win64") == Zeal::BuildPlatform::WindowsX64,
            "BuildPlatformFromId parses win64");

    const fs::path tmpDir = fs::temp_directory_path() /
        ("ZealBootTest-" + std::to_string(Zeal::Platform::ProcessId()));
    fs::create_directories(tmpDir);
    struct Guard {
        fs::path p;
        ~Guard() { std::error_code ec; fs::remove_all(p, ec); }
    } guard{ tmpDir };

    Zeal::BuildSpec spec;
    spec.app.appName = "Starlight Odyssey";
    spec.app.executableName = Zeal::SanitizeExecutableName(spec.app.appName);
    spec.app.version = "1.2.3";
    spec.app.company = "Zeal Works";
    spec.app.steamAppId = 480;
    spec.startupScene = "Assets/Scenes/Intro.zealscene";
    spec.outputRoot = "Builds";
    spec.platform = Zeal::BuildPlatform::LinuxX64;
    spec.windowWidth = 1920;
    spec.windowHeight = 1080;
    spec.fullscreen = true;
    spec.vsync = false;
    spec.resizable = true;
    spec.compileScripts = true;
    spec.openOutputFolder = false;

    const fs::path specPath = tmpDir / "game.zbuild";
    spec.Save(specPath);
    const Zeal::BuildSpec loadedSpec = Zeal::BuildSpec::Load(specPath);
    Require(loadedSpec.app.appName == "Starlight Odyssey", "BuildSpec appName round-trip");
    Require(loadedSpec.app.executableName == "Starlight_Odyssey", "BuildSpec executableName round-trip");
    Require(loadedSpec.app.version == "1.2.3", "BuildSpec version round-trip");
    Require(loadedSpec.app.company == "Zeal Works", "BuildSpec company round-trip");
    Require(loadedSpec.app.steamAppId == 480u, "BuildSpec steamAppId round-trip");
    Require(loadedSpec.platform == Zeal::BuildPlatform::LinuxX64, "BuildSpec platform round-trip");
    Require(loadedSpec.windowWidth == 1920 && loadedSpec.windowHeight == 1080, "BuildSpec resolution round-trip");
    Require(loadedSpec.fullscreen && !loadedSpec.vsync, "BuildSpec video flags round-trip");
    Require(!loadedSpec.openOutputFolder, "BuildSpec openOutputFolder round-trip");

    const fs::path appPath = tmpDir / "game.zapp";
    spec.app.Save(appPath);
    const Zeal::ZealApp loadedApp = Zeal::ZealApp::Load(appPath);
    Require(loadedApp.appName == spec.app.appName && loadedApp.steamAppId == 480u, "ZealApp round-trip");

    Zeal::ZealBoot boot = spec.ToBootManifest("libGameModule.so");
    const fs::path bootPath = tmpDir / "game.zboot";
    boot.Save(bootPath);
    const Zeal::ZealBoot loadedBoot = Zeal::ZealBoot::Load(bootPath);
    Require(loadedBoot.IsCompatibleWithCurrentRuntime(), "ZealBoot matches current runtime API version");
    Require(loadedBoot.startupScene == "Assets/Scenes/Intro.zealscene", "ZealBoot startupScene round-trip");
    Require(loadedBoot.gameModule == "libGameModule.so", "ZealBoot gameModule round-trip");

    Zeal::ZealBoot mismatched = loadedBoot;
    mismatched.runtimeApiVersion = GetRuntimeApiVersion() + 99;
    Require(!mismatched.IsCompatibleWithCurrentRuntime(), "ZealBoot detects runtime API mismatch");
}

void TestGamePackagerWindowsAndLinuxTemplates(const fs::path& tempRoot) {
    const fs::path fakeRepo = tempRoot / "repo";
    const fs::path fakeEngine = fakeRepo / "ZealEditor";
    const fs::path fakeProject = tempRoot / "MyGameProject";

    // Create minimal shaders & mock Linux/Windows templates
    WriteTextFile(fakeEngine / "Shaders/Scene.vert", "#version 460 core\nvoid main(){}\n");
    WriteTextFile(fakeRepo / "Templates/linux-x64/ZealPlayer", "ELF_MOCK_PLAYER");
    WriteTextFile(fakeRepo / "Templates/linux-x64/libEngineRuntimeZeal.so", "ELF_MOCK_RUNTIME");

    // Create a mock project with scene, .zref GUID sidecar, and a disposable .tmp file
    Scene demoScene;
    GameObject cam;
    cam.name = "Main Camera";
    cam.mesh.clear();
    cam.camera = CameraComponent{};
    cam.camera->main = true;
    demoScene.Add(std::move(cam));
    demoScene.Save(fakeProject / "Assets/Scenes/Level01.zealscene");
    WriteTextFile(fakeProject / "Assets/Scenes/Level01.zealscene.zref", "{\"guid\":\"11111111-2222-3333-4444-555555555555\"}\n");
    WriteTextFile(fakeProject / "Assets/temp_junk.tmp", "should_not_be_copied");

    const PlatformTemplateStatus linuxStatus =
        GamePackager::InspectPlatformAvailability(fakeEngine, Zeal::BuildPlatform::LinuxX64);
    Require(linuxStatus.available, "Linux template detected under Templates/linux-x64/");

    Zeal::BuildSpec linuxSpec = GamePackager::LoadOrDefaultSpec(
        fakeProject, "Chrono Drift", "Assets/Scenes/Level01.zealscene");
    linuxSpec.app.company = "Rebel Forge";
    linuxSpec.app.version = "0.9.0";
    linuxSpec.platform = Zeal::BuildPlatform::LinuxX64;
    linuxSpec.openOutputFolder = false;

    const BuildPackageResult linuxBuild =
        GamePackager::Package(linuxSpec, fakeProject, fakeEngine, false);
    Require(linuxBuild.success, "Linux cross-packaging succeeded");
    Require(!linuxBuild.includedGameModule, "No GameModule required when Scripts/ is absent");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "Chrono_Drift"), "Renamed Linux executable created");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "libEngineRuntimeZeal.so"), "Linux runtime library copied");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "launch.sh"), "Linux Steam launch.sh generated");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "game.zapp"), "game.zapp emitted");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "game.zboot"), "game.zboot emitted");
    Require(fs::is_regular_file(fakeProject / "game.zbuild"), "game.zbuild saved in project root");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "Assets/Scenes/Level01.zealscene"), "Scene copied");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "Assets/Scenes/Level01.zealscene.zref"), ".zref GUID sidecar preserved");
    Require(!fs::exists(linuxBuild.outputDirectory / "Assets/temp_junk.tmp"), "Transient .tmp files excluded");
    Require(fs::is_regular_file(linuxBuild.outputDirectory / "Shaders/Scene.vert"), "Shaders copied");

    const std::string lgplText = ReadTextFile(linuxBuild.outputDirectory / "Licenses/LICENSE-LGPL-2.1.txt");
    const std::string noticesText = ReadTextFile(linuxBuild.outputDirectory / "Licenses/THIRD_PARTY_NOTICES.txt");
    const std::string launchText = ReadTextFile(linuxBuild.outputDirectory / "launch.sh");
    Require(lgplText.find("libEngineRuntimeZeal.so") != std::string::npos, "LGPL notice references Linux runtime");
    Require(noticesText.find("JoltPhysics") != std::string::npos &&
            noticesText.find("RecastNavigation") != std::string::npos,
            "Third-party notices include Jolt and Recast");
    Require(launchText.find("LD_LIBRARY_PATH") != std::string::npos &&
            launchText.find("Chrono_Drift") != std::string::npos,
            "launch.sh sets LD_LIBRARY_PATH and execs renamed binary");

    const Zeal::ZealBoot packagedBoot = Zeal::ZealBoot::Load(linuxBuild.outputDirectory / "game.zboot");
    Require(packagedBoot.startupScene == "Assets/Scenes/Level01.zealscene", "Packaged game.zboot startupScene matches");
    Require(packagedBoot.gameModule.empty(), "Packaged game.zboot gameModule empty when no scripts");

    // Verify native host platform packaging when ZealPlayer is built alongside ZealTests
    const PlatformTemplateStatus hostStatus =
        GamePackager::InspectPlatformAvailability(fakeEngine, Zeal::CurrentHostPlatform());
    if (hostStatus.available) {
        Zeal::BuildSpec hostSpec = linuxSpec;
        hostSpec.platform = Zeal::CurrentHostPlatform();
        const BuildPackageResult hostBuild =
            GamePackager::Package(hostSpec, fakeProject, fakeEngine, false);
        Require(hostBuild.success, "Host platform packaging succeeded using built ZealPlayer");
        Require(fs::is_regular_file(hostBuild.executablePath), "Host packaged executable exists");
    }
}

void AppendLE16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
}

void AppendLE32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
}

void WriteBinaryFile(const fs::path& path, const std::vector<std::uint8_t>& data) {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!out) throw std::runtime_error("Could not write binary test file: " + path.u8string());
}

void WriteSolidTestBmp32(const fs::path& path, int w, int h,
                         std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    const std::uint32_t pixelBytes = static_cast<std::uint32_t>(w * h * 4);
    const std::uint32_t fileSize = 14u + 40u + pixelBytes;
    std::vector<std::uint8_t> bmp;
    bmp.reserve(fileSize);
    bmp.push_back('B'); bmp.push_back('M');
    AppendLE32(bmp, fileSize);
    AppendLE16(bmp, 0); AppendLE16(bmp, 0);
    AppendLE32(bmp, 54u);
    AppendLE32(bmp, 40u);
    AppendLE32(bmp, static_cast<std::uint32_t>(w));
    AppendLE32(bmp, static_cast<std::uint32_t>(h));
    AppendLE16(bmp, 1u);
    AppendLE16(bmp, 32u);
    AppendLE32(bmp, 0u);
    AppendLE32(bmp, pixelBytes);
    AppendLE32(bmp, 0u); AppendLE32(bmp, 0u); AppendLE32(bmp, 0u); AppendLE32(bmp, 0u);
    for (int i = 0; i < w * h; ++i) {
        bmp.push_back(b); bmp.push_back(g); bmp.push_back(r); bmp.push_back(a);
    }
    WriteBinaryFile(path, bmp);
}

void WriteSolidTestIco32(const fs::path& path, int size,
                         std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    const std::size_t xorSize = static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4u;
    const std::size_t andStride = ((static_cast<std::size_t>(size) + 31u) / 32u) * 4u;
    const std::size_t andSize = andStride * static_cast<std::size_t>(size);
    const std::uint32_t dibSize = static_cast<std::uint32_t>(40u + xorSize + andSize);

    std::vector<std::uint8_t> ico;
    ico.reserve(6u + 16u + dibSize);
    AppendLE16(ico, 0u); AppendLE16(ico, 1u); AppendLE16(ico, 1u);
    ico.push_back(size >= 256 ? 0u : static_cast<std::uint8_t>(size));
    ico.push_back(size >= 256 ? 0u : static_cast<std::uint8_t>(size));
    ico.push_back(0u); ico.push_back(0u);
    AppendLE16(ico, 1u); AppendLE16(ico, 32u);
    AppendLE32(ico, dibSize);
    AppendLE32(ico, 22u);

    AppendLE32(ico, 40u);
    AppendLE32(ico, static_cast<std::uint32_t>(size));
    AppendLE32(ico, static_cast<std::uint32_t>(size * 2));
    AppendLE16(ico, 1u); AppendLE16(ico, 32u); AppendLE32(ico, 0u);
    AppendLE32(ico, static_cast<std::uint32_t>(xorSize + andSize));
    AppendLE32(ico, 0u); AppendLE32(ico, 0u); AppendLE32(ico, 0u); AppendLE32(ico, 0u);
    for (int i = 0; i < size * size; ++i) {
        ico.push_back(b); ico.push_back(g); ico.push_back(r); ico.push_back(a);
    }
    ico.resize(ico.size() + andSize, 0u);
    WriteBinaryFile(path, ico);
}

void TestIconDecodingAndWindowsResourceEmbedding(const fs::path& tempRoot) {
    const fs::path fakeRepo = tempRoot / "icon_repo";
    const fs::path fakeEngine = fakeRepo / "ZealEditor";
    const fs::path fakeProject = tempRoot / "IconGameProject";
    WriteTextFile(fakeEngine / "Shaders/Scene.vert", "#version 460 core\nvoid main(){}\n");

    Scene demoScene;
    GameObject cam;
    cam.name = "Main Camera";
    cam.mesh.clear();
    cam.camera = CameraComponent{};
    cam.camera->main = true;
    demoScene.Add(std::move(cam));
    demoScene.Save(fakeProject / "Assets/Scenes/Main.zealscene");

    const fs::path bmpIcon = fakeProject / "Assets/Icons/app_icon.bmp";
    const fs::path icoIcon = fakeProject / "Assets/Icons/app_icon.ico";
    WriteSolidTestBmp32(bmpIcon, 64, 64, 0x22, 0x88, 0xEE, 0xFF);
    WriteSolidTestIco32(icoIcon, 32, 0xEE, 0x55, 0x11, 0xFF);

    Zeal::Platform::RgbaImage decodedBmp;
    std::string err;
    Require(Zeal::Platform::LoadIconImageRGBA(bmpIcon, decodedBmp, &err), "LoadIconImageRGBA decodes 32-bit BMP");
    Require(decodedBmp.width == 64 && decodedBmp.height == 64 && decodedBmp.pixels.size() == 64u * 64u * 4u,
            "Decoded BMP dimensions match 64x64 RGBA");
    Require(decodedBmp.pixels[0] == 0x22 && decodedBmp.pixels[1] == 0x88 && decodedBmp.pixels[2] == 0xEE,
            "Decoded BMP RGB channels match");

    Zeal::Platform::RgbaImage decodedIco;
    Require(Zeal::Platform::LoadIconImageRGBA(icoIcon, decodedIco, &err), "LoadIconImageRGBA decodes 32-bit .ico DIB");
    Require(decodedIco.width == 32 && decodedIco.height == 32 && decodedIco.pixels.size() == 32u * 32u * 4u,
            "Decoded .ico dimensions match 32x32 RGBA");
    Require(decodedIco.pixels[0] == 0xEE && decodedIco.pixels[1] == 0x55 &&
            decodedIco.pixels[2] == 0x11 && decodedIco.pixels[3] == 0xFF,
            "Decoded .ico RGBA channels match");

#if defined(_WIN32)
    const PlatformTemplateStatus winStatus =
        GamePackager::InspectPlatformAvailability(fakeEngine, Zeal::BuildPlatform::WindowsX64);
    if (winStatus.available) {
        Zeal::BuildSpec winSpec = GamePackager::LoadOrDefaultSpec(
            fakeProject, "Icon Test Game", "Assets/Scenes/Main.zealscene");
        winSpec.platform = Zeal::BuildPlatform::WindowsX64;
        winSpec.openOutputFolder = false;
        winSpec.app.iconAsset = "Assets/Icons/app_icon.bmp";

        const BuildPackageResult build =
            GamePackager::Package(winSpec, fakeProject, fakeEngine, false);
        Require(build.success, "Windows build with raster icon succeeded");
        Require(build.warnings.empty(), "Windows build with valid icon produced no warnings");

        const Zeal::ZealApp packagedApp = Zeal::ZealApp::Load(build.outputDirectory / "game.zapp");
        Require(packagedApp.iconAsset == "Assets/Icons/app_icon.bmp", "Packaged game.zapp preserves iconAsset");
        Require(fs::is_regular_file(build.outputDirectory / "Assets/Icons/app_icon.bmp"),
                "Icon asset copied into packaged Assets/");

        const LPCWSTR kRtIconW = MAKEINTRESOURCEW(3);
        const LPCWSTR kRtGroupIconW = MAKEINTRESOURCEW(14);
        HMODULE mod = LoadLibraryExW(build.executablePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        Require(mod != nullptr, "Packaged .exe can be loaded as Win32 datafile for resource inspection");
        HRSRC groupRes = FindResourceW(mod, MAKEINTRESOURCEW(1), kRtGroupIconW);
        HRSRC icon1Res = FindResourceW(mod, MAKEINTRESOURCEW(1), kRtIconW);
        HRSRC icon5Res = FindResourceW(mod, MAKEINTRESOURCEW(5), kRtIconW);
        const DWORD groupSize = groupRes ? SizeofResource(mod, groupRes) : 0;
        const DWORD icon5Size = icon5Res ? SizeofResource(mod, icon5Res) : 0;
        FreeLibrary(mod);
        Require(groupRes != nullptr && groupSize == 6u + 5u * 14u,
                "Packaged .exe embeds RT_GROUP_ICON with 5 multi-size entries (16/32/48/64/256)");
        Require(icon1Res != nullptr && icon5Res != nullptr && icon5Size > 40u,
                "Packaged .exe embeds RT_ICON frames including 256x256 DIB");

        // Also verify native .ico pass-through embedding
        winSpec.app.executableName = "Icon_Test_Ico";
        winSpec.app.iconAsset = "Assets/Icons/app_icon.ico";
        const BuildPackageResult icoBuild =
            GamePackager::Package(winSpec, fakeProject, fakeEngine, false);
        Require(icoBuild.success && icoBuild.warnings.empty(), "Windows build with native .ico succeeded cleanly");
        HMODULE icoMod = LoadLibraryExW(icoBuild.executablePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        Require(icoMod != nullptr, "Packaged .ico .exe loads as Win32 datafile");
        HRSRC icoGroup = FindResourceW(icoMod, MAKEINTRESOURCEW(1), kRtGroupIconW);
        const DWORD icoGroupSize = icoGroup ? SizeofResource(icoMod, icoGroup) : 0;
        FreeLibrary(icoMod);
        Require(icoGroup != nullptr && icoGroupSize == 6u + 1u * 14u,
                "Packaged .ico .exe embeds native RT_GROUP_ICON with exact 1 frame");
    }
#endif
}

void TestSplashConfigSerializationAndPackaging(const fs::path& tempRoot) {
    // 1. Round-trip SplashScreenConfig in BuildSpec & ZealBoot
    const fs::path cfgDir = tempRoot / "splash_cfg";
    fs::create_directories(cfgDir);

    Zeal::BuildSpec spec;
    spec.app.appName = "Aurora Runner";
    spec.startupScene = "Assets/Scenes/Intro.zealscene";
    spec.splash.enabled = true;
    spec.splash.backgroundImage = "Assets/UI/bg.bmp";
    spec.splash.backgroundScaleMode = Zeal::SplashScaleMode::Contain;
    spec.splash.backgroundColor = { 0.1f, 0.2f, 0.3f, 1.0f };
    spec.splash.logoImage = "Assets/UI/logo.bmp";
    spec.splash.logoPosition = { 0.45f, 0.35f };
    spec.splash.logoSize = { 0.32f, 0.24f };
    spec.splash.logoScaleMode = Zeal::SplashScaleMode::Native;
    spec.splash.loadingText = "Preparing world...";
    spec.splash.showPhaseText = false;
    spec.splash.textSize = 28.0f;
    spec.splash.textColor = { 0.9f, 0.85f, 0.7f, 1.0f };
    spec.splash.showSpinner = true;
    spec.splash.spinnerStyle = Zeal::SplashSpinnerStyle::Dots;
    spec.splash.spinnerColor = { 1.0f, 0.6f, 0.2f, 1.0f };
    spec.splash.showProgressBar = true;
    spec.splash.progressBarPosition = { 0.5f, 0.85f };
    spec.splash.progressBarSize = { 0.55f, 0.02f };
    spec.splash.progressTrackColor = { 0.1f, 0.1f, 0.12f, 0.8f };
    spec.splash.progressFillColor = { 0.2f, 0.9f, 0.5f, 1.0f };
    spec.splash.fadeInDuration = 0.4f;
    spec.splash.fadeOutDuration = 0.6f;
    spec.splash.minDisplayDuration = 1.25f;

    const fs::path zbuildPath = cfgDir / "game.zbuild";
    spec.Save(zbuildPath);
    const Zeal::BuildSpec loadedSpec = Zeal::BuildSpec::Load(zbuildPath);
    Require(loadedSpec.splash.enabled, "Splash enabled round-trip");
    Require(loadedSpec.splash.backgroundImage == "Assets/UI/bg.bmp", "Splash backgroundImage round-trip");
    Require(loadedSpec.splash.backgroundScaleMode == Zeal::SplashScaleMode::Contain, "Splash bg scale mode round-trip");
    Require(loadedSpec.splash.logoImage == "Assets/UI/logo.bmp", "Splash logoImage round-trip");
    Require(loadedSpec.splash.logoScaleMode == Zeal::SplashScaleMode::Native, "Splash logo scale mode round-trip");
    Require(loadedSpec.splash.loadingText == "Preparing world...", "Splash loadingText round-trip");
    Require(!loadedSpec.splash.showPhaseText, "Splash showPhaseText round-trip");
    Require(loadedSpec.splash.spinnerStyle == Zeal::SplashSpinnerStyle::Dots, "Splash spinnerStyle round-trip");
    Require(std::fabs(loadedSpec.splash.fadeInDuration - 0.4f) < 1e-4f, "Splash fadeInDuration round-trip");
    Require(std::fabs(loadedSpec.splash.fadeOutDuration - 0.6f) < 1e-4f, "Splash fadeOutDuration round-trip");
    Require(std::fabs(loadedSpec.splash.minDisplayDuration - 1.25f) < 1e-4f, "Splash minDisplayDuration round-trip");

    const fs::path zbootPath = cfgDir / "game.zboot";
    loadedSpec.ToBootManifest("").Save(zbootPath);
    const Zeal::ZealBoot loadedBoot = Zeal::ZealBoot::Load(zbootPath);
    Require(loadedBoot.splash.logoImage == "Assets/UI/logo.bmp", "ZealBoot splash logo round-trip");
    Require(loadedBoot.splash.spinnerStyle == Zeal::SplashSpinnerStyle::Dots, "ZealBoot splash spinner round-trip");

    // 2. Backward compatibility: legacy game.zbuild / game.zboot with NO "splash" block
    const fs::path legacyBuildPath = cfgDir / "legacy.zbuild";
    WriteTextFile(legacyBuildPath,
                  "{\"schemaVersion\":1,\"app\":{\"appName\":\"Legacy\"},\"startupScene\":\"Assets/Scenes/Main.zealscene\"}\n");
    const Zeal::BuildSpec legacySpec = Zeal::BuildSpec::Load(legacyBuildPath);
    Require(legacySpec.splash.enabled, "Legacy game.zbuild defaults splash.enabled to true");
    Require(legacySpec.splash.loadingText == "Loading...", "Legacy game.zbuild defaults loadingText");

    const fs::path legacyBootPath = cfgDir / "legacy.zboot";
    WriteTextFile(legacyBootPath,
                  "{\"schemaVersion\":1,\"runtimeApiVersion\":" + std::to_string(GetRuntimeApiVersion()) +
                  ",\"startupScene\":\"Assets/Scenes/Main.zealscene\"}\n");
    const Zeal::ZealBoot legacyBoot = Zeal::ZealBoot::Load(legacyBootPath);
    Require(legacyBoot.splash.enabled && legacyBoot.splash.showProgressBar, "Legacy game.zboot defaults splash cleanly");

    // 3. Splash image layout math
    const Zeal::SplashRectResult contain = Zeal::ComputeSplashImageLayout(0.0f, 0.0f, 1000.0f, 500.0f, 400, 400, Zeal::SplashScaleMode::Contain);
    Require(std::fabs(contain.width - 500.0f) < 1e-3f && std::fabs(contain.height - 500.0f) < 1e-3f &&
            std::fabs(contain.x - 250.0f) < 1e-3f, "Contain centers square image in 2:1 box");
    const Zeal::SplashRectResult cover = Zeal::ComputeSplashImageLayout(0.0f, 0.0f, 1000.0f, 500.0f, 400, 400, Zeal::SplashScaleMode::Cover);
    Require(std::fabs(cover.v0 - 0.25f) < 1e-3f && std::fabs(cover.v1 - 0.75f) < 1e-3f,
            "Cover crops V cleanly for square image in 2:1 box");

    // 4. GamePackager exports splash config + copies both project-relative and external splash images
    const fs::path fakeRepo = tempRoot / "splash_repo";
    const fs::path fakeEngine = fakeRepo / "ZealEditor";
    const fs::path fakeProject = tempRoot / "SplashProject";
    WriteTextFile(fakeEngine / "Shaders/Scene.vert", "#version 460 core\nvoid main(){}\n");
    WriteTextFile(fakeRepo / "Templates/linux-x64/ZealPlayer", "ELF_MOCK_PLAYER");
    WriteTextFile(fakeRepo / "Templates/linux-x64/libEngineRuntimeZeal.so", "ELF_MOCK_RUNTIME");

    Scene s;
    GameObject cam;
    cam.name = "Camera";
    cam.mesh.clear();
    cam.camera = CameraComponent{};
    s.Add(std::move(cam));
    s.Save(fakeProject / "Assets/Scenes/Start.zealscene");

    // One image inside Assets/, one external image outside project Assets/
    WriteSolidTestBmp32(fakeProject / "Assets/UI/splash_bg.bmp", 32, 32, 20, 30, 40, 255);
    const fs::path externalLogo = tempRoot / "external_brand_logo.bmp";
    WriteSolidTestBmp32(externalLogo, 16, 16, 240, 180, 60, 255);

    Zeal::BuildSpec pkgSpec = GamePackager::LoadOrDefaultSpec(
        fakeProject, "Splash Test", "Assets/Scenes/Start.zealscene");
    pkgSpec.platform = Zeal::BuildPlatform::LinuxX64;
    pkgSpec.openOutputFolder = false;
    pkgSpec.splash.enabled = true;
    pkgSpec.splash.backgroundImage = "Assets/UI/splash_bg.bmp";
    pkgSpec.splash.logoImage = externalLogo.u8string();
    pkgSpec.splash.loadingText = "Booting...";

    const BuildPackageResult pkg = GamePackager::Package(pkgSpec, fakeProject, fakeEngine, false);
    Require(pkg.success, "GamePackager succeeded with splash assets");
    Require(pkg.warnings.empty(), "GamePackager produced no warnings for valid splash assets");

    const Zeal::ZealBoot packagedBoot = Zeal::ZealBoot::Load(pkg.outputDirectory / "game.zboot");
    Require(packagedBoot.splash.loadingText == "Booting...", "Packaged game.zboot preserves splash loadingText");
    Require(packagedBoot.splash.backgroundImage == "Assets/UI/splash_bg.bmp", "Packaged splash bg keeps relative path");
    Require(fs::is_regular_file(pkg.outputDirectory / fs::u8path(packagedBoot.splash.backgroundImage)),
            "Packaged splash background file exists");
    Require(packagedBoot.splash.logoImage == "Assets/Splash/SplashLogo.bmp",
            "External splash logo bundled under Assets/Splash/");
    Require(fs::is_regular_file(pkg.outputDirectory / fs::u8path(packagedBoot.splash.logoImage)),
            "Bundled external splash logo file exists");
}

void TestAsyncSceneLoadingAndInstrumentation(const fs::path& tempRoot) {
    const fs::path projDir = tempRoot / "AsyncSceneProj";
    fs::create_directories(projDir / "Assets/Scenes");
    fs::create_directories(projDir / "Assets/Models");
    fs::create_directories(projDir / "Assets/Textures");

    // Create real assets referenced by scenes (OBJ mesh + BMP texture)
    WriteTextFile(projDir / "Assets/Models/Crate.obj",
                  "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n");
    WriteSolidTestBmp32(projDir / "Assets/Textures/Crate.bmp", 16, 16, 200, 120, 40, 255);

    Scene levelA;
    {
        GameObject crate;
        crate.name = "CrateA";
        crate.mesh = "Assets/Models/Crate.obj";
        crate.texture = "Assets/Textures/Crate.bmp";
        levelA.Add(std::move(crate));
    }
    levelA.Save(projDir / "Assets/Scenes/LevelA.zealscene");

    Scene levelB;
    {
        GameObject objB;
        objB.name = "BeaconB";
        objB.mesh = "Assets/Models/MissingMeshDoesNotCrash.obj";
        levelB.Add(std::move(objB));
    }
    levelB.Save(projDir / "Assets/Scenes/LevelB.zealscene");

    WriteTextFile(projDir / "Assets/Scenes/Corrupt.zealscene", "{ not valid json !!!");

    AssetManager assets(projDir);
    Scene activeScene;
    int loadedCallbacks = 0;
    auto onLoaded = [](void* ud) { ++(*static_cast<int*>(ud)); };
    SceneManager::Bind(&activeScene, projDir, onLoaded, &loadedCallbacks, &assets);

    // 1. LoadProfiler session + Async load with SetAllowSceneActivation(false -> true)
    Zeal::LoadProfiler::BeginSession("TestAsyncLoad");
    Zeal::LoadProfiler::MarkFirstVisibleFrame();

    AsyncSceneLoadOperation opA = SceneManager::LoadSceneAsync("LevelA");
    Require(opA.IsValid() && !opA.HasFailed() && static_cast<bool>(opA), "LoadSceneAsync returns valid operation");
    opA.SetAllowSceneActivation(false);
    Require(!opA.GetAllowSceneActivation(), "SetAllowSceneActivation(false) persisted");

    bool reachedReady = false;
    for (int i = 0; i < 400; ++i) {
        SceneManager::Pump(8.0);
        if (opA.IsReadyToActivate()) {
            reachedReady = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Require(reachedReady, "Async operation paused at ReadyToActivate when allowSceneActivation=false");
    Require(!opA.IsDone(), "Operation is not done before activation is allowed");
    Require(opA.GetProgress() >= 0.90f && opA.GetProgress() < 1.0f, "Progress reaches >= 0.90 before activation");
    Require(loadedCallbacks == 0, "Scene activation callback has not fired while paused");

    // Allow activation and pump to completion
    opA.SetAllowSceneActivation(true);
    Require(SceneManager::Pump(8.0), "Pump activates scene once allowed");
    Require(opA.IsDone() && !opA.HasFailed(), "Operation completes cleanly");
    Require(opA.GetProgress() >= 0.999f, "Progress reaches 1.0 on completion");
    Require(loadedCallbacks == 1, "Activation callback fired once");
    Require(std::string(SceneManager::GetActiveSceneName()) == "LevelA", "Active scene name updated to LevelA");
    Require(activeScene.objects.size() == 1 && activeScene.objects[0].name == "CrateA", "LevelA objects active");
    Require(assets.GetMeshAsset("Assets/Models/Crate.obj") != nullptr, "Preloaded mesh asset available in cache");

    // 2. Repeated async scene load (LevelA -> LevelB with missing asset reference)
    AsyncSceneLoadOperation opB = SceneManager::LoadSceneAsync("LevelB");
    Require(opB.IsValid() && !opB.HasFailed(), "Second sequential LoadSceneAsync succeeds");
    for (int i = 0; i < 400 && !opB.IsDone(); ++i) {
        SceneManager::Pump(8.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Require(opB.IsDone() && !opB.HasFailed(), "LevelB with missing mesh still completes gracefully");
    Require(loadedCallbacks == 2, "Second activation callback fired");
    Require(activeScene.objects.size() == 1 && activeScene.objects[0].name == "BeaconB", "LevelB objects active");

    // 3. Error handling: missing scene
    AsyncSceneLoadOperation opMissing = SceneManager::LoadSceneAsync("DoesNotExistScene");
    Require(opMissing.IsDone() && opMissing.HasFailed(), "Missing scene reports HasFailed() + IsDone()");
    Require(!static_cast<bool>(opMissing), "Failed operation converts to false for backward compatibility");
    Require(std::string(opMissing.GetError()).find("not found") != std::string::npos,
            "Missing scene reports descriptive error");

    // 4. Error handling: corrupt JSON scene
    AsyncSceneLoadOperation opCorrupt = SceneManager::LoadSceneAsync("Corrupt");
    for (int i = 0; i < 400 && !opCorrupt.IsDone(); ++i) {
        SceneManager::Pump(8.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Require(opCorrupt.IsDone() && opCorrupt.HasFailed(), "Corrupt scene reports HasFailed() + IsDone()");
    Require(std::string(opCorrupt.GetError()).size() > 0, "Corrupt scene populates GetError()");

    // 5. Verify LoadProfiler recorded metrics cleanly
    Zeal::LoadProfiler::RecordPhase(Zeal::LoadMetricCategory::PhysicsInit, 12.5, 1);
    Zeal::LoadProfiler::RecordPhase(Zeal::LoadMetricCategory::ScriptInit, 3.25, 1);
    Zeal::LoadProfiler::EndSession(false, false);

    const Zeal::LoadMetrics m = Zeal::LoadProfiler::GetMetrics();
    Require(m.sessionLabel == "TestAsyncLoad", "LoadProfiler captured session label");
    Require(m.sceneDeserializeMs > 0.0, "LoadProfiler recorded sceneDeserializeMs");
    Require(m.meshCount >= 1 && m.meshesLoadMs >= 0.0, "LoadProfiler recorded mesh loading");
    Require(std::fabs(m.physicsInitMs - 12.5) < 1e-4, "LoadProfiler recorded physicsInitMs");
    Require(std::fabs(m.scriptInitMs - 3.25) < 1e-4, "LoadProfiler recorded scriptInitMs");
    Require(m.totalTimeToInteractiveMs >= m.timeToFirstVisibleFrameMs, "Interactive >= FirstVisibleFrame");
#if defined(_WIN32)
    Require(m.peakRamBytes > 0, "LoadProfiler captured Peak RAM on Windows");
#endif
    const std::string summary = Zeal::LoadProfiler::FormatSummary();
    Require(summary.find("[LoadProfiler]") != std::string::npos &&
            summary.find("PeakRAM=") != std::string::npos,
            "LoadProfiler FormatSummary includes expected fields");

    SceneManager::Unbind();
}

} // namespace

void RunPlayerBuildTests(const fs::path& tempRoot) {
    TestManifestRoundTripAndSanitization();
    TestGamePackagerWindowsAndLinuxTemplates(tempRoot);
    TestIconDecodingAndWindowsResourceEmbedding(tempRoot);
    TestSplashConfigSerializationAndPackaging(tempRoot);
    TestAsyncSceneLoadingAndInstrumentation(tempRoot);
}
