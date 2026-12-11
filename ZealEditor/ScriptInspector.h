#pragma once

#include "Assets.h"
#include "Scene.h"
#include "ScriptFields.h"

#include <functional>
#include <string>

// Draws ImGui widgets for FieldVisual types and writes edits to GameObject::scriptFields
// TODO (Block C):
// 1. Implement all 11 FieldVisual overrides in ScriptInspector.cpp
// 2. Replace old InspectorFields in Editor.cpp with ScriptInspectorFields
// 3. Erase object->scriptFields[scriptName] when removing a script in Editor.cpp
// 4. Switch FieldVisual methods in ScriptFields.h from {} to = 0
class ScriptInspectorFields final : public FieldVisual
{
public:
    ScriptInspectorFields(
        Scene& scene,
        const AssetManager& assets,
        GameObject& object,
        const std::string& scriptName,
        std::function<void()> onBeforeEdit);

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

private:
    Scene& scene;
    const AssetManager& assets;
    GameObject& object;
    std::string scriptName;
    std::function<void()> onBeforeEdit;
};
