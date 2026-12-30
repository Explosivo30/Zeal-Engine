#include "ZealConstants.h"
#include "ZealBoot.h"
#include "Platform.h"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace Zeal {

namespace {

nlohmann::json ReadJsonFile(const std::filesystem::path& path, const char* label) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error(std::string("Could not open ") + label + ": " + path.u8string());
    }
    nlohmann::json data;
    try {
        input >> data;
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("Invalid JSON in ") + label + " (" + path.u8string() + "): " + e.what());
    }
    if (!data.is_object()) {
        throw std::runtime_error(std::string("Expected JSON object in ") + label + ": " + path.u8string());
    }
    return data;
}

nlohmann::json SerializeApp(const ZealApp& app) {
    return nlohmann::json{
        {"schemaVersion", app.schemaVersion},
        {"appName", app.appName},
        {"executableName", app.executableName},
        {"version", app.version},
        {"company", app.company},
        {"iconAsset", app.iconAsset},
        {"steamAppId", app.steamAppId}
    };
}

ZealApp DeserializeApp(const nlohmann::json& j) {
    ZealApp app;
    app.schemaVersion = j.value("schemaVersion", 1);
    app.appName = j.value("appName", app.appName);
    app.executableName = j.value("executableName", SanitizeExecutableName(app.appName));
    app.version = j.value("version", app.version);
    app.company = j.value("company", app.company);
    app.iconAsset = j.value("iconAsset", std::string{});
    app.steamAppId = j.value("steamAppId", 0u);
    if (app.executableName.empty()) {
        app.executableName = SanitizeExecutableName(app.appName);
    }
    return app;
}

template <std::size_t N>
nlohmann::json SerializeFloatArray(const std::array<float, N>& arr) {
    nlohmann::json out = nlohmann::json::array();
    for (float v : arr) out.push_back(v);
    return out;
}

template <std::size_t N>
std::array<float, N> DeserializeFloatArray(const nlohmann::json& j, const char* key, const std::array<float, N>& fallback) {
    std::array<float, N> out = fallback;
    if (!j.contains(key) || !j[key].is_array()) return out;
    const auto& arr = j[key];
    for (std::size_t i = 0; i < N && i < arr.size(); ++i) {
        if (arr[i].is_number()) {
            out[i] = arr[i].get<float>();
        }
    }
    return out;
}

nlohmann::json SerializeSplash(const SplashScreenConfig& splash) {
    return nlohmann::json{
        {"enabled", splash.enabled},
        {"backgroundImage", splash.backgroundImage},
        {"backgroundScaleMode", SplashScaleModeId(splash.backgroundScaleMode)},
        {"backgroundColor", SerializeFloatArray(splash.backgroundColor)},
        {"logoImage", splash.logoImage},
        {"logoPosition", SerializeFloatArray(splash.logoPosition)},
        {"logoSize", SerializeFloatArray(splash.logoSize)},
        {"logoScaleMode", SplashScaleModeId(splash.logoScaleMode)},
        {"loadingText", splash.loadingText},
        {"showPhaseText", splash.showPhaseText},
        {"textSize", splash.textSize},
        {"textColor", SerializeFloatArray(splash.textColor)},
        {"showSpinner", splash.showSpinner},
        {"spinnerStyle", SplashSpinnerStyleId(splash.spinnerStyle)},
        {"spinnerColor", SerializeFloatArray(splash.spinnerColor)},
        {"showProgressBar", splash.showProgressBar},
        {"progressBarPosition", SerializeFloatArray(splash.progressBarPosition)},
        {"progressBarSize", SerializeFloatArray(splash.progressBarSize)},
        {"progressTrackColor", SerializeFloatArray(splash.progressTrackColor)},
        {"progressFillColor", SerializeFloatArray(splash.progressFillColor)},
        {"fadeInDuration", std::max(0.0f, splash.fadeInDuration)},
        {"fadeOutDuration", std::max(0.0f, splash.fadeOutDuration)},
        {"minDisplayDuration", std::max(0.0f, splash.minDisplayDuration)}
    };
}

SplashScreenConfig DeserializeSplash(const nlohmann::json& j) {
    SplashScreenConfig s;
    if (!j.is_object()) return s;
    s.enabled = j.value("enabled", s.enabled);
    s.backgroundImage = j.value("backgroundImage", s.backgroundImage);
    s.backgroundScaleMode = SplashScaleModeFromId(j.value("backgroundScaleMode", std::string(SplashScaleModeId(s.backgroundScaleMode))));
    s.backgroundColor = DeserializeFloatArray(j, "backgroundColor", s.backgroundColor);
    s.logoImage = j.value("logoImage", s.logoImage);
    s.logoPosition = DeserializeFloatArray(j, "logoPosition", s.logoPosition);
    s.logoSize = DeserializeFloatArray(j, "logoSize", s.logoSize);
    s.logoScaleMode = SplashScaleModeFromId(j.value("logoScaleMode", std::string(SplashScaleModeId(s.logoScaleMode))));
    s.loadingText = j.value("loadingText", s.loadingText);
    s.showPhaseText = j.value("showPhaseText", s.showPhaseText);
    s.textSize = std::clamp(j.value("textSize", s.textSize), 10.0f, 96.0f);
    s.textColor = DeserializeFloatArray(j, "textColor", s.textColor);
    s.showSpinner = j.value("showSpinner", s.showSpinner);
    s.spinnerStyle = SplashSpinnerStyleFromId(j.value("spinnerStyle", std::string(SplashSpinnerStyleId(s.spinnerStyle))));
    s.spinnerColor = DeserializeFloatArray(j, "spinnerColor", s.spinnerColor);
    s.showProgressBar = j.value("showProgressBar", s.showProgressBar);
    s.progressBarPosition = DeserializeFloatArray(j, "progressBarPosition", s.progressBarPosition);
    s.progressBarSize = DeserializeFloatArray(j, "progressBarSize", s.progressBarSize);
    s.progressTrackColor = DeserializeFloatArray(j, "progressTrackColor", s.progressTrackColor);
    s.progressFillColor = DeserializeFloatArray(j, "progressFillColor", s.progressFillColor);
    s.fadeInDuration = std::clamp(j.value("fadeInDuration", s.fadeInDuration), 0.0f, 10.0f);
    s.fadeOutDuration = std::clamp(j.value("fadeOutDuration", s.fadeOutDuration), 0.0f, 10.0f);
    s.minDisplayDuration = std::clamp(j.value("minDisplayDuration", s.minDisplayDuration), 0.0f, 30.0f);
    return s;
}

} // namespace

const char* SplashScaleModeId(SplashScaleMode mode) noexcept {
    switch (mode) {
    case SplashScaleMode::Contain: return "contain";
    case SplashScaleMode::Cover:   return "cover";
    case SplashScaleMode::Stretch: return "stretch";
    case SplashScaleMode::Native:  return "native";
    }
    return "contain";
}

SplashScaleMode SplashScaleModeFromId(const std::string& id) noexcept {
    std::string lower = id;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "cover") return SplashScaleMode::Cover;
    if (lower == "stretch") return SplashScaleMode::Stretch;
    if (lower == "native") return SplashScaleMode::Native;
    return SplashScaleMode::Contain;
}

const char* SplashSpinnerStyleId(SplashSpinnerStyle style) noexcept {
    switch (style) {
    case SplashSpinnerStyle::Ring:  return "ring";
    case SplashSpinnerStyle::Dots:  return "dots";
    case SplashSpinnerStyle::Pulse: return "pulse";
    }
    return "ring";
}

SplashSpinnerStyle SplashSpinnerStyleFromId(const std::string& id) noexcept {
    std::string lower = id;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "dots") return SplashSpinnerStyle::Dots;
    if (lower == "pulse") return SplashSpinnerStyle::Pulse;
    return SplashSpinnerStyle::Ring;
}

BuildPlatform CurrentHostPlatform() noexcept {
#if defined(_WIN32)
    return BuildPlatform::WindowsX64;
#else
    return BuildPlatform::LinuxX64;
#endif
}

const char* BuildPlatformId(BuildPlatform platform) noexcept {
    switch (platform) {
    case BuildPlatform::WindowsX64: return "win64";
    case BuildPlatform::LinuxX64:   return "linux64";
    }
    return "win64";
}

const char* BuildPlatformDisplayName(BuildPlatform platform) noexcept {
    switch (platform) {
    case BuildPlatform::WindowsX64: return "Windows (x64)";
    case BuildPlatform::LinuxX64:   return "Linux (x64 - Steam Runtime)";
    }
    return "Windows (x64)";
}

const char* BuildPlatformFolderName(BuildPlatform platform) noexcept {
    switch (platform) {
    case BuildPlatform::WindowsX64: return "Windows-x64";
    case BuildPlatform::LinuxX64:   return "Linux-x64";
    }
    return "Windows-x64";
}

BuildPlatform BuildPlatformFromId(const std::string& id) noexcept {
    std::string lower = id;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "linux64" || lower == "linux" || lower == "linux-x64") {
        return BuildPlatform::LinuxX64;
    }
    return BuildPlatform::WindowsX64;
}

std::string SanitizeExecutableName(const std::string& rawName) {
    std::string out;
    out.reserve(rawName.size());
    for (unsigned char ch : rawName) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            out.push_back(static_cast<char>(ch));
        } else if (ch == ' ' && !out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && (out.back() == '_' || out.back() == '-')) {
        out.pop_back();
    }
    return out.empty() ? std::string("ZealGame") : out;
}

void ZealApp::Save(const std::filesystem::path& path) const {
    Zeal::Platform::WriteFileAtomic(path, SerializeApp(*this).dump(2) + "\n");
}

ZealApp ZealApp::Load(const std::filesystem::path& path) {
    return DeserializeApp(ReadJsonFile(path, "game.zapp"));
}

bool ZealBoot::IsCompatibleWithCurrentRuntime() const noexcept {
    return runtimeApiVersion == GetRuntimeApiVersion();
}

void ZealBoot::Save(const std::filesystem::path& path) const {
    const nlohmann::json j{
        {"schemaVersion", schemaVersion},
        {"runtimeApiVersion", runtimeApiVersion},
        {"startupScene", startupScene},
        {"gameModule", gameModule},
        {"window", {
            {"width", std::max(ZealConstants::Display::MinBootWidth, windowWidth)},
            {"height", std::max(ZealConstants::Display::MinBootHeight, windowHeight)},
            {"fullscreen", fullscreen},
            {"vsync", vsync},
            {"resizable", resizable}
        }},
        {"splash", SerializeSplash(splash)}
    };
    Zeal::Platform::WriteFileAtomic(path, j.dump(2) + "\n");
}

ZealBoot ZealBoot::Load(const std::filesystem::path& path) {
    const nlohmann::json j = ReadJsonFile(path, "game.zboot");
    ZealBoot boot;
    boot.schemaVersion = j.value("schemaVersion", 1);
    boot.runtimeApiVersion = j.value("runtimeApiVersion", kRuntimeApiVersion);
    boot.startupScene = j.value("startupScene", boot.startupScene);
    boot.gameModule = j.value("gameModule", std::string{});
    if (j.contains("window") && j["window"].is_object()) {
        const auto& w = j["window"];
        boot.windowWidth = std::max(ZealConstants::Display::MinBootWidth, w.value("width", boot.windowWidth));
        boot.windowHeight = std::max(ZealConstants::Display::MinBootHeight, w.value("height", boot.windowHeight));
        boot.fullscreen = w.value("fullscreen", boot.fullscreen);
        boot.vsync = w.value("vsync", boot.vsync);
        boot.resizable = w.value("resizable", boot.resizable);
    }
    if (j.contains("splash") && j["splash"].is_object()) {
        boot.splash = DeserializeSplash(j["splash"]);
    }
    return boot;
}

ZealBoot BuildSpec::ToBootManifest(const std::string& packagedGameModule) const {
    ZealBoot boot;
    boot.schemaVersion = 1;
    boot.runtimeApiVersion = GetRuntimeApiVersion();
    boot.startupScene = startupScene;
    boot.gameModule = packagedGameModule;
    boot.windowWidth = std::max(ZealConstants::Display::MinBootWidth, windowWidth);
    boot.windowHeight = std::max(ZealConstants::Display::MinBootHeight, windowHeight);
    boot.fullscreen = fullscreen;
    boot.vsync = vsync;
    boot.resizable = resizable;
    boot.splash = splash;
    return boot;
}

void BuildSpec::Save(const std::filesystem::path& path) const {
    const nlohmann::json j{
        {"schemaVersion", schemaVersion},
        {"app", SerializeApp(app)},
        {"startupScene", startupScene},
        {"outputRoot", outputRoot},
        {"platform", BuildPlatformId(platform)},
        {"window", {
            {"width", std::max(ZealConstants::Display::MinBootWidth, windowWidth)},
            {"height", std::max(ZealConstants::Display::MinBootHeight, windowHeight)},
            {"fullscreen", fullscreen},
            {"vsync", vsync},
            {"resizable", resizable}
        }},
        {"compileScripts", compileScripts},
        {"openOutputFolder", openOutputFolder},
        {"splash", SerializeSplash(splash)}
    };
    Zeal::Platform::WriteFileAtomic(path, j.dump(2) + "\n");
}

BuildSpec BuildSpec::Load(const std::filesystem::path& path) {
    const nlohmann::json j = ReadJsonFile(path, "game.zbuild");
    BuildSpec spec;
    spec.schemaVersion = j.value("schemaVersion", 1);
    if (j.contains("app") && j["app"].is_object()) {
        spec.app = DeserializeApp(j["app"]);
    }
    spec.startupScene = j.value("startupScene", spec.startupScene);
    spec.outputRoot = j.value("outputRoot", spec.outputRoot);
    spec.platform = BuildPlatformFromId(j.value("platform", std::string(BuildPlatformId(CurrentHostPlatform()))));
    if (j.contains("window") && j["window"].is_object()) {
        const auto& w = j["window"];
        spec.windowWidth = std::max(ZealConstants::Display::MinBootWidth, w.value("width", spec.windowWidth));
        spec.windowHeight = std::max(ZealConstants::Display::MinBootHeight, w.value("height", spec.windowHeight));
        spec.fullscreen = w.value("fullscreen", spec.fullscreen);
        spec.vsync = w.value("vsync", spec.vsync);
        spec.resizable = w.value("resizable", spec.resizable);
    }
    spec.compileScripts = j.value("compileScripts", spec.compileScripts);
    spec.openOutputFolder = j.value("openOutputFolder", spec.openOutputFolder);
    if (j.contains("splash") && j["splash"].is_object()) {
        spec.splash = DeserializeSplash(j["splash"]);
    }
    return spec;
}

} // namespace Zeal
