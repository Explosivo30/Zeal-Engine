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

bool MatchesAssetKind(AssetRefKind filter, AssetKind entryKind)
{
    switch (filter)
    {
    case AssetRefKind::Any:     return true;
    case AssetRefKind::Mesh:    return entryKind == AssetKind::Mesh;
    case AssetRefKind::Texture: return entryKind == AssetKind::Texture;
    case AssetRefKind::Prefab:  return entryKind == AssetKind::Prefab;
    case AssetRefKind::Scene:   return entryKind == AssetKind::Scene;
    case AssetRefKind::Script:  return entryKind == AssetKind::Script;
    }
    return false;
}

} // namespace

ScriptInspectorFields::ScriptInspectorFields(
    Scene& scene,
    const AssetManager& assets,
    GameObject& object,
    const std::string& scriptName,
    std::function<void()> onBeforeEdit)
    : scene(scene)
    , assets(assets)
    , object(object)
    , scriptName(scriptName)
    , onBeforeEdit(std::move(onBeforeEdit))
{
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

    char buffer[256];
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

    const std::vector<AssetEntry>& entries = assets.Entries();
    const char* preview = "None";
    if (!value.key.empty())
    {
        preview = value.key.c_str();
        for (const AssetEntry& entry : entries)
        {
            if (entry.key == value.key)
            {
                preview = entry.label.empty() ? entry.key.c_str() : entry.label.c_str();
                break;
            }
        }
    }

    const char* displayLabel = (label != nullptr) ? label : key;
    ImGui::PushID(key);
    if (ImGui::BeginCombo(displayLabel, preview))
    {
        std::string chosenKey = value.key;

        if (ImGui::Selectable("None", value.key.empty()))
        {
            chosenKey.clear();
        }
        if (value.key.empty())
        {
            ImGui::SetItemDefaultFocus();
        }

        for (const AssetEntry& entry : entries)
        {
            if (!MatchesAssetKind(value.kind, entry.kind))
            {
                continue;
            }

            ImGui::PushID(entry.key.c_str());
            const bool isSelected = (entry.key == value.key);
            const char* itemLabel = entry.label.empty() ? entry.key.c_str() : entry.label.c_str();
            if (ImGui::Selectable(itemLabel, isSelected))
            {
                chosenKey = entry.key;
            }
            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }

        if (chosenKey != value.key)
        {
            if (onBeforeEdit)
            {
                onBeforeEdit();
            }
            value.key = chosenKey;
            object.scriptFields[scriptName][key] = value;
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}
