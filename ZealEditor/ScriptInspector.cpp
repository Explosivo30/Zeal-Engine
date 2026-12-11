#include "ScriptInspector.h"
#include "Platform.h"

#include <imgui.h>

// TODO: add a TryLoadField<T> helper to read object.scriptFields[scriptName][key]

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

void ScriptInspectorFields::Int(const char*, const char*, int&)
{
    // TODO: load int, draw ImGui::DragInt, save on change
}

void ScriptInspectorFields::Float(const char*, const char*, float&)
{
    // TODO: load float, draw ImGui::DragFloat, save on change
}

void ScriptInspectorFields::FloatRange(const char*, const char*, float&, float, float)
{
    // TODO: load float, draw ImGui::SliderFloat(label, &value, minValue, maxValue), save on change
}

void ScriptInspectorFields::Bool(const char*, const char*, bool&)
{
    // TODO: load bool, draw ImGui::Checkbox, save on change
}

void ScriptInspectorFields::String(const char*, const char*, std::string&)
{
    // TODO: load std::string into char buffer[256] via Zeal::Platform::CopyString, draw ImGui::InputText
}

void ScriptInspectorFields::Vector2Field(const char*, const char*, Vector2&)
{
    // TODO: load Vector2, draw ImGui::DragFloat2, save on change
}

void ScriptInspectorFields::Vector3Field(const char*, const char*, Vector3&)
{
    // TODO: load Vector3 (with .x/.y/.z fallback), draw ImGui::DragFloat3, save on change
}

void ScriptInspectorFields::ColorField(const char*, const char*, Color&)
{
    // TODO: load Color, draw ImGui::ColorEdit4, save on change
}

void ScriptInspectorFields::EnumField(const char*, const char*, int&, const char* const*, int)
{
    // TODO: load int, draw ImGui::BeginCombo over options[0..optionCount-1], save on change
}

void ScriptInspectorFields::Object(const char*, const char*, GameObjectReference&)
{
    // TODO: load GameObjectReference, draw ImGui::BeginCombo with None + scene.objects, save on change
}

void ScriptInspectorFields::Asset(const char*, const char*, AssetReference&)
{
    // TODO: load AssetReference, draw ImGui::BeginCombo with None + assets.Entries() filtered by value.kind
}
