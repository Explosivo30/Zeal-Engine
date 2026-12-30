#pragma once

#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "GamePackager.h"
#include "../EngineRuntimeZeal/Assets.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

// Modal Build Settings dialog allowing platform selection, ZealApp/ZealBoot config,
// Splash Screen customization with Live Preview, and export.
class BuildGameDialog {
public:
    ~BuildGameDialog();

    void Open(const std::filesystem::path& projectRoot,
              const std::filesystem::path& engineRoot,
              const std::string& activeSceneKey);

    bool IsOpen() const { return isOpen; }

    void Draw(const std::filesystem::path& projectRoot,
              const std::filesystem::path& engineRoot,
              const AssetManager& assets,
              const std::function<void(const std::string&, bool)>& onNotify);

private:
    struct PreviewTexture {
        std::string loadedPath;
        std::uint32_t glHandle = 0;
        int width = 0;
        int height = 0;
    };

    void SyncBuffersFromSpec();
    void SyncSpecFromBuffers();
    void RefreshPlatformStatuses(const std::filesystem::path& engineRoot);
    void ExecuteBuild(const std::filesystem::path& projectRoot,
                      const std::filesystem::path& engineRoot,
                      bool launchAfterBuild,
                      const std::function<void(const std::string&, bool)>& onNotify);

    void DrawSplashTab(const std::filesystem::path& projectRoot);
    void DrawSplashPreviewCanvas(const std::filesystem::path& projectRoot, float width, float height);
    void EnsurePreviewTexture(PreviewTexture& slot,
                              const std::filesystem::path& projectRoot,
                              const std::string& assetPath);
    void ReleasePreviewTextures();

    bool isOpen = false;
    bool openPopupPending = false;
    bool customExeName = false;

    Zeal::BuildSpec spec;
    PlatformTemplateStatus winStatus;
    PlatformTemplateStatus linuxStatus;
    BuildPackageResult lastResult;
    bool hasLastResult = false;

    char appNameBuf[ZealConstants::Buffers::BuildGameDialog::AppNameBufCapacity]{};
    char exeNameBuf[ZealConstants::Buffers::BuildGameDialog::ExeNameBufCapacity]{};
    char versionBuf[ZealConstants::Buffers::BuildGameDialog::VersionBufCapacity]{};
    char companyBuf[ZealConstants::Buffers::BuildGameDialog::CompanyBufCapacity]{};
    char iconAssetBuf[ZealConstants::Buffers::BuildGameDialog::IconAssetBufCapacity]{};
    char outputRootBuf[ZealConstants::Buffers::BuildGameDialog::OutputRootBufCapacity]{};

    // Splash screen text/path buffers
    char splashBgBuf[256]{};
    char splashLogoBuf[256]{};
    char splashTextBuf[128]{};

    // Live preview state
    PreviewTexture previewBgTex;
    PreviewTexture previewLogoTex;
    float previewProgress = 0.62f;
    bool previewAnimateProgress = true;
    bool previewIndeterminate = false;
    double previewFadeTriggerTime = -100.0;
};
