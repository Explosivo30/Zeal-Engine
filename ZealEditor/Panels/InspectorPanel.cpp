#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../ScriptInspector.h"
#include "../../EngineRuntimeZeal/EngineAPI.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using namespace ZealEditorUtil;

namespace {

struct PlayModeObjectSnapshot {
    bool valid = false;
    uint32_t sourceId = 0;
    std::string sourceName;
    std::string objectJson;
};

PlayModeObjectSnapshot s_playSnapshot;

} // namespace

void Editor::DrawInspectorPanel(bool* pOpen) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Inspector", "Inspector", "Inspector");
    ImGui::Begin(title.c_str(), pOpen);

    Scene& activeScene = playing ? playScene : scene;

    // Top Inspector Lock bar (pin current object while browsing assets or selecting other objects)
    {
        const uint32_t currentTargetId = inspectorLocked ? inspectorLockedId : selection.Active();
        const char* lockLabel = inspectorLocked ? TR("Locked", "Bloqueado") : TR("Lock", "Fijar");
        const float btnW = ImGui::CalcTextSize(lockLabel).x + 20.0f;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - btnW));
        if (RebelUI::Button(lockLabel, {btnW, 22.0f},
                            inspectorLocked ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, inspectorLocked)) {
            inspectorLocked = !inspectorLocked;
            if (inspectorLocked) {
                inspectorLockedId = selection.Active();
                inspectedAssetKey.clear();
            } else {
                inspectorLockedId = 0;
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Lock Inspector to the current object.",
                                       "Fija el Inspector en el objeto actual."));
        }
        if (inspectorLocked && currentTargetId != 0 && activeScene.Find(currentTargetId) == nullptr) {
            inspectorLocked = false;
            inspectorLockedId = 0;
        }
    }

    // Asset Inspector mode when user clicked an asset in Content Browser (and Inspector is unlocked)
    if (!inspectorLocked && !inspectedAssetKey.empty()) {
        DrawAssetInspector(inspectedAssetKey);
        ImGui::End();
        return;
    }

    const uint32_t targetId = inspectorLocked ? inspectorLockedId : selection.Active();
    auto* object = activeScene.Find(targetId);
    if (!object) {
        ImGui::Spacing();
        ImGui::TextColored(pal.textMuted, "%s",
                           TR("Select an object in the Scene view or Hierarchy.",
                              "Selecciona un objeto en la vista de Escena o Jerarquía."));
        ImGui::End();
        return;
    }

    const uint32_t inspectedId = object->id;
    const auto lockOwner =
        (!playing && IsObjectLockedByOther(inspectedId)) ? CollabLockOwnerInfo(inspectedId) : std::nullopt;
    const bool lockedByOther = lockOwner.has_value();
    const bool trackCollabDiff = !playing && !lockedByOther && IsInCollabSession();
    std::string beforeObjectJson = (!playing && !lockedByOther) ? Scene::EncodeObjectJson(*object) : std::string();
    bool transformSent = false;

    auto commitObjectEdit = [&](const std::string& actionName, uint64_t mergeKey = 0ULL) {
        if (playing || lockedByOther) {
            return;
        }
        const std::string afterJson = Scene::EncodeObjectJson(*object);
        if (afterJson == beforeObjectJson) {
            return;
        }
        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
        deltas.push_back({object->id, beforeObjectJson, afterJson});
        beforeObjectJson = afterJson;
        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(actionName, std::move(deltas), mergeKey));
        if (mergeKey == 0ULL) {
            history.BreakMergeChain();
        }
        SendObjectToCollab(object->id);
        transformSent = true;
    };

    if (playing) {
        const ImVec2 bMin = ImGui::GetCursorScreenPos();
        const float bW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
        const float bH = 26.0f;
        const ImVec2 bMax{bMin.x + bW, bMin.y + bH};
        auto* dl = ImGui::GetWindowDrawList();
        const ImU32 amberBorder = IM_COL32(242, 162, 46, 255);
        const ImU32 amberBg = IM_COL32(242, 162, 46, 48);
        dl->AddRectFilled(bMin, bMax, amberBg, 5.0f);
        dl->AddRect(bMin, bMax, amberBorder, 5.0f, 0, 1.1f);
        dl->AddCircleFilled({bMin.x + 12.0f, bMin.y + bH * 0.5f}, 4.0f, amberBorder, 12);
        const char* playMsg = TR("Play Mode: temporary changes", "Play Mode: cambios temporales");
        dl->AddText({bMin.x + 22.0f, bMin.y + (bH - ImGui::GetTextLineHeight()) * 0.5f},
                    IM_COL32(255, 226, 172, 255), playMsg);
        ImGui::Dummy({bW, bH});
        if (RebelUI::Button(TR("Copy Values", "Copiar valores"), {bW, 22.0f}, RebelUI::Kind::Secondary)) {
            s_playSnapshot.valid = true;
            s_playSnapshot.sourceId = object->id;
            s_playSnapshot.sourceName = object->name;
            s_playSnapshot.objectJson = Scene::EncodeObjectJson(*object);
            Notify(TR("Copied Play Mode values from ", "Valores de Play copiados de ") + object->name,
                   ToastKind::Success, 2.2f);
        }
        ImGui::Spacing();
    } else if (s_playSnapshot.valid && !lockedByOther) {
        const float availW = ImGui::GetContentRegionAvail().x;
        const float clearW = 24.0f;
        const float pasteW = std::max(80.0f, availW - clearW - 4.0f);
        if (RebelUI::Button(TR("Paste Play Values", "Pegar valores de Play"), {pasteW, 24.0f},
                            RebelUI::Kind::Primary)) {
            try {
                GameObject pasted = Scene::DecodeObjectJson(s_playSnapshot.objectJson);
                const uint32_t keepId = object->id;
                const uint32_t keepParent = object->parent;
                const std::string keepName = object->name;
                *object = std::move(pasted);
                object->id = keepId;
                object->parent = keepParent;
                if (s_playSnapshot.sourceId != keepId) {
                    object->name = keepName;
                }
                scene.MarkTransformDirty(object->id);
                commitObjectEdit("Paste Play Mode Values");
                Notify(TR("Pasted Play Mode values (Ctrl+Z to undo)",
                          "Valores de Play pegados (Ctrl+Z para deshacer)"),
                       ToastKind::Success, 2.5f);
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s: %s", TR("From Play snapshot", "Desde copia de Play"),
                              s_playSnapshot.sourceName.c_str());
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::Button("X##ClearPlaySnap", {clearW, 24.0f}, RebelUI::Kind::Utility)) {
            s_playSnapshot.valid = false;
            s_playSnapshot.objectJson.clear();
        }
        ImGui::Spacing();
    }

    if (lockedByOther) {
        const ImVec2 bMin = ImGui::GetCursorScreenPos();
        const float bW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
        const float bH = 26.0f;
        const ImVec2 bMax{bMin.x + bW, bMin.y + bH};
        auto* dl = ImGui::GetWindowDrawList();
        const ImU32 peerCol =
            IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f), static_cast<int>(lockOwner->color.y * 255.0f),
                     static_cast<int>(lockOwner->color.z * 255.0f), 255);
        const ImU32 bannerBg =
            IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f), static_cast<int>(lockOwner->color.y * 255.0f),
                     static_cast<int>(lockOwner->color.z * 255.0f), 46);
        dl->AddRectFilled(bMin, bMax, bannerBg, 5.0f);
        dl->AddRect(bMin, bMax, peerCol, 5.0f, 0, 1.1f);
        dl->AddCircleFilled({bMin.x + 12.0f, bMin.y + bH * 0.5f}, 4.0f, peerCol, 12);
        const std::string msg =
            std::string(TR("Locked by ", "Bloqueado por ")) + lockOwner->name + TR(" — read only", " — solo lectura");
        dl->AddText({bMin.x + 22.0f, bMin.y + (bH - ImGui::GetTextLineHeight()) * 0.5f}, IM_COL32(244, 246, 250, 255),
                    msg.c_str());
        ImGui::Dummy({bW, bH});
        ImGui::Spacing();
    }

    ImGui::BeginDisabled(lockedByOther);

    // Show multi-selection banner when more than one object is selected
    const std::vector<uint32_t> selectedSet = ActiveSelection();
    if (selectedSet.size() > 1) {
        ImGui::TextColored(pal.accentHover, "%zu %s", selectedSet.size(),
                           TR("objects selected (multi-edit enabled)", "objetos seleccionados (edición múltiple activa)"));
        ImGui::Spacing();
    }

    // Fixed Object Header: Visibility Checkbox + Name Input + Duplicate & Delete icon buttons
    {
        bool visible = object->visible;
        if (ImGui::Checkbox("##ObjVisible", &visible)) {
            object->visible = visible;
            commitObjectEdit("Toggle Visibility " + object->name);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Toggle object visibility", "Alternar visibilidad del objeto"));
        }
        ImGui::SameLine(0.0f, 6.0f);

        char name[ZealConstants::Buffers::InspectorPanel::NameCapacity];
        Zeal::Platform::CopyString(name, object->name);
        const float actionBtnsW = 28.0f * 2.0f + 4.0f + 6.0f;
        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x - actionBtnsW));
        if (ImGui::InputText("##ObjectName", name, sizeof(name))) {
            object->name = name;
            commitObjectEdit("Rename Object", CommandHistory::MakeMergeKey(object->id, 201u));
        }

        ImGui::SameLine(0.0f, 6.0f);
        ImGui::BeginDisabled(playing);
        if (RebelUI::IconButton("##DupObj", RebelUI::Icon::Duplicate, TR("Duplicate (Ctrl+D)", "Duplicar (Ctrl+D)"),
                                {28.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            DuplicateSelection();
            ImGui::End();
            return;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::IconButton("##DelObj", RebelUI::Icon::Trash, TR("Delete (Del)", "Eliminar (Supr)"),
                                {28.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Destructive)) {
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            DeleteSelection();
            ImGui::End();
            return;
        }
        ImGui::EndDisabled();
    }

    // Editable Tag row used by ScriptGameObject::FindWithTag / CompareTag
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textMuted, "%s", TR("Tag", "Etiqueta"));
        ImGui::SameLine(0.0f, 8.0f);

        char tagBuf[ZealConstants::Buffers::InspectorPanel::TagBufCapacity];
        Zeal::Platform::CopyString(tagBuf, object->tag);
        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x));
        if (ImGui::InputTextWithHint("##ObjectTag", TR("Untagged", "Sin etiqueta"), tagBuf, sizeof(tagBuf))) {
            object->tag = tagBuf;
            commitObjectEdit("Edit Tag", CommandHistory::MakeMergeKey(object->id, 202u));
        }
    }

    // Selective Time row: Time Channel + Local Time Scale (supports multi-edit, Undo/Redo, and live Play tweaking)
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textMuted, "%s", TR("Time", "Tiempo"));
        ImGui::SameLine(0.0f, 8.0f);

        static const char* kTimeChannels[] = {
            "World (0)", "Player (1)", "Enemies (2)", "Effects (3)", "UI (4)"
        };
        const float avail = std::max(140.0f, ImGui::GetContentRegionAvail().x);
        const float scaleW = std::min(78.0f, avail * 0.36f);
        const float comboW = std::max(80.0f, avail - scaleW - 6.0f);

        int chIdx = std::clamp(static_cast<int>(object->timeChannel), 0, 4);
        ImGui::SetNextItemWidth(comboW);
        if (ImGui::Combo("##ObjTimeChannel", &chIdx, kTimeChannels, 5)) {
            Scene& targetScene = playing ? playScene : scene;
            std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
            for (uint32_t selId : selectedSet) {
                GameObject* target = targetScene.Find(selId);
                if (!target || (!playing && IsObjectLockedByOther(target->id))) continue;
                const std::string before = !playing ? Scene::EncodeObjectJson(*target) : std::string();
                target->timeChannel = static_cast<std::uint32_t>(chIdx);
                if (!playing) {
                    const std::string after = Scene::EncodeObjectJson(*target);
                    if (after != before) {
                        deltas.push_back({target->id, before, after});
                        SendObjectToCollab(target->id);
                    }
                }
            }
            if (!playing && !deltas.empty()) {
                beforeObjectJson = Scene::EncodeObjectJson(*object);
                PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Edit Time Channel", std::move(deltas)));
                history.BreakMergeChain();
                transformSent = true;
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Selective Time Channel (Time::SetChannelScale).",
                                       "Canal de Tiempo Selectivo (Time::SetChannelScale)."));
        }

        ImGui::SameLine(0.0f, 6.0f);
        float ts = object->timeScale;
        ImGui::SetNextItemWidth(scaleW);
        if (ImGui::DragFloat("##ObjTimeScale", &ts, 0.02f, 0.0f, 10.0f, "%.2fx")) {
            ts = std::clamp(ts, 0.0f, 10.0f);
            Scene& targetScene = playing ? playScene : scene;
            std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
            for (uint32_t selId : selectedSet) {
                GameObject* target = targetScene.Find(selId);
                if (!target || (!playing && IsObjectLockedByOther(target->id))) continue;
                const std::string before = !playing ? Scene::EncodeObjectJson(*target) : std::string();
                target->timeScale = ts;
                if (!playing) {
                    const std::string after = Scene::EncodeObjectJson(*target);
                    if (after != before) {
                        deltas.push_back({target->id, before, after});
                        SendObjectToCollab(target->id);
                    }
                }
            }
            if (!playing && !deltas.empty()) {
                beforeObjectJson = Scene::EncodeObjectJson(*object);
                PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(
                    "Edit Time Scale", std::move(deltas), CommandHistory::MakeMergeKey(object->id, 203u)));
                transformSent = true;
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Per-object local time scale multiplier (0.0 = frozen).",
                                       "Multiplicador de tiempo local del objeto (0.0 = congelado)."));
        }
    }

    ImGui::Spacing();

    // Transform Component Card
    {
        const char* trTitle =
            object->parent ? TR("Local Transform", "Transformación local") : TR("Transform", "Transformación");
        const auto card =
            RebelUI::BeginComponentCard("Transform", trTitle, RebelUI::Icon::Transform, nullptr, true, true, false);
        if (card.resetClicked) {
            std::vector<EditTransformCommand::Entry> entries;
            for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                GameObject* target = activeScene.Find(selectedSet[si]);
                if (target != nullptr && (playing || !IsObjectLockedByOther(target->id))) {
                    const Transform before = target->transform;
                    target->transform = Transform{};
                    activeScene.MarkTransformDirty(target->id);
                    if (!playing) {
                        SendTransformToCollab(target->id, target->transform);
                        entries.push_back({target->id, before, target->transform});
                    }
                }
            }
            if (!playing && !entries.empty()) {
                PushExecutedCommand(std::make_unique<EditTransformCommand>(
                    "Reset Transform " + object->name, std::move(entries), 0ULL));
                history.BreakMergeChain();
            }
            transformSent = true;
        }
        if (card.open) {
            if (ImGui::BeginTable("##TransformProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                glm::vec3 newPosition = object->transform.position;
                if (RebelUI::DrawVec3Row(TR("Position", "Posición"), newPosition, 0.0f, 0.05f, 0.0f, 0.0f, "%.3f")) {
                    const glm::vec3 delta = newPosition - object->transform.position;
                    std::vector<EditTransformCommand::Entry> entries;
                    for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                        GameObject* target = activeScene.Find(selectedSet[si]);
                        if (target != nullptr && (playing || !IsObjectLockedByOther(target->id))) {
                            const Transform before = target->transform;
                            SetTransformCommand collabCommand{};
                            collabCommand.objectId = target->id;
                            collabCommand.localTransform = target->transform;
                            collabCommand.localTransform.position =
                                (target->id == object->id) ? newPosition : (target->transform.position + delta);
                            ApplySetTransform(activeScene, collabCommand);
                            if (!playing) {
                                SendTransformToCollab(target->id, target->transform);
                                entries.push_back({target->id, before, target->transform});
                            }
                        }
                    }
                    if (!playing && !entries.empty()) {
                        PushExecutedCommand(std::make_unique<EditTransformCommand>(
                            "Move " + object->name, std::move(entries),
                            CommandHistory::MakeMergeKey(object->id, 101u)));
                    }
                    transformSent = true;
                }
                glm::vec3 newRotation = object->transform.rotation;
                if (RebelUI::DrawVec3Row(TR("Rotation", "Rotación"), newRotation, 0.0f, 0.5f, 0.0f, 0.0f, "%.2f")) {
                    const glm::vec3 delta = newRotation - object->transform.rotation;
                    std::vector<EditTransformCommand::Entry> entries;
                    for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                        GameObject* target = activeScene.Find(selectedSet[si]);
                        if (target != nullptr && (playing || !IsObjectLockedByOther(target->id))) {
                            const Transform before = target->transform;
                            const glm::vec3 targetRot =
                                (target->id == object->id) ? newRotation : (target->transform.rotation + delta);
                            SetLocalRotation(target->transform, targetRot);
                            activeScene.MarkTransformDirty(target->id);
                            if (!playing) {
                                SendTransformToCollab(target->id, target->transform);
                                entries.push_back({target->id, before, target->transform});
                            }
                        }
                    }
                    if (!playing && !entries.empty()) {
                        PushExecutedCommand(std::make_unique<EditTransformCommand>(
                            "Rotate " + object->name, std::move(entries),
                            CommandHistory::MakeMergeKey(object->id, 102u)));
                    }
                    transformSent = true;
                }
                glm::vec3 newScale = object->transform.scale;
                if (RebelUI::DrawVec3Row(TR("Scale", "Escala"), newScale, 1.0f, 0.05f, MinimumScale, 10000.f, "%.3f")) {
                    const glm::vec3 clampedScale = glm::max(newScale, glm::vec3(MinimumScale));
                    const glm::vec3 delta = clampedScale - object->transform.scale;
                    std::vector<EditTransformCommand::Entry> entries;
                    for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                        GameObject* target = activeScene.Find(selectedSet[si]);
                        if (target != nullptr && (playing || !IsObjectLockedByOther(target->id))) {
                            const Transform before = target->transform;
                            const glm::vec3 targetScale =
                                (target->id == object->id)
                                    ? clampedScale
                                    : glm::max(target->transform.scale + delta, glm::vec3(MinimumScale));
                            SetLocalScale(target->transform, targetScale);
                            activeScene.MarkTransformDirty(target->id);
                            if (!playing) {
                                SendTransformToCollab(target->id, target->transform);
                                entries.push_back({target->id, before, target->transform});
                            }
                        }
                    }
                    if (!playing && !entries.empty()) {
                        PushExecutedCommand(std::make_unique<EditTransformCommand>(
                            "Scale " + object->name, std::move(entries),
                            CommandHistory::MakeMergeKey(object->id, 103u)));
                    }
                    transformSent = true;
                }
                ImGui::EndTable();
            }

            if (!object->mesh.empty() || (object->skinnedMesh && !object->skinnedMesh->modelAsset.empty())) {
                ImGui::Spacing();
                if (RebelUI::Button(TR("Normalize to 2m", "Normalizar a 2m"),
                                    {ImGui::GetContentRegionAvail().x, 22.0f}, RebelUI::Kind::Secondary)) {
                    glm::vec3 extent{1.0f};
                    bool hasBounds = false;
                    if (object->skinnedMesh && !object->skinnedMesh->modelAsset.empty()) {
                        if (const SkinnedModelAsset* sk = assets.GetSkinnedAsset(object->skinnedMesh->modelAsset)) {
                            extent = glm::abs(sk->boundsMax - sk->boundsMin);
                            hasBounds = true;
                        }
                    }
                    if (!hasBounds && !object->mesh.empty()) {
                        if (const GpuMesh* gm = assets.GetGpuMesh(object->mesh)) {
                            extent = glm::abs(gm->BoundsMax() - gm->BoundsMin());
                            hasBounds = true;
                        } else if (const MeshAsset* ma = assets.GetMeshAsset(object->mesh)) {
                            extent = glm::abs(ma->boundsMax - ma->boundsMin);
                            hasBounds = true;
                        }
                    }
                    const float maxExtent = std::max({extent.x, extent.y, extent.z});
                    if (maxExtent > 1e-4f) {
                        const Transform before = object->transform;
                        const glm::vec3 normalizedScale = glm::max(glm::vec3(2.0f / maxExtent), glm::vec3(MinimumScale));
                        SetLocalScale(object->transform, normalizedScale);
                        activeScene.MarkTransformDirty(object->id);
                        if (!playing) {
                            std::vector<EditTransformCommand::Entry> entries;
                            entries.push_back({object->id, before, object->transform});
                            PushExecutedCommand(std::make_unique<EditTransformCommand>(
                                "Normalize Scale to 2m", std::move(entries), 0ULL));
                            history.BreakMergeChain();
                            SendTransformToCollab(object->id, object->transform);
                        }
                        transformSent = true;
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Scales the mesh so its largest bounding dimension equals 2 meters.",
                                               "Escala la malla para que su dimensión máxima sea de 2 metros."));
                }
            }
            RebelUI::EndComponentCard();
        }
    }

    DrawCsgInspectorCard(object, beforeObjectJson, transformSent);

    if (object->light) LightInspector(*object);
    if (object->camera) CameraInspector(*object);

    // Mesh Renderer Component Card (with visual Mesh & Texture slots + Drag & Drop!)
    if (!object->mesh.empty()) {
        bool meshVisible = object->meshVisible;
        const auto card = RebelUI::BeginComponentCard("MeshRenderer", TR("Mesh Renderer", "Renderizador de Malla"),
                                                      RebelUI::Icon::Mesh, &meshVisible, true, true, true);
        if (card.toggledEnabled) {
            object->meshVisible = meshVisible;
            commitObjectEdit("Toggle Mesh Renderer");
        }
        if (card.resetClicked) {
            object->color = {1.0f, 1.0f, 1.0f, 1.0f};
            object->emission = 0.0f;
            object->alphaCutoff = 0.0f;
            object->doubleSided = false;
            object->texture.clear();
            commitObjectEdit("Reset Mesh Renderer");
        }
        if (card.open) {
            bool hasAssignedMaterial = false;
            for (const std::string& matSlot : object->materials) {
                if (!matSlot.empty()) {
                    hasAssignedMaterial = true;
                    break;
                }
            }

            const AssetFieldContext assetCtx = MakeAssetFieldContext();

            if (ImGui::BeginTable("##MeshProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Render Mesh", "Renderizar"));
                bool rm = object->meshVisible;
                if (RebelUI::ToggleSwitch("##RenderMeshToggle", &rm)) {
                    object->meshVisible = rm;
                    commitObjectEdit("Toggle Render Mesh");
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Hide the mesh while keeping its collider active.",
                                               "Oculta la malla manteniendo activo su collider."));
                }

                RebelUI::PropertyLabel(TR("NavMesh Static", "NavMesh estático"));
                bool navStatic = object->includeInNavMesh;
                if (RebelUI::ToggleSwitch("##IncludeInNavMeshToggle", &navStatic)) {
                    object->includeInNavMesh = navStatic;
                    commitObjectEdit("Toggle Include in NavMesh");
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Include this object and its children when baking NavMesh.",
                                               "Incluye este objeto y sus hijos al hornear el NavMesh."));
                }

                RebelUI::PropertyLabel(TR("Mesh", "Malla"));
                {
                    AssetFieldOptions meshOpts;
                    meshOpts.allowClear = false;
                    meshOpts.emptyLabel = TR("Cube (Built-in)", "Cubo (Integrado)");
                    std::string editedMesh = object->mesh;
                    if (DrawAssetField("##MeshAssetField", AssetKind::Mesh, editedMesh, assetCtx, meshOpts)) {
                        object->mesh = editedMesh;
                        commitObjectEdit("Assign Mesh");
                    }
                }

                if (object->mesh.rfind("builtin:", 0) != 0) {
                    RebelUI::PropertyLabel(TR("Normals", "Normales"));
                    try {
                        int normals = assets.GetNormalsMode(object->mesh) == NormalsMode::Smooth ? 1 : 0;
                        const char* items = Preferences().language == EditorLanguage::Spanish
                                                ? "Usar normales OBJ\0Recalcular suaves\0"
                                                : "Use OBJ normals\0Recalculate smooth\0";
                        if (ImGui::Combo("##Normales", &normals, items)) {
                            assets.SetNormalsMode(object->mesh,
                                                  normals == 1 ? NormalsMode::Smooth : NormalsMode::Preserve);
                            Log("Updated normals for all instances of " +
                                std::filesystem::path(assets.ResolveKey(object->mesh)).stem().string() + ".");
                        }
                    } catch (const std::exception& e) {
                        ImGui::TextWrapped("%s", e.what());
                    }
                }
                ImGui::EndTable();
            }

            auto drawFallbackSurfaceProps = [&]() {
                if (ImGui::BeginTable("##MeshFallbackProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                    ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                    RebelUI::PropertyLabel(TR("Double-Sided", "Doble cara"));
                    bool ds = object->doubleSided;
                    if (RebelUI::ToggleSwitch("##DoubleSidedToggle", &ds)) {
                        object->doubleSided = ds;
                        commitObjectEdit("Toggle Double-Sided");
                    }

                    RebelUI::PropertyLabel(TR("Color", "Color"));
                    glm::vec4 color = object->color;
                    if (ImGui::ColorEdit3("##MeshColor", glm::value_ptr(color), ImGuiColorEditFlags_NoInputs)) {
                        object->color = color;
                        commitObjectEdit("Edit Mesh Color", CommandHistory::MakeMergeKey(object->id, 301u));
                    }
                    ImGui::SameLine();
                    ImGui::TextColored(pal.textMuted, "#%02X%02X%02X", static_cast<int>(object->color.x * 255.0f),
                                       static_cast<int>(object->color.y * 255.0f),
                                       static_cast<int>(object->color.z * 255.0f));

                    RebelUI::PropertyLabel(TR("Emission", "Emisión"));
                    float emission = object->emission;
                    if (ImGui::SliderFloat("##Emission", &emission, ZealConstants::Editor::InspectorPanel::MinEmission, ZealConstants::Editor::InspectorPanel::MaxEmission, "%.2f") && std::isfinite(emission)) {
                        object->emission = std::clamp(emission, 0.0f, 100.0f);
                        commitObjectEdit("Edit Emission", CommandHistory::MakeMergeKey(object->id, 302u));
                    }

                    RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
                    float cutoff = object->alphaCutoff;
                    if (ImGui::SliderFloat("##AlphaCutoff", &cutoff, ZealConstants::Editor::InspectorPanel::MinAlphaCutoff, ZealConstants::Editor::InspectorPanel::MaxAlphaCutoff, "%.2f")) {
                        object->alphaCutoff = cutoff;
                        commitObjectEdit("Edit Alpha Cutoff", CommandHistory::MakeMergeKey(object->id, 303u));
                    }

                    RebelUI::PropertyLabel(TR("Texture", "Textura"));
                    {
                        AssetFieldOptions texOpts;
                        texOpts.allowClear = true;
                        texOpts.emptyLabel = TR("Solid Color", "Color sólido");
                        texOpts.previewSize = 26.0f;
                        std::string editedTex = object->texture;
                        if (DrawAssetField("##TextureAssetField", AssetKind::Texture, editedTex, assetCtx, texOpts)) {
                            if (playing) {
                                object->texture = editedTex;
                            } else {
                                AssignTextureToObject(object->id, editedTex);
                            }
                            transformSent = true;
                        }
                    }
                    ImGui::EndTable();
                }
            };

            if (hasAssignedMaterial) {
                ImGui::Spacing();
                ImGui::TextColored(pal.textMuted, "%s",
                                   TR("Controlled by .zealmat (values below act only as fallback without material)",
                                      "Controlado por .zealmat (los valores siguientes solo actúan como fallback sin material)"));
                if (ImGui::TreeNode(TR("Fallback (no .zealmat)", "Fallback (sin .zealmat)"))) {
                    drawFallbackSurfaceProps();
                    ImGui::TreePop();
                }
            } else {
                drawFallbackSurfaceProps();
            }
            RebelUI::EndComponentCard();
        }
        if (card.removeClicked) {
            object->mesh.clear();
            object->texture.clear();
            commitObjectEdit("Remove Mesh Renderer");
        }
    }

    if (!object->mesh.empty() || (object->skinnedMesh && !object->skinnedMesh->modelAsset.empty())) MaterialsInspector(*object);
    if (object->skinnedMesh) SkinnedMeshInspector(*object);
    if (object->animator) AnimatorInspector(*object);
    if (object->decal) DecalInspector(*object);
    if (object->lightProbeGroup) LightProbeGroupInspector(*object);
    if (object->particleSystem) ParticleSystemInspector(*object);
    if (object->audioListener) AudioListenerInspector(*object);
    if (object->audioSource) AudioSourceInspector(*object);
    UIInspectors(*object);
    NavMeshInspectors(*object);
    if (object->collider) ColliderInspector(*object);
    if (object->rigidBody) RigidBodyInspector(*object);
    if (object->joint) JointInspector(*object);
    if (object->destructible) DestructibleInspector(*object);
    if (object->cloth) ClothInspector(*object);
    if (object->cameraBrain) CameraBrainInspector(*object);
    if (object->virtualCamera) VirtualCameraInspector(*object);
    if (object->cameraTargetGroup) CameraTargetGroupInspector(*object);
    if (object->cameraDollyTrack) CameraDollyTrackInspector(*object);
    if (object->characterController) CharacterControllerInspector(*object);
    if (object->player) PlayerInspector(*object);

    // Scripts
    for (size_t index = 0; index < object->scripts.size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        const std::string& scriptName = object->scripts[index];
        const auto card = RebelUI::BeginComponentCard(scriptName.c_str(), scriptName.c_str(), RebelUI::Icon::Script,
                                                      nullptr, true, false, true);
        if (card.open) {
            if (RebelUI::Button(TR("Open Script", "Abrir script"), {0.0f, 24.0f}, RebelUI::Kind::Utility, false,
                                RebelUI::Icon::Script)) {
                const auto& entries = assets.Entries();
                const auto item = std::find_if(entries.begin(), entries.end(), [&](const AssetEntry& e) {
                    return e.kind == AssetKind::Script && e.label == scriptName;
                });
                if (item != entries.end())
                    OpenScript(item->key);
                else
                    Log("Source file not found for " + scriptName + " in Scripts.");
            }
            if (!playing) {
                const auto& types = liveScripts.Types();
                const auto type = types.find(scriptName);
                if (type != types.end()) {
                    ImGui::Spacing();
                    auto preview = type->second(ScriptGameObject(scene, object->id));
                    ScriptInspectorFields inspector(scene, assets, *object, scriptName, [this]() {
                        Remember("Edit Script Field");
                    }, MakeAssetFieldContext());
                    preview->SerializeFields(inspector);
                }
            }
            RebelUI::EndComponentCard();
        }
        if (card.removeClicked) {
            object->scriptFields.erase(scriptName);
            object->scriptObjects.erase(scriptName);
            object->scriptFloats.erase(scriptName);
            object->scripts.erase(object->scripts.begin() + index);
            commitObjectEdit("Remove Script " + scriptName);
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }

    // Linked Prefab overrides (Apply / Revert / Unpack / Nested) and Save Prefab card
    if (!playing) {
        PrefabInspector(*object);
    }

    // Prominent + Add Component button (also accepts Script drag-and-drop!)
    ImGui::Spacing();
    if (RebelUI::Button(TR("Add Component", "Añadir componente"), {ImGui::GetContentRegionAvail().x, 30.0f},
                        RebelUI::Kind::Secondary, false, RebelUI::Icon::Plus)) {
        addComponentFilter[0] = 0;
        ImGui::OpenPopup("AddComponent");
    }
    if (!playing && !lockedByOther && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetDragPayloadType)) {
            if (payload->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
                const AssetDragPayload* asset = static_cast<const AssetDragPayload*>(payload->Data);
                if (asset->kind == AssetKind::Script) {
                    AttachScriptToObject(object->id, asset->key);
                    transformSent = true;
                } else if (asset->kind == AssetKind::Material) {
                    AssignMaterialToObject(object->id, 0,
                                           asset->guid[0] != '\0' ? std::string(asset->guid) : std::string(asset->key));
                    transformSent = true;
                } else if (asset->kind == AssetKind::Texture) {
                    AssignTextureToObject(object->id,
                                          asset->guid[0] != '\0' ? std::string(asset->guid) : std::string(asset->key));
                    transformSent = true;
                } else if (asset->kind == AssetKind::Audio) {
                    if (!object->audioSource) {
                        object->audioSource = AudioSourceComponent{};
                    }
                    object->audioSource->clip =
                        asset->guid[0] != '\0' ? std::string(asset->guid) : std::string(asset->key);
                    commitObjectEdit("Assign Audio Clip");
                    transformSent = true;
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    bool createScript = false;
    if (ImGui::BeginPopup("AddComponent")) {
        ImGui::SetNextItemWidth(230.0f);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::InputTextWithHint("##AddCompSearch", TR("Search components...", "Buscar componentes..."),
                                 addComponentFilter, sizeof(addComponentFilter));
        ImGui::Separator();

        const bool searching = (addComponentFilter[0] != '\0');
        auto matches = [&](const char* text) {
            return !searching || Contains(text, addComponentFilter);
        };

        struct ComponentMenuItem {
            const char* category;
            const char* label;
            const char* keywords;
            bool available;
            std::function<void()> onAdd;
        };

        const char* catCamera = TR("Camera", "Cámara");
        const char* catPhysics = TR("Physics", "Física");
        const char* catRendering = TR("Rendering & VFX", "Renderizado y VFX");
        const char* catLighting = TR("Lighting", "Iluminación");
        const char* catAnimation = TR("Animation", "Animación");
        const char* catAudio = TR("Audio", "Audio");
        const char* catUI = TR("Game UI", "UI de Juego");
        const char* catNav = TR("AI & Navigation", "IA y Navegación");
        const char* catGameplay = TR("Gameplay", "Gameplay");

        const std::vector<ComponentMenuItem> items = {
            // Camera
            { catCamera, TR("Camera", "Cámara"), "Camera Camara Main Lens", !object->camera, [&]() {
                object->camera = CameraComponent{};
                object->camera->main = false;
                commitObjectEdit("Add Camera");
            }},
            { catCamera, TR("Camera Brain", "Cerebro de Cámara"), "Camera Brain Cinemachine Director Blend Camara Cerebro", !object->cameraBrain, [&]() {
                object->cameraBrain = CameraBrainComponent{};
                commitObjectEdit("Add Camera Brain");
            }},
            { catCamera, TR("Virtual Camera", "Cámara Virtual"), "Virtual Camera VCam Cinemachine Orbital Follow LockOn Parkour Director Camara", !object->virtualCamera, [&]() {
                object->virtualCamera = VirtualCameraComponent{};
                commitObjectEdit("Add Virtual Camera");
            }},
            { catCamera, TR("Camera Target Group", "Grupo de Objetivos (Cámara)"), "Target Group Camera Cinemachine Multi Grupo Objetivos Camara", !object->cameraTargetGroup, [&]() {
                object->cameraTargetGroup = CameraTargetGroupComponent{};
                commitObjectEdit("Add Camera Target Group");
            }},
            { catCamera, TR("Camera Dolly Track", "Raíl de Cámara (Dolly)"), "Dolly Track Spline Rail Cinemachine Director Cutscene Camara", !object->cameraDollyTrack, [&]() {
                object->cameraDollyTrack = CameraDollyTrackComponent{};
                commitObjectEdit("Add Camera Dolly Track");
            }},

            // Physics
            { catPhysics, TR("Collider", "Collider"), "Collider Colision Box Sphere Capsule Mesh Fisica Physics", !object->collider, [&]() {
                object->collider = ColliderComponent{};
                object->collider->type =
                    (object->mesh == "builtin:cube" || object->mesh.empty()) ? ColliderType::Box : ColliderType::Mesh;
                commitObjectEdit("Add Collider");
            }},
            { catPhysics, TR("RigidBody", "RigidBody"), "RigidBody Cuerpo Rigido Fisica Physics", !object->rigidBody, [&]() {
                object->rigidBody = RigidBodyComponent{};
                commitObjectEdit("Add RigidBody");
            }},
            { catPhysics, TR("Physics Joint", "Articulación Física"), "Joint Articulacion Restriccion Hinge Fixed Slider Cone Distance Fisica Physics", !object->joint, [&]() {
                object->joint = JointComponent{};
                commitObjectEdit("Add Physics Joint");
            }},
            { catPhysics, TR("Destructible (Voronoi)", "Destructible (Voronoi)"), "Destructible Voronoi Fracture Romper Destruccion Fisica Physics", !object->destructible, [&]() {
                object->destructible = DestructibleComponent{};
                commitObjectEdit("Add Destructible (Voronoi)");
            }},
            { catPhysics, TR("Cloth (Multithreaded)", "Tela (Multihilo)"), "Cloth Tela Ropa Bandera Tear Rasgar PBD Fisica Physics", !object->cloth, [&]() {
                object->cloth = ClothComponent{};
                if (object->mesh.empty() || object->mesh == "builtin:cube") {
                    object->mesh = "builtin:cloth_plane";
                }
                object->doubleSided = true;
                commitObjectEdit("Add Cloth (Multithreaded)");
            }},

            // Rendering & VFX
            { catRendering, TR("Mesh Renderer (Cube)", "Malla (Cubo)"), "Mesh Renderer Cube Malla Renderizado", object->mesh.empty(), [&]() {
                object->mesh = "builtin:cube";
                commitObjectEdit("Add Mesh Renderer");
            }},
            { catRendering, TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"), "Skinned Mesh glTF GLB Esqueleto Renderizado", !object->skinnedMesh, [&]() {
                object->skinnedMesh = SkinnedMeshRendererComponent{};
                commitObjectEdit("Add Skinned Mesh");
            }},
            { catRendering, TR("Decal (Projected)", "Decal (Proyectado)"), "Decal Calcomania Proyectado Renderizado", !object->decal, [&]() {
                object->decal = DecalComponent{};
                object->mesh.clear();
                commitObjectEdit("Add Decal");
            }},
            { catRendering, TR("Particle System", "Sistema de Partículas"), "Particle System Particulas Emisor Chispas Humo VFX", !object->particleSystem, [&]() {
                object->particleSystem = ParticleSystemComponent{};
                object->mesh.clear();
                commitObjectEdit("Add Particle System");
            }},

            // Lighting
            { catLighting, TR("Light", "Luz"), "Light Luz Directional Point Spot Iluminacion", !object->light, [&]() {
                object->light = LightComponent{};
                commitObjectEdit("Add Light");
            }},
            { catLighting, TR("Light Probe Group", "Grupo Light Probes"), "Light Probe Group SH Sonda Luz Iluminacion", !object->lightProbeGroup, [&]() {
                object->lightProbeGroup = LightProbeGroupComponent{};
                object->mesh.clear();
                commitObjectEdit("Add Light Probe Group");
            }},

            // Animation
            { catAnimation, TR("Animator", "Animador"), "Animator Animacion Clips Esqueleto", !object->animator, [&]() {
                object->animator = AnimatorComponent{};
                commitObjectEdit("Add Animator");
            }},

            // Audio
            { catAudio, TR("Audio Listener", "Oyente de Audio"), "Audio Listener Oyente Sonido Oido", !object->audioListener, [&]() {
                object->audioListener = AudioListenerComponent{};
                commitObjectEdit("Add Audio Listener");
            }},
            { catAudio, TR("Audio Source", "Fuente de Audio"), "Audio Source Sonido Musica SFX Voz Clip", !object->audioSource, [&]() {
                object->audioSource = AudioSourceComponent{};
                commitObjectEdit("Add Audio Source");
            }},

            // Game UI
            { catUI, TR("UI Canvas", "Canvas UI"), "UI Canvas HUD Menu Interfaz", !object->uiCanvas, [&]() {
                object->uiCanvas = UICanvasComponent{};
                object->mesh.clear();
                commitObjectEdit("Add UI Canvas");
            }},
            { catUI, TR("Rect Transform", "Rect Transform"), "Rect Transform UI Layout Anchor Interfaz", !object->rectTransform, [&]() {
                object->rectTransform = RectTransformComponent{};
                commitObjectEdit("Add Rect Transform");
            }},
            { catUI, TR("UI Image", "Imagen UI"), "UI Image Panel Bar Barra Imagen Interfaz", !object->uiImage, [&]() {
                if (!object->rectTransform) object->rectTransform = RectTransformComponent{};
                object->uiImage = UIImageComponent{};
                object->mesh.clear();
                commitObjectEdit("Add UI Image");
            }},
            { catUI, TR("UI Text", "Texto UI"), "UI Text Label Texto Fuente Interfaz", !object->uiText, [&]() {
                if (!object->rectTransform) object->rectTransform = RectTransformComponent{};
                object->uiText = UITextComponent{};
                object->mesh.clear();
                commitObjectEdit("Add UI Text");
            }},
            { catUI, TR("UI Button", "Botón UI"), "UI Button Boton Click Interfaz", !object->uiButton, [&]() {
                if (!object->rectTransform) object->rectTransform = RectTransformComponent{};
                object->uiButton = UIButtonComponent{};
                object->mesh.clear();
                commitObjectEdit("Add UI Button");
            }},
            { catUI, TR("UI Slider", "Slider UI"), "UI Slider Deslizador Volumen Interfaz", !object->uiSlider, [&]() {
                if (!object->rectTransform) object->rectTransform = RectTransformComponent{};
                object->uiSlider = UISliderComponent{};
                object->mesh.clear();
                commitObjectEdit("Add UI Slider");
            }},
            { catUI, TR("UI Toggle", "Toggle UI"), "UI Toggle Checkbox Interruptor Interfaz", !object->uiToggle, [&]() {
                if (!object->rectTransform) object->rectTransform = RectTransformComponent{};
                object->uiToggle = UIToggleComponent{};
                object->mesh.clear();
                commitObjectEdit("Add UI Toggle");
            }},

            // AI & Navigation
            { catNav, TR("NavMesh Surface", "Superficie NavMesh"), "NavMesh Surface Pathfinding Recast Navegacion IA", !object->navMeshSurface, [&]() {
                object->navMeshSurface = NavMeshSurfaceComponent{};
                object->mesh.clear();
                commitObjectEdit("Add NavMesh Surface");
            }},
            { catNav, TR("NavMesh Agent", "Agente NavMesh"), "NavMesh Agent AI NPC Enemy Pathfinding Navegacion IA", !object->navMeshAgent, [&]() {
                object->navMeshAgent = NavMeshAgentComponent{};
                commitObjectEdit("Add NavMesh Agent");
            }},

            // Gameplay
            { catGameplay, TR("Character Controller", "Controlador de Personaje"), "Character Controller Jolt Virtual Parkour Movement Movimiento Personaje", !object->characterController, [&]() {
                object->characterController = CharacterControllerComponent{};
                commitObjectEdit("Add Character Controller");
            }},
            { catGameplay, TR("Player FPS", "Jugador FPS"), "Player FPS Jugador Character Controller Gameplay", !object->player, [&]() {
                if (!object->camera) {
                    object->camera = CameraComponent{};
                }
                object->player = PlayerComponent{};
                object->camera->fov = 74.0f;
                commitObjectEdit("Add Player FPS");
            }}
        };

        std::vector<std::string> availableScripts;
        for (const AssetEntry& entry : assets.Entries()) {
            if (entry.kind != AssetKind::Script) continue;
            const std::string& scriptName = entry.label;
            if (std::find(object->scripts.begin(), object->scripts.end(), scriptName) != object->scripts.end()) {
                continue;
            }
            availableScripts.push_back(scriptName);
        }

        if (!searching) {
            const char* categories[] = {
                catCamera, catPhysics, catRendering, catLighting, catAnimation,
                catAudio, catUI, catNav, catGameplay
            };
            for (const char* cat : categories) {
                bool anyInCategory = false;
                for (const ComponentMenuItem& item : items) {
                    if (item.available && item.category == cat) {
                        anyInCategory = true;
                        break;
                    }
                }
                if (!anyInCategory) continue;
                if (ImGui::BeginMenu(cat)) {
                    for (const ComponentMenuItem& item : items) {
                        if (item.available && item.category == cat) {
                            if (ImGui::MenuItem(item.label)) {
                                item.onAdd();
                            }
                        }
                    }
                    ImGui::EndMenu();
                }
            }

            ImGui::Separator();
            if (ImGui::BeginMenu(TR("Scripts", "Scripts"), !availableScripts.empty())) {
                for (const std::string& scriptName : availableScripts) {
                    if (ImGui::MenuItem(scriptName.c_str())) {
                        object->scripts.push_back(scriptName);
                        commitObjectEdit("Add Script " + scriptName);
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem(TR("+ New C++ Script...", "+ Nuevo script C++..."))) {
                createScript = true;
            }
        } else {
            int matchCount = 0;
            for (const ComponentMenuItem& item : items) {
                if (!item.available) continue;
                if (!matches(item.label) && !matches(item.keywords) && !matches(item.category)) continue;
                if (ImGui::MenuItem(item.label, item.category)) {
                    item.onAdd();
                }
                ++matchCount;
            }
            for (const std::string& scriptName : availableScripts) {
                if (!matches(scriptName.c_str())) continue;
                if (ImGui::MenuItem(scriptName.c_str(), "Script")) {
                    object->scripts.push_back(scriptName);
                    commitObjectEdit("Add Script " + scriptName);
                }
                ++matchCount;
            }
            if (matchCount == 0) {
                ImGui::TextDisabled("%s", TR("No matching components", "Sin coincidencias"));
            }
            ImGui::Separator();
            if (ImGui::MenuItem(TR("+ New C++ Script...", "+ Nuevo script C++..."))) {
                createScript = true;
            }
        }
        ImGui::EndPopup();
    }

    if (createScript) {
        newScriptName[0] = 0;
        ImGui::OpenPopup("New C++ Script");
    }
    if (ImGui::BeginPopupModal("New C++ Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText(TR("Name", "Nombre"), newScriptName, sizeof(newScriptName));
        ImGui::TextDisabled(
            "%s", TR("Save your script. Play compiles your changes.", "Guarda tu script. Play compila los cambios."));
        ImGui::Spacing();
        if (RebelUI::Button(TR("Create, Attach and Open", "Crear, adjuntar y abrir"), {}, RebelUI::Kind::Primary)) {
            try {
                CreateScriptSource(assets.Root(), newScriptName);
                object->scripts.emplace_back(newScriptName);
                commitObjectEdit(std::string("Attach Script ") + newScriptName);
                Log(std::string("Created script at Scripts/Script_") + newScriptName + ".cpp");
                ImGui::CloseCurrentPopup();
                assets.Scan();
                OpenScript(std::string("Scripts/Script_") + newScriptName + ".cpp");
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }
        ImGui::SameLine();
        if (RebelUI::Button(TR("Cancel", "Cancelar"), {}, RebelUI::Kind::Secondary))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::EndDisabled();

    if (trackCollabDiff && !transformSent) {
        if (const GameObject* updated = scene.Find(inspectedId)) {
            if (Scene::EncodeObjectJson(*updated) != beforeObjectJson) {
                SendObjectToCollab(inspectedId);
            }
        }
    }
    ImGui::End();
}

namespace {
class InspectorPanel final : public EditorPanel {
public:
    const char* Id() const override { return "Inspector"; }
    const char* Name() const override { return ZealUI::TR("Inspector", "Inspector"); }
    bool DisableDuringPlay() const override { return false; }
    void Draw(Editor& editor, float) override { editor.DrawInspectorPanel(&open); }
};
} // namespace

std::unique_ptr<EditorPanel> CreateInspectorPanel() {
    return std::make_unique<InspectorPanel>();
}
