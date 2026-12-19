#include "ActionRegistryUI.h"
#include "EditorPreferences.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct ParsedShortcut {
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    ImGuiKey key = ImGuiKey_None;
};

std::string UpperAscii(std::string text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
    }
    return text;
}

ImGuiKey ParseKeyToken(const std::string& token) {
    if (token.size() == 1) {
        const char ch = token[0];
        if (ch >= 'A' && ch <= 'Z') {
            return static_cast<ImGuiKey>(ImGuiKey_A + (ch - 'A'));
        }
        if (ch >= '0' && ch <= '9') {
            return static_cast<ImGuiKey>(ImGuiKey_0 + (ch - '0'));
        }
    }
    if (token == "DEL" || token == "DELETE") return ImGuiKey_Delete;
    if (token == "END") return ImGuiKey_End;
    if (token == "HOME") return ImGuiKey_Home;
    if (token == "ESC" || token == "ESCAPE") return ImGuiKey_Escape;
    if (token == "ENTER" || token == "RETURN") return ImGuiKey_Enter;
    if (token == "SPACE") return ImGuiKey_Space;
    if (token == "F1") return ImGuiKey_F1;
    if (token == "F2") return ImGuiKey_F2;
    if (token == "F5") return ImGuiKey_F5;
    return ImGuiKey_None;
}

const ParsedShortcut& GetCachedShortcut(const std::string& shortcut) {
    static std::unordered_map<std::string, ParsedShortcut> cache;
    const auto it = cache.find(shortcut);
    if (it != cache.end()) {
        return it->second;
    }
    ParsedShortcut parsed;
    if (!shortcut.empty()) {
        std::string upper = UpperAscii(shortcut);
        std::size_t start = 0;
        while (start < upper.size()) {
            const std::size_t plus = upper.find('+', start);
            const std::string tok =
                (plus == std::string::npos) ? upper.substr(start) : upper.substr(start, plus - start);
            if (tok == "CTRL" || tok == "CMD") {
                parsed.ctrl = true;
            } else if (tok == "SHIFT") {
                parsed.shift = true;
            } else if (tok == "ALT") {
                parsed.alt = true;
            } else {
                parsed.key = ParseKeyToken(tok);
            }
            if (plus == std::string::npos) {
                break;
            }
            start = plus + 1;
        }
    }
    return cache.emplace(shortcut, parsed).first->second;
}

const char* ActionLabel(const EditorAction& action) {
    const bool spanish = (ZealUI::Preferences().language == ZealUI::EditorLanguage::Spanish);
    if (spanish && !action.labelEs.empty()) {
        return action.labelEs.c_str();
    }
    return action.labelEn.c_str();
}

} // namespace

namespace ActionRegistryUI {

bool MenuItem(const ActionRegistry& registry, const std::string& id, const char* labelOverride) {
    const EditorAction* action = registry.Find(id);
    if (action == nullptr) {
        return false;
    }
    const bool enabled = registry.CanRun(id);
    const char* label = (labelOverride != nullptr) ? labelOverride : ActionLabel(*action);
    const char* shortcut = action->shortcut.empty() ? nullptr : action->shortcut.c_str();
    if (ImGui::MenuItem(label, shortcut, false, enabled)) {
        return registry.Trigger(id);
    }
    return false;
}

void ProcessShortcuts(const ActionRegistry& registry, bool blocked) {
    if (blocked) {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    // Standard Ctrl+Shift+Z alias for Redo
    if (io.KeyCtrl && io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        if (registry.Trigger("edit.redo")) {
            return;
        }
    }
    const std::vector<EditorAction>& all = registry.All();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const EditorAction& action = all[i];
        if (action.shortcut.empty()) {
            continue;
        }
        const ParsedShortcut& sc = GetCachedShortcut(action.shortcut);
        if (sc.key == ImGuiKey_None) {
            continue;
        }
        if (io.KeyCtrl == sc.ctrl && io.KeyShift == sc.shift && io.KeyAlt == sc.alt &&
            ImGui::IsKeyPressed(sc.key, false)) {
            if (registry.Trigger(action.id)) {
                return;
            }
        }
    }
}

void DrawCommandPalette(const ActionRegistry& registry, bool& open, char* queryBuf, std::size_t queryBufSize) {
    using namespace ZealUI;
    if (!open) {
        return;
    }

    const ThemePalette pal = BuildPalette();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float modalW = std::min(560.0f, vp->WorkSize.x * 0.85f);
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.22f},
                            ImGuiCond_Always, {0.5f, 0.0f});
    ImGui::SetNextWindowSize({modalW, 0.0f}, ImGuiCond_Always);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.0f, 12.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal.bgCard);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.accent);

    static int sSelectedIndex = 0;

    if (ImGui::Begin("##ZealCommandPalette", &open, flags)) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            open = false;
        }

        ImGui::TextColored(pal.accentHover, "%s", TR("Command Palette", "Paleta de Comandos"));
        ImGui::SameLine();
        ImGui::TextDisabled("(Ctrl+K)");

        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::IsWindowAppearing()) {
            sSelectedIndex = 0;
            ImGui::SetKeyboardFocusHere();
        }
        if (ImGui::InputTextWithHint("##CmdPaletteInput",
                                     TR("Type a command (e.g. Duplicate, Cube, Undo, History)...",
                                        "Escribe un comando (ej. Duplicar, Cubo, Deshacer, Historial)..."),
                                     queryBuf, queryBufSize)) {
            sSelectedIndex = 0;
        }

        const bool spanish = (Preferences().language == EditorLanguage::Spanish);
        const std::vector<const EditorAction*> results = registry.Search(queryBuf, spanish);
        if (!results.empty()) {
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                sSelectedIndex = (sSelectedIndex + 1) % static_cast<int>(results.size());
            }
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                sSelectedIndex = (sSelectedIndex - 1 + static_cast<int>(results.size())) % static_cast<int>(results.size());
            }
            sSelectedIndex = std::clamp(sSelectedIndex, 0, static_cast<int>(results.size()) - 1);
        } else {
            sSelectedIndex = 0;
        }

        ImGui::Separator();
        const float listH = std::min(280.0f, std::max(60.0f, static_cast<float>(results.size()) * 28.0f + 8.0f));
        std::string triggeredId;

        if (ImGui::BeginChild("##CmdPaletteList", {0.0f, listH}, ImGuiChildFlags_None)) {
            if (results.empty()) {
                ImGui::TextColored(pal.textMuted, "%s", TR("No matching commands.", "No hay comandos coincidentes."));
            }
            for (std::size_t i = 0; i < results.size(); ++i) {
                const EditorAction& act = *results[i];
                const bool enabled = registry.CanRun(act.id);
                const bool isHighlighted = (static_cast<int>(i) == sSelectedIndex);

                ImGui::PushID(act.id.c_str());
                ImGui::BeginDisabled(!enabled);

                const std::string display =
                    (act.category.empty() ? std::string() : ("[" + act.category + "] ")) + ActionLabel(act);
                if (ImGui::Selectable(display.c_str(), isHighlighted)) {
                    triggeredId = act.id;
                }
                if (!act.shortcut.empty()) {
                    const ImVec2 scSize = ImGui::CalcTextSize(act.shortcut.c_str());
                    ImGui::SameLine(ImGui::GetContentRegionMax().x - scSize.x - 6.0f);
                    ImGui::TextColored(pal.textMuted, "%s", act.shortcut.c_str());
                }

                ImGui::EndDisabled();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        if (ImGui::IsKeyPressed(ImGuiKey_Enter) && !results.empty()) {
            const EditorAction* chosen = results[static_cast<std::size_t>(sSelectedIndex)];
            if (registry.CanRun(chosen->id)) {
                triggeredId = chosen->id;
            }
        }

        if (!triggeredId.empty()) {
            open = false;
            registry.Trigger(triggeredId);
        }

        // Close when clicking outside the palette popup
        if (ImGui::IsMouseClicked(0) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) {
            open = false;
        }
    }
    ImGui::End();

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace ActionRegistryUI
