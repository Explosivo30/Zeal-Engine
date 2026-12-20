#pragma once

#include "EngineExport.h"
#include "Platform.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Store/platform backend identifier (kept generic for Steam, Epic, Nintendo, Xbox, PlayStation, Mobile)
enum class PlatformBackendKind : std::uint8_t {
    Local = 0,
    Steam = 1,
    Epic = 2,
    Nintendo = 3,
    PlayStation = 4,
    Xbox = 5,
    Mobile = 6,
    Custom = 7
};

// Controller prompt icon family reported by the active platform backend
enum class GamepadGlyphStyle : std::uint8_t {
    KeyboardMouse = 0,
    Xbox = 1,
    PlayStation = 2,
    Nintendo = 3,
    SteamDeck = 4,
    Generic = 5
};

struct PlatformInitConfig {
    std::string appName = "ZealGame";
    std::string appId;
    std::filesystem::path localDataDir;
    std::filesystem::path pluginDirectory;
    std::string preferredPluginName; // e.g. "ZealPlatformSteam" or "ZealPlatformEOS"
    bool allowExternalPlugin = true;
};

struct PlatformAchievement {
    std::string id;
    bool unlocked = false;
    std::int64_t unlockTimeUnix = 0;
};

// Store-agnostic platform interface implemented by LocalPlatformServices and external store plugins
class IPlatformServices {
public:
    virtual ~IPlatformServices() = default;

    virtual PlatformBackendKind BackendKind() const = 0;
    virtual const char* BackendName() const = 0;

    virtual bool Initialize(const PlatformInitConfig& config) = 0;
    virtual void Shutdown() = 0;
    virtual void Tick() = 0;

    // User identity & locale
    virtual bool IsLoggedIn() const = 0;
    virtual std::string GetUserId() const = 0;
    virtual std::string GetUserName() const = 0;
    virtual std::string GetUserLanguage() const = 0;

    // System overlay & rich presence (allows auto-pausing gameplay when overlay opens)
    virtual bool IsOverlayActive() const = 0;
    virtual void SetRichPresence(const std::string& key, const std::string& value) = 0;
    virtual void ClearRichPresence() = 0;

    // Achievements & player statistics
    virtual bool UnlockAchievement(const std::string& achievementId) = 0;
    virtual bool IsAchievementUnlocked(const std::string& achievementId) const = 0;
    virtual bool ClearAchievement(const std::string& achievementId) = 0;
    virtual std::vector<PlatformAchievement> ListAchievements() const = 0;

    virtual bool SetStatInt(const std::string& statId, int value) = 0;
    virtual int GetStatInt(const std::string& statId, int fallback = 0) const = 0;
    virtual bool SetStatFloat(const std::string& statId, float value) = 0;
    virtual float GetStatFloat(const std::string& statId, float fallback = 0.0f) const = 0;
    virtual bool FlushStats() = 0;

    // Cloud storage (falls back to local disk when running offline or on DRM-free builds)
    virtual bool IsCloudEnabled() const = 0;
    virtual bool WriteCloudFile(const std::string& relativeName, const std::string& bytes) = 0;
    virtual std::optional<std::string> ReadCloudFile(const std::string& relativeName) const = 0;
    virtual bool DeleteCloudFile(const std::string& relativeName) = 0;
    virtual std::vector<std::string> ListCloudFiles() const = 0;

    // Controller glyph family (Xbox, PlayStation, Nintendo, SteamDeck, KeyboardMouse)
    virtual GamepadGlyphStyle GetGlyphStyle() const = 0;
};

// Built-in zero-dependency backend persisting achievements, stats, and cloud files on local disk
class LocalPlatformServices final : public IPlatformServices {
public:
    PlatformBackendKind BackendKind() const override { return PlatformBackendKind::Local; }
    const char* BackendName() const override { return "Local"; }

    ENGINE_API bool Initialize(const PlatformInitConfig& config) override;
    ENGINE_API void Shutdown() override;
    void Tick() override {}

    bool IsLoggedIn() const override { return initialized; }
    std::string GetUserId() const override { return "local-0"; }
    std::string GetUserName() const override { return userName; }
    std::string GetUserLanguage() const override { return userLanguage; }

    bool IsOverlayActive() const override { return false; }
    ENGINE_API void SetRichPresence(const std::string& key, const std::string& value) override;
    ENGINE_API void ClearRichPresence() override;

    ENGINE_API bool UnlockAchievement(const std::string& achievementId) override;
    ENGINE_API bool IsAchievementUnlocked(const std::string& achievementId) const override;
    ENGINE_API bool ClearAchievement(const std::string& achievementId) override;
    ENGINE_API std::vector<PlatformAchievement> ListAchievements() const override;

    ENGINE_API bool SetStatInt(const std::string& statId, int value) override;
    ENGINE_API int GetStatInt(const std::string& statId, int fallback = 0) const override;
    ENGINE_API bool SetStatFloat(const std::string& statId, float value) override;
    ENGINE_API float GetStatFloat(const std::string& statId, float fallback = 0.0f) const override;
    ENGINE_API bool FlushStats() override;

    bool IsCloudEnabled() const override { return initialized; }
    ENGINE_API bool WriteCloudFile(const std::string& relativeName, const std::string& bytes) override;
    ENGINE_API std::optional<std::string> ReadCloudFile(const std::string& relativeName) const override;
    ENGINE_API bool DeleteCloudFile(const std::string& relativeName) override;
    ENGINE_API std::vector<std::string> ListCloudFiles() const override;

    GamepadGlyphStyle GetGlyphStyle() const override { return GamepadGlyphStyle::KeyboardMouse; }

private:
    std::filesystem::path StatsFilePath() const;
    std::filesystem::path CloudFilePath(const std::string& relativeName) const;
    void LoadPersistedStats();

    bool initialized = false;
    std::filesystem::path dataRoot;
    std::string userName = "Player";
    std::string userLanguage = "en";
    std::unordered_map<std::string, std::string> richPresence;
    std::unordered_map<std::string, PlatformAchievement> achievements;
    std::unordered_map<std::string, int> intStats;
    std::unordered_map<std::string, float> floatStats;
};

// Stable C-ABI contract exported by external store plugins (ZealPlatformSteam, ZealPlatformEOS, etc.)
inline constexpr std::uint32_t kZealPlatformPluginApiVersion = 1u;

using ZealPlatformPluginGetApiVersionFn = std::uint32_t (*)();
using ZealPlatformPluginCreateFn = IPlatformServices* (*)();
using ZealPlatformPluginDestroyFn = void (*)(IPlatformServices*);

// Loads an optional external platform plugin DLL/SO and falls back cleanly to LocalPlatformServices
class PlatformServiceHost {
public:
    PlatformServiceHost() = default;
    ENGINE_API ~PlatformServiceHost();

    PlatformServiceHost(const PlatformServiceHost&) = delete;
    PlatformServiceHost& operator=(const PlatformServiceHost&) = delete;

    ENGINE_API bool Initialize(const PlatformInitConfig& config);
    ENGINE_API bool LoadPluginFromPath(const std::filesystem::path& pluginPath, const PlatformInitConfig& config);
    ENGINE_API void Shutdown();
    ENGINE_API void Tick();

    IPlatformServices* Services() { return activeServices; }
    const IPlatformServices* Services() const { return activeServices; }
    bool IsExternalPluginLoaded() const { return pluginLibrary.IsLoaded() && pluginInstance != nullptr; }
    const std::string& LastLoadInfo() const { return lastLoadInfo; }

private:
    ENGINE_API void UnloadExternalPlugin();

    Zeal::Platform::DynamicLibrary pluginLibrary;
    ZealPlatformPluginDestroyFn pluginDestroyFn = nullptr;
    IPlatformServices* pluginInstance = nullptr;
    std::unique_ptr<LocalPlatformServices> localFallback;
    IPlatformServices* activeServices = nullptr;
    std::string lastLoadInfo;
};

// Runtime script facade bound to the active IPlatformServices backend
namespace PlatformServices {
    ENGINE_API void Bind(IPlatformServices* services);
    ENGINE_API void Unbind();
    ENGINE_API IPlatformServices* Active();

    ENGINE_API PlatformBackendKind BackendKind();
    ENGINE_API const char* BackendName();
    ENGINE_API bool IsLoggedIn();
    ENGINE_API std::string GetUserName();
    ENGINE_API std::string GetUserLanguage();
    ENGINE_API bool IsOverlayActive();

    ENGINE_API void SetRichPresence(const std::string& key, const std::string& value);
    ENGINE_API void ClearRichPresence();

    ENGINE_API bool UnlockAchievement(const std::string& achievementId);
    ENGINE_API bool IsAchievementUnlocked(const std::string& achievementId);
    ENGINE_API bool ClearAchievement(const std::string& achievementId);
    ENGINE_API std::vector<PlatformAchievement> ListAchievements();

    ENGINE_API bool SetStatInt(const std::string& statId, int value);
    ENGINE_API int GetStatInt(const std::string& statId, int fallback = 0);
    ENGINE_API bool SetStatFloat(const std::string& statId, float value);
    ENGINE_API float GetStatFloat(const std::string& statId, float fallback = 0.0f);
    ENGINE_API bool FlushStats();

    ENGINE_API bool IsCloudEnabled();
    ENGINE_API bool WriteCloudFile(const std::string& relativeName, const std::string& bytes);
    ENGINE_API std::optional<std::string> ReadCloudFile(const std::string& relativeName);
    ENGINE_API bool DeleteCloudFile(const std::string& relativeName);
    ENGINE_API std::vector<std::string> ListCloudFiles();

    ENGINE_API GamepadGlyphStyle GetGlyphStyle();
}
