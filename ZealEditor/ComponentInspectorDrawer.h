#pragma once

#include "AssetField.h"
#include "EditCommand.h"
#include "RebelUI.h"
#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/Scene.h"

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
