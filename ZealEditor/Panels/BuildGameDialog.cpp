#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "BuildGameDialog.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/Platform.h"
#include "../../EngineRuntimeZeal/SplashScreen.h"

#include <GL/glew.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr float kPi = 3.14159265358979323846f;

ImU32 ToImCol(const std::array<float, 4>& c, float alphaMul = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(
        std::clamp(c[0], 0.0f, 1.0f),
        std::clamp(c[1], 0.0f, 1.0f),
        std::clamp(c[2], 0.0f, 1.0f),
        std::clamp(c[3] * alphaMul, 0.0f, 1.0f)));
}

fs::path ResolveProjectImagePath(const fs::path& projectRoot, const std::string& assetPath) {
    if (assetPath.empty()) return {};
    const fs::path raw = fs::u8path(assetPath);
    if (raw.is_absolute()) {
        return fs::is_regular_file(raw) ? raw : fs::path{};
    }
    const fs::path direct = projectRoot / raw;
    if (fs::is_regular_file(direct)) return direct;
    const fs::path underAssets = projectRoot / "Assets" / raw;
    if (fs::is_regular_file(underAssets)) return underAssets;
    return {};
}

bool DrawScaleModeCombo(const char* label, Zeal::SplashScaleMode& mode) {
    static const char* const kModes[] = { "Contain", "Cover", "Stretch", "Native" };
    int idx = static_cast<int>(mode);
    if (ImGui::Combo(label, &idx, kModes, IM_ARRAYSIZE(kModes))) {
        mode = static_cast<Zeal::SplashScaleMode>(idx);
        return true;
    }
    return false;
}

bool DrawSpinnerStyleCombo(const char* label, Zeal::SplashSpinnerStyle& style) {
    static const char* const kStyles[] = { "Ring", "Dots", "Pulse" };
    int idx = static_cast<int>(style);
    if (ImGui::Combo(label, &idx, kStyles, IM_ARRAYSIZE(kStyles))) {
        style = static_cast<Zeal::SplashSpinnerStyle>(idx);
        return true;
    }
    return false;
}

} // namespace

BuildGameDialog::~BuildGameDialog() {
    ReleasePreviewTextures();
}

void BuildGameDialog::ReleasePreviewTextures() {
    auto freeTex = [](PreviewTexture& slot) {
        if (slot.glHandle != 0 && glDeleteTextures != nullptr) {
            GLuint id = slot.glHandle;
            glDeleteTextures(1, &id);
        }
        slot = PreviewTexture{};
    };
    freeTex(previewBgTex);
    freeTex(previewLogoTex);
}

void BuildGameDialog::EnsurePreviewTexture(PreviewTexture& slot,
                                           const fs::path& projectRoot,
                                           const std::string& assetPath) {
    if (slot.loadedPath == assetPath) return;

    if (slot.glHandle != 0 && glDeleteTextures != nullptr) {
        GLuint id = slot.glHandle;
        glDeleteTextures(1, &id);
    }
    slot = PreviewTexture{};
    slot.loadedPath = assetPath;

    const fs::path fullPath = ResolveProjectImagePath(projectRoot, assetPath);
    if (fullPath.empty()) return;

    Zeal::Platform::RgbaImage decoded;
    if (!Zeal::Platform::LoadIconImageRGBA(fullPath, decoded) ||
        decoded.width <= 0 || decoded.height <= 0 || decoded.pixels.empty()) {
        return;
    }

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, decoded.width, decoded.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, decoded.pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    slot.glHandle = id;
    slot.width = decoded.width;
    slot.height = decoded.height;
}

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
    Zeal::Platform::CopyString(splashBgBuf, spec.splash.backgroundImage);
    Zeal::Platform::CopyString(splashLogoBuf, spec.splash.logoImage);
    Zeal::Platform::CopyString(splashTextBuf, spec.splash.loadingText);
}

void BuildGameDialog::SyncSpecFromBuffers() {
    spec.app.appName = appNameBuf;
    spec.app.executableName = Zeal::SanitizeExecutableName(exeNameBuf);
    spec.app.version = versionBuf;
    spec.app.company = companyBuf;
    spec.app.iconAsset = iconAssetBuf;
    spec.outputRoot = outputRootBuf;
    spec.splash.backgroundImage = splashBgBuf;
    spec.splash.logoImage = splashLogoBuf;
    spec.splash.loadingText = splashTextBuf;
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

void BuildGameDialog::DrawSplashPreviewCanvas(const fs::path& projectRoot, float width, float height) {
    EnsurePreviewTexture(previewBgTex, projectRoot, spec.splash.backgroundImage);
    EnsurePreviewTexture(previewLogoTex, projectRoot, spec.splash.logoImage);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 end(origin.x + width, origin.y + height);
    ImGui::InvisibleButton("##SplashPreviewCanvas", ImVec2(width, height));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(origin, end, true);

    // Background color
    dl->AddRectFilled(origin, end, ToImCol(spec.splash.backgroundColor));

    if (!spec.splash.enabled) {
        const char* disabledMsg = "Splash Screen Disabled";
        const ImVec2 sz = ImGui::CalcTextSize(disabledMsg);
        dl->AddText(ImVec2(origin.x + (width - sz.x) * 0.5f, origin.y + (height - sz.y) * 0.5f),
                    IM_COL32(180, 185, 195, 220), disabledMsg);
        dl->AddRect(origin, end, IM_COL32(90, 96, 108, 255));
        dl->PopClipRect();
        return;
    }

    // Background image
    if (previewBgTex.glHandle != 0) {
        const Zeal::SplashRectResult bg = Zeal::ComputeSplashImageLayout(
            0.0f, 0.0f, width, height, previewBgTex.width, previewBgTex.height, spec.splash.backgroundScaleMode);
        dl->AddImage(
            static_cast<ImTextureID>(static_cast<uintptr_t>(previewBgTex.glHandle)),
            ImVec2(origin.x + bg.x, origin.y + bg.y),
            ImVec2(origin.x + bg.x + bg.width, origin.y + bg.y + bg.height),
            ImVec2(bg.u0, bg.v0), ImVec2(bg.u1, bg.v1));
    }

    // Logo image
    if (previewLogoTex.glHandle != 0) {
        const float boxW = std::clamp(spec.splash.logoSize[0], 0.02f, 1.0f) * width;
        const float boxH = std::clamp(spec.splash.logoSize[1], 0.02f, 1.0f) * height;
        const float boxX = spec.splash.logoPosition[0] * width - boxW * 0.5f;
        const float boxY = spec.splash.logoPosition[1] * height - boxH * 0.5f;
        const Zeal::SplashRectResult lr = Zeal::ComputeSplashImageLayout(
            boxX, boxY, boxW, boxH, previewLogoTex.width, previewLogoTex.height, spec.splash.logoScaleMode);
        dl->AddImage(
            static_cast<ImTextureID>(static_cast<uintptr_t>(previewLogoTex.glHandle)),
            ImVec2(origin.x + lr.x, origin.y + lr.y),
            ImVec2(origin.x + lr.x + lr.width, origin.y + lr.y + lr.height),
            ImVec2(lr.u0, lr.v0), ImVec2(lr.u1, lr.v1));
    }

    const float elapsed = static_cast<float>(ImGui::GetTime());
    const float liveProgress = previewAnimateProgress ? std::fmod(elapsed * 0.22f, 1.0f) : previewProgress;

    // Progress bar
    const float barW = std::clamp(spec.splash.progressBarSize[0], 0.05f, 0.95f) * width;
    const float barH = std::max(3.0f, std::clamp(spec.splash.progressBarSize[1], 0.004f, 0.12f) * height);
    const float barX = origin.x + spec.splash.progressBarPosition[0] * width - barW * 0.5f;
    const float barY = origin.y + spec.splash.progressBarPosition[1] * height - barH * 0.5f;
    const float barRadius = barH * 0.5f;

    if (spec.splash.showProgressBar) {
        dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH),
                          ToImCol(spec.splash.progressTrackColor), barRadius);
        if (previewIndeterminate) {
            const float segW = barW * 0.28f;
            const float cycle = std::fmod(elapsed * 0.85f, 1.0f);
            const float segX = barX + (barW - segW) * (0.5f - 0.5f * std::cos(cycle * 2.0f * kPi));
            dl->AddRectFilled(ImVec2(segX, barY), ImVec2(segX + segW, barY + barH),
                              ToImCol(spec.splash.progressFillColor), barRadius);
        } else {
            const float fillW = barW * std::clamp(liveProgress, 0.0f, 1.0f);
            if (fillW > 0.5f) {
                dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + fillW, barY + barH),
                                  ToImCol(spec.splash.progressFillColor), barRadius);
            }
        }
    }

    // Animated spinner
    const float previewFontScale = std::clamp(height / 720.0f, 0.42f, 1.0f);
    const float scaledText = std::max(10.0f, spec.splash.textSize * previewFontScale);
    const float spinnerY = barY - scaledText * 2.2f;
    if (spec.splash.showSpinner) {
        const float cx = origin.x + width * 0.5f;
        const float cy = spinnerY;
        const float radius = std::max(6.0f, std::min(width, height) * 0.028f);

        if (spec.splash.spinnerStyle == Zeal::SplashSpinnerStyle::Ring) {
            constexpr int kSegments = 12;
            const float headAngle = elapsed * 4.5f;
            for (int i = 0; i < kSegments; ++i) {
                const float angle = headAngle - static_cast<float>(i) * (2.0f * kPi / static_cast<float>(kSegments));
                const float fade = std::pow(1.0f - static_cast<float>(i) / static_cast<float>(kSegments), 1.8f);
                const float dotR = std::max(1.5f, radius * 0.16f * (0.65f + 0.35f * fade));
                dl->AddCircleFilled(
                    ImVec2(cx + std::cos(angle) * radius, cy + std::sin(angle) * radius),
                    dotR, ToImCol(spec.splash.spinnerColor, 0.12f + 0.88f * fade));
            }
        } else if (spec.splash.spinnerStyle == Zeal::SplashSpinnerStyle::Dots) {
            const float spacing = radius * 1.15f;
            for (int i = 0; i < 3; ++i) {
                const float phase = elapsed * 5.0f - static_cast<float>(i) * 0.85f;
                const float pulse = 0.5f + 0.5f * std::sin(phase);
                const float dotR = std::max(2.5f, radius * (0.24f + 0.18f * pulse));
                dl->AddCircleFilled(
                    ImVec2(cx + (static_cast<float>(i) - 1.0f) * spacing, cy - pulse * radius * 0.35f),
                    dotR, ToImCol(spec.splash.spinnerColor, 0.35f + 0.65f * pulse));
            }
        } else {
            const float wave = std::fmod(elapsed * 1.35f, 1.0f);
            const float r1 = radius * (0.55f + 0.85f * wave);
            dl->AddCircle(ImVec2(cx, cy), r1, ToImCol(spec.splash.spinnerColor, 1.0f - wave), 24, 2.0f);
            dl->AddCircleFilled(ImVec2(cx, cy), radius * 0.35f, ToImCol(spec.splash.spinnerColor));
        }
    }

    // Loading text & phase subtitle
    ImFont* font = ImGui::GetFont();
    if (!spec.splash.loadingText.empty()) {
        const ImVec2 sz = font->CalcTextSizeA(scaledText, FLT_MAX, 0.0f, spec.splash.loadingText.c_str());
        dl->AddText(font, scaledText,
                    ImVec2(origin.x + (width - sz.x) * 0.5f, barY - scaledText * 1.35f),
                    ToImCol(spec.splash.textColor), spec.splash.loadingText.c_str());
    }
    if (spec.splash.showPhaseText) {
        const char* samplePhase = previewIndeterminate ? "Loading scene data..." : "Decoding assets...";
        const float subSize = std::max(9.0f, scaledText * 0.72f);
        const ImVec2 sz = font->CalcTextSizeA(subSize, FLT_MAX, 0.0f, samplePhase);
        dl->AddText(font, subSize,
                    ImVec2(origin.x + (width - sz.x) * 0.5f, barY + barH + subSize * 0.45f),
                    ToImCol(spec.splash.textColor, 0.72f), samplePhase);
    }

    // Fade In / Fade Out transition preview
    const double sinceTrigger = ImGui::GetTime() - previewFadeTriggerTime;
    const float fadeIn = std::max(0.05f, spec.splash.fadeInDuration);
    const float hold = 0.75f;
    const float fadeOut = std::max(0.05f, spec.splash.fadeOutDuration);
    if (sinceTrigger >= 0.0 && sinceTrigger < static_cast<double>(fadeIn + hold + fadeOut)) {
        float overlayAlpha = 0.0f;
        if (sinceTrigger < fadeIn) {
            overlayAlpha = 1.0f - static_cast<float>(sinceTrigger / fadeIn);
        } else if (sinceTrigger > fadeIn + hold) {
            overlayAlpha = static_cast<float>((sinceTrigger - fadeIn - hold) / fadeOut);
        }
        if (overlayAlpha > 0.001f) {
            dl->AddRectFilled(origin, end, IM_COL32(0, 0, 0, static_cast<int>(std::clamp(overlayAlpha, 0.0f, 1.0f) * 255.0f)));
        }
    }

    dl->AddRect(origin, end, IM_COL32(90, 96, 108, 255));
    dl->PopClipRect();
}

void BuildGameDialog::DrawSplashTab(const fs::path& projectRoot) {
    auto browseImage = [&](char* buf, std::size_t cap, std::string& field, const char* title) {
        Zeal::Platform::FileDialogFilter filter;
        filter.description = "Image (*.png;*.jpg;*.jpeg;*.bmp;*.tga)";
        filter.pattern = "*.png;*.jpg;*.jpeg;*.bmp;*.tga";
        if (const auto picked = Zeal::Platform::ShowOpenFileDialog(title, filter)) {
            std::error_code ec;
            const fs::path rel = fs::relative(*picked, projectRoot, ec);
            const std::string chosen = (!ec && !rel.empty() && rel.generic_u8string().rfind("..", 0) != 0)
                ? rel.generic_u8string()
                : picked->generic_u8string();
            std::snprintf(buf, cap, "%s", chosen.c_str());
            field = chosen;
        }
    };

    if (ImGui::BeginTable("SplashLayoutTable", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Controls", ImGuiTableColumnFlags_WidthStretch, 0.52f);
        ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch, 0.48f);
        ImGui::TableNextRow();

        // Left column: settings
        ImGui::TableSetColumnIndex(0);
        ImGui::BeginChild("SplashControlsScroll", ImVec2(0.0f, 430.0f), false);

        ImGui::Checkbox("Enable Startup Loading Screen", &spec.splash.enabled);

        ImGui::BeginDisabled(!spec.splash.enabled);

        ImGui::Spacing();
        ImGui::TextDisabled("Background");
        ImGui::Separator();
        ImGui::ColorEdit4("Background Color", spec.splash.backgroundColor.data());
        if (ImGui::InputText("Background Image", splashBgBuf, sizeof(splashBgBuf))) {
            spec.splash.backgroundImage = splashBgBuf;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Browse##SplashBg")) {
            browseImage(splashBgBuf, sizeof(splashBgBuf), spec.splash.backgroundImage, "Select Splash Background");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##SplashBg")) {
            splashBgBuf[0] = '\0';
            spec.splash.backgroundImage.clear();
        }
        DrawScaleModeCombo("Background Scale", spec.splash.backgroundScaleMode);

        ImGui::Spacing();
        ImGui::TextDisabled("Logo");
        ImGui::Separator();
        if (ImGui::InputText("Logo Image", splashLogoBuf, sizeof(splashLogoBuf))) {
            spec.splash.logoImage = splashLogoBuf;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Browse##SplashLogo")) {
            browseImage(splashLogoBuf, sizeof(splashLogoBuf), spec.splash.logoImage, "Select Splash Logo");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##SplashLogo")) {
            splashLogoBuf[0] = '\0';
            spec.splash.logoImage.clear();
        }
        DrawScaleModeCombo("Logo Scale", spec.splash.logoScaleMode);
        ImGui::SliderFloat2("Logo Position", spec.splash.logoPosition.data(), 0.0f, 1.0f, "%.2f");
        ImGui::SliderFloat2("Logo Size", spec.splash.logoSize.data(), 0.05f, 1.0f, "%.2f");

        ImGui::Spacing();
        ImGui::TextDisabled("Text & Indicator");
        ImGui::Separator();
        if (ImGui::InputText("Loading Text", splashTextBuf, sizeof(splashTextBuf))) {
            spec.splash.loadingText = splashTextBuf;
        }
        ImGui::Checkbox("Show Current Phase Subtitle", &spec.splash.showPhaseText);
        ImGui::SliderFloat("Text Size", &spec.splash.textSize, 12.0f, 64.0f, "%.0f px");
        ImGui::ColorEdit4("Text Color", spec.splash.textColor.data());

        ImGui::Checkbox("Show Animated Spinner", &spec.splash.showSpinner);
        if (spec.splash.showSpinner) {
            DrawSpinnerStyleCombo("Spinner Style", spec.splash.spinnerStyle);
            ImGui::ColorEdit4("Spinner Color", spec.splash.spinnerColor.data());
        }

        ImGui::Spacing();
        ImGui::TextDisabled("Progress Bar");
        ImGui::Separator();
        ImGui::Checkbox("Show Progress Bar", &spec.splash.showProgressBar);
        if (spec.splash.showProgressBar) {
            ImGui::SliderFloat2("Bar Position", spec.splash.progressBarPosition.data(), 0.05f, 0.95f, "%.2f");
            ImGui::SliderFloat2("Bar Size", spec.splash.progressBarSize.data(), 0.005f, 0.90f, "%.3f");
            ImGui::ColorEdit4("Track Color", spec.splash.progressTrackColor.data());
            ImGui::ColorEdit4("Fill Color", spec.splash.progressFillColor.data());
        }

        ImGui::Spacing();
        ImGui::TextDisabled("Transitions & Timing");
        ImGui::Separator();
        ImGui::SliderFloat("Fade In (s)", &spec.splash.fadeInDuration, 0.0f, 3.0f, "%.2f s");
        ImGui::SliderFloat("Fade Out (s)", &spec.splash.fadeOutDuration, 0.0f, 3.0f, "%.2f s");
        ImGui::SliderFloat("Min Display (s)", &spec.splash.minDisplayDuration, 0.0f, 5.0f, "%.2f s");

        ImGui::EndDisabled();
        ImGui::EndChild();

        // Right column: live preview
        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("Live Preview (16:9)");
        const float availW = std::max(280.0f, ImGui::GetContentRegionAvail().x);
        const float previewH = availW * (9.0f / 16.0f);
        DrawSplashPreviewCanvas(projectRoot, availW, previewH);

        ImGui::Spacing();
        ImGui::Checkbox("Animate Progress", &previewAnimateProgress);
        ImGui::SameLine();
        ImGui::Checkbox("Indeterminate", &previewIndeterminate);
        if (!previewAnimateProgress && !previewIndeterminate) {
            ImGui::SliderFloat("Preview Progress", &previewProgress, 0.0f, 1.0f, "%.0f%%");
        }
        if (ImGui::Button("Preview Fade In / Out")) {
            previewFadeTriggerTime = ImGui::GetTime();
        }

        ImGui::EndTable();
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

    ImGui::SetNextWindowSize(ImVec2(880.0f, 0.0f), ImGuiCond_Appearing);
    bool keepOpen = true;
    if (!ImGui::BeginPopupModal("Build Game###ZealBuildGameModal", &keepOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        isOpen = false;
        ReleasePreviewTextures();
        return;
    }

    const PlatformTemplateStatus& activeStatus =
        (spec.platform == Zeal::BuildPlatform::WindowsX64) ? winStatus : linuxStatus;

    if (ImGui::BeginTabBar("BuildGameTabs")) {
        if (ImGui::BeginTabItem("Build Settings")) {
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
                ImGui::PushTextWrapPos(760.0f);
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

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Splash Screen")) {
            DrawSplashTab(projectRoot);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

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
            ImGui::PushTextWrapPos(760.0f);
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
        ReleasePreviewTextures();
    }

    if (!keepOpen) {
        isOpen = false;
        ReleasePreviewTextures();
    }
    ImGui::EndPopup();
}
