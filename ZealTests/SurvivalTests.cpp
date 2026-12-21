#include "../EngineRuntimeZeal/CrashHandler.h"
#include "../EngineRuntimeZeal/Debug.h"
#include "../EngineRuntimeZeal/Input.h"
#include "../EngineRuntimeZeal/InputState.h"
#include "../EngineRuntimeZeal/Localization.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/PlatformServices.h"
#include "../EngineRuntimeZeal/PlayerPrefs.h"
#include "../EngineRuntimeZeal/SaveSystem.h"
#include "../ZealEditor/EditorProfiler.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("SurvivalTest failed: ") + message);
    }
}

std::string ReadWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    Require(static_cast<bool>(in), "Open file for read");
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void TestCrashHandlerAndLog(const std::filesystem::path& dir) {
    const std::filesystem::path logDir = dir / "logs";

    // First session writes zeal.log and mirrors Debug::Log*
    CrashHandlerConfig cfg;
    cfg.appName = "SurvivalTestApp";
    cfg.appVersion = "0.9.5";
    cfg.logDirectory = logDir;
    cfg.installSignalHandlers = false;
    cfg.flushEveryLine = true;

    Require(CrashHandler::Initialize(cfg), "CrashHandler::Initialize succeeded");
    Require(CrashHandler::IsInitialized(), "CrashHandler reports initialized");

    Debug::Log("Survival info line");
    Debug::LogWarning("Survival warning line");
    Debug::LogError("Survival error line");

    const std::string trace = CrashHandler::CaptureStackTrace(0, 8);
    Require(!trace.empty(), "CaptureStackTrace produced non-empty output");

    const std::filesystem::path logPath = CrashHandler::LogFilePath();
    CrashHandler::Shutdown();
    Require(!CrashHandler::IsInitialized(), "CrashHandler shut down cleanly");

    const std::string firstLog = ReadWholeFile(logPath);
    Require(firstLog.find("SurvivalTestApp") != std::string::npos, "zeal.log includes app banner");
    Require(firstLog.find("Survival info line") != std::string::npos, "Debug::Log mirrored to zeal.log");
    Require(firstLog.find("[WARN] Survival warning line") != std::string::npos, "Debug::LogWarning mirrored");
    Require(firstLog.find("[ERROR] Survival error line") != std::string::npos, "Debug::LogError mirrored");
    Require(firstLog.find("Clean shutdown") != std::string::npos, "Shutdown recorded clean footer");

    // Second session rotates previous zeal.log -> zeal.prev.log
    Require(CrashHandler::Initialize(cfg), "Second CrashHandler session initialized");
    Debug::Log("Second session line");
    CrashHandler::Shutdown();

    Require(std::filesystem::is_regular_file(logDir / "zeal.prev.log"), "Previous zeal.log rotated to zeal.prev.log");
    const std::string prevLog = ReadWholeFile(logDir / "zeal.prev.log");
    Require(prevLog.find("Survival info line") != std::string::npos, "zeal.prev.log preserved previous session");
}

void TestVideoSettingsAndInputRemapping(const std::filesystem::path& dir) {
    // Button <-> string round-trip for Keyboard, Mouse, and Gamepad
    Require(Input::ButtonToString(Key::Space) == "Key.Space", "Key::Space serialized");
    Require(Input::ButtonToString(MouseButton::Right) == "Mouse.Right", "MouseButton::Right serialized");
    Require(Input::ButtonToString(GamepadButton::South) == "Gamepad.South", "GamepadButton::South serialized");

    const std::optional<InputButton> parsedSpace = Input::ParseButton("Key.Space");
    const std::optional<InputButton> parsedPad = Input::ParseButton("gamepad.south");
    Require(parsedSpace.has_value() && *parsedSpace == InputButton(Key::Space), "ParseButton parsed Key.Space");
    Require(parsedPad.has_value() && *parsedPad == InputButton(GamepadButton::South), "ParseButton parsed Gamepad.South");

    // RebindAction preserves secondary device bindings and DetectAnyPressedButton catches live press
    InputState inputState;
    {
        const ScopedScriptInput scope(inputState);
        Input::BindAction("Jump", {Key::Space, GamepadButton::South});
        Input::RebindAction("Jump", Key::E);
        const std::string spec = Input::GetActionBindingString("Jump");
        Require(spec.find("Key.E") != std::string::npos && spec.find("Gamepad.South") != std::string::npos,
                "RebindAction replaced keyboard binding while preserving Gamepad binding");

        InputSample s0;
        inputState.Advance(s0);
        InputSample s1;
        s1.keys[static_cast<std::size_t>(Key::F)] = true;
        inputState.Advance(s1);

        const std::optional<InputButton> detected = Input::DetectAnyPressedButton();
        Require(detected.has_value() && *detected == InputButton(Key::F),
                "DetectAnyPressedButton detected newly pressed Key::F");
    }

    // Video WindowMode (Borderless / Fullscreen / Windowed) + Resolutions callback + persistent bindings
    SaveStore store(dir / "settings_store");
    WindowMode observedMode = WindowMode::Windowed;
    int observedWidth = 0;
    bool observedVsync = true;

    struct VideoProbe {
        WindowMode* mode;
        int* width;
        bool* vsync;
    } probe{&observedMode, &observedWidth, &observedVsync};

    SaveSystem::SetVideoHandler(
        [](const GameSettings& s, void* ud) {
            VideoProbe* p = static_cast<VideoProbe*>(ud);
            *p->mode = s.windowMode;
            *p->width = s.windowWidth;
            *p->vsync = s.vsync;
        },
        [](void*) -> std::vector<DisplayResolution> {
            return {{1280, 720, 60}, {1920, 1080, 144}};
        },
        &probe);

    InputState runtimeInput;
    SaveSystem::Bind(&store, nullptr, &runtimeInput);

    const std::vector<DisplayResolution> modes = SaveSystem::GetAvailableResolutions();
    Require(modes.size() == 2 && modes[1].refreshRate == 144, "GetAvailableResolutions returned monitor modes");

    GameSettings settings = SaveSystem::LoadSettings();
    settings.windowMode = WindowMode::Borderless;
    settings.windowWidth = 1920;
    settings.windowHeight = 1080;
    settings.vsync = false;
    settings.language = "es";
    settings.keyBindings["Jump"] = "Key.Q,Gamepad.South";
    Require(SaveSystem::SaveSettings(settings), "SaveSettings persisted video + bindings");

    Require(observedMode == WindowMode::Borderless && observedWidth == 1920 && !observedVsync,
            "VideoSettingsHandler received live Borderless 1920px VSync=false update");

    // Simulate fresh session loading settings.json back into a clean InputState
    SaveSystem::Unbind();
    InputState freshInput;
    SaveSystem::Bind(&store, nullptr, &freshInput);
    const GameSettings reloaded = SaveSystem::ActiveSettings();
    Require(reloaded.windowMode == WindowMode::Borderless && !reloaded.vsync && reloaded.language == "es",
            "GameSettings WindowMode/VSync/Language round-tripped from settings.json");
    Require(freshInput.GetActionBindingString("Jump") == "Key.Q,Gamepad.South",
            "Persisted keyBindings restored into InputState on startup");

    {
        const ScopedScriptInput scope(freshInput);
        InputSample sample;
        sample.keys[static_cast<std::size_t>(Key::Q)] = true;
        freshInput.Advance(sample);
        Require(Input::GetAction("Jump"), "Remapped Jump action responds to Key::Q");
    }

    SaveSystem::Unbind();
}

void TestLocalizationJsonAndCsv(const std::filesystem::path& dir) {
    const std::filesystem::path locDir = dir / "Localization";
    std::filesystem::create_directories(locDir);

    // JSON file with nested objects
    Zeal::Platform::WriteFileAtomic(
        locDir / "en.json",
        "{\n  \"menu\": { \"play\": \"Play\", \"quit\": \"Quit\" },\n  \"hud.score\": \"Score: {0} / {1}\"\n}\n");

    // Multi-language RFC-4180 CSV with commas and escaped quotes
    Zeal::Platform::WriteFileAtomic(
        locDir / "strings.csv",
        "key,en,es\n"
        "menu.play,Play,Jugar\n"
        "menu.quit,Quit,Salir\n"
        "dialog.hello,\"Hello, \"\"Hero\"\"!\",\"Hola, \"\"Héroe\"\"!\"\n"
        "hud.score,\"Score: {0} / {1}\",\"Puntos: {0} / {1}\"\n");

    LocalizationTable table;
    const int loadedCount = table.LoadDirectory(locDir);
    Require(loadedCount == 2, "LoadDirectory loaded both JSON and CSV files");

    Loc::Bind(&table);
    Loc::SetLanguage("es-ES");
    Require(Loc::GetLanguage() == "es", "Regional language tag normalized to base code 'es'");
    Require(Loc::Get("menu.play") == "Jugar", "CSV Spanish entry resolved");
    Require(Loc::Get("dialog.hello") == "Hola, \"Héroe\"!", "RFC-4180 escaped quotes & commas parsed");
    Require(Loc::Format("hud.score", {"42", "100"}) == "Puntos: 42 / 100", "Placeholder formatting works");

    Loc::SetLanguage("fr");
    Require(Loc::Get("menu.quit") == "Quit", "Missing language falls back to fallback language (en)");
    Require(Loc::Get("missing.key.xyz") == "missing.key.xyz", "Missing key returns raw key safely");
    Loc::Unbind();
}

void TestPlatformServicesAndSteamPlugin(const std::filesystem::path& dir) {
    const std::filesystem::path dataDir = dir / "platform_data";

    // Built-in LocalPlatformServices persistence (achievements, stats, cloud files)
    {
        PlatformServiceHost host;
        PlatformInitConfig cfg;
        cfg.appName = "SurvivalPlatformTest";
        cfg.localDataDir = dataDir;
        cfg.allowExternalPlugin = false;

        Require(host.Initialize(cfg) && host.Services() != nullptr, "PlatformServiceHost initialized Local backend");
        Require(host.Services()->BackendKind() == PlatformBackendKind::Local, "Default backend is Local");

        PlatformServices::Bind(host.Services());
        Require(PlatformServices::UnlockAchievement("FIRST_JUMP"), "Unlocked achievement");
        Require(PlatformServices::IsAchievementUnlocked("FIRST_JUMP"), "Achievement reports unlocked");
        Require(PlatformServices::SetStatInt("coins", 77), "Set int stat");
        Require(PlatformServices::SetStatFloat("best_time", 12.5f), "Set float stat");
        Require(PlatformServices::FlushStats(), "Flushed stats to disk");

        Require(PlatformServices::WriteCloudFile("slot1.dat", "SAVE_PAYLOAD_V1"), "Wrote cloud file");
        const std::optional<std::string> readBack = PlatformServices::ReadCloudFile("slot1.dat");
        Require(readBack.has_value() && *readBack == "SAVE_PAYLOAD_V1", "Read back cloud file");
        Require(PlatformServices::ListCloudFiles().size() == 1, "Listed 1 cloud file");

        PlatformServices::Unbind();
        host.Shutdown();
    }

    // Reload LocalPlatformServices from disk to verify persistence across sessions
    {
        LocalPlatformServices reloaded;
        PlatformInitConfig cfg;
        cfg.localDataDir = dataDir;
        Require(reloaded.Initialize(cfg), "Reloaded LocalPlatformServices");
        Require(reloaded.IsAchievementUnlocked("FIRST_JUMP"), "Achievement persisted across restarts");
        Require(reloaded.GetStatInt("coins", 0) == 77, "Int stat persisted across restarts");
        Require(std::fabs(reloaded.GetStatFloat("best_time", 0.0f) - 12.5f) < 0.001f, "Float stat persisted");
        reloaded.Shutdown();
    }

    // Dynamic C-ABI external plugin loading: load compiled ZealPlatformSteam binary next to ZealTests
    const std::filesystem::path exeDir = Zeal::Platform::ExecutableDirectory();
#if defined(_WIN32)
    const std::filesystem::path steamPlugin = exeDir / "ZealPlatformSteam.dll";
#else
    const std::filesystem::path steamPlugin = exeDir / "libZealPlatformSteam.so";
#endif
    Require(std::filesystem::is_regular_file(steamPlugin), "Compiled external ZealPlatformSteam plugin exists");

    PlatformServiceHost pluginHost;
    PlatformInitConfig pluginCfg;
    pluginCfg.appName = "SteamPluginTest";
    pluginCfg.localDataDir = dir / "steam_plugin_data";
    pluginCfg.pluginDirectory = exeDir;
    pluginCfg.preferredPluginName = "ZealPlatformSteam";
    pluginCfg.allowExternalPlugin = true;

    Require(pluginHost.LoadPluginFromPath(steamPlugin, pluginCfg), "Loaded external ZealPlatformSteam via C-ABI");
    Require(pluginHost.IsExternalPluginLoaded(), "PlatformServiceHost confirms external plugin active");
    Require(pluginHost.Services()->BackendKind() == PlatformBackendKind::Steam, "Loaded plugin reports Steam backend");
    Require(pluginHost.Services()->UnlockAchievement("STEAM_PLUGIN_OK"), "External plugin unlocked achievement");
    Require(pluginHost.Services()->IsAchievementUnlocked("STEAM_PLUGIN_OK"), "External plugin verified achievement");
    // Failing to reload a missing plugin must NOT leave a dangling activeServices pointer
    Require(!pluginHost.LoadPluginFromPath(dir / "missing_plugin.dll", pluginCfg),
            "Failed plugin reload returns false");
    pluginHost.Tick();
    pluginHost.Shutdown();

    // Extended key enum coverage (F5, F9, Delete)
    Require(Input::ButtonToString(Key::F5) == "Key.F5" && Input::ParseButton("Key.F5") == InputButton(Key::F5),
            "Key::F5 roundtrip");
    Require(Input::ButtonToString(Key::F9) == "Key.F9" && Input::ParseButton("Key.F9") == InputButton(Key::F9),
            "Key::F9 roundtrip");

    // Localization CSV must ignore _notes / empty header columns and Format() must not chain-expand placeholders
    {
        LocalizationTable csvLoc;
        Require(csvLoc.LoadCsvString("key,en,es,_notes,\nhello,Hello,Hola,translator note,extra\nfmt,{0} vs {1},{0} contra {1},,\n"),
                "CSV with comment/blank columns loads");
        csvLoc.SetLanguage("en");
        Require(csvLoc.Get("hello") == "Hello", "Comment/empty CSV columns do not overwrite English");
        Require(csvLoc.Format("fmt", {"{1}", "Safe"}) == "{1} vs Safe",
                "LocalizationTable::Format performs single-pass substitution without re-expanding args");
    }
}

void TestPlayerPrefsAndTelemetry(const std::filesystem::path& tempRoot) {
    const std::filesystem::path dir = tempRoot / "playerprefs";
    std::filesystem::create_directories(dir);

    SaveStore store(dir);
    SaveSystem::Bind(&store, nullptr, nullptr);
    Require(!PlayerPrefs::FilePath().empty(), "SaveSystem::Bind automatically binds PlayerPrefs file");

    PlayerPrefs::DeleteAll();
    PlayerPrefs::SetInt("highScore", 4200);
    PlayerPrefs::SetFloat("masterGain", 0.75f);
    PlayerPrefs::SetBool("tutorialDone", true);
    PlayerPrefs::SetString("playerName", "Edgar");
    Require(PlayerPrefs::HasKey("highScore"), "HasKey detects saved int key");
    Require(PlayerPrefs::GetInt("highScore", 0) == 4200, "GetInt returns stored value");
    Require(std::fabs(PlayerPrefs::GetFloat("masterGain", 0.0f) - 0.75f) < 0.0001f, "GetFloat returns stored value");
    Require(PlayerPrefs::GetBool("tutorialDone", false), "GetBool returns stored value");
    Require(PlayerPrefs::GetString("playerName", "") == "Edgar", "GetString returns stored value");
    Require(PlayerPrefs::GetInt("missingKey", 99) == 99, "GetInt returns fallback for missing key");
    Require(PlayerPrefs::Save(), "PlayerPrefs::Save writes atomic JSON file");
    Require(std::filesystem::is_regular_file(dir / "playerprefs.json"), "playerprefs.json exists on disk");

    // Re-binding SaveSystem to the same store must preserve unsaved dirty PlayerPrefs
    PlayerPrefs::SetInt("unsavedKey", 123);
    SaveSystem::Bind(&store, nullptr, nullptr);
    Require(PlayerPrefs::GetInt("unsavedKey", 0) == 123, "Re-binding same path preserves unsaved PlayerPrefs");

    // Rebind fresh from disk to confirm full round-trip persistence
    SaveSystem::Unbind();
    SaveSystem::Bind(&store, nullptr, nullptr);
    Require(PlayerPrefs::GetInt("highScore", 0) == 4200, "Persisted int survives Unbind/Bind");
    Require(PlayerPrefs::GetInt("unsavedKey", 0) == 123, "Dirty PlayerPrefs flushed on Unbind");
    Require(PlayerPrefs::GetString("playerName", "") == "Edgar", "Persisted string survives Unbind/Bind");
    Require(PlayerPrefs::GetBool("tutorialDone", false), "Persisted bool survives Unbind/Bind");

    PlayerPrefs::DeleteKey("highScore");
    Require(!PlayerPrefs::HasKey("highScore"), "DeleteKey removes single entry");
    PlayerPrefs::DeleteAll();
    Require(PlayerPrefs::Keys().empty(), "DeleteAll clears all entries");
    SaveSystem::Unbind();

    // Verify OS RAM snapshot returns live non-zero values
    const Zeal::Platform::MemorySnapshot mem = Zeal::Platform::QueryMemorySnapshot();
    Require(mem.processWorkingSetBytes > 0, "Process working set RAM is non-zero");
    Require(mem.systemTotalBytes > 0, "System total physical RAM is non-zero");

    // Verify EditorProfiler 240-frame ring buffer wrapping, pause, and frame selection
    EditorProfiler prof;
    for (int i = 0; i < 300; ++i) {
        ProfilerFrameSample s;
        s.fps = 60.0f + static_cast<float>(i % 10);
        s.gpuTotalMs = 4.5f;
        prof.PushSample(s);
    }
    Require(prof.SampleCount() == kProfilerHistoryCapacity, "Profiler ring wraps at capacity");
    Require(prof.Latest() != nullptr && prof.Latest()->frameIndex == 300, "Profiler Latest returns frame #300");
    Require(prof.SampleAtChronological(0).frameIndex == 61, "Oldest chronological frame is #61 after 300 pushes");

    prof.SetPaused(true);
    prof.PushSample(ProfilerFrameSample{});
    Require(prof.Latest()->frameIndex == 300, "Paused profiler ignores new samples");

    prof.SetSelectedIndex(10);
    Require(prof.InspectedSample() != nullptr && prof.InspectedSample()->frameIndex == 71,
            "Selected chronological frame matches expected index");
    prof.Clear();
    Require(prof.SampleCount() == 0 && prof.Latest() == nullptr, "Profiler Clear resets history");
}

} // namespace

void RunSurvivalTests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestCrashHandlerAndLog(tempRoot);
    TestVideoSettingsAndInputRemapping(tempRoot);
    TestLocalizationJsonAndCsv(tempRoot);
    TestPlatformServicesAndSteamPlugin(tempRoot);
    TestPlayerPrefsAndTelemetry(tempRoot);
}
