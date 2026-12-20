#include "../Editor.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/PrefabSystem.h"

#include <imgui.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace ZealEditorUtil;

void Editor::PrefabInspector(GameObject& object) {
    using namespace ZealUI;
    const auto pal = BuildPalette();

    const auto card = RebelUI::BeginComponentCard("PrefabCard", TR("Prefab", "Prefab"), RebelUI::Icon::Prefab,
                                                  nullptr, false, false, false);
    if (!card.open) {
        return;
    }

    if (object.prefab) {
        const uint32_t instanceRootId = PrefabSystem::FindInstanceRoot(scene, object.id);
        const std::string resolvedKey = assets.ResolveKey(object.prefab->prefabGuid);
        const std::string assetLabel = resolvedKey.empty()
            ? object.prefab->prefabGuid
            : std::filesystem::path(resolvedKey).filename().u8string();

        ImGui::TextColored(pal.accentHover, "%s: %s",
                           TR("Linked Prefab", "Prefab vinculado"), assetLabel.c_str());

        if (!object.prefab->outerPrefabGuid.empty()) {
            const std::string outerKey = assets.ResolveKey(object.prefab->outerPrefabGuid);
            const std::string outerLabel = outerKey.empty()
                ? object.prefab->outerPrefabGuid
                : std::filesystem::path(outerKey).filename().u8string();
            ImGui::TextDisabled("%s: %s", TR("Nested inside", "Anidado en"), outerLabel.c_str());
        }

        if (instanceRootId != 0 && instanceRootId != object.id) {
            if (RebelUI::Button(TR("Select Prefab Root", "Seleccionar raíz del prefab"),
                                {ImGui::GetContentRegionAvail().x, 24.0f}, RebelUI::Kind::Utility)) {
                selection.SelectSingle(instanceRootId);
            }
        }

        const std::vector<PrefabFieldOverride> overrides =
            (!playing && instanceRootId != 0)
                ? PrefabSystem::ComputeOverrides(scene, assets, instanceRootId)
                : std::vector<PrefabFieldOverride>{};

        if (overrides.empty()) {
            ImGui::TextDisabled("%s", TR("No overrides (in sync with asset)", "Sin overrides (sincronizado)"));
        } else {
            ImGui::TextColored(pal.warnAmber, "%zu %s", overrides.size(),
                               TR("override(s)", "override(s)"));
        }

        const float availW = ImGui::GetContentRegionAvail().x;
        const float halfW = std::max(40.0f, (availW - 6.0f) * 0.5f);

        ImGui::BeginDisabled(playing || instanceRootId == 0 || resolvedKey.empty());
        if (RebelUI::Button(TR("Apply", "Aplicar"), {halfW, 26.0f}, RebelUI::Kind::Primary)) {
            Remember("Apply Prefab");
            std::vector<uint32_t> affected;
            if (PrefabSystem::ApplyInstance(scene, assets, instanceRootId, &affected)) {
                for (uint32_t id : affected) {
                    SendObjectToCollab(id);
                }
                SendObjectToCollab(instanceRootId);
                dirty = true;
                Notify("Prefab applied: " + assetLabel, ToastKind::Success, 2.5f);
            }
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Revert", "Revertir"), {halfW, 26.0f}, RebelUI::Kind::Secondary)) {
            Remember("Revert Prefab");
            std::vector<uint32_t> affected;
            if (PrefabSystem::RevertInstance(scene, assets, instanceRootId, &affected)) {
                for (uint32_t id : affected) {
                    SendObjectToCollab(id);
                }
                dirty = true;
                Notify("Prefab reverted: " + assetLabel, ToastKind::Info, 2.5f);
            }
        }
        ImGui::EndDisabled();

        if (!resolvedKey.empty()) {
            if (RebelUI::Button(TR("Select Asset", "Seleccionar asset"), {availW, 24.0f}, RebelUI::Kind::Utility)) {
                PingAsset(resolvedKey);
            }
        }

        ImGui::BeginDisabled(playing || instanceRootId == 0);
        if (RebelUI::Button(TR("Unpack", "Desempaquetar"), {halfW, 24.0f}, RebelUI::Kind::Utility)) {
            Remember("Unpack Prefab");
            std::vector<uint32_t> affected;
            if (PrefabSystem::UnpackInstance(scene, instanceRootId, false, &affected)) {
                for (uint32_t id : affected) {
                    SendObjectToCollab(id);
                }
                dirty = true;
                Notify("Prefab unpacked", ToastKind::Info, 2.2f);
            }
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Unpack All", "Desempaq. todo"), {halfW, 24.0f}, RebelUI::Kind::Utility)) {
            Remember("Unpack Prefab Completely");
            std::vector<uint32_t> affected;
            if (PrefabSystem::UnpackInstance(scene, instanceRootId, true, &affected)) {
                for (uint32_t id : affected) {
                    SendObjectToCollab(id);
                }
                dirty = true;
                Notify("Prefab unpacked completely", ToastKind::Info, 2.2f);
            }
        }
        ImGui::EndDisabled();

        if (!overrides.empty() && ImGui::TreeNode(TR("Modified Fields", "Campos modificados"))) {
            for (std::size_t i = 0; i < overrides.size(); ++i) {
                const PrefabFieldOverride& ov = overrides[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s.%s", ov.objectName.c_str(), ov.fieldKey.c_str());
                ImGui::SameLine();
                const float btnW = 62.0f;
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - btnW));
                if (RebelUI::Button(TR("Revert", "Revertir"), {btnW, 20.0f}, RebelUI::Kind::Utility)) {
                    Remember("Revert Prefab Field " + ov.fieldKey);
                    if (PrefabSystem::RevertField(scene, assets, ov.objectId, ov.fieldKey)) {
                        SendObjectToCollab(ov.objectId);
                        dirty = true;
                    }
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
    }

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##PrefabNombre", prefabName, sizeof(prefabName));
    if (RebelUI::Button(TR("Save New Prefab", "Guardar como prefab"), {ImGui::GetContentRegionAvail().x, 26.0f},
                        RebelUI::Kind::Secondary, false, RebelUI::Icon::Save)) {
        SavePrefab();
    }
    ImGui::TextDisabled("%s", TR("Drag a prefab from Content Browser to instantiate linked.",
                                 "Arrastra un prefab desde Contenido para instanciarlo vinculado."));
    RebelUI::EndComponentCard();
}
