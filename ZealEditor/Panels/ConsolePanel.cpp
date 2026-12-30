#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

using namespace ZealEditorUtil;

namespace {

struct CompilerDiagnostic {
    std::string file;
    int line = 0;
    int col = 0;
    int severity = 0; // 0 = info/note, 1 = warning, 2 = error
    std::string message;
};

std::string TrimString(std::string_view sv) {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) ++start;
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) --end;
    return std::string(sv.substr(start, end - start));
}

bool StartsWithCaseInsensitive(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

bool ParsePositiveInt(std::string_view sv, int& outValue) {
    if (sv.empty()) return false;
    int val = 0;
    for (char c : sv) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        if (val > 100000000) return false;
        val = val * 10 + (c - '0');
    }
    if (val <= 0) return false;
    outValue = val;
    return true;
}

bool ParseDiagnosticSeverity(std::string_view tail, int& outSeverity) {
    if (StartsWithCaseInsensitive(tail, "fatal error") || StartsWithCaseInsensitive(tail, "error")) {
        outSeverity = 2;
        return true;
    }
    if (StartsWithCaseInsensitive(tail, "warning")) {
        outSeverity = 1;
        return true;
    }
    if (StartsWithCaseInsensitive(tail, "note")) {
        outSeverity = 0;
        return true;
    }
    return false;
}

bool ParseCompilerDiagnosticLine(std::string_view rawLine, CompilerDiagnostic& outDiag) {
    const std::string trimmed = TrimString(rawLine);
    if (trimmed.empty()) return false;
    const std::string_view line(trimmed);

    // 1. MSVC format: path\to\File.cpp(42,10): error C2065: ...  or  File.cpp(42): warning C4100: ...
    {
        std::size_t closePos = line.find("):");
        while (closePos != std::string_view::npos) {
            const std::size_t openPos = line.rfind('(', closePos);
            if (openPos != std::string_view::npos && openPos > 0) {
                const std::string_view inside = line.substr(openPos + 1, closePos - openPos - 1);
                int parsedLine = 0;
                int parsedCol = 0;
                bool validLoc = false;
                const std::size_t comma = inside.find(',');
                if (comma == std::string_view::npos) {
                    validLoc = ParsePositiveInt(inside, parsedLine);
                } else {
                    validLoc = ParsePositiveInt(inside.substr(0, comma), parsedLine) &&
                               ParsePositiveInt(inside.substr(comma + 1), parsedCol);
                }
                if (validLoc) {
                    const std::string tail = TrimString(line.substr(closePos + 2));
                    int sev = 0;
                    if (ParseDiagnosticSeverity(tail, sev)) {
                        std::string file = TrimString(line.substr(0, openPos));
                        if (!file.empty() && file.find('.') != std::string::npos) {
                            outDiag.file = std::move(file);
                            outDiag.line = parsedLine;
                            outDiag.col = parsedCol;
                            outDiag.severity = sev;
                            outDiag.message = tail;
                            return true;
                        }
                    }
                }
            }
            closePos = line.find("):", closePos + 2);
        }
    }

    // 2. GCC/Clang format: path/to/File.cpp:42:10: error: ...  or  File.cpp:42: warning: ...
    {
        std::size_t searchPos = (line.size() >= 2 && std::isalpha(static_cast<unsigned char>(line[0])) && line[1] == ':')
                                    ? 2
                                    : 0;
        while (searchPos < line.size()) {
            const std::size_t c1 = line.find(':', searchPos);
            if (c1 == std::string_view::npos || c1 == 0) break;
            const std::size_t c2 = line.find(':', c1 + 1);
            if (c2 == std::string_view::npos) break;

            int parsedLine = 0;
            if (ParsePositiveInt(line.substr(c1 + 1, c2 - c1 - 1), parsedLine)) {
                int parsedCol = 0;
                std::size_t msgStart = c2 + 1;
                const std::size_t c3 = line.find(':', c2 + 1);
                if (c3 != std::string_view::npos && ParsePositiveInt(line.substr(c2 + 1, c3 - c2 - 1), parsedCol)) {
                    msgStart = c3 + 1;
                }
                const std::string tail = TrimString(line.substr(msgStart));
                int sev = 0;
                if (ParseDiagnosticSeverity(tail, sev)) {
                    std::string file = TrimString(line.substr(0, c1));
                    if (!file.empty() && file.find('.') != std::string::npos) {
                        outDiag.file = std::move(file);
                        outDiag.line = parsedLine;
                        outDiag.col = parsedCol;
                        outDiag.severity = sev;
                        outDiag.message = tail;
                        return true;
                    }
                }
            }
            searchPos = c1 + 1;
        }
    }

    return false;
}

std::vector<CompilerDiagnostic> ExtractDiagnostics(const std::string& text) {
    std::vector<CompilerDiagnostic> result;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::size_t len = end - start;
        if (len > 0 && text[start + len - 1] == '\r') --len;
        CompilerDiagnostic diag{};
        if (ParseCompilerDiagnosticLine(std::string_view(text).substr(start, len), diag)) {
            result.push_back(std::move(diag));
        }
        start = (end < text.size()) ? (end + 1) : text.size();
    }
    return result;
}

bool OpenExternalFileAtLine(const std::filesystem::path& file, const std::filesystem::path& app, int line) {
    return Zeal::Platform::OpenFileWithApplication(file, app, line);
}

std::string NormalizeSlashesLower(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

} // namespace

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

    // Open a parsed compiler diagnostic at its exact file + line
    auto openDiagnosticLocation = [&](const CompilerDiagnostic& diag) -> bool {
        const std::string normDiag = NormalizeSlashesLower(diag.file);
        const std::string diagFileName = NormalizeSlashesLower(std::filesystem::path(diag.file).filename().string());

        // 1. Prefer matching a registered Script asset so Editor::OpenScript handles it
        std::string bestKey;
        for (const AssetEntry& e : assets.Entries()) {
            if (e.kind != AssetKind::Script) continue;
            const std::string normKey = NormalizeSlashesLower(e.key);
            if (normDiag == normKey ||
                (normDiag.size() > normKey.size() &&
                 normDiag.compare(normDiag.size() - normKey.size(), normKey.size(), normKey) == 0)) {
                bestKey = e.key;
                break;
            }
            if (bestKey.empty() && !diagFileName.empty()) {
                const std::string entryFile = NormalizeSlashesLower(std::filesystem::path(e.key).filename().string());
                if (entryFile == diagFileName) {
                    bestKey = e.key;
                }
            }
        }
        if (!bestKey.empty()) {
            OpenScript(bestKey, diag.line);
            return true;
        }

        // 2. Fallback: open header or external source file directly if it exists on disk
        std::filesystem::path candidate(diag.file);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(candidate, ec)) {
            candidate = assets.Root() / candidate;
        }
        if (std::filesystem::is_regular_file(candidate, ec)) {
            const std::filesystem::path appPref =
                prefs.externalCodeEditor.empty() ? std::filesystem::path{} : std::filesystem::u8path(prefs.externalCodeEditor);
            return OpenExternalFileAtLine(candidate, appPref, diag.line);
        }
        return false;
    };

    // Try locating a script mentioned in a log message when double-clicked
    auto tryOpenMentionedScript = [&](const std::string& text) {
        for (const AssetEntry& e : assets.Entries()) {
            if (e.kind != AssetKind::Script) continue;
            const std::string fileName = std::filesystem::path(e.key).filename().string();
            if (Contains(text, fileName.c_str()) || Contains(text, e.label.c_str())) {
                OpenScript(e.key, 0);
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

        const std::vector<CompilerDiagnostic> diags = ExtractDiagnostics(row.body);
        if (!diags.empty()) {
            std::size_t errCnt = 0, warnCnt = 0;
            for (const CompilerDiagnostic& d : diags) {
                if (d.severity == 2) ++errCnt;
                else if (d.severity == 1) ++warnCnt;
            }
            ImGui::SameLine(0.0f, 8.0f);
            if (diags.size() == 1 && row.body.find('\n') == std::string::npos) {
                const CompilerDiagnostic& d = diags.front();
                const std::string shortFile = std::filesystem::path(d.file).filename().string();
                const std::string loc = d.col > 0
                                            ? (shortFile + "(" + std::to_string(d.line) + "," + std::to_string(d.col) + ")")
                                            : (shortFile + "(" + std::to_string(d.line) + ")");
                const std::string lineText = loc + ": " + d.message;
                if (ImGui::Selectable(lineText.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
                    ImGui::IsMouseDoubleClicked(0)) {
                    if (!openDiagnosticLocation(d)) {
                        ImGui::SetClipboardText(row.body.c_str());
                        Notify(TR("Log copied to clipboard", "Log copiado al portapapeles"), ToastKind::Info, 1.8f);
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s:%d\n%s", d.file.c_str(), d.line,
                                      TR("Double-click to open at line", "Doble clic para abrir en la línea"));
                }
            } else {
                std::string summary = std::string(TR("Compiler output: ", "Salida del compilador: ")) +
                                      std::to_string(errCnt) + " " + TR("error(s)", "error(es)") + ", " +
                                      std::to_string(warnCnt) + " " + TR("warning(s)", "aviso(s)");
                ImGui::TextColored(errCnt > 0 ? errorRed : pal.warnAmber, "%s", summary.c_str());

                ImGui::Indent(16.0f);
                for (std::size_t di = 0; di < diags.size(); ++di) {
                    const CompilerDiagnostic& d = diags[di];
                    ImGui::PushID(static_cast<int>(di));
                    const ImVec4 dCol = d.severity == 2 ? errorRed : (d.severity == 1 ? pal.warnAmber : pal.textSecondary);
                    const std::string shortFile = std::filesystem::path(d.file).filename().string();
                    const std::string loc = d.col > 0
                                                ? (shortFile + "(" + std::to_string(d.line) + "," + std::to_string(d.col) + ")")
                                                : (shortFile + "(" + std::to_string(d.line) + ")");
                    const std::string diagLine = loc + ": " + d.message;
                    ImGui::PushStyleColor(ImGuiCol_Text, dCol);
                    if (ImGui::Selectable(diagLine.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
                        ImGui::IsMouseDoubleClicked(0)) {
                        if (!openDiagnosticLocation(d)) {
                            ImGui::SetClipboardText(diagLine.c_str());
                            Notify(TR("Diagnostic copied to clipboard", "Diagnóstico copiado al portapapeles"),
                                   ToastKind::Info, 1.8f);
                        }
                    }
                    ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s:%d\n%s", d.file.c_str(), d.line,
                                          TR("Double-click to open at line", "Doble clic para abrir en la línea"));
                    }
                    ImGui::PopID();
                }

                if (ImGui::TreeNode(TR("Raw compiler output", "Salida cruda del compilador"))) {
                    ImGui::TextWrapped("%s", row.body.c_str());
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                        ImGui::SetClipboardText(row.body.c_str());
                        Notify(TR("Log copied to clipboard", "Log copiado al portapapeles"), ToastKind::Info, 1.8f);
                    }
                    ImGui::TreePop();
                }
                ImGui::Unindent(16.0f);
            }
        } else {
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextWrapped("%s", row.body.c_str());
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                if (!tryOpenMentionedScript(row.body)) {
                    ImGui::SetClipboardText(row.body.c_str());
                    Notify(TR("Log copied to clipboard", "Log copiado al portapapeles"), ToastKind::Info, 1.8f);
                }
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
