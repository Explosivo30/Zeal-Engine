#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../Editor.h"
#include "../EditorPreferences.h"

#include <imgui.h>

#include <cstddef>
#include <string>

namespace {
class HistoryPanel final : public EditorPanel {
public:
    HistoryPanel() { open = false; }

    const char* Id() const override { return "History"; }
    const char* Name() const override { return ZealUI::TR("Undo History", "Historial de cambios"); }
    bool DisableDuringPlay() const override { return true; }

    void Draw(Editor& editor, float dt) override {
        (void)dt;
        editor.DrawHistoryPanel(&open);
    }
};
} // namespace

std::unique_ptr<EditorPanel> CreateHistoryPanel() {
    return std::make_unique<HistoryPanel>();
}

void Editor::DrawHistoryPanel(bool* pOpen) {
    using namespace ZealUI;
    const ThemePalette pal = BuildPalette();
    const std::string title = PanelTitle("Undo History", "Historial de cambios", "History");
    ImGui::Begin(title.c_str(), pOpen);

    if (ImGui::Button(TR("Undo", "Deshacer")) && CanUndo()) {
        Undo();
    }
    ImGui::SameLine();
    if (ImGui::Button(TR("Redo", "Rehacer")) && CanRedo()) {
        Redo();
    }
    ImGui::SameLine();
    if (ImGui::Button(TR("Clear", "Limpiar"))) {
        CommitPendingSnapshot();
        history.Clear();
    }
    ImGui::Separator();

    const std::vector<std::unique_ptr<IEditCommand>>& undoStack = history.UndoStack();
    const std::vector<std::unique_ptr<IEditCommand>>& redoStack = history.RedoStack();

    if (undoStack.empty() && redoStack.empty() && !pendingSnapshot.has_value()) {
        ImGui::TextColored(pal.textMuted, "%s", TR("No recorded edits yet.", "Aún no hay cambios registrados."));
        ImGui::End();
        return;
    }

    int stepsToUndo = 0;
    int stepsToRedo = 0;

    if (ImGui::BeginChild("##HistoryList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
        for (std::size_t i = 0; i < undoStack.size(); ++i) {
            const bool isLatest = (i + 1 == undoStack.size()) && !pendingSnapshot.has_value();
            const std::string rowLabel =
                std::to_string(i + 1) + ". " + undoStack[i]->Name() + "##UndoStep" + std::to_string(i);
            if (isLatest) {
                ImGui::PushStyleColor(ImGuiCol_Text, pal.accentHover);
            }
            if (ImGui::Selectable(rowLabel.c_str(), isLatest)) {
                stepsToUndo = static_cast<int>(undoStack.size() - 1 - i);
            }
            if (isLatest) {
                ImGui::PopStyleColor();
            }
        }

        if (pendingSnapshot.has_value()) {
            ImGui::PushStyleColor(ImGuiCol_Text, pal.accentHover);
            const std::string pendingLabel =
                std::to_string(undoStack.size() + 1) + ". " + pendingSnapshot->label + " (editing...)";
            ImGui::Selectable(pendingLabel.c_str(), true);
            ImGui::PopStyleColor();
        }

        for (std::size_t r = redoStack.size(); r > 0; --r) {
            const std::size_t idx = r - 1;
            const std::size_t redoSteps = redoStack.size() - idx;
            ImGui::PushStyleColor(ImGuiCol_Text, pal.textMuted);
            const std::string rowLabel =
                std::string("[Redo] ") + redoStack[idx]->Name() + "##RedoStep" + std::to_string(idx);
            if (ImGui::Selectable(rowLabel.c_str(), false)) {
                stepsToRedo = static_cast<int>(redoSteps);
            }
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();

    for (int i = 0; i < stepsToUndo; ++i) {
        Undo();
    }
    for (int i = 0; i < stepsToRedo; ++i) {
        Redo();
    }

    ImGui::End();
}
