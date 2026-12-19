#include "ComponentReflection.h"

#include <algorithm>
#include <cmath>

namespace {

Color ToColor(const glm::vec3& rgb) {
    return Color{rgb.x, rgb.y, rgb.z, 1.0f};
}

Color ToColor(const glm::vec4& rgba) {
    return Color{rgba.x, rgba.y, rgba.z, rgba.w};
}

glm::vec3 ToVec3Color(const Color& c) {
    return glm::vec3(c.r, c.g, c.b);
}

glm::vec4 ToVec4Color(const Color& c) {
    return glm::vec4(c.r, c.g, c.b, c.a);
}

Vector3 ToVector3(const glm::vec3& v) {
    return Vector3{v.x, v.y, v.z};
}

glm::vec3 FromVector3(const Vector3& v) {
    return glm::vec3(v.x, v.y, v.z);
}

} // namespace

void ReflectComponent(FieldVisual& fields, LightComponent& light) {
    static const char* kLightTypes[] = {"Directional", "Point", "Spot"};
    int typeIdx = static_cast<int>(light.type);
    fields.EnumField("type", "Type", typeIdx, kLightTypes, 3);
    light.type = static_cast<LightType>(std::clamp(typeIdx, 0, 2));

    Color col = ToColor(light.color);
    fields.ColorField("color", "Color", col);
    light.color = ToVec3Color(col);

    fields.FloatRange("intensity", "Intensity", light.intensity, 0.0f, 100.0f);
    if (light.type != LightType::Directional) {
        fields.FloatRange("range", "Range", light.range, 0.01f, 10000.0f);
    }
    if (light.type == LightType::Spot) {
        const float maxInner = std::min(light.outerAngle, 89.8f);
        fields.FloatRange("innerAngle", "Inner Cone", light.innerAngle, 0.1f, maxInner);
        fields.FloatRange("outerAngle", "Outer Cone", light.outerAngle, light.innerAngle, 89.9f);
        fields.Bool("followCamera", "Follow Cam", light.followCamera);
    }
}

void ReflectComponent(FieldVisual& fields, CameraComponent& camera) {
    fields.Bool("main", "Main Camera", camera.main);
    fields.FloatRange("fov", "Field of View", camera.fov, 10.0f, 120.0f);
    fields.FloatRange("moveSpeed", "Move Speed", camera.moveSpeed, 0.01f, 1000.0f);

    const float maxNear = std::max(0.02f, camera.farPlane - 0.1f);
    fields.FloatRange("nearPlane", "Near Plane", camera.nearPlane, 0.01f, maxNear);
    const float minFar = camera.nearPlane + 0.1f;
    fields.FloatRange("farPlane", "Far Plane", camera.farPlane, minFar, 10000.0f);
}

void ReflectComponent(FieldVisual& fields, DecalComponent& decal) {
    AssetReference texRef{decal.texture, AssetRefKind::Texture};
    fields.Asset("texture", "Texture", texRef);
    decal.texture = texRef.key;

    Color col = ToColor(decal.color);
    fields.ColorField("color", "Color", col);
    decal.color = ToVec4Color(col);

    fields.FloatRange("opacity", "Opacity", decal.opacity, 0.0f, 1.0f);
    fields.FloatRange("normalAngleFade", "Angle Fade", decal.normalAngleFade, -0.5f, 0.9f);
    fields.Int("sortOrder", "Sort Order", decal.sortOrder);
}

void ReflectComponent(FieldVisual& fields, RigidBodyComponent& rb) {
    static const char* kBodyTypes[] = {"Static", "Kinematic", "Dynamic"};
    int bodyIdx = static_cast<int>(rb.bodyType);
    fields.EnumField("bodyType", "Body Type", bodyIdx, kBodyTypes, 3);
    rb.bodyType = static_cast<BodyType>(std::clamp(bodyIdx, 0, 2));

    fields.FloatRange("friction", "Friction", rb.friction, 0.0f, 10.0f);
    fields.FloatRange("restitution", "Restitution", rb.restitution, 0.0f, 1.0f);

    if (rb.bodyType == BodyType::Dynamic) {
        fields.FloatRange("mass", "Mass", rb.mass, 0.01f, 100000.0f);
        fields.FloatRange("linearDamping", "Linear Damp", rb.linearDamping, 0.0f, 100.0f);
        fields.FloatRange("angularDamping", "Angular Damp", rb.angularDamping, 0.0f, 100.0f);
        fields.Bool("useGravity", "Use Gravity", rb.useGravity);
        if (rb.useGravity) {
            fields.FloatRange("gravityScale", "Gravity Scale", rb.gravityScale, -10.0f, 10.0f);
        }
        fields.Bool("continuousCollision", "CCD (Fast)", rb.continuousCollision);
        fields.Bool("freezePosX", "Freeze Pos X", rb.freezePosX);
        fields.Bool("freezePosY", "Freeze Pos Y", rb.freezePosY);
        fields.Bool("freezePosZ", "Freeze Pos Z", rb.freezePosZ);
        fields.Bool("freezeRotX", "Freeze Rot X", rb.freezeRotX);
        fields.Bool("freezeRotY", "Freeze Rot Y", rb.freezeRotY);
        fields.Bool("freezeRotZ", "Freeze Rot Z", rb.freezeRotZ);
    }
}

void ReflectComponent(FieldVisual& fields, ColliderComponent& collider) {
    static const char* kShapes[] = {"Box", "Sphere", "Capsule", "Convex Hull", "Static Mesh"};
    int shapeIdx = static_cast<int>(collider.type);
    fields.EnumField("type", "Shape", shapeIdx, kShapes, 5);
    collider.type = static_cast<ColliderType>(std::clamp(shapeIdx, 0, 4));

    fields.Bool("isTrigger", "Is Trigger", collider.isTrigger);

    int layer = static_cast<int>(collider.layer);
    fields.Int("layer", "Layer", layer);
    collider.layer = static_cast<std::uint32_t>(std::clamp(layer, 0, 31));

    Vector3 center = ToVector3(collider.center);
    fields.Vector3Field("center", "Center", center);
    collider.center = FromVector3(center);

    if (collider.type == ColliderType::Box) {
        fields.Bool("useMeshBounds", "Fit to Mesh", collider.useMeshBounds);
        if (!collider.useMeshBounds) {
            Vector3 size = ToVector3(collider.size);
            fields.Vector3Field("size", "Size", size);
            collider.size = glm::clamp(FromVector3(size), glm::vec3(0.001f), glm::vec3(10000.0f));
        }
    } else if (collider.type == ColliderType::Sphere) {
        fields.FloatRange("radius", "Radius", collider.radius, 0.01f, 1000.0f);
    } else if (collider.type == ColliderType::Capsule) {
        fields.FloatRange("radius", "Radius", collider.radius, 0.01f, 1000.0f);
        const float minH = std::max(0.02f, collider.radius * 2.0f + 0.02f);
        fields.FloatRange("height", "Height", collider.height, minH, 1000.0f);
    }
}

void ReflectComponent(FieldVisual& fields, ParticleSystemComponent& ps) {
    fields.Bool("playing", "Playing", ps.playing);
    fields.Bool("loop", "Loop", ps.loop);
    fields.FloatRange("emissionRate", "Rate / sec", ps.emissionRate, 0.0f, 2000.0f);
    fields.Int("maxParticles", "Max Particles", ps.maxParticles);
    ps.maxParticles = std::clamp(ps.maxParticles, 1, 10000);

    static const char* kShapes[] = {"Point", "Sphere", "Cone", "Box"};
    int shapeIdx = static_cast<int>(ps.shape);
    fields.EnumField("shape", "Shape", shapeIdx, kShapes, 4);
    ps.shape = static_cast<EmitterShape>(std::clamp(shapeIdx, 0, 3));

    if (ps.shape == EmitterShape::Sphere || ps.shape == EmitterShape::Cone) {
        fields.FloatRange("shapeRadius", "Radius", ps.shapeRadius, 0.0f, 50.0f);
    }
    if (ps.shape == EmitterShape::Cone) {
        fields.FloatRange("shapeAngleDegrees", "Cone Angle", ps.shapeAngleDegrees, 0.0f, 89.0f);
    }
    if (ps.shape == EmitterShape::Box) {
        Vector3 box = ToVector3(ps.shapeBoxExtents);
        fields.Vector3Field("shapeBoxExtents", "Box Size", box);
        ps.shapeBoxExtents = glm::clamp(FromVector3(box), glm::vec3(0.01f), glm::vec3(50.0f));
    }

    fields.FloatRange("startLifetimeMin", "Min Lifetime", ps.startLifetimeMin, 0.05f, 60.0f);
    fields.FloatRange("startLifetimeMax", "Max Lifetime", ps.startLifetimeMax, ps.startLifetimeMin, 60.0f);
    fields.FloatRange("startSpeedMin", "Min Speed", ps.startSpeedMin, 0.0f, 200.0f);
    fields.FloatRange("startSpeedMax", "Max Speed", ps.startSpeedMax, ps.startSpeedMin, 200.0f);
    fields.FloatRange("gravity", "Gravity", ps.gravity, -50.0f, 50.0f);
    fields.FloatRange("startSize", "Start Size", ps.startSize, 0.01f, 20.0f);
    fields.FloatRange("endSize", "End Size", ps.endSize, 0.01f, 20.0f);

    Color startCol = ToColor(ps.startColor);
    fields.ColorField("startColor", "Start Color", startCol);
    ps.startColor = ToVec4Color(startCol);

    Color endCol = ToColor(ps.endColor);
    fields.ColorField("endColor", "End Color", endCol);
    ps.endColor = ToVec4Color(endCol);

    fields.FloatRange("emissiveBoost", "HDR Glow", ps.emissiveBoost, 0.0f, 20.0f);
    fields.Bool("additiveBlend", "Additive", ps.additiveBlend);

    AssetReference texRef{ps.texture, AssetRefKind::Texture};
    fields.Asset("texture", "Texture", texRef);
    ps.texture = texRef.key;

    fields.Int("flipbookCols", "Flipbook Cols", ps.flipbookCols);
    fields.Int("flipbookRows", "Flipbook Rows", ps.flipbookRows);
    ps.flipbookCols = std::clamp(ps.flipbookCols, 1, 16);
    ps.flipbookRows = std::clamp(ps.flipbookRows, 1, 16);
}

void ReflectComponent(FieldVisual& fields, PlayerComponent& p) {
    fields.FloatRange("speed", "Speed", p.speed, 0.1f, 30.0f);
    p.walkSpeed = std::min(p.walkSpeed, p.speed);
    p.crouchSpeed = std::min(p.crouchSpeed, p.speed);
    fields.FloatRange("walkSpeed", "Walk (Shift)", p.walkSpeed, 0.1f, p.speed);
    fields.FloatRange("crouchSpeed", "Crouch (Ctrl)", p.crouchSpeed, 0.1f, p.speed);
    fields.FloatRange("jumpSpeed", "Jump", p.jumpSpeed, 0.0f, 20.0f);
    fields.FloatRange("sensitivity", "Sensitivity", p.sensitivity, 0.01f, 2.0f);

    fields.FloatRange("gravity", "Gravity", p.gravity, 1.0f, 60.0f);
    fields.FloatRange("groundAcceleration", "Ground Accel", p.groundAcceleration, 0.1f, 100.0f);
    fields.FloatRange("airAcceleration", "Air Accel", p.airAcceleration, 0.0f, 100.0f);
    fields.FloatRange("airSpeedCap", "Air Speed Cap", p.airSpeedCap, 0.0f, 30.0f);
    fields.FloatRange("friction", "Friction", p.friction, 0.0f, 30.0f);
    fields.FloatRange("stopSpeed", "Stop Speed", p.stopSpeed, 0.0f, 10.0f);
    fields.FloatRange("stepHeight", "Max Step", p.stepHeight, 0.0f, 0.7f);
    fields.FloatRange("maxSlope", "Max Slope", p.maxSlope, 0.0f, 80.0f);

    fields.FloatRange("radius", "Radius", p.radius, 0.1f, 0.49f);
    const float minHeight = 2.0f * p.radius + 0.02f;
    p.height = std::max(p.height, minHeight);
    fields.FloatRange("height", "Height", p.height, minHeight, 4.0f);
    p.crouchHeight = std::clamp(p.crouchHeight, minHeight, p.height);
    fields.FloatRange("crouchHeight", "Crouch Height", p.crouchHeight, minHeight, p.height);
    p.eyeHeight = std::min(p.eyeHeight, p.height - 0.05f);
    p.crouchEyeHeight = std::min(p.crouchEyeHeight, p.crouchHeight - 0.05f);
    fields.FloatRange("eyeHeight", "Eye Height", p.eyeHeight, 0.1f, p.height - 0.05f);
    fields.FloatRange("crouchEyeHeight", "Crouch Eyes", p.crouchEyeHeight, 0.1f, p.crouchHeight - 0.05f);
}

void ReflectComponent(FieldVisual& fields, SkinnedMeshRendererComponent& sm) {
    AssetReference modelRef{sm.modelAsset, AssetRefKind::Mesh};
    fields.Asset("modelAsset", "glTF Asset", modelRef);
    sm.modelAsset = modelRef.key;

    AssetReference texRef{sm.texture, AssetRefKind::Texture};
    fields.Asset("texture", "Texture", texRef);
    sm.texture = texRef.key;

    Color col = ToColor(sm.color);
    fields.ColorField("color", "Color", col);
    sm.color = ToVec4Color(col);
}

void ReflectComponent(FieldVisual& fields, LightProbeGroupComponent& lp) {
    int gx = lp.gridSize.x;
    int gy = lp.gridSize.y;
    int gz = lp.gridSize.z;
    fields.Int("gridX", "Grid X", gx);
    fields.Int("gridY", "Grid Y", gy);
    fields.Int("gridZ", "Grid Z", gz);
    lp.gridSize = glm::clamp(glm::ivec3(gx, gy, gz), glm::ivec3(1), glm::ivec3(16));

    Vector3 spacing = ToVector3(lp.spacing);
    fields.Vector3Field("spacing", "Spacing", spacing);
    lp.spacing = glm::clamp(FromVector3(spacing), glm::vec3(0.5f), glm::vec3(50.0f));
}

void ReflectComponent(FieldVisual& fields, AudioListenerComponent& listener) {
    fields.FloatRange("masterGain", "Master Gain", listener.masterGain, 0.0f, 2.0f);
}

void ReflectComponent(FieldVisual& fields, AudioSourceComponent& src) {
    AssetReference clipRef{src.clip, AssetRefKind::Audio};
    fields.Asset("clip", "Audio Clip", clipRef);
    src.clip = clipRef.key;

    static const char* kBuses[] = {"Master", "SFX", "Music", "Voice"};
    int busIdx = static_cast<int>(src.bus);
    fields.EnumField("bus", "Bus", busIdx, kBuses, 4);
    src.bus = static_cast<AudioBus>(std::clamp(busIdx, 0, 3));

    static const char* kModes[] = {"Memory (SFX)", "Stream (Music)"};
    int modeIdx = static_cast<int>(src.loadMode);
    fields.EnumField("loadMode", "Load Mode", modeIdx, kModes, 2);
    src.loadMode = static_cast<AudioLoadMode>(std::clamp(modeIdx, 0, 1));

    fields.FloatRange("volume", "Volume", src.volume, 0.0f, 2.0f);
    fields.FloatRange("pitch", "Pitch", src.pitch, 0.1f, 4.0f);
    fields.Bool("loop", "Loop", src.loop);
    fields.Bool("playOnAwake", "Play On Awake", src.playOnAwake);

    fields.FloatRange("spatialBlend", "Spatial (2D-3D)", src.spatialBlend, 0.0f, 1.0f);
    if (src.spatialBlend > 0.001f) {
        fields.FloatRange("minDistance", "Min Distance", src.minDistance, 0.01f, 1000.0f);
        const float minMax = src.minDistance + 0.01f;
        fields.FloatRange("maxDistance", "Max Distance", src.maxDistance, minMax, 10000.0f);

        static const char* kRolloffs[] = {"Inverse", "Linear", "Exponential"};
        int rollIdx = static_cast<int>(src.rolloff);
        fields.EnumField("rolloff", "Rolloff", rollIdx, kRolloffs, 3);
        src.rolloff = static_cast<AudioRolloff>(std::clamp(rollIdx, 0, 2));
    }
}

void FieldCaptureVisitor::Int(const char* key, const char* label, int& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::Float(const char* key, const char* label, float& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) {
    (void)label;
    (void)minValue;
    (void)maxValue;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::Bool(const char* key, const char* label, bool& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::String(const char* key, const char* label, std::string& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::Vector2Field(const char* key, const char* label, Vector2& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::Vector3Field(const char* key, const char* label, Vector3& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::ColorField(const char* key, const char* label, Color& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) {
    (void)label;
    (void)options;
    (void)optionCount;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::Object(const char* key, const char* label, GameObjectReference& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

void FieldCaptureVisitor::Asset(const char* key, const char* label, AssetReference& value) {
    (void)label;
    if (key != nullptr) captured[key] = value;
}

FieldApplySingleVisitor::FieldApplySingleVisitor(const std::string& targetKey, const ScriptFieldValue& newValue)
    : keyFilter(targetKey), valueToApply(newValue) {}

void FieldApplySingleVisitor::Int(const char* key, const char* label, int& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<int>(valueToApply)) {
        value = std::get<int>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::Float(const char* key, const char* label, float& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<float>(valueToApply)) {
        value = std::get<float>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<float>(valueToApply)) {
        const float incoming = std::get<float>(valueToApply);
        value = (minValue <= maxValue) ? std::clamp(incoming, minValue, maxValue) : incoming;
        applied = true;
    }
}

void FieldApplySingleVisitor::Bool(const char* key, const char* label, bool& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<bool>(valueToApply)) {
        value = std::get<bool>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::String(const char* key, const char* label, std::string& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<std::string>(valueToApply)) {
        value = std::get<std::string>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::Vector2Field(const char* key, const char* label, Vector2& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<Vector2>(valueToApply)) {
        value = std::get<Vector2>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::Vector3Field(const char* key, const char* label, Vector3& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<Vector3>(valueToApply)) {
        value = std::get<Vector3>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::ColorField(const char* key, const char* label, Color& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<Color>(valueToApply)) {
        value = std::get<Color>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) {
    (void)label;
    (void)options;
    if (key != nullptr && keyFilter == key && std::holds_alternative<int>(valueToApply)) {
        const int incoming = std::get<int>(valueToApply);
        value = (optionCount > 0) ? std::clamp(incoming, 0, optionCount - 1) : incoming;
        applied = true;
    }
}

void FieldApplySingleVisitor::Object(const char* key, const char* label, GameObjectReference& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<GameObjectReference>(valueToApply)) {
        value = std::get<GameObjectReference>(valueToApply);
        applied = true;
    }
}

void FieldApplySingleVisitor::Asset(const char* key, const char* label, AssetReference& value) {
    (void)label;
    if (key != nullptr && keyFilter == key && std::holds_alternative<AssetReference>(valueToApply)) {
        value.key = std::get<AssetReference>(valueToApply).key;
        applied = true;
    }
}

FieldApplyMapVisitor::FieldApplyMapVisitor(const ScriptFieldMap& sourceMap) : mapPtr(&sourceMap) {}

void FieldApplyMapVisitor::Int(const char* key, const char* label, int& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<int>(it->second)) value = std::get<int>(it->second);
}

void FieldApplyMapVisitor::Float(const char* key, const char* label, float& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<float>(it->second)) value = std::get<float>(it->second);
}

void FieldApplyMapVisitor::FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<float>(it->second)) {
        const float incoming = std::get<float>(it->second);
        value = (minValue <= maxValue) ? std::clamp(incoming, minValue, maxValue) : incoming;
    }
}

void FieldApplyMapVisitor::Bool(const char* key, const char* label, bool& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<bool>(it->second)) value = std::get<bool>(it->second);
}

void FieldApplyMapVisitor::String(const char* key, const char* label, std::string& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<std::string>(it->second)) value = std::get<std::string>(it->second);
}

void FieldApplyMapVisitor::Vector2Field(const char* key, const char* label, Vector2& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<Vector2>(it->second)) value = std::get<Vector2>(it->second);
}

void FieldApplyMapVisitor::Vector3Field(const char* key, const char* label, Vector3& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<Vector3>(it->second)) value = std::get<Vector3>(it->second);
}

void FieldApplyMapVisitor::ColorField(const char* key, const char* label, Color& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<Color>(it->second)) value = std::get<Color>(it->second);
}

void FieldApplyMapVisitor::EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) {
    (void)label;
    (void)options;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<int>(it->second)) {
        const int incoming = std::get<int>(it->second);
        value = (optionCount > 0) ? std::clamp(incoming, 0, optionCount - 1) : incoming;
    }
}

void FieldApplyMapVisitor::Object(const char* key, const char* label, GameObjectReference& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<GameObjectReference>(it->second)) value = std::get<GameObjectReference>(it->second);
}

void FieldApplyMapVisitor::Asset(const char* key, const char* label, AssetReference& value) {
    (void)label;
    if (mapPtr == nullptr || key == nullptr) return;
    const ScriptFieldMap::const_iterator it = mapPtr->find(key);
    if (it != mapPtr->end() && std::holds_alternative<AssetReference>(it->second)) {
        value.key = std::get<AssetReference>(it->second).key;
    }
}
