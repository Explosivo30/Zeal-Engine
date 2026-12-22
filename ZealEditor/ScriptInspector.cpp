#include "../EngineRuntimeZeal/ZealConstants.h"
#include "ScriptInspector.h"
#include "Platform.h"

#include <imgui.h>

#include <algorithm>
#include <cstdint>

namespace {

template <class T>
bool TryLoadField(const GameObject& object, const std::string& scriptName, const char* key, T& outValue)
{
    if (key == nullptr)
    {
        return false;
    }

    const auto scriptIt = object.scriptFields.find(scriptName);
    if (scriptIt == object.scriptFields.end())
    {
        return false;
    }

    const auto fieldIt = scriptIt->second.find(key);
    if (fieldIt == scriptIt->second.end() || !std::holds_alternative<T>(fieldIt->second))
    {
        return false;
    }

    outValue = std::get<T>(fieldIt->second);
    return true;
}

AssetKind ToAssetKind(AssetRefKind filter)
{
    switch (filter)
    {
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

ScriptInspectorFields::ScriptInspectorFields(
    Scene& scene,
    AssetManager& assets,
    GameObject& object,
    const std::string& scriptName,
    std::function<void()> onBeforeEdit,
    AssetFieldContext assetFieldCtx)
    : scene(scene)
    , assets(assets)
    , object(object)
    , scriptName(scriptName)
    , onBeforeEdit(std::move(onBeforeEdit))
    , assetContext(std::move(assetFieldCtx))
{
    if (assetContext.assets == nullptr)
    {
        assetContext.assets = &assets;
    }
}

void ScriptInspectorFields::Int(const char* key, const char* label, int& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<int>(object, scriptName, key, value);

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::DragInt(displayLabel, &value);
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::Float(const char* key, const char* label, float& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<float>(object, scriptName, key, value);

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::DragFloat(displayLabel, &value, 0.1f);
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<float>(object, scriptName, key, value);
    if (minValue <= maxValue)
    {
        value = std::clamp(value, minValue, maxValue);
    }

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::SliderFloat(displayLabel, &value, minValue, maxValue);
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::Bool(const char* key, const char* label, bool& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<bool>(object, scriptName, key, value);

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    if (ImGui::Checkbox(displayLabel, &value))
    {
        if (onBeforeEdit)
        {
            onBeforeEdit();
        }
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::String(const char* key, const char* label, std::string& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<std::string>(object, scriptName, key, value);

    char buffer[ZealConstants::Buffers::ScriptInspector::BufferCapacity];
    Zeal::Platform::CopyString(buffer, value);

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::InputText(displayLabel, buffer, sizeof(buffer));
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        value = buffer;
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::Vector2Field(const char* key, const char* label, Vector2& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<Vector2>(object, scriptName, key, value);

    float coords[2] = { value.x, value.y };
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::DragFloat2(displayLabel, coords, 0.1f);
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        value.x = coords[0];
        value.y = coords[1];
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::Vector3Field(const char* key, const char* label, Vector3& value)
{
    if (key == nullptr)
    {
        return;
    }

    if (!TryLoadField<Vector3>(object, scriptName, key, value))
    {
        // Fallback for old scenes that saved vectors as separate .x/.y/.z floats
        const std::string base(key);
        TryLoadField<float>(object, scriptName, (base + ".x").c_str(), value.x);
        TryLoadField<float>(object, scriptName, (base + ".y").c_str(), value.y);
        TryLoadField<float>(object, scriptName, (base + ".z").c_str(), value.z);
    }

    float coords[3] = { value.x, value.y, value.z };
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::DragFloat3(displayLabel, coords, 0.1f);
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        value.x = coords[0];
        value.y = coords[1];
        value.z = coords[2];
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::ColorField(const char* key, const char* label, Color& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<Color>(object, scriptName, key, value);

    float rgba[4] = { value.r, value.g, value.b, value.a };
    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const bool changed = ImGui::ColorEdit4(displayLabel, rgba);
    if (ImGui::IsItemActivated() && onBeforeEdit)
    {
        onBeforeEdit();
    }
    if (changed)
    {
        value.r = rgba[0];
        value.g = rgba[1];
        value.b = rgba[2];
        value.a = rgba[3];
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}

void ScriptInspectorFields::EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount)
{
    if (key == nullptr || options == nullptr || optionCount <= 0)
    {
        return;
    }

    TryLoadField<int>(object, scriptName, key, value);
    value = std::clamp(value, 0, optionCount - 1);

    const char* displayLabel = (label != nullptr) ? label : key;
    const char* preview = (options[value] != nullptr) ? options[value] : "";

    ImGui::PushID(key);
    if (ImGui::BeginCombo(displayLabel, preview))
    {
        int chosen = value;
        for (int i = 0; i < optionCount; ++i)
        {
            ImGui::PushID(i);
            const char* optionLabel = (options[i] != nullptr) ? options[i] : "";
            const bool isSelected = (i == value);
            if (ImGui::Selectable(optionLabel, isSelected))
            {
                chosen = i;
            }
            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }

        if (chosen != value)
        {
            if (onBeforeEdit)
            {
                onBeforeEdit();
            }
            value = chosen;
            object.scriptFields[scriptName][key] = value;
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}

void ScriptInspectorFields::Object(const char* key, const char* label, GameObjectReference& value)
{
    if (key == nullptr)
    {
        return;
    }

    TryLoadField<GameObjectReference>(object, scriptName, key, value);

    const GameObject* selected = scene.Find(value.id);
    const char* preview = "None";
    if (selected != nullptr)
    {
        preview = selected->name.c_str();
    }
    else if (value.id != 0)
    {
        preview = "Deleted object";
    }

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    const ImGuiPayload* activeDrag = ImGui::GetDragDropPayload();
    const bool draggingObject = activeDrag != nullptr && activeDrag->IsDataType("ENGINE_OBJECT");
    if (draggingObject) {
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.27f, 0.88f, 0.50f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.0f);
    }
    if (ImGui::BeginCombo(displayLabel, preview))
    {
        std::uint32_t chosenId = value.id;

        if (ImGui::Selectable("None", value.id == 0))
        {
            chosenId = 0;
        }
        if (value.id == 0)
        {
            ImGui::SetItemDefaultFocus();
        }

        for (const GameObject& candidate : scene.objects)
        {
            ImGui::PushID(static_cast<int>(candidate.id));
            const bool isSelected = (candidate.id == value.id);
            if (ImGui::Selectable(candidate.name.c_str(), isSelected))
            {
                chosenId = candidate.id;
            }
            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }

        if (chosenId != value.id)
        {
            if (onBeforeEdit)
            {
                onBeforeEdit();
            }
            value.id = chosenId;
            object.scriptFields[scriptName][key] = value;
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
                    if (onBeforeEdit) {
                        onBeforeEdit();
                    }
                    value.id = droppedId;
                    object.scriptFields[scriptName][key] = value;
                }
            }
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::PopID();
}

void ScriptInspectorFields::Asset(const char* key, const char* label, AssetReference& value)
{
    if (key == nullptr)
    {
        return;
    }

    AssetReference stored;
    if (TryLoadField<AssetReference>(object, scriptName, key, stored))
    {
        // Keep the script's AssetRefKind filter, only apply the saved key
        value.key = stored.key;
    }

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(displayLabel);
    ImGui::SameLine(0.0f, 8.0f);

    AssetFieldOptions opts;
    opts.allowAnyKind = (value.kind == AssetRefKind::Any);
    opts.allowClear = true;
    opts.emptyLabel = "(None)";
    std::string editedKey = value.key;
    if (DrawAssetField("##ScriptAsset", ToAssetKind(value.kind), editedKey, assetContext, opts))
    {
        if (onBeforeEdit)
        {
            onBeforeEdit();
        }
        value.key = editedKey;
        object.scriptFields[scriptName][key] = value;
    }
    ImGui::PopID();
}
