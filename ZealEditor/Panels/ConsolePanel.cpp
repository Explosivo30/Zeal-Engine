#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

using namespace ZealEditorUtil;

void Editor::DrawConsolePanel(bool* pOpen) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    auto& prefs = Preferences();
    const std::string title = PanelTitle("Console", "Consola", "Console");
    ImGui::Begin(title.c_str(), pOpen);

    auto classify = [](const std::string& text) -> int {
        if (text.rfind("[Error] ", 0) == 0) return 2;
        if (text.rfind("[Warning] ", 0) == 0) return 1;
        return 0;
    };

    auto stripPrefix = [](const std::string& text, int sev) -> std::string {
        if (sev == 2 && text.size() >= 8) return text.substr(8);
        if (sev == 1 && text.size() >= 10) return text.substr(10);
        return text;
    };

    std::size_t infoCount = 0;
    std::size_t warnCount = assets.messages.size();
    std::size_t errorCount = 0;
    for (const std::string& m : messages) {
        const int sev = classify(m);
        if (sev == 2) ++errorCount;
        else if (sev == 1) ++warnCount;
        else ++infoCount;
    }

    // Top bar: INFO / WARN / ERROR filters + Collapse + Clear on Play + Search + Clear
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

    ImGui::SameLine(0.0f, 8.0f);
    if (RebelUI::Button(TR("Collapse", "Agrupar"), {0.0f, 24.0f},
                        prefs.consoleCollapse ? RebelUI::Kind::Primary : RebelUI::Kind::Utility,
                        prefs.consoleCollapse)) {
        prefs.consoleCollapse = !prefs.consoleCollapse;
        prefs.Save();
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::Button(TR("Clear on Play", "Limpiar al Play"), {0.0f, 24.0f},
                        prefs.consoleClearOnPlay ? RebelUI::Kind::Primary : RebelUI::Kind::Utility,
                        prefs.consoleClearOnPlay)) {
        prefs.consoleClearOnPlay = !prefs.consoleClearOnPlay;
        prefs.Save();
    }

    ImGui::SameLine(0.0f, 8.0f);
    const float clearW = 64.0f;
    const float searchW = std::max(70.0f, ImGui::GetContentRegionAvail().x - clearW - 8.0f);
    ImGui::SetNextItemWidth(searchW);
    ImGui::InputTextWithHint("##ConsoleSearch", TR("Filter logs...", "Filtrar logs..."), consoleSearch,
                             sizeof(consoleSearch));

    ImGui::SameLine(0.0f, 6.0f);
    if (RebelUI::Button(TR("Clear", "Limpiar"), {clearW, 24.0f}, RebelUI::Kind::Secondary)) {
        messages.clear();
        assets.messages.clear();
    }
    ImGui::Separator();

    // Build visible entries list (optionally collapsed with counts)
    struct DisplayLog {
        int sev = 0;
        std::string body;
        std::size_t count = 1;
    };
    std::vector<DisplayLog> rows;
    std::unordered_map<std::string, std::size_t> collapseMap;

    auto pushEntry = [&](int sev, const std::string& body) {
        if ((sev == 0 && !consoleShowInfo) || (sev == 1 && !consoleShowWarn) || (sev == 2 && !consoleShowError)) {
            return;
        }
        if (consoleSearch[0] != '\0' && !Contains(body, consoleSearch)) {
            return;
        }
        if (prefs.consoleCollapse) {
            const std::string key = std::to_string(sev) + "|" + body;
            const auto it = collapseMap.find(key);
            if (it != collapseMap.end()) {
                ++rows[it->second].count;
                return;
            }
            collapseMap[key] = rows.size();
        }
        rows.push_back({sev, body, 1});
    };

    for (const std::string& m : messages) {
        const int sev = classify(m);
        pushEntry(sev, stripPrefix(m, sev));
    }
    for (const std::string& am : assets.messages) {
        pushEntry(1, am);
    }

    // Try locating a script mentioned in a log message when double-clicked
    auto tryOpenMentionedScript = [&](const std::string& text) {
        for (const AssetEntry& e : assets.Entries()) {
            if (e.kind != AssetKind::Script) continue;
            const std::string fileName = std::filesystem::path(e.key).filename().string();
            if (Contains(text, fileName.c_str()) || Contains(text, e.label.c_str())) {
                OpenScript(e.key);
                return true;
            }
        }
        return false;
    };

    const ImVec4 errorRed(0.92f, 0.28f, 0.30f, 1.0f);
    ImGui::BeginChild("##ConsoleScroll", {0.0f, 0.0f});
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const DisplayLog& row = rows[i];
        ImGui::PushID(static_cast<int>(i));

        const char* tag = row.sev == 2 ? "ERROR" : (row.sev == 1 ? "WARN" : "INFO");
        const ImVec4 badgeCol = row.sev == 2 ? errorRed : (row.sev == 1 ? pal.warnAmber : pal.infoBlue);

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

        if (row.count > 1) {
            ImGui::SameLine(0.0f, 5.0f);
            const std::string cnt = "x" + std::to_string(row.count);
            const ImVec2 cp = ImGui::GetCursorScreenPos();
            const ImVec2 cSz = ImGui::CalcTextSize(cnt.c_str());
            const float cw = cSz.x + 8.0f;
            draw->AddRectFilled(cp, {cp.x + cw, cp.y + bh}, ImGui::GetColorU32(pal.bgCardHeader), 8.0f);
            draw->AddText({cp.x + 4.0f, cp.y + 2.0f}, ImGui::GetColorU32(pal.textSecondary), cnt.c_str());
            ImGui::Dummy({cw, bh});
        }

        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextWrapped("%s", row.body.c_str());
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
            if (!tryOpenMentionedScript(row.body)) {
                ImGui::SetClipboardText(row.body.c_str());
                Notify(TR("Log copied to clipboard", "Log copiado al portapapeles"), ToastKind::Info, 1.8f);
            }
        }

        ImGui::PopID();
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

namespace {
class ConsolePanel final : public EditorPanel {
public:
    const char* Id() const override { return "Console"; }
    const char* Name() const override { return ZealUI::TR("Console", "Consola"); }
    void Draw(Editor& editor, float) override { editor.DrawConsolePanel(&open); }
};
} // namespace

std::unique_ptr<EditorPanel> CreateConsolePanel() {
    return std::make_unique<ConsolePanel>();
}
