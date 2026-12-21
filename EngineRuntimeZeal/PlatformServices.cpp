#include "PlatformServices.h"
#include "Debug.h"

#include <json.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

namespace {

using Json = nlohmann::json;

IPlatformServices* g_activeServices = nullptr;

std::int64_t CurrentUnixSeconds() {
    const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
}

std::string SanitizeCloudFileName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (std::size_t i = 0; i < name.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') {
            out.push_back(static_cast<char>(c));
        }
    }
    if (out == "." || out == ".." || out.find("..") != std::string::npos) {
        return {};
    }
    return out;
}

std::filesystem::path SharedLibraryFileName(const std::string& baseName) {
#if defined(_WIN32)
    return std::filesystem::path(baseName + ".dll");
#else
    return std::filesystem::path("lib" + baseName + ".so");
#endif
}

} // namespace

bool LocalPlatformServices::Initialize(const PlatformInitConfig& config) {
    dataRoot = config.localDataDir.empty()
        ? Zeal::Platform::UserDataDirectory(config.appName.empty() ? "ZealGame" : config.appName)
        : config.localDataDir;

    std::error_code ec;
    std::filesystem::create_directories(dataRoot / "Cloud", ec);
    initialized = true;
    LoadPersistedStats();
    return true;
}

void LocalPlatformServices::Shutdown() {
    if (initialized) {
        FlushStats();
        initialized = false;
    }
}

void LocalPlatformServices::SetRichPresence(const std::string& key, const std::string& value) {
    if (!key.empty()) {
        richPresence[key] = value;
    }
}

void LocalPlatformServices::ClearRichPresence() {
    richPresence.clear();
}

bool LocalPlatformServices::UnlockAchievement(const std::string& achievementId) {
    if (!initialized || achievementId.empty()) {
        return false;
    }
    PlatformAchievement& entry = achievements[achievementId];
    entry.id = achievementId;
    if (!entry.unlocked) {
        entry.unlocked = true;
        entry.unlockTimeUnix = CurrentUnixSeconds();
        FlushStats();
    }
    return true;
}

bool LocalPlatformServices::IsAchievementUnlocked(const std::string& achievementId) const {
    const std::unordered_map<std::string, PlatformAchievement>::const_iterator it = achievements.find(achievementId);
    return it != achievements.end() && it->second.unlocked;
}

bool LocalPlatformServices::ClearAchievement(const std::string& achievementId) {
    if (!initialized || achievementId.empty()) {
        return false;
    }
    const std::unordered_map<std::string, PlatformAchievement>::iterator it = achievements.find(achievementId);
    if (it != achievements.end()) {
        it->second.unlocked = false;
        it->second.unlockTimeUnix = 0;
        FlushStats();
    }
    return true;
}

std::vector<PlatformAchievement> LocalPlatformServices::ListAchievements() const {
    std::vector<PlatformAchievement> result;
    result.reserve(achievements.size());
    for (std::unordered_map<std::string, PlatformAchievement>::const_iterator it = achievements.begin();
         it != achievements.end(); ++it) {
        result.push_back(it->second);
    }
    std::sort(result.begin(), result.end(), [](const PlatformAchievement& a, const PlatformAchievement& b) {
        return a.id < b.id;
    });
    return result;
}

bool LocalPlatformServices::SetStatInt(const std::string& statId, int value) {
    if (!initialized || statId.empty()) {
        return false;
    }
    intStats[statId] = value;
    return true;
}

int LocalPlatformServices::GetStatInt(const std::string& statId, int fallback) const {
    const std::unordered_map<std::string, int>::const_iterator it = intStats.find(statId);
    return (it != intStats.end()) ? it->second : fallback;
}

bool LocalPlatformServices::SetStatFloat(const std::string& statId, float value) {
    if (!initialized || statId.empty()) {
        return false;
    }
    floatStats[statId] = value;
    return true;
}

float LocalPlatformServices::GetStatFloat(const std::string& statId, float fallback) const {
    const std::unordered_map<std::string, float>::const_iterator it = floatStats.find(statId);
    return (it != floatStats.end()) ? it->second : fallback;
}

bool LocalPlatformServices::FlushStats() {
    if (!initialized) {
        return false;
    }
    Json achObj = Json::object();
    for (std::unordered_map<std::string, PlatformAchievement>::const_iterator it = achievements.begin();
         it != achievements.end(); ++it) {
        achObj[it->first] = {
            {"unlocked", it->second.unlocked},
            {"unlockTimeUnix", it->second.unlockTimeUnix}
        };
    }

    Json intObj = Json::object();
    for (std::unordered_map<std::string, int>::const_iterator it = intStats.begin(); it != intStats.end(); ++it) {
        intObj[it->first] = it->second;
    }

    Json floatObj = Json::object();
    for (std::unordered_map<std::string, float>::const_iterator it = floatStats.begin(); it != floatStats.end(); ++it) {
        floatObj[it->first] = it->second;
    }

    const Json payload = {
        {"format", "zeal-platform-stats"},
        {"version", 1},
        {"achievements", achObj},
        {"intStats", intObj},
        {"floatStats", floatObj}
    };

    try {
        Zeal::Platform::WriteFileAtomic(StatsFilePath(), payload.dump(2));
        return true;
    } catch (...) {
        return false;
    }
}

bool LocalPlatformServices::WriteCloudFile(const std::string& relativeName, const std::string& bytes) {
    if (!initialized) {
        return false;
    }
    const std::filesystem::path target = CloudFilePath(relativeName);
    if (target.empty()) {
        return false;
    }
    try {
        Zeal::Platform::WriteFileAtomic(target, bytes);
        return true;
    } catch (...) {
        return false;
    }
}

std::optional<std::string> LocalPlatformServices::ReadCloudFile(const std::string& relativeName) const {
    if (!initialized) {
        return std::nullopt;
    }
    const std::filesystem::path target = CloudFilePath(relativeName);
    if (target.empty() || !std::filesystem::is_regular_file(target)) {
        return std::nullopt;
    }
    std::ifstream in(target, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool LocalPlatformServices::DeleteCloudFile(const std::string& relativeName) {
    if (!initialized) {
        return false;
    }
    const std::filesystem::path target = CloudFilePath(relativeName);
    if (target.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::remove(target, ec);
}

std::vector<std::string> LocalPlatformServices::ListCloudFiles() const {
    std::vector<std::string> files;
    if (!initialized) {
        return files;
    }
    std::error_code ec;
    const std::filesystem::path cloudDir = dataRoot / "Cloud";
    if (!std::filesystem::is_directory(cloudDir, ec)) {
        return files;
    }
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(cloudDir, ec)) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path().filename().u8string());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::filesystem::path LocalPlatformServices::StatsFilePath() const {
    return dataRoot / "platform_stats.json";
}

std::filesystem::path LocalPlatformServices::CloudFilePath(const std::string& relativeName) const {
    const std::string clean = SanitizeCloudFileName(relativeName);
    if (clean.empty()) {
        return {};
    }
    return dataRoot / "Cloud" / clean;
}

void LocalPlatformServices::LoadPersistedStats() {
    achievements.clear();
    intStats.clear();
    floatStats.clear();

    const std::filesystem::path path = StatsFilePath();
    if (!std::filesystem::is_regular_file(path)) {
        return;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return;
    }
    try {
        Json parsed;
        in >> parsed;
        if (!parsed.is_object() || parsed.value("format", std::string{}) != "zeal-platform-stats") {
            return;
        }
        if (parsed.contains("achievements") && parsed.at("achievements").is_object()) {
            const Json& a = parsed.at("achievements");
            for (Json::const_iterator it = a.begin(); it != a.end(); ++it) {
                if (!it.value().is_object()) continue;
                PlatformAchievement pa;
                pa.id = it.key();
                pa.unlocked = it.value().value("unlocked", false);
                pa.unlockTimeUnix = it.value().value("unlockTimeUnix", std::int64_t{0});
                achievements[pa.id] = std::move(pa);
            }
        }
        if (parsed.contains("intStats") && parsed.at("intStats").is_object()) {
            const Json& s = parsed.at("intStats");
            for (Json::const_iterator it = s.begin(); it != s.end(); ++it) {
                if (it.value().is_number_integer()) {
                    intStats[it.key()] = it.value().get<int>();
                }
            }
        }
        if (parsed.contains("floatStats") && parsed.at("floatStats").is_object()) {
            const Json& s = parsed.at("floatStats");
            for (Json::const_iterator it = s.begin(); it != s.end(); ++it) {
                if (it.value().is_number()) {
                    floatStats[it.key()] = it.value().get<float>();
                }
            }
        }
    } catch (...) {
    }
}

PlatformServiceHost::~PlatformServiceHost() {
    Shutdown();
}

void PlatformServiceHost::UnloadExternalPlugin() {
    if (pluginInstance != nullptr) {
        if (activeServices == pluginInstance) {
            activeServices = localFallback.get();
        }
        pluginInstance->Shutdown();
        if (pluginDestroyFn != nullptr) {
            pluginDestroyFn(pluginInstance);
        }
        pluginInstance = nullptr;
    }
    pluginDestroyFn = nullptr;
    pluginLibrary.Unload();
}

bool PlatformServiceHost::LoadPluginFromPath(const std::filesystem::path& pluginPath, const PlatformInitConfig& config) {
    UnloadExternalPlugin();
    if (!std::filesystem::is_regular_file(pluginPath)) {
        lastLoadInfo = "Plugin binary not found: " + pluginPath.u8string();
        return false;
    }

    std::string loadError;
    if (!pluginLibrary.Load(pluginPath, &loadError)) {
        lastLoadInfo = "Failed to load platform plugin: " + loadError;
        return false;
    }

    const ZealPlatformPluginGetApiVersionFn getVersion =
        pluginLibrary.GetFunction<ZealPlatformPluginGetApiVersionFn>("ZealPlatformPlugin_GetApiVersion");
    const ZealPlatformPluginCreateFn createFn =
        pluginLibrary.GetFunction<ZealPlatformPluginCreateFn>("ZealPlatformPlugin_Create");
    const ZealPlatformPluginDestroyFn destroyFn =
        pluginLibrary.GetFunction<ZealPlatformPluginDestroyFn>("ZealPlatformPlugin_Destroy");

    if (getVersion == nullptr || createFn == nullptr || destroyFn == nullptr) {
        lastLoadInfo = "Platform plugin is missing required C-ABI symbols.";
        pluginLibrary.Unload();
        return false;
    }

    const std::uint32_t apiVersion = getVersion();
    if (apiVersion != kZealPlatformPluginApiVersion) {
        lastLoadInfo = "Incompatible platform plugin API version: " + std::to_string(apiVersion);
        pluginLibrary.Unload();
        return false;
    }

    IPlatformServices* instance = createFn();
    if (instance == nullptr) {
        lastLoadInfo = "Platform plugin Create() returned null.";
        pluginLibrary.Unload();
        return false;
    }

    if (!instance->Initialize(config)) {
        destroyFn(instance);
        pluginLibrary.Unload();
        lastLoadInfo = "Platform plugin Initialize() returned false; falling back to Local backend.";
        return false;
    }

    pluginDestroyFn = destroyFn;
    pluginInstance = instance;
    activeServices = pluginInstance;
    lastLoadInfo = std::string("Loaded external platform plugin: ") + pluginInstance->BackendName();
    return true;
}

bool PlatformServiceHost::Initialize(const PlatformInitConfig& config) {
    Shutdown();

    if (config.allowExternalPlugin) {
        const std::filesystem::path searchDir =
            config.pluginDirectory.empty() ? Zeal::Platform::ExecutableDirectory() : config.pluginDirectory;
        std::vector<std::string> candidates;
        if (!config.preferredPluginName.empty()) {
            candidates.push_back(config.preferredPluginName);
        }
        candidates.push_back("ZealPlatformSteam");
        candidates.push_back("ZealPlatformEOS");

        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const std::filesystem::path candidatePath = searchDir / SharedLibraryFileName(candidates[i]);
            if (std::filesystem::is_regular_file(candidatePath) && LoadPluginFromPath(candidatePath, config)) {
                Debug::Log(lastLoadInfo.c_str());
                return true;
            }
        }
    }

    localFallback = std::make_unique<LocalPlatformServices>();
    if (!localFallback->Initialize(config)) {
        localFallback.reset();
        return false;
    }
    activeServices = localFallback.get();
    if (lastLoadInfo.empty()) {
        lastLoadInfo = "Using built-in LocalPlatformServices backend.";
    }
    return true;
}

void PlatformServiceHost::Shutdown() {
    activeServices = nullptr;
    UnloadExternalPlugin();
    if (localFallback) {
        localFallback->Shutdown();
        localFallback.reset();
    }
}

void PlatformServiceHost::Tick() {
    if (activeServices != nullptr) {
        activeServices->Tick();
    }
}

namespace PlatformServices {

void Bind(IPlatformServices* services) {
    g_activeServices = services;
}

void Unbind() {
    g_activeServices = nullptr;
}

IPlatformServices* Active() {
    return g_activeServices;
}

PlatformBackendKind BackendKind() {
    return (g_activeServices != nullptr) ? g_activeServices->BackendKind() : PlatformBackendKind::Local;
}

const char* BackendName() {
    return (g_activeServices != nullptr) ? g_activeServices->BackendName() : "Unbound";
}

bool IsLoggedIn() {
    return (g_activeServices != nullptr) && g_activeServices->IsLoggedIn();
}

std::string GetUserName() {
    return (g_activeServices != nullptr) ? g_activeServices->GetUserName() : std::string("Player");
}

std::string GetUserLanguage() {
    return (g_activeServices != nullptr) ? g_activeServices->GetUserLanguage() : std::string("en");
}

bool IsOverlayActive() {
    return (g_activeServices != nullptr) && g_activeServices->IsOverlayActive();
}

void SetRichPresence(const std::string& key, const std::string& value) {
    if (g_activeServices != nullptr) {
        g_activeServices->SetRichPresence(key, value);
    }
}

void ClearRichPresence() {
    if (g_activeServices != nullptr) {
        g_activeServices->ClearRichPresence();
    }
}

bool UnlockAchievement(const std::string& achievementId) {
    return (g_activeServices != nullptr) && g_activeServices->UnlockAchievement(achievementId);
}

bool IsAchievementUnlocked(const std::string& achievementId) {
    return (g_activeServices != nullptr) && g_activeServices->IsAchievementUnlocked(achievementId);
}

bool ClearAchievement(const std::string& achievementId) {
    return (g_activeServices != nullptr) && g_activeServices->ClearAchievement(achievementId);
}

std::vector<PlatformAchievement> ListAchievements() {
    return (g_activeServices != nullptr) ? g_activeServices->ListAchievements() : std::vector<PlatformAchievement>{};
}

bool SetStatInt(const std::string& statId, int value) {
    return (g_activeServices != nullptr) && g_activeServices->SetStatInt(statId, value);
}

int GetStatInt(const std::string& statId, int fallback) {
    return (g_activeServices != nullptr) ? g_activeServices->GetStatInt(statId, fallback) : fallback;
}

bool SetStatFloat(const std::string& statId, float value) {
    return (g_activeServices != nullptr) && g_activeServices->SetStatFloat(statId, value);
}

float GetStatFloat(const std::string& statId, float fallback) {
    return (g_activeServices != nullptr) ? g_activeServices->GetStatFloat(statId, fallback) : fallback;
}

bool FlushStats() {
    return (g_activeServices != nullptr) && g_activeServices->FlushStats();
}

bool IsCloudEnabled() {
    return (g_activeServices != nullptr) && g_activeServices->IsCloudEnabled();
}

bool WriteCloudFile(const std::string& relativeName, const std::string& bytes) {
    return (g_activeServices != nullptr) && g_activeServices->WriteCloudFile(relativeName, bytes);
}

std::optional<std::string> ReadCloudFile(const std::string& relativeName) {
    return (g_activeServices != nullptr) ? g_activeServices->ReadCloudFile(relativeName) : std::nullopt;
}

bool DeleteCloudFile(const std::string& relativeName) {
    return (g_activeServices != nullptr) && g_activeServices->DeleteCloudFile(relativeName);
}

std::vector<std::string> ListCloudFiles() {
    return (g_activeServices != nullptr) ? g_activeServices->ListCloudFiles() : std::vector<std::string>{};
}

GamepadGlyphStyle GetGlyphStyle() {
    return (g_activeServices != nullptr) ? g_activeServices->GetGlyphStyle() : GamepadGlyphStyle::KeyboardMouse;
}

} // namespace PlatformServices
