#pragma once

#include "AssetField.h"
#include "EditCommand.h"
#include "EditorPreferences.h"
#include "RebelUI.h"
#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <imgui.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct ReflectedFieldEdit {
    std::string key;
    std::string label;
    ScriptFieldValue value;
    uint32_t fieldTag = 0;
};

// Draws FieldVisual properties inside a 2-column RebelUI table with drag-on-label, Reset-field, and AssetField
class ReflectedFieldDrawer final : public FieldVisual {
public:
    ReflectedFieldDrawer(Scene& scene,
                         const AssetFieldContext& assetCtx,
                         const ScriptFieldMap* defaultValues = nullptr);

    void Int(const char* key, const char* label, int& value) override;
    void Float(const char* key, const char* label, float& value) override;
    void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) override;
    void Bool(const char* key, const char* label, bool& value) override;
    void String(const char* key, const char* label, std::string& value) override;
    void Vector2Field(const char* key, const char* label, Vector2& value) override;
    void Vector3Field(const char* key, const char* label, Vector3& value) override;
    void ColorField(const char* key, const char* label, Color& value) override;
    void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) override;
    void Object(const char* key, const char* label, GameObjectReference& value) override;
    void Asset(const char* key, const char* label, AssetReference& value) override;

    bool HasEdits() const { return !edits.empty(); }
    const std::vector<ReflectedFieldEdit>& Edits() const { return edits; }

private:
    bool DrawScrubLabel(const char* key, const char* displayLabel, bool allowScrub, float& outDragDelta, bool& outResetRequested);
    void RecordEdit(const char* key, const char* label, const ScriptFieldValue& val);
    static uint32_t HashFieldKey(const char* key);

    Scene& scene;
    AssetFieldContext assetContext;
    const ScriptFieldMap* defaults = nullptr;
    std::vector<ReflectedFieldEdit> edits;
};

// Shared clipboard storing copied component field maps by component type id
std::unordered_map<std::string, ScriptFieldMap>& ComponentClipboard();

// Reusable card drawer for any component implementing ReflectComponent(FieldVisual&, ComponentT&)
// Handles enabled toggle, reset, copy/paste, multi-selection editing, Collab sync, and ModifyObjectsCommand undo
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

    std::unordered_map<std::string, ScriptFieldMap>& clipMap = ComponentClipboard();
    const bool hasClipboard = (clipMap.find(cardId) != clipMap.end());
    bool ctxReset = false;
    bool ctxCopy = false;
    bool ctxPaste = false;
    bool ctxRemove = false;
    const std::string ctxId = std::string("##CompCtx_") + cardId;
    if (ImGui::BeginPopupContextItem(ctxId.c_str())) {
        if (ImGui::MenuItem(TR("Reset Component", "Restablecer componente"))) ctxReset = true;
        if (ImGui::MenuItem(TR("Copy Component Values", "Copiar valores"))) ctxCopy = true;
        if (ImGui::MenuItem(TR("Paste Component Values", "Pegar valores"), nullptr, false, hasClipboard)) ctxPaste = true;
        ImGui::Separator();
        if (ImGui::MenuItem(TR("Remove Component", "Eliminar componente"))) ctxRemove = true;
        ImGui::EndPopup();
    }

    if (card.toggledEnabled) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            (targets[i]->*memberPtr)->enabled = enabled;
        }
        commitDeltas(std::string("Toggle ") + cardId, 0ULL);
    }

    if (card.resetClicked || ctxReset) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            *(targets[i]->*memberPtr) = ComponentT{};
        }
        onPostEdit(activeObject, "reset");
        commitDeltas(std::string("Reset ") + cardId, 0ULL);
    }

    if (ctxCopy) {
        FieldCaptureVisitor capture;
        ReflectComponent(capture, comp);
        clipMap[cardId] = std::move(capture.captured);
    }
    if (ctxPaste && hasClipboard) {
        const ScriptFieldMap& stored = clipMap[cardId];
        for (std::size_t i = 0; i < targets.size(); ++i) {
            FieldApplyMapVisitor applier(stored);
            ReflectComponent(applier, *(targets[i]->*memberPtr));
        }
        onPostEdit(activeObject, "paste");
        commitDeltas(std::string("Paste ") + cardId, 0ULL);
    }

    if (card.open) {
        // Compact Copy / Paste component strip inside the card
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

    if (card.removeClicked || ctxRemove) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            (targets[i]->*memberPtr).reset();
            onRemoved(*targets[i]);
        }
        commitDeltas(std::string("Remove ") + cardId, 0ULL);
    }
}
