#pragma once

#include "EngineExport.h"
#include "Scene.h"
#include "ScriptFields.h"

#include <string>

// Declares built-in engine component fields once via FieldVisual for UI, multi-edit, copy/paste, and undo
ENGINE_API void ReflectComponent(FieldVisual& fields, LightComponent& light);
ENGINE_API void ReflectComponent(FieldVisual& fields, CameraComponent& camera);
ENGINE_API void ReflectComponent(FieldVisual& fields, CameraBrainComponent& brain);
ENGINE_API void ReflectComponent(FieldVisual& fields, VirtualCameraComponent& vcam);
ENGINE_API void ReflectComponent(FieldVisual& fields, CameraTargetGroupComponent& group);
ENGINE_API void ReflectComponent(FieldVisual& fields, CameraDollyTrackComponent& track);
ENGINE_API void ReflectComponent(FieldVisual& fields, DecalComponent& decal);
ENGINE_API void ReflectComponent(FieldVisual& fields, RigidBodyComponent& rb);
ENGINE_API void ReflectComponent(FieldVisual& fields, JointComponent& joint);
ENGINE_API void ReflectComponent(FieldVisual& fields, DestructibleComponent& destructible);
ENGINE_API void ReflectComponent(FieldVisual& fields, ClothComponent& cloth);
ENGINE_API void ReflectComponent(FieldVisual& fields, ColliderComponent& collider);
ENGINE_API void ReflectComponent(FieldVisual& fields, ParticleSystemComponent& ps);
ENGINE_API void ReflectComponent(FieldVisual& fields, CharacterControllerComponent& cc);
ENGINE_API void ReflectComponent(FieldVisual& fields, PlayerComponent& player);
ENGINE_API void ReflectComponent(FieldVisual& fields, SkinnedMeshRendererComponent& skinned);
ENGINE_API void ReflectComponent(FieldVisual& fields, LightProbeGroupComponent& lp);
ENGINE_API void ReflectComponent(FieldVisual& fields, AudioListenerComponent& listener);
ENGINE_API void ReflectComponent(FieldVisual& fields, AudioSourceComponent& source);
ENGINE_API void ReflectComponent(FieldVisual& fields, UICanvasComponent& canvas);
ENGINE_API void ReflectComponent(FieldVisual& fields, RectTransformComponent& rectTransform);
ENGINE_API void ReflectComponent(FieldVisual& fields, UIImageComponent& image);
ENGINE_API void ReflectComponent(FieldVisual& fields, UITextComponent& text);
ENGINE_API void ReflectComponent(FieldVisual& fields, UIButtonComponent& button);
ENGINE_API void ReflectComponent(FieldVisual& fields, UISliderComponent& slider);
ENGINE_API void ReflectComponent(FieldVisual& fields, UIToggleComponent& toggle);
ENGINE_API void ReflectComponent(FieldVisual& fields, NavMeshSurfaceComponent& surface);
ENGINE_API void ReflectComponent(FieldVisual& fields, NavMeshAgentComponent& agent);

// Captures all reflected field values of a component into a ScriptFieldMap (for Copy Component & Reset defaults)
class FieldCaptureVisitor final : public FieldVisual {
public:
    ENGINE_API void Int(const char* key, const char* label, int& value) override;
    ENGINE_API void Float(const char* key, const char* label, float& value) override;
    ENGINE_API void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) override;
    ENGINE_API void Bool(const char* key, const char* label, bool& value) override;
    ENGINE_API void String(const char* key, const char* label, std::string& value) override;
    ENGINE_API void Vector2Field(const char* key, const char* label, Vector2& value) override;
    ENGINE_API void Vector3Field(const char* key, const char* label, Vector3& value) override;
    ENGINE_API void ColorField(const char* key, const char* label, Color& value) override;
    ENGINE_API void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) override;
    ENGINE_API void Object(const char* key, const char* label, GameObjectReference& value) override;
    ENGINE_API void Asset(const char* key, const char* label, AssetReference& value) override;

    ScriptFieldMap captured;
};

// Applies a single edited field key/value onto a target component (used by multi-object Inspector editing)
class FieldApplySingleVisitor final : public FieldVisual {
public:
    ENGINE_API FieldApplySingleVisitor(const std::string& targetKey, const ScriptFieldValue& newValue);

    ENGINE_API void Int(const char* key, const char* label, int& value) override;
    ENGINE_API void Float(const char* key, const char* label, float& value) override;
    ENGINE_API void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) override;
    ENGINE_API void Bool(const char* key, const char* label, bool& value) override;
    ENGINE_API void String(const char* key, const char* label, std::string& value) override;
    ENGINE_API void Vector2Field(const char* key, const char* label, Vector2& value) override;
    ENGINE_API void Vector3Field(const char* key, const char* label, Vector3& value) override;
    ENGINE_API void ColorField(const char* key, const char* label, Color& value) override;
    ENGINE_API void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) override;
    ENGINE_API void Object(const char* key, const char* label, GameObjectReference& value) override;
    ENGINE_API void Asset(const char* key, const char* label, AssetReference& value) override;

    bool Applied() const { return applied; }

private:
    std::string keyFilter;
    ScriptFieldValue valueToApply;
    bool applied = false;
};

// Applies a full ScriptFieldMap onto a component (used by Paste Component)
class FieldApplyMapVisitor final : public FieldVisual {
public:
    ENGINE_API explicit FieldApplyMapVisitor(const ScriptFieldMap& sourceMap);

    ENGINE_API void Int(const char* key, const char* label, int& value) override;
    ENGINE_API void Float(const char* key, const char* label, float& value) override;
    ENGINE_API void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) override;
    ENGINE_API void Bool(const char* key, const char* label, bool& value) override;
    ENGINE_API void String(const char* key, const char* label, std::string& value) override;
    ENGINE_API void Vector2Field(const char* key, const char* label, Vector2& value) override;
    ENGINE_API void Vector3Field(const char* key, const char* label, Vector3& value) override;
    ENGINE_API void ColorField(const char* key, const char* label, Color& value) override;
    ENGINE_API void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) override;
    ENGINE_API void Object(const char* key, const char* label, GameObjectReference& value) override;
    ENGINE_API void Asset(const char* key, const char* label, AssetReference& value) override;

private:
    const ScriptFieldMap* mapPtr = nullptr;
};
