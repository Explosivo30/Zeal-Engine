#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "BuildGameDialog.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui.h>

#include <algorithm>
#include <vector>

namespace fs = std::filesystem;

void BuildGameDialog::Open(const fs::path& projectRoot,
                           const fs::path& engineRoot,
                           const std::string& activeSceneKey) {
    spec = GamePackager::LoadOrDefaultSpec(projectRoot, projectRoot.filename().u8string(), activeSceneKey);
    if (!activeSceneKey.empty() && !fs::is_regular_file(projectRoot / fs::u8path(spec.startupScene))) {
        spec.startupScene = activeSceneKey;
    }
    customExeName = (spec.app.executableName != Zeal::SanitizeExecutableName(spec.app.appName));
    SyncBuffersFromSpec();
    RefreshPlatformStatuses(engineRoot);
    hasLastResult = false;
    isOpen = true;
    openPopupPending = true;
}

void BuildGameDialog::SyncBuffersFromSpec() {
    Zeal::Platform::CopyString(appNameBuf, spec.app.appName);
    Zeal::Platform::CopyString(exeNameBuf, spec.app.executableName);
    Zeal::Platform::CopyString(versionBuf, spec.app.version);
    Zeal::Platform::CopyString(companyBuf, spec.app.company);
    Zeal::Platform::CopyString(iconAssetBuf, spec.app.iconAsset);
    Zeal::Platform::CopyString(outputRootBuf, spec.outputRoot);
}

void BuildGameDialog::SyncSpecFromBuffers() {
    spec.app.appName = appNameBuf;
    spec.app.executableName = Zeal::SanitizeExecutableName(exeNameBuf);
    spec.app.version = versionBuf;
    spec.app.company = companyBuf;
    spec.app.iconAsset = iconAssetBuf;
    spec.outputRoot = outputRootBuf;
}

void BuildGameDialog::RefreshPlatformStatuses(const fs::path& engineRoot) {
    winStatus = GamePackager::InspectPlatformAvailability(engineRoot, Zeal::BuildPlatform::WindowsX64);
    linuxStatus = GamePackager::InspectPlatformAvailability(engineRoot, Zeal::BuildPlatform::LinuxX64);
}

void BuildGameDialog::ExecuteBuild(const fs::path& projectRoot,
                                   const fs::path& engineRoot,
                                   bool launchAfterBuild,
                                   const std::function<void(const std::string&, bool)>& onNotify) {
    SyncSpecFromBuffers();
    lastResult = GamePackager::Package(spec, projectRoot, engineRoot, !launchAfterBuild);
    hasLastResult = true;

    if (!lastResult.success) {
        if (onNotify) onNotify("Build failed: " + lastResult.error, false);
        return;
    }

    if (launchAfterBuild) {
        if (spec.openOutputFolder) {
            Zeal::Platform::OpenFolderInFileManager(lastResult.outputDirectory);
        }
        Zeal::Platform::LaunchDetachedProcess(lastResult.executablePath, lastResult.outputDirectory);
    }

    if (onNotify) {
        onNotify("Built " + spec.app.appName + " (" + Zeal::BuildPlatformFolderName(spec.platform) + ")", true);
    }
}

void BuildGameDialog::Draw(const fs::path& projectRoot,
                           const fs::path& engineRoot,
                           const AssetManager& assets,
                           const std::function<void(const std::string&, bool)>& onNotify) {
    if (!isOpen) return;

    if (openPopupPending) {
        ImGui::OpenPopup("Build Game###ZealBuildGameModal");
        openPopupPending = false;
    }

    ImGui::SetNextWindowSize(ImVec2(640.0f, 0.0f), ImGuiCond_Appearing);
    bool keepOpen = true;
    if (!ImGui::BeginPopupModal("Build Game###ZealBuildGameModal", &keepOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        isOpen = false;
        return;
    }

    const PlatformTemplateStatus& activeStatus =
        (spec.platform == Zeal::BuildPlatform::WindowsX64) ? winStatus : linuxStatus;

    ImGui::TextDisabled("Target Platform (game.zbuild)");
    ImGui::Separator();

    const auto drawPlatformCard = [&](const PlatformTemplateStatus& st) {
        const bool selected = (spec.platform == st.platform);
        if (ImGui::RadioButton(Zeal::BuildPlatformDisplayName(st.platform), selected)) {
            spec.platform = st.platform;
        }
        ImGui::SameLine();
        if (st.available) {
            ImGui::TextColored(ImVec4(0.32f, 0.85f, 0.45f, 1.0f), "[Ready]");
        } else {
            ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.25f, 1.0f), "[Template Missing]");
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", st.statusMessage.c_str());
        }
    };

    drawPlatformCard(winStatus);
    drawPlatformCard(linuxStatus);
    if (!activeStatus.available) {
        ImGui::PushTextWrapPos(600.0f);
        ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.25f, 1.0f), "%s", activeStatus.statusMessage.c_str());
        ImGui::PopTextWrapPos();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Application Identity (game.zapp)");
    ImGui::Separator();

    if (ImGui::InputText("Game Name", appNameBuf, sizeof(appNameBuf)) && !customExeName) {
        Zeal::Platform::CopyString(exeNameBuf, Zeal::SanitizeExecutableName(appNameBuf));
    }
    if (ImGui::InputText("Executable Name", exeNameBuf, sizeof(exeNameBuf))) {
        customExeName = true;
    }
    ImGui::InputText("Version", versionBuf, sizeof(versionBuf));
    ImGui::InputText("Company / Studio", companyBuf, sizeof(companyBuf));
    ImGui::InputText("App Icon (.ico/.png)", iconAssetBuf, sizeof(iconAssetBuf));
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse...##AppIcon")) {
        Zeal::Platform::FileDialogFilter filter;
        filter.description = "Icon or Image (*.ico;*.png;*.jpg;*.bmp;*.tga)";
        filter.pattern = "*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.tga";
        if (const auto picked = Zeal::Platform::ShowOpenFileDialog("Select Application Icon", filter)) {
            std::error_code ec;
            const fs::path rel = fs::relative(*picked, projectRoot, ec);
            const std::string chosen = (!ec && !rel.empty() && rel.generic_u8string().rfind("..", 0) != 0)
                ? rel.generic_u8string()
                : picked->generic_u8string();
            Zeal::Platform::CopyString(iconAssetBuf, chosen);
            spec.app.iconAsset = chosen;
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear##AppIcon")) {
        iconAssetBuf[0] = '\0';
        spec.app.iconAsset.clear();
    }
    int steamId = static_cast<int>(spec.app.steamAppId);
    if (ImGui::InputInt("Steam AppID (0 = none)", &steamId)) {
        spec.app.steamAppId = static_cast<std::uint32_t>(std::max(0, steamId));
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Startup & Video (game.zboot)");
    ImGui::Separator();

    std::vector<std::string> scenes;
    for (const AssetEntry& entry : assets.Entries()) {
        if (entry.kind == AssetKind::Scene) {
            scenes.push_back(entry.key);
        }
    }
    if (ImGui::BeginCombo("Startup Scene", spec.startupScene.c_str())) {
        for (const std::string& sceneKey : scenes) {
            const bool isSelected = (spec.startupScene == sceneKey);
            if (ImGui::Selectable(sceneKey.c_str(), isSelected)) {
                spec.startupScene = sceneKey;
            }
            if (isSelected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    int res[2] = {spec.windowWidth, spec.windowHeight};
    if (ImGui::InputInt2("Resolution", res)) {
        spec.windowWidth = std::clamp(res[0], ZealConstants::Display::MinBootWidth, ZealConstants::Display::MaxWidth);
        spec.windowHeight = std::clamp(res[1], ZealConstants::Display::MinBootHeight, ZealConstants::Display::MaxHeight);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("720p")) { spec.windowWidth = ZealConstants::Display::HdWidth; spec.windowHeight = ZealConstants::Display::HdHeight; }
    ImGui::SameLine();
    if (ImGui::SmallButton("1080p")) { spec.windowWidth = ZealConstants::Display::FullHdWidth; spec.windowHeight = ZealConstants::Display::FullHdHeight; }
    ImGui::SameLine();
    if (ImGui::SmallButton("1440p")) { spec.windowWidth = ZealConstants::Display::QhdWidth; spec.windowHeight = ZealConstants::Display::QhdHeight; }

    ImGui::Checkbox("Fullscreen", &spec.fullscreen);
    ImGui::SameLine();
    ImGui::Checkbox("VSync", &spec.vsync);
    ImGui::SameLine();
    ImGui::Checkbox("Resizable Window", &spec.resizable);

    ImGui::Spacing();
    ImGui::TextDisabled("Packaging");
    ImGui::Separator();

    ImGui::InputText("Output Folder", outputRootBuf, sizeof(outputRootBuf));
    const bool hasScripts = GamePackager::ProjectHasCppScripts(projectRoot);
    ImGui::Checkbox(hasScripts ? "Compile C++ Scripts (GameModule)" : "Compile C++ Scripts (none detected)",
                    &spec.compileScripts);
    ImGui::Checkbox("Open output folder when finished", &spec.openOutputFolder);

    if (hasLastResult) {
        ImGui::Spacing();
        ImGui::Separator();
        if (lastResult.success) {
            ImGui::TextColored(ImVec4(0.32f, 0.85f, 0.45f, 1.0f),
                               "Build succeeded: %zu assets packaged.", lastResult.assetsCopied);
            ImGui::TextWrapped("Output: %s", lastResult.outputDirectory.u8string().c_str());
            for (const std::string& warn : lastResult.warnings) {
                ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.25f, 1.0f), "Warning: %s", warn.c_str());
            }
            if (ImGui::SmallButton("Open Output Folder")) {
                Zeal::Platform::OpenFolderInFileManager(lastResult.outputDirectory);
            }
        } else {
            ImGui::PushTextWrapPos(600.0f);
            ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "Error: %s", lastResult.error.c_str());
            ImGui::PopTextWrapPos();
        }
    }

    ImGui::Spacing();
    ImGui::Separator();

    if (RebelUI::Button("Save Spec", {105.0f, 30.0f}, RebelUI::Kind::Secondary)) {
        SyncSpecFromBuffers();
        try {
            spec.Save(projectRoot / "game.zbuild");
            if (onNotify) onNotify("Saved game.zbuild", true);
        } catch (const std::exception& e) {
            if (onNotify) onNotify(e.what(), false);
        }
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!activeStatus.available);
    if (RebelUI::Button("Build Game", {120.0f, 30.0f}, RebelUI::Kind::Primary)) {
        ExecuteBuild(projectRoot, engineRoot, false, onNotify);
    }

    const bool canRunLocally = activeStatus.available && (spec.platform == Zeal::CurrentHostPlatform());
    ImGui::SameLine();
    ImGui::BeginDisabled(!canRunLocally);
    if (RebelUI::Button("Build & Run", {120.0f, 30.0f}, RebelUI::Kind::Play)) {
        ExecuteBuild(projectRoot, engineRoot, true, onNotify);
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    ImGui::SameLine();
    if (RebelUI::Button("Close", {80.0f, 30.0f}, RebelUI::Kind::Utility)) {
        ImGui::CloseCurrentPopup();
        isOpen = false;
    }

    if (!keepOpen) {
        isOpen = false;
    }
    ImGui::EndPopup();
}
