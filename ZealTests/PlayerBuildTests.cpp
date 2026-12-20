#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/ZealBoot.h"
#include "GamePackager.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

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

} // namespace

void RunPlayerBuildTests(const fs::path& tempRoot) {
    TestManifestRoundTripAndSanitization();
    TestGamePackagerWindowsAndLinuxTemplates(tempRoot);
}
