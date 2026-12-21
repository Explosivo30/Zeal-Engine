// Optional external Steamworks plugin module (decoupled from EngineRuntimeZeal LGPL core)
// Configure CMake with -DZEAL_STEAMWORKS_SDK_DIR=<path/to/steamworks/sdk> to enable real Steamworks SDK linkage.

#include "../../EngineRuntimeZeal/PlatformServices.h"

#include <cstring>
#include <string>
#include <vector>

#if defined(ZEAL_HAS_STEAMWORKS_SDK)
#include <steam/steam_api.h>
#endif

#if defined(_WIN32)
#define ZEAL_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define ZEAL_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

#if defined(ZEAL_HAS_STEAMWORKS_SDK)

std::string MapSteamLanguageToIso(const char* steamLang) {
    if (steamLang == nullptr) return "en";
    if (std::strcmp(steamLang, "spanish") == 0 || std::strcmp(steamLang, "latam") == 0) return "es";
    if (std::strcmp(steamLang, "french") == 0) return "fr";
    if (std::strcmp(steamLang, "german") == 0) return "de";
    if (std::strcmp(steamLang, "italian") == 0) return "it";
    if (std::strcmp(steamLang, "portuguese") == 0 || std::strcmp(steamLang, "brazilian") == 0) return "pt";
    if (std::strcmp(steamLang, "japanese") == 0) return "ja";
    if (std::strcmp(steamLang, "koreana") == 0) return "ko";
    if (std::strcmp(steamLang, "schinese") == 0 || std::strcmp(steamLang, "tchinese") == 0) return "zh";
    return "en";
}

class SteamPlatformServices final : public IPlatformServices {
public:
    PlatformBackendKind BackendKind() const override { return PlatformBackendKind::Steam; }
    const char* BackendName() const override { return "Steamworks"; }

    bool Initialize(const PlatformInitConfig& config) override {
        (void)config;
        if (!SteamAPI_Init()) {
            return false;
        }
        initialized = true;
        if (SteamUserStats() != nullptr) {
            SteamUserStats()->RequestCurrentStats();
        }
        if (SteamInput() != nullptr) {
            SteamInput()->Init(false);
        }
        return true;
    }

    void Shutdown() override {
        if (!initialized) return;
        if (SteamInput() != nullptr) {
            SteamInput()->Shutdown();
        }
        SteamAPI_Shutdown();
        initialized = false;
    }

    void Tick() override {
        if (!initialized) return;
        SteamAPI_RunCallbacks();
        if (SteamInput() != nullptr) {
            SteamInput()->RunFrame();
        }
    }

    bool IsLoggedIn() const override {
        return initialized && SteamUser() != nullptr && SteamUser()->BLoggedOn();
    }

    std::string GetUserId() const override {
        if (!IsLoggedIn()) return {};
        return std::to_string(SteamUser()->GetSteamID().ConvertToUint64());
    }

    std::string GetUserName() const override {
        if (!initialized || SteamFriends() == nullptr) return "SteamUser";
        const char* name = SteamFriends()->GetPersonaName();
        return name != nullptr ? std::string(name) : std::string("SteamUser");
    }

    std::string GetUserLanguage() const override {
        if (!initialized || SteamApps() == nullptr) return "en";
        return MapSteamLanguageToIso(SteamApps()->GetCurrentGameLanguage());
    }

    bool IsOverlayActive() const override {
        return overlayActive;
    }

    void SetRichPresence(const std::string& key, const std::string& value) override {
        if (initialized && SteamFriends() != nullptr) {
            SteamFriends()->SetRichPresence(key.c_str(), value.c_str());
        }
    }

    void ClearRichPresence() override {
        if (initialized && SteamFriends() != nullptr) {
            SteamFriends()->ClearRichPresence();
        }
    }

    bool UnlockAchievement(const std::string& achievementId) override {
        if (!initialized || SteamUserStats() == nullptr) return false;
        return SteamUserStats()->SetAchievement(achievementId.c_str()) && SteamUserStats()->StoreStats();
    }

    bool IsAchievementUnlocked(const std::string& achievementId) const override {
        if (!initialized || SteamUserStats() == nullptr) return false;
        bool achieved = false;
        return SteamUserStats()->GetAchievement(achievementId.c_str(), &achieved) && achieved;
    }

    bool ClearAchievement(const std::string& achievementId) override {
        if (!initialized || SteamUserStats() == nullptr) return false;
        return SteamUserStats()->ClearAchievement(achievementId.c_str()) && SteamUserStats()->StoreStats();
    }

    std::vector<PlatformAchievement> ListAchievements() const override {
        std::vector<PlatformAchievement> list;
        if (!initialized || SteamUserStats() == nullptr) return list;
        const std::uint32_t count = SteamUserStats()->GetNumAchievements();
        for (std::uint32_t i = 0; i < count; ++i) {
            const char* name = SteamUserStats()->GetAchievementName(i);
            if (name == nullptr) continue;
            bool achieved = false;
            std::uint32_t unlockTime = 0;
            SteamUserStats()->GetAchievementAndUnlockTime(name, &achieved, &unlockTime);
            list.push_back({name, achieved, static_cast<std::int64_t>(unlockTime)});
        }
        return list;
    }

    bool SetStatInt(const std::string& statId, int value) override {
        if (!initialized || SteamUserStats() == nullptr) return false;
        return SteamUserStats()->SetStat(statId.c_str(), static_cast<int32>(value));
    }

    int GetStatInt(const std::string& statId, int fallback) const override {
        if (!initialized || SteamUserStats() == nullptr) return fallback;
        int32 val = fallback;
        return SteamUserStats()->GetStat(statId.c_str(), &val) ? static_cast<int>(val) : fallback;
    }

    bool SetStatFloat(const std::string& statId, float value) override {
        if (!initialized || SteamUserStats() == nullptr) return false;
        return SteamUserStats()->SetStat(statId.c_str(), value);
    }

    float GetStatFloat(const std::string& statId, float fallback) const override {
        if (!initialized || SteamUserStats() == nullptr) return fallback;
        float val = fallback;
        return SteamUserStats()->GetStat(statId.c_str(), &val) ? val : fallback;
    }

    bool FlushStats() override {
        return initialized && SteamUserStats() != nullptr && SteamUserStats()->StoreStats();
    }

    bool IsCloudEnabled() const override {
        return initialized && SteamRemoteStorage() != nullptr &&
               SteamRemoteStorage()->IsCloudEnabledForAccount() &&
               SteamRemoteStorage()->IsCloudEnabledForApp();
    }

    bool WriteCloudFile(const std::string& relativeName, const std::string& bytes) override {
        if (!initialized || SteamRemoteStorage() == nullptr) return false;
        return SteamRemoteStorage()->FileWrite(relativeName.c_str(), bytes.data(), static_cast<int32>(bytes.size()));
    }

    std::optional<std::string> ReadCloudFile(const std::string& relativeName) const override {
        if (!initialized || SteamRemoteStorage() == nullptr) return std::nullopt;
        if (!SteamRemoteStorage()->FileExists(relativeName.c_str())) return std::nullopt;
        const int32 size = SteamRemoteStorage()->GetFileSize(relativeName.c_str());
        if (size <= 0) return std::string();
        std::string buffer(static_cast<std::size_t>(size), '\0');
        const int32 read = SteamRemoteStorage()->FileRead(relativeName.c_str(), buffer.data(), size);
        if (read < 0) return std::nullopt;
        buffer.resize(static_cast<std::size_t>(read));
        return buffer;
    }

    bool DeleteCloudFile(const std::string& relativeName) override {
        return initialized && SteamRemoteStorage() != nullptr &&
               SteamRemoteStorage()->FileDelete(relativeName.c_str());
    }

    std::vector<std::string> ListCloudFiles() const override {
        std::vector<std::string> files;
        if (!initialized || SteamRemoteStorage() == nullptr) return files;
        const int32 count = SteamRemoteStorage()->GetFileCount();
        for (int32 i = 0; i < count; ++i) {
            int32 ignoredSize = 0;
            const char* name = SteamRemoteStorage()->GetFileNameAndSize(i, &ignoredSize);
            if (name != nullptr) files.emplace_back(name);
        }
        return files;
    }

    GamepadGlyphStyle GetGlyphStyle() const override {
        if (!initialized || SteamInput() == nullptr) return GamepadGlyphStyle::KeyboardMouse;
        InputHandle_t handles[STEAM_INPUT_MAX_COUNT]{};
        const int count = SteamInput()->GetConnectedControllers(handles);
        if (count <= 0) return GamepadGlyphStyle::KeyboardMouse;
        const ESteamInputType type = SteamInput()->GetInputTypeForHandle(handles[0]);
        switch (type) {
        case k_ESteamInputType_SteamDeckController: return GamepadGlyphStyle::SteamDeck;
        case k_ESteamInputType_PS4Controller:
        case k_ESteamInputType_PS5Controller:
        case k_ESteamInputType_PS3Controller:       return GamepadGlyphStyle::PlayStation;
        case k_ESteamInputType_SwitchProController:
        case k_ESteamInputType_SwitchJoyConPair:
        case k_ESteamInputType_SwitchJoyConSingle:  return GamepadGlyphStyle::Nintendo;
        case k_ESteamInputType_XBox360Controller:
        case k_ESteamInputType_XBoxOneController:   return GamepadGlyphStyle::Xbox;
        default:                                    return GamepadGlyphStyle::Generic;
        }
    }

private:
    STEAM_CALLBACK(SteamPlatformServices, OnOverlayActivated, GameOverlayActivated_t) {
        overlayActive = (pParam != nullptr && pParam->m_bActive != 0);
    }

    bool initialized = false;
    bool overlayActive = false;
};

#else

// Stub build when ZEAL_STEAMWORKS_SDK_DIR is not configured; validates plugin C-ABI and delegates cleanly to local storage
class SteamStubPlatformServices final : public IPlatformServices {
public:
    PlatformBackendKind BackendKind() const override { return PlatformBackendKind::Steam; }
    const char* BackendName() const override { return "Steamworks (Stub - SDK not linked)"; }

    bool Initialize(const PlatformInitConfig& config) override { return local.Initialize(config); }
    void Shutdown() override { local.Shutdown(); }
    void Tick() override { local.Tick(); }

    bool IsLoggedIn() const override { return local.IsLoggedIn(); }
    std::string GetUserId() const override { return "steam-stub-0"; }
    std::string GetUserName() const override { return local.GetUserName(); }
    std::string GetUserLanguage() const override { return local.GetUserLanguage(); }

    bool IsOverlayActive() const override { return false; }
    void SetRichPresence(const std::string& key, const std::string& value) override { local.SetRichPresence(key, value); }
    void ClearRichPresence() override { local.ClearRichPresence(); }

    bool UnlockAchievement(const std::string& achievementId) override { return local.UnlockAchievement(achievementId); }
    bool IsAchievementUnlocked(const std::string& achievementId) const override { return local.IsAchievementUnlocked(achievementId); }
    bool ClearAchievement(const std::string& achievementId) override { return local.ClearAchievement(achievementId); }
    std::vector<PlatformAchievement> ListAchievements() const override { return local.ListAchievements(); }

    bool SetStatInt(const std::string& statId, int value) override { return local.SetStatInt(statId, value); }
    int GetStatInt(const std::string& statId, int fallback) const override { return local.GetStatInt(statId, fallback); }
    bool SetStatFloat(const std::string& statId, float value) override { return local.SetStatFloat(statId, value); }
    float GetStatFloat(const std::string& statId, float fallback) const override { return local.GetStatFloat(statId, fallback); }
    bool FlushStats() override { return local.FlushStats(); }

    bool IsCloudEnabled() const override { return local.IsCloudEnabled(); }
    bool WriteCloudFile(const std::string& relativeName, const std::string& bytes) override { return local.WriteCloudFile(relativeName, bytes); }
    std::optional<std::string> ReadCloudFile(const std::string& relativeName) const override { return local.ReadCloudFile(relativeName); }
    bool DeleteCloudFile(const std::string& relativeName) override { return local.DeleteCloudFile(relativeName); }
    std::vector<std::string> ListCloudFiles() const override { return local.ListCloudFiles(); }

    GamepadGlyphStyle GetGlyphStyle() const override { return GamepadGlyphStyle::KeyboardMouse; }

private:
    LocalPlatformServices local;
};

#endif

} // namespace

ZEAL_PLUGIN_EXPORT std::uint32_t ZealPlatformPlugin_GetApiVersion() {
    return kZealPlatformPluginApiVersion;
}

ZEAL_PLUGIN_EXPORT IPlatformServices* ZealPlatformPlugin_Create() {
#if defined(ZEAL_HAS_STEAMWORKS_SDK)
    return new SteamPlatformServices();
#else
    return new SteamStubPlatformServices();
#endif
}

ZEAL_PLUGIN_EXPORT void ZealPlatformPlugin_Destroy(IPlatformServices* instance) {
    delete instance;
}
