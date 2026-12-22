#include "../EngineRuntimeZeal/ZealConstants.h"
#include "ComponentInspectorDrawer.h"
#include "EditorPreferences.h"
#include "../EngineRuntimeZeal/Platform.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

AssetKind RefKindToAssetKind(AssetRefKind kind) {
    switch (kind) {
    case AssetRefKind::Mesh:     return AssetKind::Mesh;
    case AssetRefKind::Texture:  return AssetKind::Texture;
    case AssetRefKind::Material: return AssetKind::Material;
    case AssetRefKind::Prefab:   return AssetKind::Prefab;
    case AssetRefKind::Scene:    return AssetKind::Scene;
    case AssetRefKind::Script:   return AssetKind::Script;
    case AssetRefKind::Audio:    return AssetKind::Audio;
    case AssetRefKind::Any:      break;
    }
    return AssetKind::Mesh;
}

} // namespace

std::unordered_map<std::string, ScriptFieldMap>& ComponentClipboard() {
    static std::unordered_map<std::string, ScriptFieldMap> sClipboard;
    return sClipboard;
}

ReflectedFieldDrawer::ReflectedFieldDrawer(Scene& targetScene,
                                           const AssetFieldContext& assetCtx,
                                           const ScriptFieldMap* defaultValues)
    : scene(targetScene), assetContext(assetCtx), defaults(defaultValues) {}

uint32_t ReflectedFieldDrawer::HashFieldKey(const char* key) {
    uint32_t hash = 2166136261u;
    if (key != nullptr) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(key); *p != 0; ++p) {
            hash ^= static_cast<uint32_t>(*p);
            hash *= 16777619u;
        }
    }
    return hash == 0u ? 1u : hash;
}

void ReflectedFieldDrawer::RecordEdit(const char* key, const char* label, const ScriptFieldValue& val) {
    ReflectedFieldEdit edit;
    edit.key = (key != nullptr) ? key : "";
    edit.label = (label != nullptr) ? label : edit.key;
    edit.value = val;
    edit.fieldTag = HashFieldKey(key);
    edits.push_back(std::move(edit));
}

bool ReflectedFieldDrawer::DrawScrubLabel(const char* key,
                                          const char* displayLabel,
                                          bool allowScrub,
                                          float& outDragDelta,
                                          bool& outResetRequested) {
    using namespace ZealUI;
    outDragDelta = 0.0f;
    outResetRequested = false;

    const ThemePalette pal = BuildPalette();
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float colW = std::max(40.0f, ImGui::GetContentRegionAvail().x);
    const float rowH = ImGui::GetFrameHeight();
    const std::string hitId = std::string("##LblHit_") + (key != nullptr ? key : "");

    ImGui::InvisibleButton(hitId.c_str(), {colW, rowH});
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();

    if (allowScrub && (hovered || active)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (allowScrub && active && ImGui::IsMouseDragging(0, 0.0f)) {
        outDragDelta = ImGui::GetIO().MouseDelta.x;
    }

    // Right-click on any field label to reset that single property to its default
    if (defaults != nullptr && key != nullptr && defaults->find(key) != defaults->end()) {
        const std::string ctxId = std::string("##FieldCtx_") + key;
        if (ImGui::BeginPopupContextItem(ctxId.c_str())) {
            if (ImGui::MenuItem(TR("Reset Property", "Restablecer propiedad"))) {
                outResetRequested = true;
            }
            ImGui::EndPopup();
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 textCol = ImGui::GetColorU32((allowScrub && (hovered || active)) ? pal.accentHover : pal.textSecondary);
    const float textY = pos.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f;
    const ImVec4 clip{pos.x, pos.y, pos.x + colW, pos.y + rowH};
    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {pos.x, textY}, textCol, displayLabel, nullptr, 0.0f, &clip);

    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
    return outDragDelta != 0.0f || outResetRequested;
}

void ReflectedFieldDrawer::Int(const char* key, const char* label, int& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, true, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<int>(it->second)) {
            value = std::get<int>(it->second);
            changed = true;
        }
    }
    if (dragDx != 0.0f) {
        static float sIntAccum = 0.0f;
        sIntAccum += dragDx * 0.15f;
        const int step = static_cast<int>(std::trunc(sIntAccum));
        if (step != 0) {
            sIntAccum -= static_cast<float>(step);
            value += step;
            changed = true;
        }
    }
    if (ImGui::DragInt("##v", &value, ZealConstants::Editor::ComponentInspectorDrawer::StepInteger)) {
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::Float(const char* key, const char* label, float& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, true, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<float>(it->second)) {
            value = std::get<float>(it->second);
            changed = true;
        }
    }
    if (dragDx != 0.0f) {
        value += dragDx * 0.05f;
        changed = true;
    }
    if (ImGui::DragFloat("##v", &value, ZealConstants::Editor::ComponentInspectorDrawer::StepFloat, ZealConstants::Editor::ComponentInspectorDrawer::MinFloat, ZealConstants::Editor::ComponentInspectorDrawer::MaxFloat, "%.3f") && std::isfinite(value)) {
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, true, dragDx, resetReq);

    const float span = std::max(0.01f, maxValue - minValue);
    const float speed = std::clamp(span * 0.004f, 0.005f, 1.0f);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<float>(it->second)) {
            value = std::clamp(std::get<float>(it->second), minValue, maxValue);
            changed = true;
        }
    }
    if (dragDx != 0.0f) {
        value = std::clamp(value + dragDx * speed, minValue, maxValue);
        changed = true;
    }
    if (span <= 120.0f) {
        if (ImGui::SliderFloat("##v", &value, minValue, maxValue, "%.2f") && std::isfinite(value)) {
            value = std::clamp(value, minValue, maxValue);
            changed = true;
        }
    } else {
        if (ImGui::DragFloat("##v", &value, speed, minValue, maxValue, "%.2f") && std::isfinite(value)) {
            value = std::clamp(value, minValue, maxValue);
            changed = true;
        }
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::Bool(const char* key, const char* label, bool& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<bool>(it->second)) {
            value = std::get<bool>(it->second);
            changed = true;
        }
    }
    if (RebelUI::ToggleSwitch("##v", &value)) {
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::String(const char* key, const char* label, std::string& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<std::string>(it->second)) {
            value = std::get<std::string>(it->second);
            changed = true;
        }
    }
    char buf[ZealConstants::Buffers::ComponentInspectorDrawer::BufCapacity];
    Zeal::Platform::CopyString(buf, value);
    if (ImGui::InputText("##v", buf, sizeof(buf))) {
        value = buf;
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::Vector2Field(const char* key, const char* label, Vector2& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<Vector2>(it->second)) {
            value = std::get<Vector2>(it->second);
            changed = true;
        }
    }
    float coords[2] = {value.x, value.y};
    if (ImGui::DragFloat2("##v", coords, ZealConstants::Editor::ComponentInspectorDrawer::StepFloat, ZealConstants::Editor::ComponentInspectorDrawer::MinFloat, ZealConstants::Editor::ComponentInspectorDrawer::MaxFloat, "%.2f")) {
        value.x = coords[0];
        value.y = coords[1];
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::Vector3Field(const char* key, const char* label, Vector3& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<Vector3>(it->second)) {
            value = std::get<Vector3>(it->second);
            changed = true;
        }
    }
    float coords[3] = {value.x, value.y, value.z};
    if (ImGui::DragFloat3("##v", coords, ZealConstants::Editor::ComponentInspectorDrawer::StepFloat, ZealConstants::Editor::ComponentInspectorDrawer::MinFloat, ZealConstants::Editor::ComponentInspectorDrawer::MaxFloat, "%.2f")) {
        if (std::isfinite(coords[0]) && std::isfinite(coords[1]) && std::isfinite(coords[2])) {
            value.x = coords[0];
            value.y = coords[1];
            value.z = coords[2];
            changed = true;
        }
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::ColorField(const char* key, const char* label, Color& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<Color>(it->second)) {
            value = std::get<Color>(it->second);
            changed = true;
        }
    }
    float rgba[4] = {value.r, value.g, value.b, value.a};
    if (ImGui::ColorEdit4("##v", rgba, ImGuiColorEditFlags_NoInputs)) {
        value.r = rgba[0];
        value.g = rgba[1];
        value.b = rgba[2];
        value.a = rgba[3];
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) {
    if (key == nullptr || options == nullptr || optionCount <= 0) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<int>(it->second)) {
            value = std::clamp(std::get<int>(it->second), 0, optionCount - 1);
            changed = true;
        }
    }
    value = std::clamp(value, 0, optionCount - 1);
    if (ImGui::Combo("##v", &value, options, optionCount)) {
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::Object(const char* key, const char* label, GameObjectReference& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    const GameObject* found = scene.Find(value.id);
    const char* preview = (found != nullptr) ? found->name.c_str() : "None";
    const ImGuiPayload* activeDrag = ImGui::GetDragDropPayload();
    const bool draggingObject = activeDrag != nullptr && activeDrag->IsDataType("ENGINE_OBJECT");
    if (draggingObject) {
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.27f, 0.88f, 0.50f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.0f);
    }
    if (ImGui::BeginCombo("##v", preview)) {
        if (ImGui::Selectable("None", value.id == 0)) {
            if (value.id != 0) {
                value.id = 0;
                RecordEdit(key, displayLabel, value);
            }
        }
        for (const GameObject& obj : scene.objects) {
            ImGui::PushID(static_cast<int>(obj.id));
            if (ImGui::Selectable(obj.name.c_str(), obj.id == value.id)) {
                if (obj.id != value.id) {
                    value.id = obj.id;
                    RecordEdit(key, displayLabel, value);
                }
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (draggingObject) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ENGINE_OBJECT")) {
            if (payload->DataSize == static_cast<int>(sizeof(uint32_t))) {
                const uint32_t droppedId = *static_cast<const uint32_t*>(payload->Data);
                if (droppedId != value.id && scene.Find(droppedId) != nullptr) {
                    value.id = droppedId;
                    RecordEdit(key, displayLabel, value);
                }
            }
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::PopID();
}

void ReflectedFieldDrawer::Asset(const char* key, const char* label, AssetReference& value) {
    if (key == nullptr) return;
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);

    float dragDx = 0.0f;
    bool resetReq = false;
    DrawScrubLabel(key, displayLabel, false, dragDx, resetReq);

    bool changed = false;
    if (resetReq && defaults != nullptr) {
        const ScriptFieldMap::const_iterator it = defaults->find(key);
        if (it != defaults->end() && std::holds_alternative<AssetReference>(it->second)) {
            value.key = std::get<AssetReference>(it->second).key;
            changed = true;
        }
    }
    AssetFieldOptions opts;
    opts.allowAnyKind = (value.kind == AssetRefKind::Any);
    opts.allowClear = true;
    opts.emptyLabel = "(None)";
    if (DrawAssetField("##v", RefKindToAssetKind(value.kind), value.key, assetContext, opts)) {
        changed = true;
    }
    if (changed) {
        RecordEdit(key, displayLabel, value);
    }
    ImGui::PopID();
}
