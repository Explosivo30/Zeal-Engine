#include "../Editor.h"
#include "../ComponentInspectorDrawer.h"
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

namespace {

template <class ComponentT, class OptionalMemberPtr, class PostEditFn, class FooterFn, class OnRemoveFn>
void DrawReflectedComponent(Scene& scene,
                            GameObject& activeObject,
                            OptionalMemberPtr memberPtr,
                            const char* cardId,
                            const char* title,
                            RebelUI::Icon icon,
                            const std::vector<uint32_t>& selectedIds,
                            const AssetFieldContext& assetCtx,
                            const std::function<bool(uint32_t)>& isLocked,
                            const std::function<void(std::unique_ptr<IEditCommand>)>& pushCommand,
                            const std::function<void(uint32_t)>& sendToCollab,
                            const std::function<void()>& breakMerge,
                            PostEditFn onPostEdit,
                            FooterFn onFooter,
                            OnRemoveFn onRemoved) {
    using namespace ZealUI;
    std::optional<ComponentT>& activeOpt = activeObject.*memberPtr;
    if (!activeOpt.has_value()) {
        return;
    }

    // Collect unlocked selected objects that own this component for multi-edit, copy/paste, and reset
    std::vector<GameObject*> targets;
    std::vector<std::string> beforeJsons;
    for (std::size_t i = 0; i < selectedIds.size(); ++i) {
        GameObject* candidate = scene.Find(selectedIds[i]);
        if (candidate != nullptr && (candidate->*memberPtr).has_value() && !isLocked(candidate->id)) {
            targets.push_back(candidate);
            beforeJsons.push_back(Scene::EncodeObjectJson(*candidate));
        }
    }
    if (targets.empty()) {
        targets.push_back(&activeObject);
        beforeJsons.push_back(Scene::EncodeObjectJson(activeObject));
    }

    const std::function<void(const std::string&, uint64_t)> commitDeltas = [&](const std::string& actionName,
                                                                               uint64_t mergeKey) {
        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            const std::string afterJson = Scene::EncodeObjectJson(*targets[i]);
            if (afterJson != beforeJsons[i]) {
                deltas.push_back({targets[i]->id, beforeJsons[i], afterJson});
                sendToCollab(targets[i]->id);
            }
        }
        if (!deltas.empty()) {
            pushCommand(std::make_unique<ModifyObjectsCommand>(actionName, std::move(deltas), mergeKey));
            if (mergeKey == 0ULL) {
                breakMerge();
            }
        }
    };

    ComponentT defaultComp{};
    FieldCaptureVisitor defaultCapture;
    ReflectComponent(defaultCapture, defaultComp);

    ComponentT& comp = *activeOpt;
    bool enabled = comp.enabled;
    const RebelUI::ComponentCardResult card =
        RebelUI::BeginComponentCard(cardId, title, icon, &enabled, true, true, true);

    if (card.toggledEnabled) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            (targets[i]->*memberPtr)->enabled = enabled;
        }
        commitDeltas(std::string("Toggle ") + cardId, 0ULL);
    }

    if (card.resetClicked) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            *(targets[i]->*memberPtr) = ComponentT{};
        }
        onPostEdit(activeObject, "reset");
        commitDeltas(std::string("Reset ") + cardId, 0ULL);
    }

    if (card.open) {
        // Compact Copy / Paste component strip inside the card
        std::unordered_map<std::string, ScriptFieldMap>& clipMap = ComponentClipboard();
        const bool hasClipboard = (clipMap.find(cardId) != clipMap.end());
        if (RebelUI::SmallButton(TR("Copy", "Copiar"))) {
            FieldCaptureVisitor capture;
            ReflectComponent(capture, comp);
            clipMap[cardId] = std::move(capture.captured);
        }
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::BeginDisabled(!hasClipboard);
        if (RebelUI::SmallButton(TR("Paste", "Pegar")) && hasClipboard) {
            const ScriptFieldMap& stored = clipMap[cardId];
            for (std::size_t i = 0; i < targets.size(); ++i) {
                FieldApplyMapVisitor applier(stored);
                ReflectComponent(applier, *(targets[i]->*memberPtr));
            }
            onPostEdit(activeObject, "paste");
            commitDeltas(std::string("Paste ") + cardId, 0ULL);
        }
        ImGui::EndDisabled();
        if (targets.size() > 1) {
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextDisabled("(%zu %s)", targets.size(), TR("selected", "seleccionados"));
        }

        const std::string tableId = std::string("##Reflected_") + cardId;
        if (ImGui::BeginTable(tableId.c_str(), 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            ReflectedFieldDrawer drawer(scene, assetCtx, &defaultCapture.captured);
            ReflectComponent(drawer, comp);

            if (drawer.HasEdits()) {
                const std::vector<ReflectedFieldEdit>& edits = drawer.Edits();
                for (std::size_t e = 0; e < edits.size(); ++e) {
                    const ReflectedFieldEdit& edit = edits[e];
                    for (std::size_t t = 0; t < targets.size(); ++t) {
                        if (targets[t]->id == activeObject.id) {
                            continue;
                        }
                        FieldApplySingleVisitor singleApplier(edit.key, edit.value);
                        ReflectComponent(singleApplier, *(targets[t]->*memberPtr));
                    }
                    onPostEdit(activeObject, edit.key);
                }
                const ReflectedFieldEdit& primary = edits.front();
                const uint64_t mergeKey = CommandHistory::MakeMergeKey(activeObject.id, primary.fieldTag);
                commitDeltas(std::string("Edit ") + cardId + ": " + primary.label, mergeKey);
            }

            ImGui::EndTable();
        }

        onFooter(activeObject);
        RebelUI::EndComponentCard();
    }

    if (card.removeClicked) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            (targets[i]->*memberPtr).reset();
            onRemoved(*targets[i]);
        }
        commitDeltas(std::string("Remove ") + cardId, 0ULL);
    }
}

} // namespace

void Editor::DrawInspectorPanel(bool* pOpen) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Inspector", "Inspector", "Inspector");
    ImGui::Begin(title.c_str(), pOpen);

    auto* object = (playing ? playScene : scene).Find(selected);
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
    const std::string beforeObjectJson = trackCollabDiff ? Scene::EncodeObjectJson(*object) : std::string();
    bool transformSent = false;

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
            Remember();
            object->visible = visible;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Toggle object visibility", "Alternar visibilidad del objeto"));
        }
        ImGui::SameLine(0.0f, 6.0f);

        char name[128];
        Zeal::Platform::CopyString(name, object->name);
        const float actionBtnsW = 28.0f * 2.0f + 4.0f + 6.0f;
        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x - actionBtnsW));
        const bool renamed = ImGui::InputText("##ObjectName", name, sizeof(name));
        if (ImGui::IsItemActivated())
            Remember();
        if (renamed)
            object->name = name;

        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::IconButton("##DupObj", RebelUI::Icon::Duplicate, TR("Duplicate (Ctrl+D)", "Duplicar (Ctrl+D)"),
                                {28.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
            ImGui::EndDisabled();
            DuplicateSelection();
            ImGui::End();
            return;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::IconButton("##DelObj", RebelUI::Icon::Trash, TR("Delete (Del)", "Eliminar (Supr)"),
                                {28.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Destructive)) {
            ImGui::EndDisabled();
            DeleteSelection();
            ImGui::End();
            return;
        }
    }

    // Editable Tag row used by ScriptGameObject::FindWithTag / CompareTag
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textMuted, "%s", TR("Tag", "Etiqueta"));
        ImGui::SameLine(0.0f, 8.0f);

        char tagBuf[64];
        Zeal::Platform::CopyString(tagBuf, object->tag);
        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x));
        const bool tagEdited =
            ImGui::InputTextWithHint("##ObjectTag", TR("Untagged", "Sin etiqueta"), tagBuf, sizeof(tagBuf));
        if (ImGui::IsItemActivated())
            Remember();
        if (tagEdited)
            object->tag = tagBuf;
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
                GameObject* target = scene.Find(selectedSet[si]);
                if (target != nullptr && !IsObjectLockedByOther(target->id)) {
                    const Transform before = target->transform;
                    target->transform = Transform{};
                    scene.MarkTransformDirty(target->id);
                    SendTransformToCollab(target->id, target->transform);
                    entries.push_back({target->id, before, target->transform});
                }
            }
            if (!entries.empty()) {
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
                const bool posChanged = RebelUI::DrawVec3Row(TR("Position", "Posición"), newPosition, 0.0f, 0.05f, 0.0f,
                                                             0.0f, "%.3f");
                if (posChanged) {
                    const glm::vec3 delta = newPosition - object->transform.position;
                    std::vector<EditTransformCommand::Entry> entries;
                    for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                        GameObject* target = scene.Find(selectedSet[si]);
                        if (target != nullptr && !IsObjectLockedByOther(target->id)) {
                            const Transform before = target->transform;
                            SetTransformCommand collabCommand{};
                            collabCommand.objectId = target->id;
                            collabCommand.localTransform = target->transform;
                            collabCommand.localTransform.position =
                                (target->id == object->id) ? newPosition : (target->transform.position + delta);
                            ApplySetTransform(scene, collabCommand);
                            SendTransformToCollab(target->id, target->transform);
                            entries.push_back({target->id, before, target->transform});
                        }
                    }
                    if (!entries.empty()) {
                        PushExecutedCommand(std::make_unique<EditTransformCommand>(
                            "Move " + object->name, std::move(entries),
                            CommandHistory::MakeMergeKey(object->id, 101u)));
                    }
                    transformSent = true;
                }
                glm::vec3 newRotation = object->transform.rotation;
                const bool rotChanged = RebelUI::DrawVec3Row(TR("Rotation", "Rotación"), newRotation, 0.0f, 0.5f, 0.0f,
                                                             0.0f, "%.2f");
                if (rotChanged) {
                    const glm::vec3 delta = newRotation - object->transform.rotation;
                    std::vector<EditTransformCommand::Entry> entries;
                    for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                        GameObject* target = scene.Find(selectedSet[si]);
                        if (target != nullptr && !IsObjectLockedByOther(target->id)) {
                            const Transform before = target->transform;
                            const glm::vec3 targetRot =
                                (target->id == object->id) ? newRotation : (target->transform.rotation + delta);
                            SetLocalRotation(target->transform, targetRot);
                            scene.MarkTransformDirty(target->id);
                            SendTransformToCollab(target->id, target->transform);
                            entries.push_back({target->id, before, target->transform});
                        }
                    }
                    if (!entries.empty()) {
                        PushExecutedCommand(std::make_unique<EditTransformCommand>(
                            "Rotate " + object->name, std::move(entries),
                            CommandHistory::MakeMergeKey(object->id, 102u)));
                    }
                    transformSent = true;
                }
                glm::vec3 newScale = object->transform.scale;
                const bool scaleChanged = RebelUI::DrawVec3Row(TR("Scale", "Escala"), newScale, 1.0f, 0.05f,
                                                               MinimumScale, 10000.f, "%.3f");
                if (scaleChanged) {
                    const glm::vec3 clampedScale = glm::max(newScale, glm::vec3(MinimumScale));
                    const glm::vec3 delta = clampedScale - object->transform.scale;
                    std::vector<EditTransformCommand::Entry> entries;
                    for (std::size_t si = 0; si < selectedSet.size(); ++si) {
                        GameObject* target = scene.Find(selectedSet[si]);
                        if (target != nullptr && !IsObjectLockedByOther(target->id)) {
                            const Transform before = target->transform;
                            const glm::vec3 targetScale =
                                (target->id == object->id)
                                    ? clampedScale
                                    : glm::max(target->transform.scale + delta, glm::vec3(MinimumScale));
                            SetLocalScale(target->transform, targetScale);
                            scene.MarkTransformDirty(target->id);
                            SendTransformToCollab(target->id, target->transform);
                            entries.push_back({target->id, before, target->transform});
                        }
                    }
                    if (!entries.empty()) {
                        PushExecutedCommand(std::make_unique<EditTransformCommand>(
                            "Scale " + object->name, std::move(entries),
                            CommandHistory::MakeMergeKey(object->id, 103u)));
                    }
                    transformSent = true;
                }
                ImGui::EndTable();
            }
            RebelUI::EndComponentCard();
        }
    }

    if (object->light)
        LightInspector(*object);
    if (object->camera)
        CameraInspector(*object);

    // Mesh Renderer Component Card (with visual Mesh & Texture slots + Drag & Drop!)
    if (!object->mesh.empty()) {
        bool meshVisible = object->meshVisible;
        const auto card = RebelUI::BeginComponentCard("MeshRenderer", TR("Mesh Renderer", "Renderizador de Malla"),
                                                      RebelUI::Icon::Mesh, &meshVisible, true, true, true);
        if (card.toggledEnabled) {
            Remember();
            object->meshVisible = meshVisible;
        }
        if (card.resetClicked) {
            Remember();
            object->color = {1.0f, 1.0f, 1.0f, 1.0f};
            object->emission = 0.0f;
            object->alphaCutoff = 0.0f;
            object->doubleSided = false;
            object->texture.clear();
        }
        if (card.open) {
            if (ImGui::BeginTable("##MeshProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Render Mesh", "Renderizar"));
                bool rm = object->meshVisible;
                if (RebelUI::ToggleSwitch("##RenderMeshToggle", &rm)) {
                    Remember();
                    object->meshVisible = rm;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Hide the mesh while keeping its collider active.",
                                               "Oculta la malla manteniendo activo su collider."));
                }

                RebelUI::PropertyLabel(TR("Double-Sided", "Doble cara"));
                bool ds = object->doubleSided;
                if (RebelUI::ToggleSwitch("##DoubleSidedToggle", &ds)) {
                    Remember();
                    object->doubleSided = ds;
                }

                RebelUI::PropertyLabel(TR("Color", "Color"));
                glm::vec4 color = object->color;
                const bool colorChanged =
                    ImGui::ColorEdit3("##MeshColor", glm::value_ptr(color), ImGuiColorEditFlags_NoInputs);
                if (ImGui::IsItemActivated())
                    Remember();
                if (colorChanged)
                    object->color = color;
                ImGui::SameLine();
                ImGui::TextColored(pal.textMuted, "#%02X%02X%02X", static_cast<int>(object->color.x * 255.0f),
                                   static_cast<int>(object->color.y * 255.0f),
                                   static_cast<int>(object->color.z * 255.0f));

                RebelUI::PropertyLabel(TR("Emission", "Emisión"));
                float emission = object->emission;
                const bool emissionChanged = ImGui::SliderFloat("##Emission", &emission, 0.0f, 10.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (emissionChanged && std::isfinite(emission))
                    object->emission = std::clamp(emission, 0.0f, 100.0f);

                RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
                float cutoff = object->alphaCutoff;
                const bool cutoffChanged = ImGui::SliderFloat("##AlphaCutoff", &cutoff, 0.0f, 1.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (cutoffChanged)
                    object->alphaCutoff = cutoff;

                // Unified Mesh AssetField (thumbnail, typed Drag & Drop, Ping, searchable picker)
                const AssetFieldContext assetCtx = MakeAssetFieldContext();
                RebelUI::PropertyLabel(TR("Mesh", "Malla"));
                {
                    AssetFieldOptions meshOpts;
                    meshOpts.allowClear = false;
                    meshOpts.emptyLabel = TR("Cube (Built-in)", "Cubo (Integrado)");
                    std::string editedMesh = object->mesh;
                    if (DrawAssetField("##MeshAssetField", AssetKind::Mesh, editedMesh, assetCtx, meshOpts)) {
                        Remember("Assign Mesh");
                        object->mesh = editedMesh;
                    }
                }

                if (object->mesh != "builtin:cube") {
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

                // Unified Texture AssetField (preview, typed Drag & Drop, Ping, searchable picker)
                RebelUI::PropertyLabel(TR("Texture", "Textura"));
                {
                    AssetFieldOptions texOpts;
                    texOpts.allowClear = true;
                    texOpts.emptyLabel = TR("Solid Color", "Color sólido");
                    texOpts.previewSize = 26.0f;
                    std::string editedTex = object->texture;
                    if (DrawAssetField("##TextureAssetField", AssetKind::Texture, editedTex, assetCtx, texOpts)) {
                        Remember("Assign Texture");
                        object->texture = editedTex;
                    }
                }
                ImGui::EndTable();
            }
            RebelUI::EndComponentCard();
        }
        if (card.removeClicked) {
            Remember();
            object->mesh.clear();
            object->texture.clear();
        }
    }


    if (!object->mesh.empty())
        MaterialsInspector(*object);
    if (object->skinnedMesh)
        SkinnedMeshInspector(*object);
    if (object->animator)
        AnimatorInspector(*object);
    if (object->decal)
    {
        DecalInspector(*object);
    }
    if (object->lightProbeGroup)
    {
        LightProbeGroupInspector(*object);
    }
    if (object->particleSystem)
    {
        ParticleSystemInspector(*object);
    }
    if (object->collider)
        ColliderInspector(*object);
    if (object->rigidBody)
        RigidBodyInspector(*object);
    if (object->player)
        PlayerInspector(*object);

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
            Remember();
            object->scriptFields.erase(scriptName);
            object->scriptObjects.erase(scriptName);
            object->scriptFloats.erase(scriptName);
            object->scripts.erase(object->scripts.begin() + index);
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }

    // Save as Prefab card
    {
        const auto card = RebelUI::BeginComponentCard("PrefabCard", TR("Prefab", "Prefab"), RebelUI::Icon::Prefab,
                                                      nullptr, false, false, false);
        if (card.open) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##PrefabNombre", prefabName, sizeof(prefabName));
            if (RebelUI::Button(TR("Save Prefab", "Guardar prefab"), {ImGui::GetContentRegionAvail().x, 26.0f},
                                RebelUI::Kind::Secondary, false, RebelUI::Icon::Save)) {
                SavePrefab();
            }
            ImGui::TextDisabled("%s", TR("Drag the prefab from Content Browser to instantiate.",
                                         "Arrastra el prefab desde el Navegador de Contenido."));
            RebelUI::EndComponentCard();
        }
    }

    // Prominent + Add Component button
    ImGui::Spacing();
    if (RebelUI::Button(TR("Add Component", "Añadir componente"), {ImGui::GetContentRegionAvail().x, 30.0f},
                        RebelUI::Kind::Secondary, false, RebelUI::Icon::Plus)) {
        addComponentFilter[0] = 0;
        ImGui::OpenPopup("AddComponent");
    }

    bool createScript = false;
    if (ImGui::BeginPopup("AddComponent")) {
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputTextWithHint("##AddCompSearch", TR("Search components...", "Buscar componentes..."),
                                 addComponentFilter, sizeof(addComponentFilter));
        ImGui::Separator();

        auto matches = [&](const char* label) {
            return addComponentFilter[0] == 0 || Contains(label, addComponentFilter);
        };

        ImGui::TextDisabled("%s", TR("Components", "Componentes"));
        if (!object->light && matches("Light Luz") && ImGui::MenuItem(TR("Light", "Luz"))) {
            Remember();
            object->light = LightComponent{};
        }
        if (!object->collider && matches("Collider Colision") && ImGui::MenuItem(TR("Collider", "Collider"))) {
            Remember();
            object->collider = ColliderComponent{};
            object->collider->type =
                (object->mesh == "builtin:cube" || object->mesh.empty()) ? ColliderType::Box : ColliderType::Mesh;
        }
        if (!object->rigidBody && matches("RigidBody Cuerpo Rigido Fisica") &&
            ImGui::MenuItem(TR("RigidBody", "RigidBody"))) {
            Remember();
            object->rigidBody = RigidBodyComponent{};
        }
        if (!object->camera && matches("Camera Camara") && ImGui::MenuItem(TR("Camera", "Cámara"))) {
            Remember();
            object->camera = CameraComponent{};
            object->camera->main = false;
        }
        if (object->camera && !object->player && matches("Player FPS Jugador") &&
            ImGui::MenuItem(TR("Player FPS", "Jugador FPS"))) {
            Remember();
            object->player = PlayerComponent{};
            object->camera->fov = 74;
        }
        if (object->mesh.empty() && matches("Mesh Renderer Cube Malla") &&
            ImGui::MenuItem(TR("Mesh Renderer (Cube)", "Malla (Cubo)"))) {
            Remember();
            object->mesh = "builtin:cube";
        }
        if (!object->skinnedMesh && matches("Skinned Mesh glTF GLB Esqueleto") &&
            ImGui::MenuItem(TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"))) {
            Remember();
            object->skinnedMesh = SkinnedMeshRendererComponent{};
        }
        if (!object->animator && matches("Animator Animacion Clips") && ImGui::MenuItem(TR("Animator", "Animador"))) {
            Remember();
            object->animator = AnimatorComponent{};
        }
        if (!object->decal && matches("Decal Calcomania Proyectado") && ImGui::MenuItem(TR("Decal (Projected)", "Decal (Proyectado)"))) {
            Remember();
            object->decal = DecalComponent{};
            object->mesh.clear();
        }

        if (!object->lightProbeGroup && matches("Light Probe Group SH Sonda Luz") && ImGui::MenuItem(TR("Light Probe Group", "Grupo Light Probes"))) {
            Remember();
            object->lightProbeGroup = LightProbeGroupComponent{};
            object->mesh.clear();
        }
        if (!object->particleSystem && matches("Particle System Particulas Emisor Chispas Humo") && ImGui::MenuItem(TR("Particle System", "Sistema de Partículas"))) {
            Remember();
            object->particleSystem = ParticleSystemComponent{};
            object->mesh.clear();
        }

        ImGui::Separator();
        ImGui::TextDisabled("%s", TR("Scripts", "Scripts"));
        for (const AssetEntry& entry : assets.Entries()) {
            if (entry.kind != AssetKind::Script)
                continue;
            const std::string& scriptName = entry.label;
            if (!matches(scriptName.c_str()))
                continue;
            const bool alreadyAssigned =
                std::find(object->scripts.begin(), object->scripts.end(), scriptName) != object->scripts.end();
            if (alreadyAssigned)
                continue;
            if (ImGui::MenuItem(scriptName.c_str())) {
                Remember();
                object->scripts.push_back(scriptName);
            }
        }
        if (ImGui::MenuItem(TR("+ New C++ Script...", "+ Nuevo script C++..."))) {
            createScript = true;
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
                Remember();
                object->scripts.emplace_back(newScriptName);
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


void Editor::LightInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<LightComponent>(
        scene, object, &GameObject::light, "Light", TR("Light", "Luz"), RebelUI::Icon::Light, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "type" && obj.light && obj.light->type != LightType::Directional &&
                (obj.id == scene.dayNight.sun || obj.id == scene.dayNight.moon)) {
                scene.dayNight.enabled = false;
            }
        },
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::CameraInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<CameraComponent>(
        scene, object, &GameObject::camera, "Camera", TR("Camera", "Cámara"), RebelUI::Icon::Camera, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "main" && obj.camera && obj.camera->main) {
                for (GameObject& other : scene.objects) {
                    if (other.id != obj.id && other.camera && !IsObjectLockedByOther(other.id)) {
                        other.camera->main = false;
                        SendObjectToCollab(other.id);
                    }
                }
            }
        },
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::CapturePlayerInput() {
    if (!playing || !playerController || paused)
        return;
    auto& io = ImGui::GetIO();
    restoreKeyboardNav = (io.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    playerCaptured = true;
    rawMouseReady = false;
    navigating = false;
    if (nativeWindow) {
        glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported())
            glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
}

void Editor::ReleasePlayerInput() {
    if (!playerCaptured)
        return;
    playerCaptured = false;
    rawMouseReady = false;
    playerInput = PlayerInput{};
    auto& io = ImGui::GetIO();
    io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
    if (restoreKeyboardNav)
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (nativeWindow) {
        if (glfwRawMouseMotionSupported())
            glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

void Editor::SyncCursorLock() {
    // If the built-in FPS PlayerController owns cursor capture let it manage GLFW cursor mode.
    if (playerCaptured) {
        scriptCursorLocked = false;
        return;
    }

    const bool wantLock = playing && !paused && scriptInput.IsCursorLocked();
    if (wantLock == scriptCursorLocked) {
        return;
    }

    scriptCursorLocked = wantLock;
    inputReader.ResetMouse();

    ImGuiIO& io = ImGui::GetIO();
    if (wantLock) {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
        if (nativeWindow != nullptr) {
            glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            if (glfwRawMouseMotionSupported()) {
                glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
            }
        }
    } else {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        if (nativeWindow != nullptr) {
            if (glfwRawMouseMotionSupported()) {
                glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
            }
            glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        }
    }
}

void Editor::ColliderInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<ColliderComponent>(
        scene, object, &GameObject::collider, "Collider", TR("Collider", "Colisionador"), RebelUI::Icon::Collider,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject& obj) {
            if (!obj.collider) return;
            if (obj.collider->type == ColliderType::Mesh) {
                ImGui::TextDisabled("%s", TR("Uses mesh triangles for static ramps and uneven surfaces.",
                                             "Usa triángulos de malla para rampas y superficies estáticas."));
            } else if (obj.collider->type == ColliderType::ConvexHull) {
                ImGui::TextDisabled("%s", TR("Generates a convex hull from the object mesh (supports Dynamic).",
                                             "Genera una envolvente convexa desde la malla (soporta Dynamic)."));
            }
        },
        [](GameObject&) {});
}

void Editor::RigidBodyInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<RigidBodyComponent>(
        scene, object, &GameObject::rigidBody, "RigidBody", TR("RigidBody", "RigidBody"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}


void Editor::UpdateEditSkinPalettes() {
    skinPalettes.clear();
    for (const GameObject& object : scene.objects) {
        if (!object.skinnedMesh || !object.skinnedMesh->enabled || object.skinnedMesh->modelAsset.empty())
            continue;
        if (!object.animator || !object.animator->enabled)
            continue;
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
        if (!asset || asset->clips.empty())
            continue;
        const std::string clip =
            !object.animator->clipName.empty() ? object.animator->clipName : asset->clips.front().name;
        AnimatorInstance preview;
        if (preview.EvaluateAtTime(*asset, clip.c_str(), object.animator->currentTime, object.animator->loop)) {
            skinPalettes[object.id] = preview.GetSkinMatrices();
        }
    }
}


void Editor::MaterialsInspector(GameObject& object) {
    using namespace ZealUI;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "Materials", TR("Materials (.zealmat)", "Materiales (.zealmat)"), RebelUI::Icon::Cube, nullptr, false, false, true);
    if (!card.open) {
        return;
    }

    const GpuMesh* gpuMesh = assets.GetGpuMesh(object.mesh);
    const std::size_t slotCount = (gpuMesh && !gpuMesh->MaterialNames().empty()) ? gpuMesh->MaterialNames().size() : 1;
    if (object.materials.size() < slotCount) {
        object.materials.resize(slotCount);
    }

    for (std::size_t slot = 0; slot < slotCount; ++slot) {
        ImGui::PushID(static_cast<int>(slot));
        const std::string slotLabel = (gpuMesh && slot < gpuMesh->MaterialNames().size())
            ? ("Slot " + std::to_string(slot) + ": " + gpuMesh->MaterialNames()[slot])
            : ("Slot " + std::to_string(slot));
        ImGui::TextDisabled("%s", slotLabel.c_str());

        std::string& matKey = object.materials[slot];
        const AssetFieldContext matCtx = MakeAssetFieldContext();
        AssetFieldOptions matOpts;
        matOpts.allowClear = true;
        matOpts.emptyLabel = TR("(Default PBR)", "(PBR por defecto)");
        std::string editedMat = matKey;
        if (DrawAssetField("##MatSlotField", AssetKind::Material, editedMat, matCtx, matOpts)) {
            Remember("Assign Material");
            matKey = editedMat;
        }
        if (RebelUI::Button(TR("+ Create New Material (.zealmat)", "+ Crear nuevo material (.zealmat)"),
                            {ImGui::GetContentRegionAvail().x, 22.0f}, RebelUI::Kind::Secondary)) {
            const std::string baseName = SafeName(object.name.empty() ? "Material" : object.name.c_str()) + "_Slot" + std::to_string(slot);
            const std::string relPath = "Assets/Materials/" + baseName + ".zealmat";
            try {
                MaterialAsset fresh;
                fresh.name = baseName;
                fresh.albedoColor = object.color;
                fresh.albedoMap = object.texture;
                fresh.doubleSided = object.doubleSided;
                fresh.Save(assets.Root() / relPath);
                assets.Scan();
                Remember("Create Material");
                const std::string guid = assets.GuidFor(relPath);
                matKey = guid.empty() ? relPath : guid;
                Log("Created material: " + relPath);
            }
            catch (const std::exception& e) {
                Log(e.what());
            }
        }

        // Inline live editor for the assigned .zealmat asset
        const MaterialAsset* loaded = matKey.empty() ? nullptr : assets.GetMaterial(matKey);
        if (loaded && ImGui::BeginTable("##MatProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);
            MaterialAsset edited = *loaded;
            bool changed = false;

            const char* shaders[] = { "StandardPBR", "StylizedToon", "Unlit", "Custom" };
            int shaderIdx = static_cast<int>(edited.shader);
            RebelUI::PropertyLabel(TR("Shader", "Shader"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##MatShader", &shaderIdx, shaders, 4)) {
                edited.shader = static_cast<MaterialShader>(shaderIdx);
                changed = true;
            }

            const char* queues[] = { "Opaque", "AlphaCutout", "Transparent" };
            int queueIdx = static_cast<int>(edited.queue);
            RebelUI::PropertyLabel(TR("Queue", "Cola"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##MatQueue", &queueIdx, queues, 3)) {
                edited.queue = static_cast<RenderQueue>(queueIdx);
                changed = true;
            }

            RebelUI::PropertyLabel(TR("Albedo", "Albedo"));
            if (ImGui::ColorEdit4("##MatAlbedo", &edited.albedoColor.x, ImGuiColorEditFlags_NoInputs)) {
                changed = true;
            }

            const std::function<void(const char*, const char*, std::string&)> texField =
                [&](const char* label, const char* id, std::string& texKey) {
                    RebelUI::PropertyLabel(label);
                    AssetFieldOptions texOpts;
                    texOpts.allowClear = true;
                    texOpts.emptyLabel = "(None)";
                    if (DrawAssetField(id, AssetKind::Texture, texKey, matCtx, texOpts)) {
                        changed = true;
                    }
                };

            texField("Albedo Map", "##MatAlbedoMap", edited.albedoMap);
            if (edited.shader != MaterialShader::Unlit) {
                texField("Normal Map", "##MatNormalMap", edited.normalMap);
            }
            if (edited.shader == MaterialShader::StandardPBR || edited.shader == MaterialShader::Custom) {
                texField("Metal/Rough", "##MatMRMap", edited.metallicRoughnessMap);
                texField("AO Map", "##MatAOMap", edited.aoMap);
                RebelUI::PropertyLabel(TR("Metallic", "Metálico"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatMetallic", &edited.metallic, 0.0f, 1.0f, "%.2f");
                RebelUI::PropertyLabel(TR("Roughness", "Rugosidad"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatRoughness", &edited.roughness, 0.04f, 1.0f, "%.2f");
            }
            if (edited.shader == MaterialShader::StylizedToon) {
                RebelUI::PropertyLabel(TR("Toon Steps", "Bandas Toon"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderInt("##MatToonSteps", &edited.toonSteps, 1, 12);
                RebelUI::PropertyLabel(TR("Smoothness", "Suavizado"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatToonSmooth", &edited.toonSmoothness, 0.001f, 0.5f, "%.3f");
                RebelUI::PropertyLabel(TR("Rim Color", "Color Borde"));
                changed |= ImGui::ColorEdit3("##MatRimColor", &edited.rimColor.x, ImGuiColorEditFlags_NoInputs);
                RebelUI::PropertyLabel(TR("Rim Strength", "Fuerza Borde"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatRimStr", &edited.rimStrength, 0.0f, 2.0f, "%.2f");
            }
            if (edited.shader == MaterialShader::Custom) {
                char fragBuf[256]{};
                Zeal::Platform::CopyString(fragBuf, edited.customFragmentShader);
                RebelUI::PropertyLabel("Frag Shader");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText("##MatCustomFrag", fragBuf, sizeof(fragBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                    edited.customFragmentShader = fragBuf;
                    changed = true;
                }
                char vertBuf[256]{};
                Zeal::Platform::CopyString(vertBuf, edited.customVertexShader);
                RebelUI::PropertyLabel("Vert Shader");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText("##MatCustomVert", vertBuf, sizeof(vertBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                    edited.customVertexShader = vertBuf;
                    changed = true;
                }
            }

            RebelUI::PropertyLabel(TR("Emissive", "Emisivo"));
            changed |= ImGui::ColorEdit3("##MatEmissive", &edited.emissiveColor.x, ImGuiColorEditFlags_NoInputs);
            RebelUI::PropertyLabel(TR("Emissive Int.", "Int. Emisiva"));
            ImGui::SetNextItemWidth(-1.0f);
            changed |= ImGui::DragFloat("##MatEmissiveInt", &edited.emissiveIntensity, 0.1f, 0.0f, 50.0f, "%.2f");
            if (edited.queue == RenderQueue::AlphaCutout) {
                RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatCutoff", &edited.alphaCutoff, 0.0f, 1.0f, "%.2f");
            }
            RebelUI::PropertyLabel(TR("Double Sided", "Doble cara"));
            if (RebelUI::ToggleSwitch("##MatDouble", &edited.doubleSided)) {
                changed = true;
            }

            if (changed) {
                try {
                    edited.Save(assets.Path(matKey));
                    assets.ReloadMaterial(matKey);
                }
                catch (const std::exception& e) {
                    Log(e.what());
                }
            }
            ImGui::EndTable();
        }
        if (slot + 1 < slotCount) {
            ImGui::Separator();
        }
        ImGui::PopID();
    }
    RebelUI::EndComponentCard();
}



void Editor::SkinnedMeshInspector(GameObject& object) {
    using namespace ZealUI;
    auto& sm = *object.skinnedMesh;
    bool enabled = sm.enabled;
    const auto card = RebelUI::BeginComponentCard("SkinnedMesh", TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"),
                                                  RebelUI::Icon::Cube, &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        sm.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        sm = SkinnedMeshRendererComponent{};
    }
    if (card.open) {
        if (ImGui::BeginTable("##SkinnedMeshProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            const AssetFieldContext skinCtx = MakeAssetFieldContext();
            RebelUI::PropertyLabel(TR("glTF Asset", "Asset glTF"));
            {
                AssetFieldOptions gltfOpts;
                gltfOpts.allowClear = true;
                gltfOpts.emptyLabel = TR("(None)", "(Ninguno)");
                gltfOpts.extensionFilter = ".glb,.gltf";
                std::string editedModel = sm.modelAsset;
                if (DrawAssetField("##SkinnedAssetField", AssetKind::Mesh, editedModel, skinCtx, gltfOpts)) {
                    Remember("Assign Skinned Asset");
                    sm.modelAsset = editedModel;
                    if (sm.texture.empty() && !sm.modelAsset.empty()) {
                        sm.texture = assets.MatchingTexture(sm.modelAsset);
                    }
                }
            }

            RebelUI::PropertyLabel(TR("Texture", "Textura"));
            {
                AssetFieldOptions texOpts;
                texOpts.allowClear = true;
                texOpts.emptyLabel = TR("(None)", "(Ninguna)");
                std::string editedTex = sm.texture;
                if (DrawAssetField("##SkinnedTexField", AssetKind::Texture, editedTex, skinCtx, texOpts)) {
                    Remember("Assign Skinned Texture");
                    sm.texture = editedTex;
                }
            }

            RebelUI::PropertyLabel(TR("Color", "Color"));
            glm::vec4 col = sm.color;
            ImGui::SetNextItemWidth(-1.0f);
            const bool edited = ImGui::ColorEdit4("##SkinnedColor", &col.x, ImGuiColorEditFlags_NoInputs);
            if (ImGui::IsItemActivated())
                Remember();
            if (edited)
                sm.color = col;

            if (!sm.modelAsset.empty()) {
                if (const SkinnedModelAsset* asset = assets.GetSkinnedAsset(sm.modelAsset)) {
                    RebelUI::PropertyLabel(TR("Info", "Info"));
                    ImGui::TextDisabled("%zu %s, %zu %s", asset->skeleton.bones.size(), TR("bones", "huesos"),
                                        asset->clips.size(), TR("clips", "clips"));
                }
            }

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.skinnedMesh.reset();
    }
}

void Editor::UpdateParticles(const Scene& targetScene, float dt) {
    particleBatches.clear();
    for (const GameObject& object : targetScene.objects) {
        if (!object.particleSystem || !object.particleSystem->enabled || !targetScene.IsVisible(object.id)) {
            continue;
        }
        const ParticleSystemComponent& ps = *object.particleSystem;
        ParticleSystemRuntime& rt = particleRuntimes[object.id];
        const float stepDt = playing ? (paused ? 0.0f : Time::DeltaTimeFor(ps.timeChannel, 1.0f)) : dt;
        rt.Update(ps, targetScene.WorldMatrix(object.id), stepDt);

        if (rt.ActiveCount() > 0) {
            ParticleRenderBatch batch;
            batch.texture = ps.texture;
            batch.additiveBlend = ps.additiveBlend;
            rt.BuildInstances(ps, camera.position, batch.instances);
            if (!batch.instances.empty()) {
                particleBatches.push_back(std::move(batch));
            }
        }
    }
}

void Editor::ParticleSystemInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<ParticleSystemComponent>(
        scene, object, &GameObject::particleSystem, "ParticleSystem", TR("Particle System", "Sistema de Partículas"),
        RebelUI::Icon::Light, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "reset") {
                particleRuntimes[obj.id].Reset();
            }
        },
        [this](GameObject& obj) {
            if (!obj.particleSystem) return;
            const ParticleSystemComponent& ps = *obj.particleSystem;
            ImGui::TextDisabled("%s: %zu / %d", TR("Active", "Activas"), particleRuntimes[obj.id].ActiveCount(),
                                ps.maxParticles);
            ImGui::Spacing();
            const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
            if (RebelUI::Button(TR("Burst +25", "Ráfaga +25"), {halfW, 24.0f}, RebelUI::Kind::Secondary)) {
                particleRuntimes[obj.id].EmitBurst(ps, scene.WorldMatrix(obj.id), 25);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Reset Sim", "Reiniciar"), {halfW, 24.0f}, RebelUI::Kind::Utility)) {
                particleRuntimes[obj.id].Reset();
            }
        },
        [this](GameObject& obj) { particleRuntimes.erase(obj.id); });
}

void Editor::LightProbeGroupInspector(GameObject& object) {
    using namespace ZealUI;
    LightProbeGroupComponent& lp = *object.lightProbeGroup;
    bool enabled = lp.enabled;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "LightProbeGroup", TR("Light Probe Group (SH L2)", "Grupo Light Probes (SH L2)"), RebelUI::Icon::Light, &enabled, true, true, true);
    if (card.toggledEnabled) { Remember(); lp.enabled = enabled; }
    if (card.resetClicked) { Remember(); lp = LightProbeGroupComponent{}; }
    if (card.open) {
        if (ImGui::BeginTable("##LPProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Grid Size", "Rejilla"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragInt3("##LPGrid", &lp.gridSize.x, 1.0f, 1, 16)) {
                Remember();
                lp.gridSize = glm::clamp(lp.gridSize, glm::ivec3(1), glm::ivec3(16));
            }

            RebelUI::PropertyLabel(TR("Spacing", "Espaciado"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat3("##LPSpacing", &lp.spacing.x, 0.2f, 0.5f, 50.0f, "%.1f")) {
                Remember();
            }

            RebelUI::PropertyLabel(TR("Status", "Estado"));
            ImGui::TextDisabled("%s", lp.baked ? TR("Baked (SH L2)", "Horneado (SH L2)") : TR("Not baked", "Sin hornear"));
            ImGui::EndTable();
        }
        ImGui::Spacing();
        if (RebelUI::Button(TR("Bake Light Probes", "Hornear Light Probes"), { ImGui::GetContentRegionAvail().x, 26.0f }, RebelUI::Kind::Primary)) {
            Remember();
            const glm::vec3 zenith = glm::max(scene.lighting.background * 1.4f + glm::vec3(0.06f, 0.12f, 0.24f), glm::vec3(0.04f, 0.08f, 0.18f));
            const glm::vec3 horizon = glm::max(scene.lighting.background * 1.8f + glm::vec3(0.22f, 0.26f, 0.34f), glm::vec3(0.18f, 0.22f, 0.28f));
            const glm::vec3 ground(0.07f, 0.06f, 0.055f);
            glm::vec3 sunDir = glm::normalize(glm::vec3(0.5f, 0.85f, 0.35f));
            glm::vec3 sunCol(1.0f, 0.96f, 0.90f);
            for (const GameObject& obj : scene.objects) {
                if (obj.light && obj.light->enabled && obj.light->type == LightType::Directional) {
                    const glm::mat4 w = scene.WorldMatrix(obj.id);
                    sunDir = -glm::normalize(glm::mat3(w) * glm::vec3(0.0f, 0.0f, -1.0f));
                    sunCol = obj.light->color;
                    break;
                }
            }
            lp.bakedIrradiance = SphericalHarmonicsL2::BakeSkyAndSun(zenith, horizon, ground, sunDir, sunCol);
            lp.baked = true;
            Log("Baked LightProbeGroup SH L2 irradiance.");
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) { Remember(); object.lightProbeGroup.reset(); }
}



void Editor::DecalInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<DecalComponent>(
        scene, object, &GameObject::decal, "Decal", TR("Decal (Projected)", "Decal (Proyectado)"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}


void Editor::AnimatorInspector(GameObject& object) {
    using namespace ZealUI;
    auto& anim = *object.animator;
    bool enabled = anim.enabled;
    const auto card = RebelUI::BeginComponentCard("Animator", TR("Animator", "Animador"), RebelUI::Icon::Play, &enabled,
                                                  true, true, true);
    if (card.toggledEnabled) {
        Remember();
        anim.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        anim = AnimatorComponent{};
    }
    if (card.open) {
        const SkinnedModelAsset* asset = (object.skinnedMesh && !object.skinnedMesh->modelAsset.empty())
                                             ? assets.GetSkinnedAsset(object.skinnedMesh->modelAsset)
                                             : nullptr;
        float clipDuration = 0.0f;

        if (ImGui::BeginTable("##AnimatorProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Clip", "Clip"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string clipPreview =
                anim.clipName.empty() ? std::string(TR("(None)", "(Ninguno)")) : anim.clipName;
            if (ImGui::BeginCombo("##AnimClip", clipPreview.c_str())) {
                if (ImGui::Selectable(TR("(None)", "(Ninguno)"), anim.clipName.empty())) {
                    Remember();
                    anim.clipName.clear();
                }
                if (asset) {
                    for (const AnimationClipAsset& clip : asset->clips) {
                        const bool isSelected = (anim.clipName == clip.name);
                        if (ImGui::Selectable(clip.name.c_str(), isSelected)) {
                            Remember();
                            anim.clipName = clip.name;
                            anim.currentTime = 0.0f;
                        }
                        if (isSelected)
                            ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            if (asset && !anim.clipName.empty()) {
                const int idx = asset->FindClipIndex(anim.clipName.c_str());
                if (idx >= 0)
                    clipDuration = asset->clips[static_cast<std::size_t>(idx)].duration;
            }

            RebelUI::PropertyLabel(TR("Playing", "Reproducir"));
            bool isPlaying = anim.playing;
            if (RebelUI::ToggleSwitch("##AnimPlaying", &isPlaying)) {
                Remember();
                anim.playing = isPlaying;
            }

            RebelUI::PropertyLabel(TR("Loop", "Bucle"));
            bool isLoop = anim.loop;
            if (RebelUI::ToggleSwitch("##AnimLoop", &isLoop)) {
                Remember();
                anim.loop = isLoop;
            }

            RebelUI::PropertyLabel(TR("Speed", "Velocidad"));
            float speedVal = anim.speed;
            ImGui::SetNextItemWidth(-1.0f);
            const bool speedEdited = ImGui::DragFloat("##AnimSpeed", &speedVal, 0.05f, -5.0f, 5.0f, "%.2f");
            if (ImGui::IsItemActivated())
                Remember();
            if (speedEdited && std::isfinite(speedVal))
                anim.speed = std::clamp(speedVal, -5.0f, 5.0f);

            RebelUI::PropertyLabel(TR("Time Channel", "Canal Tiempo"));
            const char* channels[] = {"World", "Player", "Enemies", "Effects", "UI"};
            int chIdx = std::clamp(static_cast<int>(anim.timeChannel), 0, 4);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##AnimTimeChannel", &chIdx, channels, 5)) {
                Remember();
                anim.timeChannel = static_cast<TimeChannelId>(chIdx);
            }

            RebelUI::PropertyLabel(TR("Scrub Time", "Tiempo"));
            float scrub = anim.currentTime;
            const float maxScrub = std::max(clipDuration, 0.01f);
            ImGui::SetNextItemWidth(-1.0f);
            const bool scrubEdited = ImGui::SliderFloat("##AnimScrub", &scrub, 0.0f, maxScrub, "%.3f s");
            if (ImGui::IsItemActivated())
                Remember();
            if (scrubEdited && std::isfinite(scrub)) {
                anim.currentTime = std::clamp(scrub, 0.0f, maxScrub);
            }

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.animator.reset();
    }
}

void Editor::PlayerInspector(GameObject& object) {
    using namespace ZealUI;
    auto& p = *object.player;
    bool enabled = p.enabled;
    const auto card = RebelUI::BeginComponentCard("Player", TR("Player FPS", "Jugador FPS"), RebelUI::Icon::Player,
                                                  &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        p.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        p = PlayerComponent{};
    }
    if (card.open) {
        ImGui::TextDisabled("%s", TR("Object origin marks feet. Camera sits at eye height.",
                                     "El origen marca los pies. La cámara se coloca a la altura de los ojos."));
        ImGui::Spacing();
        auto field = [&](const char* label, const char* id, float& target, float low, float high, float speed = 0.05f) {
            RebelUI::PropertyLabel(label);
            float value = target;
            const bool changed = ImGui::DragFloat(id, &value, speed, low, high, "%.2f");
            if (ImGui::IsItemActivated())
                Remember();
            if (changed && std::isfinite(value))
                target = std::clamp(value, low, high);
        };

        if (ImGui::TreeNodeEx(TR("Movement", "Movimiento"),
                              ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (ImGui::BeginTable("##PMove", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 118.0f);
                ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);
                field(TR("Speed", "Velocidad"), "##PSpd", p.speed, 0.1f, 30.0f);
                p.walkSpeed = std::min(p.walkSpeed, p.speed);
                p.crouchSpeed = std::min(p.crouchSpeed, p.speed);
                field(TR("Walk (Shift)", "Caminar (Shift)"), "##PWalk", p.walkSpeed, 0.1f, p.speed);
                field(TR("Crouch (Ctrl)", "Agachado (Ctrl)"), "##PCrouch", p.crouchSpeed, 0.1f, p.speed);
                field(TR("Jump", "Salto"), "##PJump", p.jumpSpeed, 0.0f, 20.0f);
                field(TR("Sensitivity", "Sensibilidad"), "##PSens", p.sensitivity, 0.01f, 2.0f, 0.01f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx(TR("Air & Physics", "Aire y Física"), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (ImGui::BeginTable("##PPhys", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 118.0f);
                ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);
                field(TR("Gravity", "Gravedad"), "##PGrav", p.gravity, 1.0f, 60.0f);
                field(TR("Ground Accel", "Acel. suelo"), "##PGAcc", p.groundAcceleration, 0.1f, 100.0f);
                field(TR("Air Accel", "Acel. aire"), "##PAAcc", p.airAcceleration, 0.0f, 100.0f);
                field(TR("Air Speed Cap", "Límite aire"), "##PACap", p.airSpeedCap, 0.0f, 30.0f);
                field(TR("Friction", "Fricción"), "##PFric", p.friction, 0.0f, 30.0f);
                field(TR("Stop Speed", "Frenado mín."), "##PStop", p.stopSpeed, 0.0f, 10.0f);
                field(TR("Max Step", "Escalón máx."), "##PStep", p.stepHeight, 0.0f, 0.7f, 0.01f);
                field(TR("Max Slope", "Pendiente máx."), "##PSlope", p.maxSlope, 0.0f, 80.0f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx(TR("Capsule & Eyes", "Cápsula y Cámara"), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (ImGui::BeginTable("##PCap", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 118.0f);
                ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);
                field(TR("Radius", "Radio"), "##PRad", p.radius, 0.1f, 0.49f, 0.01f);
                p.height = std::max(p.height, 2.0f * p.radius + 0.02f);
                field(TR("Height", "Altura"), "##PHgt", p.height, 2.0f * p.radius + 0.02f, 4.0f, 0.01f);
                p.crouchHeight = std::clamp(p.crouchHeight, 2.0f * p.radius + 0.02f, p.height);
                field(TR("Crouch Height", "Alt. agachado"), "##PCHgt", p.crouchHeight, 2.0f * p.radius + 0.02f,
                      p.height, 0.01f);
                p.eyeHeight = std::min(p.eyeHeight, p.height - 0.05f);
                p.crouchEyeHeight = std::min(p.crouchEyeHeight, p.crouchHeight - 0.05f);
                field(TR("Eye Height", "Alt. ojos"), "##PEye", p.eyeHeight, 0.1f, p.height - 0.05f, 0.01f);
                field(TR("Crouch Eyes", "Ojos agachado"), "##PCEye", p.crouchEyeHeight, 0.1f, p.crouchHeight - 0.05f,
                      0.01f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.player.reset();
    }
}


namespace
{
    class InspectorPanel final : public EditorPanel
    {
    public:
        const char* Id() const override { return "Inspector"; }
        const char* Name() const override { return ZealUI::TR("Inspector", "Inspector"); }
        bool DisableDuringPlay() const override { return true; }
        void Draw(Editor& editor, float) override { editor.DrawInspectorPanel(&open); }
    };
}

std::unique_ptr<EditorPanel> CreateInspectorPanel() { return std::make_unique<InspectorPanel>(); }