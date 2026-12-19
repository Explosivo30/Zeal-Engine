#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../ScriptInspector.h"
#include "../ViewportInput.h"
#include "../../EngineRuntimeZeal/Debug.h"
#include "../../EngineRuntimeZeal/EngineAPI.h"
#include "../../EngineRuntimeZeal/Platform.h"
#include "../../EngineRuntimeZeal/SceneManager.h"
#include "../../EngineRuntimeZeal/ZealTime.h"

#include <GLFW/glfw3.h>
#include <imgui_internal.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

using namespace ZealEditorUtil;
void Editor::DrawConsolePanel(bool* pOpen) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Console", "Consola", "Console");
    ImGui::Begin(title.c_str(), pOpen);

    // Classify messages using the prefixes written by EditorDebugLogHandler
    auto classify = [](const std::string& text) -> int {
        if (text.rfind("[Error] ", 0) == 0)
            return 2;
        if (text.rfind("[Warning] ", 0) == 0)
            return 1;
        return 0;
    };

    std::size_t infoCount = 0;
    std::size_t warnCount = assets.messages.size();
    std::size_t errorCount = 0;
    for (std::size_t i = 0; i < messages.size(); i++) {
        const int sev = classify(messages[i]);
        if (sev == 2)
            errorCount++;
        else if (sev == 1)
            warnCount++;
        else
            infoCount++;
    }

    // Filter toggle buttons: INFO / WARN / ERROR
    const std::string infoLabel = "INFO (" + std::to_string(infoCount) + ")##FilterInfo";
    const std::string warnLabel = "WARN (" + std::to_string(warnCount) + ")##FilterWarn";
    const std::string errorLabel = "ERROR (" + std::to_string(errorCount) + ")##FilterError";

    if (RebelUI::Button(infoLabel.c_str(), {0.0f, 24.0f},
                        consoleShowInfo ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility)) {
        consoleShowInfo = !consoleShowInfo;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::Button(warnLabel.c_str(), {0.0f, 24.0f},
                        consoleShowWarn ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility)) {
        consoleShowWarn = !consoleShowWarn;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::Button(errorLabel.c_str(), {0.0f, 24.0f},
                        consoleShowError ? RebelUI::Kind::Destructive : RebelUI::Kind::Utility)) {
        consoleShowError = !consoleShowError;
    }

    ImGui::SameLine();
    const float clearW = 68.0f;
    const float targetX = ImGui::GetWindowWidth() - clearW - 10.0f;
    if (targetX > ImGui::GetCursorPosX() + 8.0f)
        ImGui::SetCursorPosX(targetX);
    if (RebelUI::Button(TR("Clear", "Limpiar"), {clearW, 24.0f}, RebelUI::Kind::Secondary)) {
        messages.clear();
        assets.messages.clear();
    }
    ImGui::Separator();

    ImGui::BeginChild("##ConsoleScroll", {0.0f, 0.0f});
    auto drawBadgeRow = [&](const char* tag, ImVec4 badgeCol, const std::string& text) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 tSz = ImGui::CalcTextSize(tag);
        const float bw = tSz.x + 10.0f;
        const float bh = tSz.y + 4.0f;
        draw->AddRectFilled(p, {p.x + bw, p.y + bh}, ImGui::GetColorU32({badgeCol.x, badgeCol.y, badgeCol.z, 0.22f}),
                            3.0f);
        draw->AddRect(p, {p.x + bw, p.y + bh}, ImGui::GetColorU32({badgeCol.x, badgeCol.y, badgeCol.z, 0.55f}), 3.0f);
        draw->AddText({p.x + 5.0f, p.y + 2.0f}, ImGui::GetColorU32(badgeCol), tag);
        ImGui::Dummy({bw, bh});
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextWrapped("%s", text.c_str());
    };

    const ImVec4 errorRed(0.92f, 0.28f, 0.30f, 1.0f);
    for (std::size_t i = 0; i < messages.size(); i++) {
        const int sev = classify(messages[i]);
        if (sev == 2 && consoleShowError) {
            drawBadgeRow("ERROR", errorRed, messages[i].substr(8));
        } else if (sev == 1 && consoleShowWarn) {
            drawBadgeRow("WARN", pal.warnAmber, messages[i].substr(10));
        } else if (sev == 0 && consoleShowInfo) {
            drawBadgeRow("INFO", pal.infoBlue, messages[i]);
        }
    }
    if (consoleShowWarn) {
        for (std::size_t i = 0; i < assets.messages.size(); i++) {
            drawBadgeRow("WARN", pal.warnAmber, assets.messages[i]);
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

glm::vec3 Editor::PlacementPoint(const ImVec2& mouse) const {
    const float x = (mouse.x - sceneOrigin.x) / std::max(sceneSize.x, 1.f) * 2.f - 1.f;
    const float y = 1.f - (mouse.y - sceneOrigin.y) / std::max(sceneSize.y, 1.f) * 2.f;
    const int px = static_cast<int>((mouse.x - sceneOrigin.x) / std::max(sceneSize.x, 1.f) * renderer.Width());
    const int py = renderer.Height() - 1 -
                   static_cast<int>((mouse.y - sceneOrigin.y) / std::max(sceneSize.y, 1.f) * renderer.Height());
    if (const auto point = renderer.SurfacePoint(px, py, camera))
        return *point;
    const auto inverse = glm::inverse(camera.Projection(sceneSize.x / std::max(sceneSize.y, 1.f)) * camera.View());
    auto nearPoint = inverse * glm::vec4(x, y, -1, 1);
    nearPoint /= nearPoint.w;
    auto farPoint = inverse * glm::vec4(x, y, 1, 1);
    farPoint /= farPoint.w;
    const auto direction = glm::normalize(glm::vec3(farPoint - nearPoint));
    if (std::abs(direction.y) > .0001f) {
        const float t = -nearPoint.y / direction.y;
        if (t > 0 && t < 500.f)
            return glm::vec3(nearPoint) + direction * t;
    }
    return camera.position + camera.Forward() * 5.f;
}


namespace
{
    class ConsolePanel final : public EditorPanel
    {
    public:
        const char* Id() const override { return "Console"; }
        const char* Name() const override { return ZealUI::TR("Console", "Consola"); }
        void Draw(Editor& editor, float) override { editor.DrawConsolePanel(&open); }
    };
}

std::unique_ptr<EditorPanel> CreateConsolePanel() { return std::make_unique<ConsolePanel>(); }