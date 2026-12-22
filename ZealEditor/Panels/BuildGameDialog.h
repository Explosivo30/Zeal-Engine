#pragma once

#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "GamePackager.h"
#include "../EngineRuntimeZeal/Assets.h"

#include <filesystem>
#include <functional>
#include <string>

// Modal Build Settings dialog allowing platform selection, ZealApp/ZealBoot config, and export.
class BuildGameDialog {
public:
    void Open(const std::filesystem::path& projectRoot,
              const std::filesystem::path& engineRoot,
              const std::string& activeSceneKey);

    bool IsOpen() const { return isOpen; }

    void Draw(const std::filesystem::path& projectRoot,
              const std::filesystem::path& engineRoot,
              const AssetManager& assets,
              const std::function<void(const std::string&, bool)>& onNotify);

private:
    void SyncBuffersFromSpec();
    void SyncSpecFromBuffers();
    void RefreshPlatformStatuses(const std::filesystem::path& engineRoot);
    void ExecuteBuild(const std::filesystem::path& projectRoot,
                      const std::filesystem::path& engineRoot,
                      bool launchAfterBuild,
                      const std::function<void(const std::string&, bool)>& onNotify);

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
};
