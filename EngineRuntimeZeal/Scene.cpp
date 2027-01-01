#include "ZealConstants.h"
#include "Scene.h"
#include "EngineAPI.h"
#include "Platform.h"
#include "NavMeshSerialization.h"
#include "PrefabSerialization.h"
#include "UISerialization.h"

#include <json.hpp>
#include <gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <unordered_set>

using Json = nlohmann::json;

namespace {

constexpr uint32_t kIdLocalMask = 0x000FFFFFu; // 20 bits (~1M objects per peer namespace)
constexpr uint32_t kIdNamespaceShift = 20u;
constexpr uint32_t kMaxIdNamespace = 0x0FFEu;  // 4094 distinct collab peer namespaces

Json Vec(const glm::vec3& v)
{
    return Json::array({ v.x, v.y, v.z });
}

glm::vec3 ReadVec(const Json& j)
{
    if (!j.is_array() || j.size() != 3)
    {
        throw std::runtime_error("Invalid vector.");
    }

    const glm::vec3 v(
        j.at(0).get<float>(),
        j.at(1).get<float>(),
        j.at(2).get<float>()
    );

    for (int i = 0; i < 3; ++i)
    {
        if (!std::isfinite(v[i]))
        {
            throw std::runtime_error("Value must be finite.");
        }
    }

    return v;
}

float Number(const Json& j, const char* key, float fallback, float minimum, float maximum)
{
    const float value = j.value(key, fallback);
    if (!std::isfinite(value) || value < minimum || value > maximum)
    {
        throw std::runtime_error(std::string("Value out of range: ") + key);
    }

    return value;
}

uint32_t Id(const Json& j, const char* key)
{
    if (!j.contains(key))
    {
        return 0;
    }

    const Json& value = j.at(key);
    if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<int64_t>() < 0))
    {
        throw std::runtime_error("Invalid ID.");
    }

    const uint64_t id = value.get<uint64_t>();
    if (id >= std::numeric_limits<uint32_t>::max())
    {
        throw std::runtime_error("ID out of range.");
    }

    return static_cast<uint32_t>(id);
}

// Pack a script field value into tagged JSON
Json EncodeFieldValue(const ScriptFieldValue& value)
{
    if (std::holds_alternative<int>(value))
    {
        return { { "type", "int" }, { "value", std::get<int>(value) } };
    }
    if (std::holds_alternative<float>(value))
    {
        return { { "type", "float" }, { "value", std::get<float>(value) } };
    }
    if (std::holds_alternative<bool>(value))
    {
        return { { "type", "bool" }, { "value", std::get<bool>(value) } };
    }
    if (std::holds_alternative<std::string>(value))
    {
        return { { "type", "string" }, { "value", std::get<std::string>(value) } };
    }
    if (std::holds_alternative<Vector2>(value))
    {
        const Vector2& v = std::get<Vector2>(value);
        return { { "type", "vec2" }, { "value", Json::array({ v.x, v.y }) } };
    }
    if (std::holds_alternative<Vector3>(value))
    {
        const Vector3& v = std::get<Vector3>(value);
        return { { "type", "vec3" }, { "value", Json::array({ v.x, v.y, v.z }) } };
    }
    if (std::holds_alternative<Color>(value))
    {
        const Color& c = std::get<Color>(value);
        return { { "type", "color" }, { "value", Json::array({ c.r, c.g, c.b, c.a }) } };
    }
    if (std::holds_alternative<GameObjectReference>(value))
    {
        const GameObjectReference& ref = std::get<GameObjectReference>(value);
        return { { "type", "object" }, { "value", ref.id } };
    }

    const AssetReference& asset = std::get<AssetReference>(value);
    return {
        { "type", "asset" },
        { "value", asset.key },
        { "kind", static_cast<int>(asset.kind) }
    };
}

// Unpack a tagged JSON object into a ScriptFieldValue
ScriptFieldValue DecodeFieldValue(const Json& item)
{
    const std::string type = item.at("type").get<std::string>();
    const Json& raw = item.at("value");

    if (type == "int") return raw.get<int>();
    if (type == "float") return raw.get<float>();
    if (type == "bool") return raw.get<bool>();
    if (type == "string") return raw.get<std::string>();
    if (type == "vec2")
    {
        return Vector2(raw.at(0).get<float>(), raw.at(1).get<float>());
    }
    if (type == "vec3")
    {
        return Vector3(raw.at(0).get<float>(), raw.at(1).get<float>(), raw.at(2).get<float>());
    }
    if (type == "color")
    {
        Color c;
        c.r = raw.at(0).get<float>();
        c.g = raw.at(1).get<float>();
        c.b = raw.at(2).get<float>();
        c.a = raw.at(3).get<float>();
        return c;
    }
    if (type == "object")
    {
        GameObjectReference ref;
        ref.id = raw.get<uint32_t>();
        return ref;
    }
    if (type == "asset")
    {
        AssetReference asset;
        asset.key = raw.get<std::string>();
        asset.kind = static_cast<AssetRefKind>(item.value("kind", 0));
        return asset;
    }

    throw std::runtime_error("Unknown script field type: " + type);
}

Json Encode(const GameObject& o)
{
    Json data = {
        { "id", o.id },
        { "parent", o.parent },
        { "name", o.name },
        { "tag", o.tag },
        { "mesh", o.mesh },
        { "texture", o.texture },
        { "materials", o.materials},
        { "visible", o.visible },
        { "meshVisible", o.meshVisible },
        { "includeInNavMesh", o.includeInNavMesh },
        { "doubleSided", o.doubleSided },
        { "alphaCutoff", o.alphaCutoff },
        { "emission", o.emission },
        { "color", { o.color.r, o.color.g, o.color.b, o.color.a } },
        { "transform", {
            { "position", Vec(o.transform.position) },
            { "rotation", Vec(o.transform.rotation) },
            { "scale", Vec(o.transform.scale) }
        }}
    };

    if (o.timeChannel != 0)
    {
        data["timeChannel"] = o.timeChannel;
    }
    if (std::fabs(o.timeScale - 1.0f) > 0.0001f)
    {
        data["timeScale"] = o.timeScale;
    }

    if (!o.scripts.empty())
    {
        data["scripts"] = o.scripts;
    }

    if (!o.scriptFloats.empty())
    {
        data["scriptFloats"] = o.scriptFloats;
    }

    if (!o.scriptObjects.empty())
    {
        data["scriptObjects"] = o.scriptObjects;
    }

    if (!o.scriptFields.empty())
    {
        Json scriptsJson = Json::object();
        for (const std::pair<const std::string, ScriptFieldMap>& scriptEntry : o.scriptFields)
        {
            Json fieldsJson = Json::object();
            for (const std::pair<const std::string, ScriptFieldValue>& fieldEntry : scriptEntry.second)
            {
                fieldsJson[fieldEntry.first] = EncodeFieldValue(fieldEntry.second);
            }
            if (!fieldsJson.empty())
            {
                scriptsJson[scriptEntry.first] = fieldsJson;
            }
        }
        if (!scriptsJson.empty())
        {
            data["scriptFields"] = scriptsJson;
        }
    }

    if (o.light)
    {
        const LightComponent& l = *o.light;
        const char* type = "point";
        if (l.type == LightType::Directional)
        {
            type = "directional";
        }
        else if (l.type == LightType::Spot)
        {
            type = "spot";
        }

        data["light"] = {
            { "type", type },
            { "color", Vec(l.color) },
            { "intensity", l.intensity },
            { "range", l.range },
            { "innerAngle", l.innerAngle },
            { "outerAngle", l.outerAngle },
            { "enabled", l.enabled },
            { "followCamera", l.followCamera }
        };
    }

    if (o.camera)
    {
        const CameraComponent& c = *o.camera;
        data["camera"] = {
            { "enabled", c.enabled },
            { "main", c.main },
            { "fov", c.fov },
            { "near", c.nearPlane },
            { "far", c.farPlane },
            { "moveSpeed", c.moveSpeed },
            { "usePhysicalLens", c.usePhysicalLens },
            { "focalLengthMm", c.focalLengthMm },
            { "sensorHeightMm", c.sensorHeightMm }
        };
    }

    if (o.collider)
    {
        const ColliderComponent& c = *o.collider;
        const char* type = "box";
        if (c.type == ColliderType::Sphere) type = "sphere";
        else if (c.type == ColliderType::Capsule) type = "capsule";
        else if (c.type == ColliderType::ConvexHull) type = "convex";
        else if (c.type == ColliderType::Mesh) type = "mesh";

        data["collider"] = {
            { "type", type },
            { "enabled", c.enabled },
            { "useMeshBounds", c.useMeshBounds },
            { "isTrigger", c.isTrigger },
            { "center", Vec(c.center) },
            { "size", Vec(c.size) },
            { "radius", c.radius },
            { "height", c.height },
            { "layer", c.layer },
            { "layerMask", c.layerMask }
        };
    }

    if (o.characterController)
    {
        const CharacterControllerComponent& cc = *o.characterController;
        data["characterController"] = {
            { "enabled", cc.enabled },
            { "radius", cc.radius },
            { "height", cc.height },
            { "minHeight", cc.minHeight },
            { "slopeLimit", cc.slopeLimit },
            { "stepOffset", cc.stepOffset },
            { "stickToFloorDistance", cc.stickToFloorDistance },
            { "skinWidth", cc.skinWidth },
            { "mass", cc.mass },
            { "maxPushStrength", cc.maxPushStrength },
            { "gravityScale", cc.gravityScale },
            { "useGravity", cc.useGravity },
            { "enableInnerBody", cc.enableInnerBody },
            { "enhancedInternalEdgeRemoval", cc.enhancedInternalEdgeRemoval },
            { "center", Vec(cc.center) },
            { "layer", cc.layer },
            { "layerMask", cc.layerMask }
        };
    }

    if (o.player)
    {
        const PlayerComponent& p = *o.player;
        data["player"] = {
            { "enabled", p.enabled },
            { "radius", p.radius },
            { "height", p.height },
            { "crouchHeight", p.crouchHeight },
            { "eyeHeight", p.eyeHeight },
            { "crouchEyeHeight", p.crouchEyeHeight },
            { "speed", p.speed },
            { "walkSpeed", p.walkSpeed },
            { "crouchSpeed", p.crouchSpeed },
            { "groundAcceleration", p.groundAcceleration },
            { "airAcceleration", p.airAcceleration },
            { "airSpeedCap", p.airSpeedCap },
            { "friction", p.friction },
            { "stopSpeed", p.stopSpeed },
            { "gravity", p.gravity },
            { "jumpSpeed", p.jumpSpeed },
            { "stepHeight", p.stepHeight },
            { "maxSlope", p.maxSlope },
            { "sensitivity", p.sensitivity }
        };
    }

    if (o.rigidBody)
    {
        const RigidBodyComponent& rb = *o.rigidBody;
        const char* bodyTypeStr = "dynamic";
        if (rb.bodyType == BodyType::Static) bodyTypeStr = "static";
        else if (rb.bodyType == BodyType::Kinematic) bodyTypeStr = "kinematic";

        data["rigidbody"] = {
            { "bodyType", bodyTypeStr },
            { "enabled", rb.enabled },
            { "mass", rb.mass },
            { "linearDamping", rb.linearDamping },
            { "angularDamping", rb.angularDamping },
            { "gravityScale", rb.gravityScale },
            { "friction", rb.friction },
            { "restitution", rb.restitution },
            { "useGravity", rb.useGravity },
            { "continuousCollision", rb.continuousCollision },
            { "freezePosX", rb.freezePosX },
            { "freezePosY", rb.freezePosY },
            { "freezePosZ", rb.freezePosZ },
            { "freezeRotX", rb.freezeRotX },
            { "freezeRotY", rb.freezeRotY },
            { "freezeRotZ", rb.freezeRotZ }
        };
    }

    if (o.joint)
    {
        const JointComponent& jt = *o.joint;
        const char* jtTypeStr = "fixed";
        switch (jt.type)
        {
        case JointType::Fixed:    jtTypeStr = "fixed"; break;
        case JointType::Hinge:    jtTypeStr = "hinge"; break;
        case JointType::Slider:   jtTypeStr = "slider"; break;
        case JointType::Distance: jtTypeStr = "distance"; break;
        case JointType::Cone:     jtTypeStr = "cone"; break;
        }
        data["joint"] = {
            { "enabled", jt.enabled },
            { "type", jtTypeStr },
            { "connectedBodyId", jt.connectedBodyId },
            { "anchor", { jt.anchor.x, jt.anchor.y, jt.anchor.z } },
            { "connectedAnchor", { jt.connectedAnchor.x, jt.connectedAnchor.y, jt.connectedAnchor.z } },
            { "autoConfigureConnectedAnchor", jt.autoConfigureConnectedAnchor },
            { "axis", { jt.axis.x, jt.axis.y, jt.axis.z } },
            { "secondaryAxis", { jt.secondaryAxis.x, jt.secondaryAxis.y, jt.secondaryAxis.z } },
            { "useLimits", jt.useLimits },
            { "limitMin", jt.limitMin },
            { "limitMax", jt.limitMax },
            { "useSpring", jt.useSpring },
            { "springFrequency", jt.springFrequency },
            { "springDamping", jt.springDamping },
            { "useMotor", jt.useMotor },
            { "motorTargetVelocity", jt.motorTargetVelocity },
            { "motorMaxForce", jt.motorMaxForce },
            { "breakForce", jt.breakForce },
            { "collideConnected", jt.collideConnected }
        };
    }

    if (o.destructible)
    {
        const DestructibleComponent& ds = *o.destructible;
        data["destructible"] = {
            { "enabled", ds.enabled },
            { "anchor", ds.anchor },
            { "chunks", ds.chunks },
            { "seed", ds.seed },
            { "density", ds.density },
            { "internalStrength", ds.internalStrength },
            { "impactThreshold", ds.impactThreshold },
            { "forceMultiplier", ds.forceMultiplier },
            { "fractureToughness", ds.fractureToughness },
            { "colliderShrink", ds.colliderShrink },
            { "maxTimerDestruction", ds.maxTimerDestruction },
            { "insideMaterial", ds.insideMaterial },
            { "outsideMaterial", ds.outsideMaterial },
            { "bakedAsset", ds.bakedAsset },
            { "inheritTimeScale", ds.inheritTimeScale },
            { "debrisCollideWithDebris", ds.debrisCollideWithDebris }
        };
    }

    if (o.cloth)
    {
        const ClothComponent& cl = *o.cloth;
        const char* pinStr = "topY";
        if (cl.pinningType == ClothPinningMethod::None) pinStr = "none";
        else if (cl.pinningType == ClothPinningMethod::CustomIndices) pinStr = "custom";
        data["cloth"] = {
            { "enabled", cl.enabled },
            { "gridCols", cl.gridCols },
            { "gridRows", cl.gridRows },
            { "planeSize", { cl.planeSize.x, cl.planeSize.y } },
            { "mass", cl.mass },
            { "gravity", Vec(cl.gravity) },
            { "damping", cl.damping },
            { "stretchDamping", cl.stretchDamping },
            { "solverIterations", cl.solverIterations },
            { "substeps", cl.substeps },
            { "stiffnessFactor", cl.stiffnessFactor },
            { "maxStretchPercent", cl.maxStretchPercent },
            { "wind", Vec(cl.wind) },
            { "windTurbulence", cl.windTurbulence },
            { "pinningType", pinStr },
            { "topVerticesPinPercentage", cl.topVerticesPinPercentage },
            { "customFixedVertexIndices", cl.customFixedVertexIndices },
            { "collideWithScene", cl.collideWithScene },
            { "collisionOffset", cl.collisionOffset },
            { "collisionLayerMask", cl.collisionLayerMask },
            { "allowTearing", cl.allowTearing },
            { "tearStretchRatio", cl.tearStretchRatio },
            { "minTearExtension", cl.minTearExtension },
            { "maxTears", cl.maxTears }
        };
    }

    if (o.cameraBrain)
    {
        const CameraBrainComponent& br = *o.cameraBrain;
        Json overrides = Json::array();
        for (const CameraBlendOverride& ov : br.customBlends)
        {
            overrides.push_back({
                { "fromName", ov.fromName },
                { "toName", ov.toName },
                { "style", static_cast<int>(ov.blend.style) },
                { "duration", ov.blend.duration }
            });
        }
        data["cameraBrain"] = {
            { "enabled", br.enabled },
            { "defaultBlendStyle", static_cast<int>(br.defaultBlend.style) },
            { "defaultBlendDuration", br.defaultBlend.duration },
            { "ignoreTimeScale", br.ignoreTimeScale },
            { "customBlends", std::move(overrides) }
        };
    }

    if (o.virtualCamera)
    {
        const VirtualCameraComponent& vc = *o.virtualCamera;
        data["virtualCamera"] = {
            { "enabled", vc.enabled },
            { "priority", vc.priority },
            { "followTargetId", vc.followTargetId },
            { "lookAtTargetId", vc.lookAtTargetId },
            { "timeChannel", vc.timeChannel },
            { "fov", vc.fov },
            { "usePhysicalLens", vc.usePhysicalLens },
            { "focalLengthMm", vc.focalLengthMm },
            { "sensorHeightMm", vc.sensorHeightMm },
            { "nearPlane", vc.nearPlane },
            { "farPlane", vc.farPlane },
            { "dutchRoll", vc.dutchRoll },
            { "focusDistance", vc.focusDistance },
            { "aperture", vc.aperture },
            { "bodyMode", static_cast<int>(vc.bodyMode) },
            { "bindingMode", static_cast<int>(vc.bindingMode) },
            { "followOffset", Vec(vc.followOffset) },
            { "followDamping", Vec(vc.followDamping) },
            { "cameraDistance", vc.cameraDistance },
            { "useInputAxis", vc.useInputAxis },
            { "orbitalRadius", vc.orbitalRadius },
            { "orbitalYaw", vc.orbitalYaw },
            { "orbitalPitch", vc.orbitalPitch },
            { "minPitch", vc.minPitch },
            { "maxPitch", vc.maxPitch },
            { "yawSpeed", vc.yawSpeed },
            { "pitchSpeed", vc.pitchSpeed },
            { "invertY", vc.invertY },
            { "recenterToTargetHeading", vc.recenterToTargetHeading },
            { "recenterWaitTime", vc.recenterWaitTime },
            { "recenterTime", vc.recenterTime },
            { "dollyTrackId", vc.dollyTrackId },
            { "pathPosition", vc.pathPosition },
            { "autoDolly", vc.autoDolly },
            { "autoDollyOffset", vc.autoDollyOffset },
            { "aimMode", static_cast<int>(vc.aimMode) },
            { "trackedObjectOffset", Vec(vc.trackedObjectOffset) },
            { "horizontalDamping", vc.horizontalDamping },
            { "verticalDamping", vc.verticalDamping },
            { "screenX", vc.screenX },
            { "screenY", vc.screenY },
            { "deadZoneWidth", vc.deadZoneWidth },
            { "deadZoneHeight", vc.deadZoneHeight },
            { "softZoneWidth", vc.softZoneWidth },
            { "softZoneHeight", vc.softZoneHeight },
            { "lookaheadTime", vc.lookaheadTime },
            { "lookaheadSmoothing", vc.lookaheadSmoothing },
            { "lookaheadIgnoreY", vc.lookaheadIgnoreY },
            { "lockOnTargetId", vc.lockOnTargetId },
            { "lockOnBlendWeight", vc.lockOnBlendWeight },
            { "lockOnShoulderOffset", Vec(vc.lockOnShoulderOffset) },
            { "lockOnMaxDistance", vc.lockOnMaxDistance },
            { "lockOnDamping", vc.lockOnDamping },
            { "autoFrameTargetGroup", vc.autoFrameTargetGroup },
            { "groupFramingSize", vc.groupFramingSize },
            { "groupMinFov", vc.groupMinFov },
            { "groupMaxFov", vc.groupMaxFov },
            { "groupMinDistance", vc.groupMinDistance },
            { "groupMaxDistance", vc.groupMaxDistance },
            { "avoidObstacles", vc.avoidObstacles },
            { "collisionRadius", vc.collisionRadius },
            { "collisionBuffer", vc.collisionBuffer },
            { "minCollisionDistance", vc.minCollisionDistance },
            { "collisionDampingIn", vc.collisionDampingIn },
            { "collisionDampingOut", vc.collisionDampingOut },
            { "collisionLayerMask", vc.collisionLayerMask },
            { "dynamicFovEnabled", vc.dynamicFovEnabled },
            { "dynamicFovMaxAdd", vc.dynamicFovMaxAdd },
            { "dynamicFovReferenceSpeed", vc.dynamicFovReferenceSpeed },
            { "dynamicFovDamping", vc.dynamicFovDamping },
            { "noisePreset", static_cast<int>(vc.noisePreset) },
            { "noiseAmplitude", vc.noiseAmplitude },
            { "noiseFrequency", vc.noiseFrequency },
            { "receiveImpulses", vc.receiveImpulses }
        };
    }

    if (o.cameraTargetGroup)
    {
        const CameraTargetGroupComponent& tg = *o.cameraTargetGroup;
        Json membersArr = Json::array();
        for (const CameraTargetGroupMember& m : tg.members)
        {
            membersArr.push_back({
                { "targetId", m.targetId },
                { "weight", m.weight },
                { "radius", m.radius }
            });
        }
        data["cameraTargetGroup"] = {
            { "enabled", tg.enabled },
            { "members", std::move(membersArr) }
        };
    }

    if (o.cameraDollyTrack)
    {
        const CameraDollyTrackComponent& dt = *o.cameraDollyTrack;
        Json pts = Json::array();
        for (const glm::vec3& p : dt.waypoints)
        {
            pts.push_back(Vec(p));
        }
        data["cameraDollyTrack"] = {
            { "enabled", dt.enabled },
            { "looped", dt.looped },
            { "waypoints", std::move(pts) }
        };
    }

    if (o.skinnedMesh)
    {
        const SkinnedMeshRendererComponent& sm = *o.skinnedMesh;
        Json smJson = {
            { "enabled", sm.enabled },
            { "modelAsset", sm.modelAsset },
            { "texture", sm.texture },
            { "color", { sm.color.r, sm.color.g, sm.color.b, sm.color.a } }
        };
        if (!sm.materials.empty())
        {
            smJson["materials"] = sm.materials;
        }
        data["skinnedMesh"] = std::move(smJson);
    }

    if (o.animator)
    {
        const AnimatorComponent& anim = *o.animator;
        Json eventsArr = Json::array();
        for (const AnimatorClipEvent& ev : anim.events)
        {
            eventsArr.push_back({
                { "clipName", ev.clipName },
                { "time", ev.time },
                { "name", ev.name }
            });
        }
        data["animator"] = {
            { "enabled", anim.enabled },
            { "playing", anim.playing },
            { "loop", anim.loop },
            { "speed", anim.speed },
            { "currentTime", anim.currentTime },
            { "defaultCrossFade", anim.defaultCrossFade },
            { "clipName", anim.clipName },
            { "animationAsset", anim.animationAsset }, { "clipOverrides", anim.clipOverrides },
            { "timeChannel", anim.timeChannel },
            { "events", std::move(eventsArr) }
        };
    }

    if (o.decal)
    {
        const DecalComponent& dc = *o.decal;
        data["decal"] = {
            { "enabled", dc.enabled },
            { "texture", dc.texture },
            { "color", { dc.color.r, dc.color.g, dc.color.b, dc.color.a } },
            { "opacity", dc.opacity },
            { "normalAngleFade", dc.normalAngleFade },
            { "sortOrder", dc.sortOrder }
        };
    }

    if (o.lightProbeGroup)
    {
        const LightProbeGroupComponent& lp = *o.lightProbeGroup;
        Json shArr = Json::array();
        for (int i = 0; i < 9; ++i)
        {
            const glm::vec3& c = lp.bakedIrradiance.coeff[static_cast<std::size_t>(i)];
            shArr.push_back({ c.r, c.g, c.b });
        }
        data["lightProbeGroup"] = {
            { "enabled", lp.enabled },
            { "gridSize", { lp.gridSize.x, lp.gridSize.y, lp.gridSize.z } },
            { "spacing", Vec(lp.spacing) },
            { "baked", lp.baked },
            { "sh", shArr }
        };
    }

    if (o.particleSystem)
    {
        const ParticleSystemComponent& ps = *o.particleSystem;
        Json burstsArr = Json::array();
        for (const ParticleBurst& b : ps.bursts)
            burstsArr.push_back({ { "time", b.time }, { "count", b.count } });
        data["particleSystem"] = {
            { "enabled", ps.enabled },
            { "playing", ps.playing },
            { "loop", ps.loop },
            { "duration", ps.duration },
            { "maxParticles", ps.maxParticles },
            { "emissionRate", ps.emissionRate },
            { "bursts", burstsArr },
            { "shape", EmitterShapeToString(ps.shape) },
            { "shapeRadius", ps.shapeRadius },
            { "shapeAngleDegrees", ps.shapeAngleDegrees },
            { "shapeBoxExtents", Vec(ps.shapeBoxExtents) },
            { "startLifetimeMin", ps.startLifetimeMin },
            { "startLifetimeMax", ps.startLifetimeMax },
            { "startSpeedMin", ps.startSpeedMin },
            { "startSpeedMax", ps.startSpeedMax },
            { "gravity", ps.gravity },
            { "startSize", ps.startSize },
            { "endSize", ps.endSize },
            { "startColor", { ps.startColor.r, ps.startColor.g, ps.startColor.b, ps.startColor.a } },
            { "endColor", { ps.endColor.r, ps.endColor.g, ps.endColor.b, ps.endColor.a } },
            { "emissiveBoost", ps.emissiveBoost },
            { "texture", ps.texture },
            { "flipbookCols", ps.flipbookCols },
            { "flipbookRows", ps.flipbookRows },
            { "additiveBlend", ps.additiveBlend },
            { "timeChannel", ps.timeChannel }
        };
    }

    if (o.audioListener)
    {
        const AudioListenerComponent& al = *o.audioListener;
        data["audioListener"] = {
            { "enabled", al.enabled },
            { "masterGain", al.masterGain }
        };
    }

    if (o.audioSource)
    {
        const AudioSourceComponent& as = *o.audioSource;
        const char* busName = "SFX";
        if (as.bus == AudioBus::Master) busName = "Master";
        else if (as.bus == AudioBus::Music) busName = "Music";
        else if (as.bus == AudioBus::Voice) busName = "Voice";

        const char* rolloffName = "Inverse";
        if (as.rolloff == AudioRolloff::Linear) rolloffName = "Linear";
        else if (as.rolloff == AudioRolloff::Exponential) rolloffName = "Exponential";

        data["audioSource"] = {
            { "enabled", as.enabled },
            { "clip", as.clip },
            { "bus", busName },
            { "mixerGroup", as.mixerGroup },
            { "loadMode", as.loadMode == AudioLoadMode::Stream ? "Stream" : "Memory" },
            { "priority", as.priority },
            { "volume", as.volume },
            { "pitch", as.pitch },
            { "loop", as.loop },
            { "playOnAwake", as.playOnAwake },
            { "spatialBlend", as.spatialBlend },
            { "minDistance", as.minDistance },
            { "maxDistance", as.maxDistance },
            { "rolloff", rolloffName },
            { "occlusionEnabled", as.occlusionEnabled },
            { "occlusionLowPassHz", as.occlusionLowPassHz },
            { "occlusionVolumeScale", as.occlusionVolumeScale }
        };
    }

    EncodeUIComponents(o, data);
    EncodeNavMeshComponents(o, data);
    EncodePrefabData(o, data);

    if (o.csgGroup)
    {
        const CsgGroupComponent& cg = *o.csgGroup;
        Json opsArr = Json::array();
        for (const CsgBrush& b : cg.operations)
        {
            const char* opStr = "add";
            if (b.op == CsgOperation::Subtract) opStr = "subtract";
            else if (b.op == CsgOperation::Intersect) opStr = "intersect";

            const char* shapeStr = "box";
            if (b.shape == CsgShape::Wedge) shapeStr = "wedge";
            else if (b.shape == CsgShape::Stairs) shapeStr = "stairs";
            else if (b.shape == CsgShape::Prism) shapeStr = "prism";

            const char* depthStr = (b.depthMode == CsgCutDepthMode::Manual) ? "manual" : "through";

            Json faceMatsArr = Json::array();
            if (!b.faceMaterials.empty())
            {
                std::vector<int> faceKeys;
                faceKeys.reserve(b.faceMaterials.size());
                for (const std::pair<const int, CsgFaceMaterial>& kv : b.faceMaterials)
                {
                    faceKeys.push_back(kv.first);
                }
                std::sort(faceKeys.begin(), faceKeys.end());
                for (int faceIdx : faceKeys)
                {
                    const CsgFaceMaterial& fm = b.faceMaterials.at(faceIdx);
                    faceMatsArr.push_back({
                        { "face", faceIdx },
                        { "material", fm.material },
                        { "uvScale", Json::array({ fm.uvScale.x, fm.uvScale.y }) },
                        { "uvOffset", Json::array({ fm.uvOffset.x, fm.uvOffset.y }) },
                        { "uvRotationDeg", fm.uvRotationDeg }
                    });
                }
            }

            opsArr.push_back({
                { "brushId", b.brushId },
                { "name", b.name },
                { "op", opStr },
                { "shape", shapeStr },
                { "localTransform", {
                    { "position", Vec(b.localTransform.position) },
                    { "rotation", Vec(b.localTransform.rotation) },
                    { "scale", Vec(b.localTransform.scale) }
                }},
                { "size", Vec(b.size) },
                { "depthMode", depthStr },
                { "manualDepth", b.manualDepth },
                { "targetBrushId", b.targetBrushId },
                { "targetFaceIndex", b.targetFaceIndex },
                { "stairSteps", b.stairSteps },
                { "defaultMaterial", b.defaultMaterial },
                { "faceMaterials", std::move(faceMatsArr) }
            });
        }
        data["csgGroup"] = {
            { "version", cg.version },
            { "nextLocalBrushId", cg.nextLocalBrushId },
            { "operations", std::move(opsArr) }
        };
    }

    return data;
}

GameObject Decode(const Json& j)
{
    GameObject o;
    o.id = Id(j, "id");
    o.parent = Id(j, "parent");

    if (j.contains("scripts"))
    {
        o.scripts = j.at("scripts").get<std::vector<std::string>>();
    }

    if (j.contains("scriptFloats"))
    {
        j.at("scriptFloats").get_to(o.scriptFloats);
    }

    if (j.contains("scriptObjects"))
    {
        j.at("scriptObjects").get_to(o.scriptObjects);
    }

    if (j.contains("scriptFields"))
    {
        const Json& scriptsJson = j.at("scriptFields");
        for (Json::const_iterator scriptIt = scriptsJson.begin(); scriptIt != scriptsJson.end(); ++scriptIt)
        {
            ScriptFieldMap& fieldMap = o.scriptFields[scriptIt.key()];
            const Json& fieldsJson = scriptIt.value();
            for (Json::const_iterator fieldIt = fieldsJson.begin(); fieldIt != fieldsJson.end(); ++fieldIt)
            {
                fieldMap[fieldIt.key()] = DecodeFieldValue(fieldIt.value());
            }
        }
    }

    // Legacy fallback: copy old scriptFloats/scriptObjects into scriptFields
    for (const std::pair<const std::string, FloatFields>& scriptEntry : o.scriptFloats)
    {
        ScriptFieldMap& fieldMap = o.scriptFields[scriptEntry.first];
        for (const std::pair<const std::string, float>& fieldEntry : scriptEntry.second)
        {
            if (fieldMap.find(fieldEntry.first) == fieldMap.end())
            {
                fieldMap[fieldEntry.first] = fieldEntry.second;
            }
        }
    }
    for (const std::pair<const std::string, ObjectFields>& scriptEntry : o.scriptObjects)
    {
        ScriptFieldMap& fieldMap = o.scriptFields[scriptEntry.first];
        for (const std::pair<const std::string, std::uint32_t>& fieldEntry : scriptEntry.second)
        {
            if (fieldMap.find(fieldEntry.first) == fieldMap.end())
            {
                GameObjectReference ref;
                ref.id = fieldEntry.second;
                fieldMap[fieldEntry.first] = ref;
            }
        }
    }

    o.name = j.at("name").get<std::string>();
    o.tag = j.value("tag", std::string());
    o.mesh = j.value("mesh", std::string("builtin:cube"));
    o.texture = j.value("texture", std::string());

    if (j.contains("materials") && j["materials"].is_array())
        o.materials = j["materials"].get<std::vector<std::string>>();

    o.visible = j.value("visible", true);
    o.meshVisible = j.value("meshVisible", true);
    o.includeInNavMesh = j.value("includeInNavMesh", true);
    o.doubleSided = j.value("doubleSided", true);
    o.alphaCutoff = Number(j, "alphaCutoff", ZealConstants::GameObject::DefaultAlphaCutoff, ZealConstants::GameObject::MinAlphaCutoff, ZealConstants::GameObject::MaxAlphaCutoff);
    o.emission = Number(j, "emission", ZealConstants::GameObject::DefaultEmission, ZealConstants::GameObject::MinEmission, ZealConstants::GameObject::MaxEmission);
    o.timeChannel = j.value("timeChannel", std::uint32_t{0});
    o.timeScale = Number(j, "timeScale", ZealConstants::GameObject::DefaultTimeScale, ZealConstants::GameObject::MinTimeScale, ZealConstants::GameObject::MaxTimeScale);

    if (o.name.size() > 127 || o.tag.size() > 127 || o.mesh.size() > 1024 || o.texture.size() > 1024)
    {
        throw std::runtime_error("Name or path is too long.");
    }

    const Json& t = j.at("transform");
    o.transform.position = ReadVec(t.at("position"));
    o.transform.rotation = ReadVec(t.at("rotation"));
    o.transform.scale = ReadVec(t.at("scale"));

    for (int i = 0; i < 3; ++i)
    {
        if (o.transform.scale[i] < MinimumScale || o.transform.scale[i] > ZealConstants::Scene::MaxScale)
        {
            throw std::runtime_error("Scale is outside the allowed range.");
        }
    }

    const Json color = j.value("color", Json::array({ 1.0f, 1.0f, 1.0f, 1.0f }));
    if (!color.is_array() || color.size() != 4)
    {
        throw std::runtime_error("Invalid color.");
    }

    for (int i = 0; i < 4; ++i)
    {
        o.color[i] = color.at(i).get<float>();
        if (!std::isfinite(o.color[i]))
        {
            throw std::runtime_error("Color values must be finite.");
        }
        o.color[i] = std::clamp(o.color[i], 0.0f, 1.0f);
    }

    if (j.contains("light"))
    {
        const Json& data = j.at("light");
        LightComponent light;
        const std::string type = data.value("type", std::string("directional"));

        if (type == "point")
        {
            light.type = LightType::Point;
        }
        else if (type == "spot")
        {
            light.type = LightType::Spot;
        }
        else if (type != "directional")
        {
            throw std::runtime_error("Unknown light type.");
        }

        if (data.contains("color"))
        {
            light.color = ReadVec(data.at("color"));
        }

        for (int i = 0; i < 3; ++i)
        {
            if (light.color[i] < 0.0f || light.color[i] > 1.0f)
            {
                throw std::runtime_error("Invalid light color.");
            }
        }

        light.intensity = Number(data, "intensity", ZealConstants::Light::DefaultIntensity, ZealConstants::Light::MinIntensity, ZealConstants::Light::MaxIntensity);
        light.range = Number(data, "range", ZealConstants::Light::DefaultRange, ZealConstants::Light::MinRange, ZealConstants::Light::MaxRange);
        light.innerAngle = Number(data, "innerAngle", ZealConstants::Light::DefaultInnerAngle, ZealConstants::Light::MinInnerAngle, ZealConstants::Light::MaxInnerAngle);
        light.outerAngle = Number(data, "outerAngle", ZealConstants::Light::DefaultOuterAngle, light.innerAngle, ZealConstants::Light::MaxOuterAngle);
        light.enabled = data.value("enabled", true);
        light.followCamera = data.value("followCamera", false);
        o.light = light;
    }

    if (j.contains("camera"))
    {
        const Json& data = j.at("camera");
        CameraComponent camera;
        camera.enabled = data.value("enabled", true);
        camera.main = data.value("main", true);
        camera.fov = Number(data, "fov", ZealConstants::Camera::DefaultFov, ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
        camera.nearPlane = Number(data, "near", ZealConstants::Camera::DefaultNearPlane, ZealConstants::Camera::MinNearPlane, ZealConstants::Camera::MaxNearPlane);
        camera.farPlane = Number(data, "far", ZealConstants::Camera::DefaultFarPlane, camera.nearPlane + 0.00001f, ZealConstants::Camera::MaxFarPlane);
        camera.moveSpeed = Number(data, "moveSpeed", ZealConstants::Camera::DefaultMoveSpeed, ZealConstants::Camera::MinMoveSpeed, ZealConstants::Camera::MaxMoveSpeed);
        camera.usePhysicalLens = data.value("usePhysicalLens", false);
        camera.focalLengthMm = Number(data, "focalLengthMm", ZealConstants::Camera::DefaultFocalLengthMm, ZealConstants::Camera::MinFocalLengthMm, ZealConstants::Camera::MaxFocalLengthMm);
        camera.sensorHeightMm = Number(data, "sensorHeightMm", ZealConstants::Camera::DefaultSensorHeightMm, ZealConstants::Camera::MinSensorHeightMm, ZealConstants::Camera::MaxSensorHeightMm);
        o.camera = camera;
    }

    if (j.contains("collider"))
    {
        const Json& d = j.at("collider");
        ColliderComponent c;
        const std::string type = d.value("type", std::string("box"));

        if (type == "box")
        {
            c.type = ColliderType::Box;
        }
        else if (type == "sphere")
        {
            c.type = ColliderType::Sphere;
        }
        else if (type == "capsule")
        {
            c.type = ColliderType::Capsule;
        }
        else if (type == "convex")
        {
            c.type = ColliderType::ConvexHull;
        }
        else if (type == "mesh")
        {
            c.type = ColliderType::Mesh;
        }
        else
        {
            throw std::runtime_error("Unknown collider type.");
        }

        c.enabled = d.value("enabled", true);
        c.useMeshBounds = d.value("useMeshBounds", true);
        c.isTrigger = d.value("isTrigger", false);
        c.radius = Number(d, "radius", c.radius, ZealConstants::Collider::MinRadius, ZealConstants::Collider::MaxRadius);
        c.height = Number(d, "height", c.height, ZealConstants::Collider::MinHeight, ZealConstants::Collider::MaxHeight);
        c.layer = std::min<std::uint32_t>(d.value("layer", 0u), 31u);
        c.layerMask = d.value("layerMask", 0xFFFFFFFFu);

        if (d.contains("center"))
        {
            c.center = ReadVec(d.at("center"));
        }

        if (d.contains("size"))
        {
            c.size = ReadVec(d.at("size"));
        }

        for (int i = 0; i < 3; ++i)
        {
            if (c.size[i] < 0.001f || c.size[i] > 10000.0f)
            {
                throw std::runtime_error("Invalid collider size.");
            }
        }

        o.collider = c;
    }

    if (j.contains("characterController"))
    {
        const Json& d = j.at("characterController");
        CharacterControllerComponent cc;
        cc.enabled = d.value("enabled", true);
        cc.radius = Number(d, "radius", cc.radius, 0.05f, 5.0f);
        const float minCapH = 2.0f * cc.radius + 0.02f;
        cc.height = Number(d, "height", cc.height, minCapH, 20.0f);
        cc.minHeight = Number(d, "minHeight", cc.minHeight, minCapH, cc.height);
        cc.slopeLimit = Number(d, "slopeLimit", cc.slopeLimit, 1.0f, 89.0f);
        cc.stepOffset = Number(d, "stepOffset", cc.stepOffset, 0.0f, 5.0f);
        cc.stickToFloorDistance = Number(d, "stickToFloorDistance", cc.stickToFloorDistance, 0.0f, 5.0f);
        cc.skinWidth = Number(d, "skinWidth", cc.skinWidth, 0.002f, 0.25f);
        cc.mass = Number(d, "mass", cc.mass, 1.0f, 10000.0f);
        cc.maxPushStrength = Number(d, "maxPushStrength", cc.maxPushStrength, 0.0f, 100000.0f);
        cc.gravityScale = Number(d, "gravityScale", cc.gravityScale, -10.0f, 10.0f);
        cc.useGravity = d.value("useGravity", true);
        cc.enableInnerBody = d.value("enableInnerBody", true);
        cc.enhancedInternalEdgeRemoval = d.value("enhancedInternalEdgeRemoval", true);
        if (d.contains("center") && d.at("center").is_array() && d.at("center").size() == 3)
        {
            for (int i = 0; i < 3; ++i)
            {
                cc.center[i] = std::clamp(d.at("center").at(i).get<float>(), -100.0f, 100.0f);
            }
        }
        cc.layer = std::min<std::uint32_t>(d.value("layer", 0u), 31u);
        cc.layerMask = d.value("layerMask", 0xFFFFFFFFu);
        o.characterController = cc;
    }

    if (j.contains("player"))
    {
        const Json& d = j.at("player");
        PlayerComponent p;
        p.enabled = d.value("enabled", true);
        p.radius = Number(d, "radius", p.radius, ZealConstants::PlayerController::MinRadius, ZealConstants::PlayerController::MaxRadius);
        p.height = Number(d, "height", p.height, 2.0f * p.radius + 0.02f, ZealConstants::PlayerController::MaxHeight);
        p.crouchHeight = Number(d, "crouchHeight", p.crouchHeight, 2.0f * p.radius + 0.02f, p.height);
        p.eyeHeight = Number(d, "eyeHeight", p.eyeHeight, ZealConstants::PlayerController::MinEyeHeight, p.height);
        p.crouchEyeHeight = Number(d, "crouchEyeHeight", p.crouchEyeHeight, ZealConstants::PlayerController::MinCrouchEyeHeight, p.crouchHeight);
        p.speed = Number(d, "speed", p.speed, ZealConstants::PlayerController::MinSpeed, ZealConstants::PlayerController::MaxSpeed);
        p.walkSpeed = Number(d, "walkSpeed", p.walkSpeed, ZealConstants::PlayerController::MinWalkSpeed, p.speed);
        p.crouchSpeed = Number(d, "crouchSpeed", p.crouchSpeed, ZealConstants::PlayerController::MinCrouchSpeed, p.speed);
        p.groundAcceleration = Number(d, "groundAcceleration", p.groundAcceleration, ZealConstants::PlayerController::MinGroundAcceleration, ZealConstants::PlayerController::MaxGroundAcceleration);
        p.airAcceleration = Number(d, "airAcceleration", p.airAcceleration, ZealConstants::PlayerController::MinAirAcceleration, ZealConstants::PlayerController::MaxAirAcceleration);
        p.airSpeedCap = Number(d, "airSpeedCap", p.airSpeedCap, ZealConstants::PlayerController::MinAirSpeedCap, ZealConstants::PlayerController::MaxAirSpeedCap);
        p.friction = Number(d, "friction", p.friction, ZealConstants::PlayerController::MinFriction, ZealConstants::PlayerController::MaxFriction);
        p.stopSpeed = Number(d, "stopSpeed", p.stopSpeed, ZealConstants::PlayerController::MinStopSpeed, ZealConstants::PlayerController::MaxStopSpeed);
        p.gravity = Number(d, "gravity", p.gravity, ZealConstants::PlayerController::MinGravity, ZealConstants::PlayerController::MaxGravity);
        p.jumpSpeed = Number(d, "jumpSpeed", p.jumpSpeed, ZealConstants::PlayerController::MinJumpSpeed, ZealConstants::PlayerController::MaxJumpSpeed);
        p.stepHeight = Number(d, "stepHeight", p.stepHeight, ZealConstants::PlayerController::MinStepHeight, ZealConstants::PlayerController::MaxStepHeight);
        p.maxSlope = Number(d, "maxSlope", p.maxSlope, ZealConstants::PlayerController::SlopeFloor, ZealConstants::PlayerController::SlopeCeiling);
        p.sensitivity = Number(d, "sensitivity", p.sensitivity, ZealConstants::PlayerController::MinSensitivity, ZealConstants::PlayerController::MaxSensitivity);
        o.player = p;
    }

    if (j.contains("rigidbody"))
    {
        const Json& d = j.at("rigidbody");
        RigidBodyComponent rb;
        const std::string bodyTypeStr = d.value("bodyType", std::string("dynamic"));
        if (bodyTypeStr == "static") rb.bodyType = BodyType::Static;
        else if (bodyTypeStr == "kinematic") rb.bodyType = BodyType::Kinematic;
        else if (bodyTypeStr == "dynamic") rb.bodyType = BodyType::Dynamic;
        else throw std::runtime_error("Unknown rigidbody bodyType.");

        rb.enabled = d.value("enabled", true);
        rb.mass = Number(d, "mass", rb.mass, ZealConstants::RigidBody::MinMass, ZealConstants::RigidBody::MaxMass);
        rb.linearDamping = Number(d, "linearDamping", rb.linearDamping, ZealConstants::RigidBody::MinLinearDamping, ZealConstants::RigidBody::MaxLinearDamping);
        rb.angularDamping = Number(d, "angularDamping", rb.angularDamping, ZealConstants::RigidBody::MinAngularDamping, ZealConstants::RigidBody::MaxAngularDamping);
        rb.gravityScale = Number(d, "gravityScale", rb.gravityScale, ZealConstants::RigidBody::MinGravityScale, ZealConstants::RigidBody::MaxGravityScale);
        rb.friction = Number(d, "friction", rb.friction, ZealConstants::RigidBody::MinFriction, ZealConstants::RigidBody::MaxFriction);
        rb.restitution = Number(d, "restitution", rb.restitution, ZealConstants::RigidBody::MinRestitution, ZealConstants::RigidBody::MaxRestitution);
        rb.useGravity = d.value("useGravity", true);
        rb.continuousCollision = d.value("continuousCollision", false);
        rb.freezePosX = d.value("freezePosX", false);
        rb.freezePosY = d.value("freezePosY", false);
        rb.freezePosZ = d.value("freezePosZ", false);
        rb.freezeRotX = d.value("freezeRotX", false);
        rb.freezeRotY = d.value("freezeRotY", false);
        rb.freezeRotZ = d.value("freezeRotZ", false);
        o.rigidBody = rb;
    }

    if (j.contains("joint"))
    {
        const Json& d = j.at("joint");
        JointComponent jt;
        jt.enabled = d.value("enabled", true);
        const std::string jtStr = d.value("type", std::string("fixed"));
        if (jtStr == "fixed") jt.type = JointType::Fixed;
        else if (jtStr == "hinge") jt.type = JointType::Hinge;
        else if (jtStr == "slider") jt.type = JointType::Slider;
        else if (jtStr == "distance") jt.type = JointType::Distance;
        else if (jtStr == "cone") jt.type = JointType::Cone;
        else jt.type = JointType::Fixed;

        jt.connectedBodyId = d.value("connectedBodyId", 0u);
        if (d.contains("anchor")) jt.anchor = ReadVec(d.at("anchor"));
        if (d.contains("connectedAnchor")) jt.connectedAnchor = ReadVec(d.at("connectedAnchor"));
        jt.autoConfigureConnectedAnchor = d.value("autoConfigureConnectedAnchor", true);
        if (d.contains("axis")) jt.axis = ReadVec(d.at("axis"));
        if (d.contains("secondaryAxis")) jt.secondaryAxis = ReadVec(d.at("secondaryAxis"));
        jt.useLimits = d.value("useLimits", false);
        jt.limitMin = Number(d, "limitMin", jt.limitMin, ZealConstants::Joint::MinLimitMin, ZealConstants::Joint::MaxLimitMin);
        jt.limitMax = Number(d, "limitMax", jt.limitMax, ZealConstants::Joint::MinLimitMax, ZealConstants::Joint::MaxLimitMax);
        jt.useSpring = d.value("useSpring", false);
        jt.springFrequency = Number(d, "springFrequency", jt.springFrequency, ZealConstants::Joint::MinSpringFrequency, ZealConstants::Joint::MaxSpringFrequency);
        jt.springDamping = Number(d, "springDamping", jt.springDamping, ZealConstants::Joint::MinSpringDamping, ZealConstants::Joint::MaxSpringDamping);
        jt.useMotor = d.value("useMotor", false);
        jt.motorTargetVelocity = Number(d, "motorTargetVelocity", jt.motorTargetVelocity, ZealConstants::Joint::MinMotorTargetVelocity, ZealConstants::Joint::MaxMotorTargetVelocity);
        jt.motorMaxForce = Number(d, "motorMaxForce", jt.motorMaxForce, ZealConstants::Joint::MinMotorMaxForce, ZealConstants::Joint::MaxMotorMaxForce);
        jt.breakForce = Number(d, "breakForce", jt.breakForce, ZealConstants::Joint::MinBreakForce, ZealConstants::Joint::MaxBreakForce);
        jt.collideConnected = d.value("collideConnected", false);
        o.joint = jt;
    }

    if (j.contains("destructible"))
    {
        const Json& d = j.at("destructible");
        DestructibleComponent ds;
        ds.enabled = d.value("enabled", true);
        ds.anchor = d.value("anchor", static_cast<std::uint32_t>(AnchorBottom));
        ds.chunks = std::clamp(d.value("chunks", 24), 2, 512);
        ds.seed = d.value("seed", 1337);
        ds.density = Number(d, "density", ds.density, 0.1f, 50000.0f);
        ds.internalStrength = Number(d, "internalStrength", ds.internalStrength, 0.0f, 1000000.0f);
        ds.impactThreshold = Number(d, "impactThreshold", ds.impactThreshold, 0.0f, 1000000.0f);
        ds.forceMultiplier = Number(d, "forceMultiplier", ds.forceMultiplier, 0.0f, 100.0f);
        ds.fractureToughness = Number(d, "fractureToughness", ds.fractureToughness, 0.0f, 1000000.0f);
        ds.colliderShrink = Number(d, "colliderShrink", ds.colliderShrink, 0.85f, 1.0f);
        ds.maxTimerDestruction = Number(d, "maxTimerDestruction", ds.maxTimerDestruction, 0.0f, 3600.0f);
        ds.insideMaterial = d.value("insideMaterial", std::string());
        ds.outsideMaterial = d.value("outsideMaterial", std::string());
        ds.bakedAsset = d.value("bakedAsset", std::string());
        ds.inheritTimeScale = d.value("inheritTimeScale", true);
        ds.debrisCollideWithDebris = d.value("debrisCollideWithDebris", false);
        o.destructible = ds;
    }

    if (j.contains("cloth") && j.at("cloth").is_object())
    {
        const Json& d = j.at("cloth");
        ClothComponent cl;
        cl.enabled = d.value("enabled", true);
        cl.gridCols = std::clamp(d.value("gridCols", 20), 2, 128);
        cl.gridRows = std::clamp(d.value("gridRows", 20), 2, 128);
        if (d.contains("planeSize") && d.at("planeSize").is_array() && d.at("planeSize").size() >= 2)
        {
            cl.planeSize.x = std::clamp(d.at("planeSize").at(0).get<float>(), 0.1f, 200.0f);
            cl.planeSize.y = std::clamp(d.at("planeSize").at(1).get<float>(), 0.1f, 200.0f);
        }
        cl.mass = Number(d, "mass", cl.mass, 0.001f, 1000.0f);
        if (d.contains("gravity")) cl.gravity = ReadVec(d.at("gravity"));
        cl.damping = Number(d, "damping", cl.damping, 0.0f, 1.0f);
        cl.stretchDamping = Number(d, "stretchDamping", cl.stretchDamping, 0.0f, 1.0f);
        cl.solverIterations = std::clamp(d.value("solverIterations", 10), 1, 64);
        cl.substeps = std::clamp(d.value("substeps", 1), 1, 8);
        cl.stiffnessFactor = Number(d, "stiffnessFactor", cl.stiffnessFactor, 0.0f, 1.0f);
        cl.maxStretchPercent = Number(d, "maxStretchPercent", cl.maxStretchPercent, 0.0f, 300.0f);
        if (d.contains("wind")) cl.wind = ReadVec(d.at("wind"));
        cl.windTurbulence = Number(d, "windTurbulence", cl.windTurbulence, 0.0f, 5.0f);
        const std::string pinStr = d.value("pinningType", std::string("topY"));
        if (pinStr == "none") cl.pinningType = ClothPinningMethod::None;
        else if (pinStr == "custom") cl.pinningType = ClothPinningMethod::CustomIndices;
        else cl.pinningType = ClothPinningMethod::TopVerticesByY;
        cl.topVerticesPinPercentage = Number(d, "topVerticesPinPercentage", cl.topVerticesPinPercentage, 0.0f, 1.0f);
        if (d.contains("customFixedVertexIndices") && d.at("customFixedVertexIndices").is_array())
        {
            cl.customFixedVertexIndices = d.at("customFixedVertexIndices").get<std::vector<int>>();
        }
        cl.collideWithScene = d.value("collideWithScene", true);
        cl.collisionOffset = Number(d, "collisionOffset", cl.collisionOffset, 0.0f, 2.0f);
        cl.collisionLayerMask = d.value("collisionLayerMask", 0xFFFFFFFFu);
        cl.allowTearing = d.value("allowTearing", false);
        cl.tearStretchRatio = Number(d, "tearStretchRatio", cl.tearStretchRatio, 1.01f, 10.0f);
        cl.minTearExtension = Number(d, "minTearExtension", cl.minTearExtension, 0.0f, 10.0f);
        cl.maxTears = std::clamp(d.value("maxTears", -1), -1, 10000);
        o.cloth = cl;
    }

    if (j.contains("cameraBrain") && j.at("cameraBrain").is_object())
    {
        const Json& d = j.at("cameraBrain");
        CameraBrainComponent br;
        br.enabled = d.value("enabled", true);
        br.defaultBlend.style = static_cast<CameraBlendStyle>(std::clamp(d.value("defaultBlendStyle", 1), 0, 6));
        br.defaultBlend.duration = Number(d, "defaultBlendDuration", br.defaultBlend.duration, 0.0f, 30.0f);
        br.ignoreTimeScale = d.value("ignoreTimeScale", true);
        if (d.contains("customBlends") && d.at("customBlends").is_array())
        {
            for (const Json& ovj : d.at("customBlends"))
            {
                if (!ovj.is_object()) continue;
                CameraBlendOverride ov;
                ov.fromName = ovj.value("fromName", std::string());
                ov.toName = ovj.value("toName", std::string());
                ov.blend.style = static_cast<CameraBlendStyle>(std::clamp(ovj.value("style", 1), 0, 6));
                ov.blend.duration = Number(ovj, "duration", ov.blend.duration, 0.0f, 30.0f);
                br.customBlends.push_back(std::move(ov));
            }
        }
        o.cameraBrain = std::move(br);
    }

    if (j.contains("virtualCamera") && j.at("virtualCamera").is_object())
    {
        const Json& d = j.at("virtualCamera");
        VirtualCameraComponent vc;
        vc.enabled = d.value("enabled", true);
        vc.priority = std::clamp(d.value("priority", 10), -10000, 10000);
        vc.followTargetId = d.value("followTargetId", 0u);
        vc.lookAtTargetId = d.value("lookAtTargetId", 0u);
        vc.timeChannel = d.value("timeChannel", TimeChannels::World);
        vc.fov = Number(d, "fov", vc.fov, ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
        vc.usePhysicalLens = d.value("usePhysicalLens", false);
        vc.focalLengthMm = Number(d, "focalLengthMm", vc.focalLengthMm, 4.0f, 600.0f);
        vc.sensorHeightMm = Number(d, "sensorHeightMm", vc.sensorHeightMm, 4.0f, 100.0f);
        vc.nearPlane = Number(d, "nearPlane", vc.nearPlane, 0.001f, 100.0f);
        vc.farPlane = Number(d, "farPlane", vc.farPlane, std::max(vc.nearPlane + 0.1f, 1.0f), 100000.0f);
        vc.dutchRoll = Number(d, "dutchRoll", vc.dutchRoll, -180.0f, 180.0f);
        vc.focusDistance = Number(d, "focusDistance", vc.focusDistance, 0.05f, 10000.0f);
        vc.aperture = Number(d, "aperture", vc.aperture, 0.5f, 64.0f);
        vc.bodyMode = static_cast<CameraBodyMode>(std::clamp(d.value("bodyMode", 2), 0, 5));
        vc.bindingMode = static_cast<CameraBindingMode>(std::clamp(d.value("bindingMode", 3), 0, 3));
        if (d.contains("followOffset")) vc.followOffset = ReadVec(d.at("followOffset"));
        if (d.contains("followDamping")) vc.followDamping = glm::clamp(ReadVec(d.at("followDamping")), glm::vec3(0.0f), glm::vec3(20.0f));
        vc.cameraDistance = Number(d, "cameraDistance", vc.cameraDistance, 0.1f, 200.0f);
        vc.useInputAxis = d.value("useInputAxis", true);
        vc.orbitalRadius = Number(d, "orbitalRadius", vc.orbitalRadius, 0.2f, 200.0f);
        vc.orbitalYaw = Number(d, "orbitalYaw", vc.orbitalYaw, -3600.0f, 3600.0f);
        vc.orbitalPitch = Number(d, "orbitalPitch", vc.orbitalPitch, -89.0f, 89.0f);
        vc.minPitch = Number(d, "minPitch", vc.minPitch, -89.0f, 89.0f);
        vc.maxPitch = Number(d, "maxPitch", vc.maxPitch, -89.0f, 89.0f);
        if (vc.minPitch > vc.maxPitch) std::swap(vc.minPitch, vc.maxPitch);
        vc.yawSpeed = Number(d, "yawSpeed", vc.yawSpeed, 0.001f, 20.0f);
        vc.pitchSpeed = Number(d, "pitchSpeed", vc.pitchSpeed, 0.001f, 20.0f);
        vc.invertY = d.value("invertY", false);
        vc.recenterToTargetHeading = d.value("recenterToTargetHeading", false);
        vc.recenterWaitTime = Number(d, "recenterWaitTime", vc.recenterWaitTime, 0.0f, 30.0f);
        vc.recenterTime = Number(d, "recenterTime", vc.recenterTime, 0.05f, 30.0f);
        vc.dollyTrackId = d.value("dollyTrackId", 0u);
        vc.pathPosition = Number(d, "pathPosition", vc.pathPosition, 0.0f, 1.0f);
        vc.autoDolly = d.value("autoDolly", false);
        vc.autoDollyOffset = Number(d, "autoDollyOffset", vc.autoDollyOffset, -1.0f, 1.0f);
        vc.aimMode = static_cast<CameraAimMode>(std::clamp(d.value("aimMode", 2), 0, 4));
        if (d.contains("trackedObjectOffset")) vc.trackedObjectOffset = ReadVec(d.at("trackedObjectOffset"));
        vc.horizontalDamping = Number(d, "horizontalDamping", vc.horizontalDamping, 0.0f, 20.0f);
        vc.verticalDamping = Number(d, "verticalDamping", vc.verticalDamping, 0.0f, 20.0f);
        vc.screenX = Number(d, "screenX", vc.screenX, 0.05f, 0.95f);
        vc.screenY = Number(d, "screenY", vc.screenY, 0.05f, 0.95f);
        vc.deadZoneWidth = Number(d, "deadZoneWidth", vc.deadZoneWidth, 0.0f, 1.0f);
        vc.deadZoneHeight = Number(d, "deadZoneHeight", vc.deadZoneHeight, 0.0f, 1.0f);
        vc.softZoneWidth = Number(d, "softZoneWidth", vc.softZoneWidth, 0.05f, 1.0f);
        vc.softZoneHeight = Number(d, "softZoneHeight", vc.softZoneHeight, 0.05f, 1.0f);
        vc.lookaheadTime = Number(d, "lookaheadTime", vc.lookaheadTime, 0.0f, 2.0f);
        vc.lookaheadSmoothing = Number(d, "lookaheadSmoothing", vc.lookaheadSmoothing, 0.1f, 30.0f);
        vc.lookaheadIgnoreY = d.value("lookaheadIgnoreY", true);
        vc.lockOnTargetId = d.value("lockOnTargetId", 0u);
        vc.lockOnBlendWeight = Number(d, "lockOnBlendWeight", vc.lockOnBlendWeight, 0.0f, 1.0f);
        if (d.contains("lockOnShoulderOffset")) vc.lockOnShoulderOffset = ReadVec(d.at("lockOnShoulderOffset"));
        vc.lockOnMaxDistance = Number(d, "lockOnMaxDistance", vc.lockOnMaxDistance, 1.0f, 500.0f);
        vc.lockOnDamping = Number(d, "lockOnDamping", vc.lockOnDamping, 0.0f, 10.0f);
        vc.autoFrameTargetGroup = d.value("autoFrameTargetGroup", true);
        vc.groupFramingSize = Number(d, "groupFramingSize", vc.groupFramingSize, 0.1f, 0.98f);
        vc.groupMinFov = Number(d, "groupMinFov", vc.groupMinFov, 10.0f, 140.0f);
        vc.groupMaxFov = Number(d, "groupMaxFov", vc.groupMaxFov, vc.groupMinFov, 150.0f);
        vc.groupMinDistance = Number(d, "groupMinDistance", vc.groupMinDistance, 0.5f, 200.0f);
        vc.groupMaxDistance = Number(d, "groupMaxDistance", vc.groupMaxDistance, vc.groupMinDistance, 500.0f);
        vc.avoidObstacles = d.value("avoidObstacles", true);
        vc.collisionRadius = Number(d, "collisionRadius", vc.collisionRadius, 0.05f, 2.0f);
        vc.collisionBuffer = Number(d, "collisionBuffer", vc.collisionBuffer, 0.0f, 2.0f);
        vc.minCollisionDistance = Number(d, "minCollisionDistance", vc.minCollisionDistance, 0.1f, 20.0f);
        vc.collisionDampingIn = Number(d, "collisionDampingIn", vc.collisionDampingIn, 0.0f, 5.0f);
        vc.collisionDampingOut = Number(d, "collisionDampingOut", vc.collisionDampingOut, 0.0f, 5.0f);
        vc.collisionLayerMask = d.value("collisionLayerMask", 0xFFFFFFFFu);
        vc.dynamicFovEnabled = d.value("dynamicFovEnabled", false);
        vc.dynamicFovMaxAdd = Number(d, "dynamicFovMaxAdd", vc.dynamicFovMaxAdd, -40.0f, 60.0f);
        vc.dynamicFovReferenceSpeed = Number(d, "dynamicFovReferenceSpeed", vc.dynamicFovReferenceSpeed, 0.5f, 200.0f);
        vc.dynamicFovDamping = Number(d, "dynamicFovDamping", vc.dynamicFovDamping, 0.01f, 10.0f);
        vc.noisePreset = static_cast<CameraNoisePreset>(std::clamp(d.value("noisePreset", 0), 0, 4));
        vc.noiseAmplitude = Number(d, "noiseAmplitude", vc.noiseAmplitude, 0.0f, 10.0f);
        vc.noiseFrequency = Number(d, "noiseFrequency", vc.noiseFrequency, 0.05f, 10.0f);
        vc.receiveImpulses = d.value("receiveImpulses", true);
        o.virtualCamera = vc;
    }

    if (j.contains("cameraTargetGroup") && j.at("cameraTargetGroup").is_object())
    {
        const Json& d = j.at("cameraTargetGroup");
        CameraTargetGroupComponent tg;
        tg.enabled = d.value("enabled", true);
        if (d.contains("members") && d.at("members").is_array())
        {
            for (const Json& mj : d.at("members"))
            {
                if (!mj.is_object()) continue;
                CameraTargetGroupMember m;
                m.targetId = mj.value("targetId", 0u);
                m.weight = Number(mj, "weight", 1.0f, 0.0f, 100.0f);
                m.radius = Number(mj, "radius", 0.5f, 0.0f, 100.0f);
                tg.members.push_back(m);
            }
        }
        o.cameraTargetGroup = std::move(tg);
    }

    if (j.contains("cameraDollyTrack") && j.at("cameraDollyTrack").is_object())
    {
        const Json& d = j.at("cameraDollyTrack");
        CameraDollyTrackComponent dt;
        dt.enabled = d.value("enabled", true);
        dt.looped = d.value("looped", false);
        dt.waypoints.clear();
        if (d.contains("waypoints") && d.at("waypoints").is_array())
        {
            for (const Json& pt : d.at("waypoints"))
            {
                dt.waypoints.push_back(ReadVec(pt));
            }
        }
        o.cameraDollyTrack = std::move(dt);
    }

    if (j.contains("skinnedMesh"))
    {
        const Json& d = j.at("skinnedMesh");
        SkinnedMeshRendererComponent sm;
        sm.enabled = d.value("enabled", true);
        sm.modelAsset = d.value("modelAsset", std::string());
        sm.texture = d.value("texture", std::string());
        if (d.contains("color") && d.at("color").is_array() && d.at("color").size() == 4)
        {
            for (int i = 0; i < 4; ++i)
            {
                sm.color[i] = std::clamp(d.at("color").at(i).get<float>(), 0.0f, 1.0f);
            }
        }
        if (d.contains("materials") && d.at("materials").is_array())
        {
            for (const Json& m : d.at("materials"))
            {
                sm.materials.push_back(m.is_string() ? m.get<std::string>() : std::string());
            }
        }
        o.skinnedMesh = sm;
    }

    if (j.contains("animator"))
    {
        const Json& d = j.at("animator");
        AnimatorComponent anim;
        anim.animationAsset = d.value("animationAsset", std::string{});
        anim.clipOverrides = d.value("clipOverrides", std::map<std::string, std::string>{});
        anim.enabled = d.value("enabled", true);
        anim.playing = d.value("playing", true);
        anim.loop = d.value("loop", true);
        anim.speed = Number(d, "speed", anim.speed, ZealConstants::Animator::MinSpeed, ZealConstants::Animator::MaxSpeed);
        anim.currentTime = Number(d, "currentTime", anim.currentTime, ZealConstants::Animator::MinCurrentTime, ZealConstants::Animator::MaxCurrentTime);
        anim.defaultCrossFade = Number(d, "defaultCrossFade", anim.defaultCrossFade, ZealConstants::Animator::MinDefaultCrossFade, ZealConstants::Animator::MaxDefaultCrossFade);
        anim.clipName = d.value("clipName", std::string());
        anim.timeChannel = d.value("timeChannel", 0u);
        if (d.contains("events") && d.at("events").is_array())
        {
            for (const Json& evJson : d.at("events"))
            {
                AnimatorClipEvent ev;
                ev.clipName = evJson.value("clipName", std::string());
                ev.time = Number(evJson, "time", ZealConstants::AnimationEvent::DefaultTime, ZealConstants::AnimationEvent::MinTime, ZealConstants::AnimationEvent::MaxTime);
                ev.name = evJson.value("name", std::string());
                if (!ev.name.empty())
                {
                    anim.events.push_back(std::move(ev));
                }
            }
        }
        o.animator = anim;
    }
    
    if (j.contains("decal"))
    {
        const Json& d = j.at("decal");
        DecalComponent dc;
        dc.enabled = d.value("enabled", true);
        dc.texture = d.value("texture", std::string());
        if (d.contains("color") && d["color"].is_array() && d["color"].size() >= 4)
        {
            dc.color = glm::vec4(
                d["color"][0].get<float>(),
                d["color"][1].get<float>(),
                d["color"][2].get<float>(),
                d["color"][3].get<float>());
        }
        dc.opacity = Number(d, "opacity", dc.opacity, ZealConstants::Decal::MinOpacity, ZealConstants::Decal::MaxOpacity);
        dc.normalAngleFade = Number(d, "normalAngleFade", dc.normalAngleFade, ZealConstants::Decal::MinNormalAngleFade, ZealConstants::Decal::MaxNormalAngleFade);
        dc.sortOrder = d.value("sortOrder", 0);
        o.decal = dc;
    }

    if (j.contains("lightProbeGroup"))
    {
        const Json& d = j.at("lightProbeGroup");
        LightProbeGroupComponent lp;
        lp.enabled = d.value("enabled", true);
        if (d.contains("gridSize") && d["gridSize"].is_array() && d["gridSize"].size() >= 3)
        {
            lp.gridSize = glm::ivec3(
                std::clamp(d["gridSize"][0].get<int>(), 1, 16),
                std::clamp(d["gridSize"][1].get<int>(), 1, 16),
                std::clamp(d["gridSize"][2].get<int>(), 1, 16));
        }
        if (d.contains("spacing")) lp.spacing = ReadVec(d.at("spacing"));
        lp.baked = d.value("baked", false);
        if (d.contains("sh") && d["sh"].is_array() && d["sh"].size() >= 9)
        {
            for (int i = 0; i < 9; ++i)
            {
                const Json& c = d["sh"][static_cast<std::size_t>(i)];
                if (c.is_array() && c.size() >= 3)
                    lp.bakedIrradiance.coeff[static_cast<std::size_t>(i)] = glm::vec3(c[0].get<float>(), c[1].get<float>(), c[2].get<float>());
            }
        }
        o.lightProbeGroup = lp;
    }

    if (j.contains("particleSystem"))
    {
        const Json& d = j.at("particleSystem");
        ParticleSystemComponent ps;
        ps.enabled = d.value("enabled", true);
        ps.playing = d.value("playing", true);
        ps.loop = d.value("loop", true);
        ps.duration = Number(d, "duration", ps.duration, ZealConstants::ParticleSystem::MinDuration, ZealConstants::ParticleSystem::MaxDuration);
        ps.maxParticles = std::clamp(d.value("maxParticles", ZealConstants::ParticleSystem::DefaultMaxParticles), 1, ZealConstants::ParticleSystem::CapacityLimit);
        ps.emissionRate = Number(d, "emissionRate", ps.emissionRate, ZealConstants::ParticleSystem::MinEmissionRate, ZealConstants::ParticleSystem::MaxEmissionRate);
        if (d.contains("bursts") && d["bursts"].is_array())
        {
            for (const Json& bj : d["bursts"])
            {
                ParticleBurst b;
                b.time = Number(bj, "time", ZealConstants::ParticleBurst::DefaultTime, ZealConstants::ParticleBurst::MinTime, ZealConstants::ParticleBurst::MaxTime);
                b.count = std::clamp(bj.value("count", 10), 1, 5000);
                ps.bursts.push_back(b);
            }
        }
        ps.shape = EmitterShapeFromString(d.value("shape", std::string("Cone")));
        ps.shapeRadius = Number(d, "shapeRadius", ps.shapeRadius, ZealConstants::ParticleSystem::MinShapeRadius, ZealConstants::ParticleSystem::MaxShapeRadius);
        ps.shapeAngleDegrees = Number(d, "shapeAngleDegrees", ps.shapeAngleDegrees, ZealConstants::ParticleSystem::MinShapeAngleDegrees, ZealConstants::ParticleSystem::MaxShapeAngleDegrees);
        if (d.contains("shapeBoxExtents")) ps.shapeBoxExtents = ReadVec(d.at("shapeBoxExtents"));
        ps.startLifetimeMin = Number(d, "startLifetimeMin", ps.startLifetimeMin, ZealConstants::ParticleSystem::MinStartLifetimeMin, ZealConstants::ParticleSystem::MaxStartLifetimeMin);
        ps.startLifetimeMax = Number(d, "startLifetimeMax", ps.startLifetimeMax, ZealConstants::ParticleSystem::MinStartLifetimeMax, ZealConstants::ParticleSystem::MaxStartLifetimeMax);
        ps.startSpeedMin = Number(d, "startSpeedMin", ps.startSpeedMin, ZealConstants::ParticleSystem::MinStartSpeedMin, ZealConstants::ParticleSystem::MaxStartSpeedMin);
        ps.startSpeedMax = Number(d, "startSpeedMax", ps.startSpeedMax, ZealConstants::ParticleSystem::MinStartSpeedMax, ZealConstants::ParticleSystem::MaxStartSpeedMax);
        ps.gravity = Number(d, "gravity", ps.gravity, ZealConstants::ParticleSystem::MinGravity, ZealConstants::ParticleSystem::MaxGravity);
        ps.startSize = Number(d, "startSize", ps.startSize, ZealConstants::ParticleSystem::MinStartSize, ZealConstants::ParticleSystem::MaxStartSize);
        ps.endSize = Number(d, "endSize", ps.endSize, ZealConstants::ParticleSystem::MinEndSize, ZealConstants::ParticleSystem::MaxEndSize);
        if (d.contains("startColor") && d["startColor"].is_array() && d["startColor"].size() >= 4)
            ps.startColor = glm::vec4(d["startColor"][0].get<float>(), d["startColor"][1].get<float>(), d["startColor"][2].get<float>(), d["startColor"][3].get<float>());
        if (d.contains("endColor") && d["endColor"].is_array() && d["endColor"].size() >= 4)
            ps.endColor = glm::vec4(d["endColor"][0].get<float>(), d["endColor"][1].get<float>(), d["endColor"][2].get<float>(), d["endColor"][3].get<float>());
        ps.emissiveBoost = Number(d, "emissiveBoost", ps.emissiveBoost, ZealConstants::ParticleSystem::MinEmissiveBoost, ZealConstants::ParticleSystem::MaxEmissiveBoost);
        ps.texture = d.value("texture", std::string());
        ps.flipbookCols = std::clamp(d.value("flipbookCols", 1), 1, 32);
        ps.flipbookRows = std::clamp(d.value("flipbookRows", 1), 1, 32);
        ps.additiveBlend = d.value("additiveBlend", true);
        ps.timeChannel = d.value("timeChannel", TimeChannels::Effects);
        o.particleSystem = ps;
    }

    if (j.contains("audioListener"))
    {
        const Json& d = j.at("audioListener");
        AudioListenerComponent al;
        al.enabled = d.value("enabled", true);
        al.masterGain = Number(d, "masterGain", ZealConstants::AudioListener::DefaultMasterGain, ZealConstants::AudioListener::MinMasterGain, ZealConstants::AudioListener::MaxMasterGain);
        o.audioListener = al;
    }

    if (j.contains("audioSource"))
    {
        const Json& d = j.at("audioSource");
        AudioSourceComponent as;
        as.enabled = d.value("enabled", true);
        as.clip = d.value("clip", std::string());

        const std::string busStr = d.value("bus", std::string("SFX"));
        if (busStr == "Master") as.bus = AudioBus::Master;
        else if (busStr == "Music") as.bus = AudioBus::Music;
        else if (busStr == "Voice") as.bus = AudioBus::Voice;
        else as.bus = AudioBus::SFX;
        as.mixerGroup = d.value("mixerGroup", std::string());

        const std::string modeStr = d.value("loadMode", std::string("Memory"));
        as.loadMode = (modeStr == "Stream") ? AudioLoadMode::Stream : AudioLoadMode::Memory;
        as.priority = std::clamp(d.value("priority", ZealConstants::AudioSource::DefaultPriority), 0, ZealConstants::Audio::LowestPriority);

        as.volume = Number(d, "volume", ZealConstants::AudioSource::DefaultVolume, ZealConstants::AudioSource::MinVolume, ZealConstants::AudioSource::MaxVolume);
        as.pitch = Number(d, "pitch", ZealConstants::AudioSource::DefaultPitch, ZealConstants::AudioSource::MinPitch, ZealConstants::AudioSource::MaxPitch);
        as.loop = d.value("loop", false);
        as.playOnAwake = d.value("playOnAwake", false);
        as.spatialBlend = Number(d, "spatialBlend", ZealConstants::AudioSource::DefaultSpatialBlend, ZealConstants::AudioSource::MinSpatialBlend, ZealConstants::AudioSource::MaxSpatialBlend);
        as.minDistance = Number(d, "minDistance", ZealConstants::AudioSource::DefaultMinDistance, ZealConstants::AudioSource::NearDistanceFloor, ZealConstants::AudioSource::NearDistanceCeiling);
        as.maxDistance = Number(d, "maxDistance", ZealConstants::AudioSource::DefaultMaxDistance, as.minDistance + 0.01f, ZealConstants::AudioSource::FarDistanceCeiling);

        const std::string rolloffStr = d.value("rolloff", std::string("Inverse"));
        if (rolloffStr == "Linear") as.rolloff = AudioRolloff::Linear;
        else if (rolloffStr == "Exponential") as.rolloff = AudioRolloff::Exponential;
        else as.rolloff = AudioRolloff::Inverse;

        as.occlusionEnabled = d.value("occlusionEnabled", false);
        as.occlusionLowPassHz = Number(d, "occlusionLowPassHz", ZealConstants::AudioSource::DefaultOcclusionLowPassHz, ZealConstants::AudioSource::MinOcclusionLowPassHz, ZealConstants::AudioSource::MaxOcclusionLowPassHz);
        as.occlusionVolumeScale = Number(d, "occlusionVolumeScale", ZealConstants::AudioSource::DefaultOcclusionVolumeScale, ZealConstants::AudioSource::MinOcclusionVolumeScale, ZealConstants::AudioSource::MaxOcclusionVolumeScale);

        o.audioSource = as;
    }

    DecodeUIComponents(j, o);
    DecodeNavMeshComponents(j, o);
    DecodePrefabData(j, o);

    if (j.contains("csgGroup") && j.at("csgGroup").is_object())
    {
        const Json& d = j.at("csgGroup");
        CsgGroupComponent cg;
        cg.version = d.value("version", static_cast<uint64_t>(1));
        cg.nextLocalBrushId = std::max<uint64_t>(1, d.value("nextLocalBrushId", static_cast<uint64_t>(1)));
        if (d.contains("operations") && d.at("operations").is_array())
        {
            for (const Json& bj : d.at("operations"))
            {
                CsgBrush b;
                b.brushId = bj.value("brushId", static_cast<uint64_t>(0));
                b.name = bj.value("name", std::string("Wall"));

                const std::string opStr = bj.value("op", std::string("add"));
                if (opStr == "subtract") b.op = CsgOperation::Subtract;
                else if (opStr == "intersect") b.op = CsgOperation::Intersect;
                else b.op = CsgOperation::Add;

                const std::string shapeStr = bj.value("shape", std::string("box"));
                if (shapeStr == "wedge") b.shape = CsgShape::Wedge;
                else if (shapeStr == "stairs") b.shape = CsgShape::Stairs;
                else if (shapeStr == "prism") b.shape = CsgShape::Prism;
                else b.shape = CsgShape::Box;

                if (bj.contains("localTransform") && bj.at("localTransform").is_object())
                {
                    const Json& tj = bj.at("localTransform");
                    if (tj.contains("position")) b.localTransform.position = ReadVec(tj.at("position"));
                    if (tj.contains("rotation")) b.localTransform.rotation = ReadVec(tj.at("rotation"));
                    if (tj.contains("scale")) b.localTransform.scale = ReadVec(tj.at("scale"));
                }

                if (bj.contains("size"))
                {
                    b.size = glm::max(ReadVec(bj.at("size")), glm::vec3(0.02f));
                }

                const std::string depthStr = bj.value("depthMode", std::string("through"));
                b.depthMode = (depthStr == "manual") ? CsgCutDepthMode::Manual : CsgCutDepthMode::Through;

                b.manualDepth = Number(bj, "manualDepth", b.manualDepth, 0.01f, 1000.0f);
                b.targetBrushId = bj.value("targetBrushId", static_cast<uint64_t>(0));
                b.targetFaceIndex = std::clamp(bj.value("targetFaceIndex", -1), -1, 5);
                b.stairSteps = std::clamp(bj.value("stairSteps", 8), 2, 64);
                b.defaultMaterial = bj.value("defaultMaterial", std::string());

                if (bj.contains("faceMaterials") && bj.at("faceMaterials").is_array())
                {
                    for (const Json& fmj : bj.at("faceMaterials"))
                    {
                        if (!fmj.is_object())
                            continue;
                        const int faceIdx = fmj.value("face", -1);
                        if (faceIdx < 0)
                            continue;

                        CsgFaceMaterial fm;
                        fm.material = fmj.value("material", std::string());
                        if (fmj.contains("uvScale") && fmj.at("uvScale").is_array() && fmj.at("uvScale").size() == 2)
                        {
                            const float sx = fmj.at("uvScale").at(0).get<float>();
                            const float sy = fmj.at("uvScale").at(1).get<float>();
                            if (std::isfinite(sx) && std::isfinite(sy))
                            {
                                fm.uvScale = glm::vec2(sx, sy);
                            }
                        }
                        if (fmj.contains("uvOffset") && fmj.at("uvOffset").is_array() && fmj.at("uvOffset").size() == 2)
                        {
                            const float ox = fmj.at("uvOffset").at(0).get<float>();
                            const float oy = fmj.at("uvOffset").at(1).get<float>();
                            if (std::isfinite(ox) && std::isfinite(oy))
                            {
                                fm.uvOffset = glm::vec2(ox, oy);
                            }
                        }
                        const float rot = fmj.value("uvRotationDeg", 0.0f);
                        if (std::isfinite(rot))
                        {
                            fm.uvRotationDeg = rot;
                        }
                        b.faceMaterials[faceIdx] = std::move(fm);
                    }
                }

                if (b.brushId == 0)
                {
                    b.brushId = cg.AllocateBrushId(0);
                }
                else
                {
                    const uint64_t localPart = b.brushId & 0xFFFFFFFFull;
                    if ((b.brushId >> 32) == 0 && localPart >= cg.nextLocalBrushId)
                    {
                        cg.nextLocalBrushId = localPart + 1;
                    }
                }

                cg.operations.push_back(std::move(b));
            }
        }
        o.csgGroup = std::move(cg);
    }

    return o;
}

Json Read(const std::filesystem::path& path, const char* type, const char* legacyType = nullptr)
{
    std::ifstream in(path);
    if (!in)
    {
        throw std::runtime_error("Could not open: " + path.string());
    }

    const Json data = Json::parse(in);
    const std::string format = data.value("format", std::string{});
    const bool validType = (format == type) || (legacyType && format == legacyType);

    if (!validType || data.at("version") != 1)
    {
        throw std::runtime_error("Unsupported format.");
    }

    return data;
}

void Write(const std::filesystem::path& path, const Json& data)
{
    Zeal::Platform::WriteFileAtomic(path, data.dump(2) + "\n");
}

void UpdateOrbitBody(
    Scene& scene,
    float radius,
    uint32_t lightId,
    uint32_t visualId,
    float degrees,
    float elevation,
    const glm::vec3& color,
    float intensity)
{
    GameObject* object = scene.Find(lightId);
    if (!object || !object->light)
    {
        return;
    }

    const float radians = glm::radians(degrees);
    const glm::vec3 position(
        std::sin(radians) * radius,
        std::cos(radians) * radius,
        0.0f
    );

    Transform world;
    world.position = position;
    world.rotation = DirectionToRotation(-position);
    scene.SetWorldMatrix(lightId, world.Matrix());

    object->light->color = color;
    object->light->intensity = intensity;
    object->light->enabled = (elevation > 0.0f) && (intensity > 0.00001f);

    GameObject* visual = scene.Find(visualId);
    if (visual)
    {
        glm::mat4 matrix = scene.WorldMatrix(visualId);
        matrix[3] = glm::vec4(position, 1.0f);
        scene.SetWorldMatrix(visualId, matrix);
    }
}

Json EncodeSceneData(const Scene& scene)
{
    scene.ValidateHierarchy();

    Json list = Json::array();
    for (const GameObject& o : scene.objects)
    {
        list.push_back(Encode(o));
    }

    Json data = {
        { "format", "zeal-scene" },
        { "version", 1 },
        { "objects", list },
        { "lighting", {
            { "mode", "editor" },
            { "position", Vec(scene.lighting.position) },
            { "background", Vec(scene.lighting.background) },
            { "ambientColor", Vec(scene.lighting.ambientColor) },
            { "ambientIntensity", scene.lighting.ambientIntensity },
            { "shadowsEnabled", scene.lighting.shadowsEnabled },
            { "ssaoEnabled", scene.lighting.ssaoEnabled },
            { "skyboxEnabled", scene.lighting.skyboxEnabled },
            { "bloomEnabled", scene.lighting.bloomEnabled },
            { "fxaaEnabled", scene.lighting.fxaaEnabled },
            { "exposure", scene.lighting.exposure },
            { "bloomThreshold", scene.lighting.bloomThreshold },
            { "bloomIntensity", scene.lighting.bloomIntensity },
            { "fog", {
                { "enabled", scene.lighting.fog.enabled },
                { "color", Vec(scene.lighting.fog.color) },
                { "sunScatterColor", Vec(scene.lighting.fog.sunScatterColor) },
                { "density", scene.lighting.fog.density },
                { "startDistance", scene.lighting.fog.startDistance },
                { "heightFalloff", scene.lighting.fog.heightFalloff },
                { "baseHeight", scene.lighting.fog.baseHeight },
                { "maxOpacity", scene.lighting.fog.maxOpacity },
                { "sunScatterIntensity", scene.lighting.fog.sunScatterIntensity },
                { "skyFogBlend", scene.lighting.fog.skyFogBlend }
            }}
        }},
        { "editorView", {
            { "showGrid", scene.view.showGrid },
            { "highlightSelection", scene.view.highlightSelection },
            { "showHelpers", scene.view.showHelpers }
        }},
        { "dayNight", {
            { "enabled", scene.dayNight.enabled },
            { "angle", scene.dayNight.angle },
            { "duration", scene.dayNight.duration },
            { "radius", scene.dayNight.radius },
            { "sun", scene.dayNight.sun },
            { "moon", scene.dayNight.moon },
            { "sunVisual", scene.dayNight.sunVisual },
            { "moonVisual", scene.dayNight.moonVisual }
        }},
        { "destruction", {
            { "maxActiveDebris", scene.maxActiveDebris }
        }}
    };

    if (scene.view.hasCamera)
    {
        data["editorView"]["camera"] = {
            { "position", Vec(scene.view.position) },
            { "yaw", scene.view.yaw },
            { "pitch", scene.view.pitch },
            { "fov", scene.view.fov },
            { "near", scene.view.nearPlane },
            { "far", scene.view.farPlane }
        };
    }

    return data;
}

} // namespace

glm::vec3 DirectionToRotation(const glm::vec3& direction)
{
    if (glm::length(direction) < 0.00001f)
    {
        return glm::vec3(0.0f);
    }

    const glm::vec3 d = glm::normalize(direction);
    const float pitch = std::asin(std::clamp(d.y, -1.0f, 1.0f));
    const float yaw = (std::abs(std::cos(pitch)) < 0.0001f)
        ? 0.0f
        : std::atan2(-d.x, -d.z);

    return glm::degrees(glm::vec3(pitch, yaw, 0.0f));
}

void Scene::SetIdNamespace(uint32_t peerNamespace)
{
    idNamespace = (peerNamespace <= kMaxIdNamespace)
        ? peerNamespace
        : (peerNamespace % kMaxIdNamespace) + 1u;
    nextScopedCounter = 1;

    if (idNamespace != 0)
    {
        for (const GameObject& o : objects)
        {
            if ((o.id >> kIdNamespaceShift) == idNamespace)
            {
                const uint32_t local = o.id & kIdLocalMask;
                if (local >= nextScopedCounter && local < kIdLocalMask)
                {
                    nextScopedCounter = local + 1;
                }
            }
        }
    }
}

uint32_t Scene::Add(GameObject object)
{
    if (objects.size() >= ZealConstants::Scene::MaxObjects)
    {
        throw std::runtime_error("Object limit reached.");
    }

    if (object.parent && !Find(object.parent))
    {
        throw std::runtime_error("Parent object not found.");
    }

    uint32_t allocatedId = 0;

    if (idNamespace == 0)
    {
        while (nextId == 0 || Find(nextId) != nullptr)
        {
            if (nextId >= kIdLocalMask)
            {
                throw std::runtime_error("Object ID limit reached.");
            }
            ++nextId;
        }
        allocatedId = nextId++;
    }
    else
    {
        while (nextScopedCounter < kIdLocalMask)
        {
            const uint32_t candidate = (idNamespace << kIdNamespaceShift) | nextScopedCounter++;
            if (candidate != 0 && Find(candidate) == nullptr)
            {
                allocatedId = candidate;
                break;
            }
        }

        if (allocatedId == 0)
        {
            throw std::runtime_error("Object ID limit reached for this peer.");
        }
    }

    object.id = allocatedId;
    if (object.name.empty())
    {
        object.name = "Object";
    }

    objects.push_back(std::move(object));
    idToIndex[allocatedId] = objects.size() - 1;
    return objects.back().id;
}

bool Scene::Upsert(GameObject object)
{
    if (object.id == 0 || object.id == std::numeric_limits<uint32_t>::max())
    {
        return false;
    }

    if (object.parent && object.parent == object.id)
    {
        return false;
    }

    if (object.parent)
    {
        const GameObject* ancestor = Find(object.parent);
        if (!ancestor)
        {
            return false;
        }

        int depth = 0;
        while (ancestor)
        {
            if (ancestor->id == object.id || ++depth >= ZealConstants::Scene::MaxHierarchyDepth)
            {
                return false;
            }
            ancestor = Find(ancestor->parent);
        }
    }

    if (object.name.empty())
    {
        object.name = "Object";
    }

    GameObject* existing = Find(object.id);
    if (existing)
    {
        *existing = std::move(object);
        MarkTransformDirty(existing->id);

        return true;
    }

    if (objects.size() >= ZealConstants::Scene::MaxObjects)
    {
        return false;
    }

    const uint32_t ns = object.id >> kIdNamespaceShift;
    const uint32_t local = object.id & kIdLocalMask;

    if (ns == 0 && local < kIdLocalMask)
    {
        nextId = std::max(nextId, local + 1);
    }
    else if (idNamespace != 0 && ns == idNamespace && local < kIdLocalMask)
    {
        nextScopedCounter = std::max(nextScopedCounter, local + 1);
    }

    objects.push_back(std::move(object));
    idToIndex[objects.back().id] = objects.size() - 1;
    return true;
}

GameObject* Scene::Find(uint32_t id)
{
    const std::unordered_map<uint32_t, std::size_t>::iterator it = idToIndex.find(id);
    if (it == idToIndex.end())
    {
        return nullptr;
    }

    const std::size_t index = it->second;
    return &objects[index];
}

const GameObject* Scene::Find(uint32_t id) const
{
    const std::unordered_map<uint32_t, std::size_t>::const_iterator it = idToIndex.find(id);
    if (it == idToIndex.end())
    {
        return nullptr;
    }

    const std::size_t index = it->second;
    return &objects[index];
}

glm::mat4 Scene::WorldMatrix(uint32_t id) const
{
    if (!Find(id))
    {
        return glm::mat4(1.0f);
    }

    return ResolveWorldMatrix(id, 0).matrix;
    
}

bool Scene::IsVisible(uint32_t id) const
{
    const GameObject* object = Find(id);
    int depth = 0;

    while (object)
    {
        if (++depth > ZealConstants::Scene::MaxHierarchyDepth)
        {
            return false;
        }

        if (!object->visible)
        {
            return false;
        }

        if (!object->parent)
        {
            return true;
        }

        object = Find(object->parent);
    }

    return false;
}

std::optional<Transform> Scene::LocalTransformFromWorld(
    const GameObject& object,
    const glm::mat4& world) const
{
    if (object.parent == 0)
    {
        return Transform::FromMatrix(world);
    }

    const glm::mat4 parentWorld = WorldMatrix(object.parent);
    const glm::mat4 local = glm::inverse(parentWorld) * world;
    return Transform::FromMatrix(local);
}

bool Scene::SetWorldMatrix(uint32_t id, const glm::mat4& world)
{
    GameObject* object = Find(id);
    if (!object)
    {
        return false;
    }

    const std::optional<Transform> transform = LocalTransformFromWorld(*object, world);
    if (!transform)
    {
        return false;
    }

    SetLocalPosition(object->transform, transform->position);
    SetLocalRotation(object->transform, transform->rotation);
    SetLocalScale(object->transform, transform->scale);
    MarkTransformDirty(id);
    return true;
}

bool Scene::SetParent(uint32_t id, uint32_t parent)
{
    GameObject* object = Find(id);
    if (!object || id == parent || (parent && !Find(parent)))
    {
        return false;
    }

    const GameObject* ancestor = Find(parent);
    int depth = 0;
    while (ancestor)
    {
        if (ancestor->id == id || ++depth >= ZealConstants::Scene::MaxHierarchyDepth)
        {
            return false;
        }
        ancestor = Find(ancestor->parent);
    }

    const glm::mat4 world = WorldMatrix(id);
    const glm::mat4 local = parent ? (glm::inverse(WorldMatrix(parent)) * world) : world;
    const std::optional<Transform> transform = Transform::FromMatrix(local);
    if (!transform)
    {
        return false;
    }

    object->parent = parent;
    object->transform = *transform;

    MarkTransformDirty(id);

    return true;
}

bool Scene::Remove(uint32_t id)
{
    if (!Find(id))
    {
        return false;
    }

    std::unordered_set<uint32_t> removed{ id };
    bool changed = true;

    while (changed)
    {
        changed = false;
        for (const GameObject& o : objects)
        {
            if (removed.count(o.parent) && removed.insert(o.id).second)
            {
                changed = true;
            }
        }
    }

    const std::vector<GameObject>::iterator newEnd = std::remove_if(
        objects.begin(),
        objects.end(),
        [&](const GameObject& o)
        {
            return removed.count(o.id) > 0;
        }
    );
    objects.erase(newEnd, objects.end());

    RebuildIndex();

    for (GameObject& remaining : objects)
    {
        std::map<std::string, ObjectFields>::iterator scriptIt = remaining.scriptObjects.begin();
        while (scriptIt != remaining.scriptObjects.end())
        {
            ObjectFields& fields = scriptIt->second;
            ObjectFields::iterator fieldIt = fields.begin();

            while (fieldIt != fields.end())
            {
                if (removed.count(fieldIt->second))
                {
                    fieldIt = fields.erase(fieldIt);
                }
                else
                {
                    ++fieldIt;
                }
            }

            if (fields.empty())
            {
                scriptIt = remaining.scriptObjects.erase(scriptIt);
            }
            else
            {
                ++scriptIt;
            }
        }

        // Clear dangling object refs inside scriptFields
        std::map<std::string, ScriptFieldMap>::iterator typedScriptIt = remaining.scriptFields.begin();
        while (typedScriptIt != remaining.scriptFields.end())
        {
            ScriptFieldMap& fields = typedScriptIt->second;
            ScriptFieldMap::iterator fieldIt = fields.begin();

            while (fieldIt != fields.end())
            {
                if (std::holds_alternative<GameObjectReference>(fieldIt->second) &&
                    removed.count(std::get<GameObjectReference>(fieldIt->second).id) > 0)
                {
                    fieldIt = fields.erase(fieldIt);
                }
                else
                {
                    ++fieldIt;
                }
            }

            if (fields.empty())
            {
                typedScriptIt = remaining.scriptFields.erase(typedScriptIt);
            }
            else
            {
                ++typedScriptIt;
            }
        }
    }

    if (removed.count(dayNight.sun) || removed.count(dayNight.moon))
    {
        dayNight.enabled = false;
    }

    uint32_t* dayNightRefs[] = {
        &dayNight.sun,
        &dayNight.moon,
        &dayNight.sunVisual,
        &dayNight.moonVisual
    };
    for (uint32_t* reference : dayNightRefs)
    {
        if (removed.count(*reference))
        {
            *reference = 0;
        }
    }

    return true;
}

void Scene::ValidateHierarchy() const
{
    std::unordered_set<uint32_t> ids;

    for (const GameObject& object : objects)
    {
        if (!object.id ||
            object.id == std::numeric_limits<uint32_t>::max() ||
            !ids.insert(object.id).second)
        {
            throw std::runtime_error("Duplicate or invalid ID.");
        }
    }

    for (const GameObject& o : objects)
    {
        if (o.parent && !Find(o.parent))
        {
            throw std::runtime_error("Parent object not found.");
        }
        WorldMatrix(o.id);
    }

    if (dayNight.enabled)
    {
        const GameObject* sun = Find(dayNight.sun);
        const GameObject* moon = Find(dayNight.moon);

        if (!sun || !moon ||
            !sun->light || !moon->light ||
            sun->light->type != LightType::Directional ||
            moon->light->type != LightType::Directional)
        {
            throw std::runtime_error("Invalid day/night cycle lights.");
        }

        if ((dayNight.sunVisual && !Find(dayNight.sunVisual)) ||
            (dayNight.moonVisual && !Find(dayNight.moonVisual)))
        {
            throw std::runtime_error("Day/night cycle model not found.");
        }
    }
}

void Scene::UpdateDayNight(float dt)
{
    if (!dayNight.enabled)
    {
        return;
    }

    if (!std::isfinite(dt) || dt < 0.0f ||
        !std::isfinite(dayNight.duration) || dayNight.duration < 0.1f)
    {
        return;
    }

    const double nextAngle = std::fmod(
        static_cast<double>(dayNight.angle) + (360.0 / static_cast<double>(dayNight.duration)) * dt,
        360.0
    );
    dayNight.angle = static_cast<float>(nextAngle);

    if (dayNight.angle < 0.0f)
    {
        dayNight.angle += 360.0f;
    }

    const float height = std::cos(glm::radians(dayNight.angle));
    const float daylight = glm::smoothstep(-0.16f, 0.25f, height);
    const float twilight = (1.0f - glm::smoothstep(0.045f, 0.4f, std::abs(height)))
        * glm::smoothstep(-0.28f, -0.065f, height);

    const glm::vec3 sunColor = glm::mix(
        glm::vec3(1.0f, 0.76f, 0.52f),
        glm::vec3(1.0f, 0.98f, 0.94f),
        glm::smoothstep(0.025f, 0.5f, height)
    );
    const float sunIntensity = glm::smoothstep(0.0f, 0.14f, height)
        * glm::mix(0.35f, 1.0f, glm::smoothstep(0.0f, 0.85f, height));

    const float moonHeight = -height;
    const float moonIntensity = 0.14f
        * glm::smoothstep(0.0f, 0.2f, moonHeight)
        * glm::mix(0.35f, 1.0f, glm::smoothstep(0.0f, 0.8f, moonHeight));

    UpdateOrbitBody(
        *this,
        dayNight.radius,
        dayNight.sun,
        dayNight.sunVisual,
        dayNight.angle,
        height,
        sunColor,
        sunIntensity
    );
    UpdateOrbitBody(
        *this,
        dayNight.radius,
        dayNight.moon,
        dayNight.moonVisual,
        dayNight.angle + 180.0f,
        moonHeight,
        glm::vec3(0.78f, 0.85f, 1.0f),
        moonIntensity
    );

    lighting.ambientColor = glm::mix(
        glm::vec3(0.65f, 0.72f, 0.86f),
        glm::vec3(0.93f, 0.97f, 1.0f),
        daylight
    );
    lighting.ambientColor = glm::mix(
        lighting.ambientColor,
        glm::vec3(1.0f, 0.91f, 0.79f),
        twilight * 0.8f
    );
    lighting.ambientIntensity = glm::mix(0.025f, 0.18f, daylight) + 0.07f * twilight;

    lighting.background = glm::mix(
        glm::vec3(0.012f, 0.018f, 0.038f),
        glm::vec3(0.42f, 0.62f, 0.83f),
        daylight
    );
    lighting.background = glm::mix(
        lighting.background,
        glm::vec3(0.82f, 0.5f, 0.3f),
        twilight * 0.9f
    );
}

void Scene::Save(const std::filesystem::path& path) const
{
    Write(path, EncodeSceneData(*this));
}

Scene Scene::Load(const std::filesystem::path& path)
{
    std::ifstream in(path);
    if (!in)
    {
        throw std::runtime_error("Could not open: " + path.string());
    }

    const std::string text(
        (std::istreambuf_iterator<char>(in)),
        std::istreambuf_iterator<char>()
    );
    return FromJsonString(text);
}

std::string Scene::ToJsonString() const
{
    return EncodeSceneData(*this).dump();
}

Scene Scene::FromJsonString(const std::string& text)
{
    const Json data = Json::parse(text);
    const std::string format = data.value("format", std::string{});

    if ((format != "zeal-scene" && format != "myengine-scene") || data.at("version") != 1)
    {
        throw std::runtime_error("Unsupported format.");
    }

    const Json& list = data.at("objects");
    if (!list.is_array() || list.size() > ZealConstants::Scene::MaxObjects)
    {
        throw std::runtime_error("Invalid object list.");
    }

    Scene scene;

    if (data.contains("lighting"))
    {
        const Json& l = data.at("lighting");
        if (l.contains("position"))
        {
            scene.lighting.position = ReadVec(l.at("position"));
        }
        if (l.contains("background"))
        {
            scene.lighting.background = ReadVec(l.at("background"));
        }
        if (l.contains("ambientColor"))
        {
            scene.lighting.ambientColor = ReadVec(l.at("ambientColor"));
        }

        scene.lighting.ambientIntensity = Number(
            l,
            "ambientIntensity",
            scene.lighting.ambientIntensity,
            0.0f,
            1000.0f
        );

        if (l.contains("fog") && l.at("fog").is_object())
        {
            const Json& f = l.at("fog");
            scene.lighting.fog.enabled = f.value("enabled", scene.lighting.fog.enabled);
            if (f.contains("color")) scene.lighting.fog.color = ReadVec(f.at("color"));
            if (f.contains("sunScatterColor")) scene.lighting.fog.sunScatterColor = ReadVec(f.at("sunScatterColor"));
            scene.lighting.fog.density = Number(f, "density", scene.lighting.fog.density, ZealConstants::SceneFog::MinDensity, ZealConstants::SceneFog::MaxDensity);
            scene.lighting.fog.startDistance = Number(f, "startDistance", scene.lighting.fog.startDistance, ZealConstants::SceneFog::MinStartDistance, ZealConstants::SceneFog::MaxStartDistance);
            scene.lighting.fog.heightFalloff = Number(f, "heightFalloff", scene.lighting.fog.heightFalloff, ZealConstants::SceneFog::MinHeightFalloff, ZealConstants::SceneFog::MaxHeightFalloff);
            scene.lighting.fog.baseHeight = Number(f, "baseHeight", scene.lighting.fog.baseHeight, ZealConstants::SceneFog::MinBaseHeight, ZealConstants::SceneFog::MaxBaseHeight);
            scene.lighting.fog.maxOpacity = Number(f, "maxOpacity", scene.lighting.fog.maxOpacity, ZealConstants::SceneFog::OpacityFloor, ZealConstants::SceneFog::OpacityCeiling);
            scene.lighting.fog.sunScatterIntensity = Number(f, "sunScatterIntensity", scene.lighting.fog.sunScatterIntensity, ZealConstants::SceneFog::MinSunScatterIntensity, ZealConstants::SceneFog::MaxSunScatterIntensity);
            scene.lighting.fog.skyFogBlend = Number(f, "skyFogBlend", scene.lighting.fog.skyFogBlend, ZealConstants::SceneFog::MinSkyFogBlend, ZealConstants::SceneFog::MaxSkyFogBlend);
        }

        scene.lighting.shadowsEnabled = l.value("shadowsEnabled", scene.lighting.shadowsEnabled);
        scene.lighting.ssaoEnabled = l.value("ssaoEnabled", scene.lighting.ssaoEnabled);
        scene.lighting.skyboxEnabled = l.value("skyboxEnabled", scene.lighting.skyboxEnabled);
        scene.lighting.bloomEnabled = l.value("bloomEnabled", scene.lighting.bloomEnabled);
        scene.lighting.fxaaEnabled = l.value("fxaaEnabled", scene.lighting.fxaaEnabled);
        scene.lighting.exposure = Number(
            l,
            "exposure",
            scene.lighting.exposure,
            ZealConstants::Editor::SceneSettingsPanel::MinExposure,
            ZealConstants::Editor::SceneSettingsPanel::MaxExposure
        );
        scene.lighting.bloomThreshold = Number(
            l,
            "bloomThreshold",
            scene.lighting.bloomThreshold,
            ZealConstants::Editor::SceneSettingsPanel::MinBloomThreshold,
            ZealConstants::Editor::SceneSettingsPanel::MaxBloomThreshold
        );
        scene.lighting.bloomIntensity = Number(
            l,
            "bloomIntensity",
            scene.lighting.bloomIntensity,
            ZealConstants::Editor::SceneSettingsPanel::MinBloomIntensity,
            ZealConstants::Editor::SceneSettingsPanel::MaxBloomIntensity
        );

        for (int i = 0; i < 3; ++i)
        {
            if (scene.lighting.background[i] < 0.0f || scene.lighting.background[i] > 1.0f ||
                scene.lighting.ambientColor[i] < 0.0f || scene.lighting.ambientColor[i] > 1.0f)
            {
                throw std::runtime_error("Invalid scene color.");
            }
        }
    }

    if (data.contains("editorView"))
    {
        const Json& v = data.at("editorView");
        scene.view.showGrid = v.value("showGrid", true);
        scene.view.highlightSelection = v.value("highlightSelection", true);
        scene.view.showHelpers = v.value("showHelpers", true);

        if (v.contains("camera"))
        {
            const Json& c = v.at("camera");
            scene.view.position = ReadVec(c.at("position"));
            scene.view.yaw = Number(c, "yaw", ZealConstants::SceneView::DefaultYaw, ZealConstants::SceneView::MinYaw, ZealConstants::SceneView::MaxYaw);
            scene.view.pitch = Number(c, "pitch", ZealConstants::SceneView::DefaultPitch, -ZealConstants::Camera::PitchLimitDegrees, ZealConstants::Camera::PitchLimitDegrees);
            scene.view.fov = Number(c, "fov", ZealConstants::SceneView::DefaultFov, ZealConstants::SceneView::MinFov, ZealConstants::SceneView::MaxFov);
            scene.view.nearPlane = Number(c, "near", ZealConstants::SceneView::DefaultNearPlane, ZealConstants::SceneView::MinNearPlane, ZealConstants::SceneView::MaxNearPlane);
            scene.view.farPlane = Number(
                c,
                "far",
                1000.0f,
                scene.view.nearPlane + 0.00001f,
                100000.0f
            );
            scene.view.hasCamera = true;
        }
    }

    if (data.contains("dayNight"))
    {
        const Json& c = data.at("dayNight");
        scene.dayNight.enabled = c.value("enabled", false);
        scene.dayNight.angle = Number(c, "angle", ZealConstants::DayNightCycle::DefaultAngle, ZealConstants::DayNightCycle::MinAngle, ZealConstants::DayNightCycle::MaxAngle);
        scene.dayNight.duration = Number(c, "duration", ZealConstants::DayNightCycle::DefaultDuration, ZealConstants::DayNightCycle::MinDuration, ZealConstants::DayNightCycle::MaxDuration);
        scene.dayNight.radius = Number(c, "radius", ZealConstants::DayNightCycle::DefaultRadius, ZealConstants::DayNightCycle::MinRadius, ZealConstants::DayNightCycle::MaxRadius);
        scene.dayNight.sun = Id(c, "sun");
        scene.dayNight.moon = Id(c, "moon");
        scene.dayNight.sunVisual = Id(c, "sunVisual");
        scene.dayNight.moonVisual = Id(c, "moonVisual");
    }

    if (data.contains("destruction") && data.at("destruction").is_object())
    {
        const Json& d = data.at("destruction");
        scene.maxActiveDebris = std::clamp(d.value("maxActiveDebris", 512), 1, 4096);
    }

    std::unordered_set<uint32_t> ids;
    for (const Json& item : list)
    {
        GameObject object = Decode(item);
        if (!object.id || !ids.insert(object.id).second)
        {
            throw std::runtime_error("Duplicate or invalid ID.");
        }

        const uint32_t ns = object.id >> kIdNamespaceShift;
        const uint32_t local = object.id & kIdLocalMask;
        if (ns == 0 && local < kIdLocalMask)
        {
            scene.nextId = std::max(scene.nextId, local + 1);
        }

        scene.objects.push_back(std::move(object));
    }

    scene.RebuildIndex();
    scene.ValidateHierarchy();
    scene.UpdateDayNight(0.0f);
    return scene;
}

std::string Scene::EncodeObjectJson(const GameObject& object)
{
    return Encode(object).dump();
}

GameObject Scene::DecodeObjectJson(const std::string& text)
{
    return Decode(Json::parse(text));
}

void Scene::SavePrefab(const GameObject& object, const std::filesystem::path& path)
{
    Json data = Encode(object);
    data.erase("id");
    data["parent"] = 0;
    data.erase("scriptObjects");

    Write(path, 
    {
        { "format", "zeal-prefab" },
        { "version", 1 },
        { "object", data }
    });
}

GameObject Scene::LoadPrefab(const std::filesystem::path& path)
{
    GameObject object = Decode(Read(path, "zeal-prefab", "myengine-prefab").at("object"));
    object.parent = 0;
    return object;
}

void Scene::SavePrefabSubtree(uint32_t rootId, const std::filesystem::path& path) const
{
    if (!Find(rootId))
    {
        throw std::runtime_error("Prefab root not found.");
    }

    // Collect root and descendants in parent-before-child order
    std::vector<uint32_t> order;
    std::unordered_set<uint32_t> subtreeIds;
    order.push_back(rootId);
    subtreeIds.insert(rootId);

    for (std::size_t i = 0; i < order.size(); i++)
    {
        const uint32_t currentId = order[i];
        for (const GameObject& o : objects)
        {
            if (o.parent == currentId && subtreeIds.insert(o.id).second)
            {
                order.push_back(o.id);
            }
        }
    }

    Json list = Json::array();
    for (std::size_t i = 0; i < order.size(); i++)
    {
        GameObject copy = *Find(order[i]);
        if (copy.id == rootId)
        {
            copy.parent = 0;
        }

        // Strip object refs that point outside this prefab subtree
        std::map<std::string, ObjectFields>::iterator objScriptIt = copy.scriptObjects.begin();
        while (objScriptIt != copy.scriptObjects.end())
        {
            ObjectFields& fields = objScriptIt->second;
            ObjectFields::iterator fieldIt = fields.begin();
            while (fieldIt != fields.end())
            {
                if (subtreeIds.count(fieldIt->second) == 0)
                {
                    fieldIt = fields.erase(fieldIt);
                }
                else
                {
                    ++fieldIt;
                }
            }

            if (fields.empty())
            {
                objScriptIt = copy.scriptObjects.erase(objScriptIt);
            }
            else
            {
                ++objScriptIt;
            }
        }

        std::map<std::string, ScriptFieldMap>::iterator typedScriptIt = copy.scriptFields.begin();
        while (typedScriptIt != copy.scriptFields.end())
        {
            ScriptFieldMap& fields = typedScriptIt->second;
            ScriptFieldMap::iterator fieldIt = fields.begin();
            while (fieldIt != fields.end())
            {
                if (std::holds_alternative<GameObjectReference>(fieldIt->second) &&
                    subtreeIds.count(std::get<GameObjectReference>(fieldIt->second).id) == 0)
                {
                    fieldIt = fields.erase(fieldIt);
                }
                else
                {
                    ++fieldIt;
                }
            }

            if (fields.empty())
            {
                typedScriptIt = copy.scriptFields.erase(typedScriptIt);
            }
            else
            {
                ++typedScriptIt;
            }
        }

        list.push_back(Encode(copy));
    }

    Write(path, {
        { "format", "zeal-prefab" },
        { "version", 2 },
        { "objects", list }
    });
}

PrefabAsset Scene::LoadPrefabAsset(const std::filesystem::path& path)
{
    std::ifstream in(path);
    if (!in)
    {
        throw std::runtime_error("Could not open: " + path.string());
    }

    const Json data = Json::parse(in);
    const std::string format = data.value("format", std::string());
    const int version = data.at("version").get<int>();

    if ((format != "zeal-prefab" && format != "myengine-prefab") || (version != 1 && version != 2))
    {
        throw std::runtime_error("Unsupported prefab format.");
    }

    PrefabAsset asset;
    if (version == 1)
    {
        GameObject obj = Decode(data.at("object"));
        obj.parent = 0;
        asset.objects.push_back(std::move(obj));
        return asset;
    }

    const Json& list = data.at("objects");
    if (!list.is_array() || list.empty())
    {
        throw std::runtime_error("Invalid prefab object list.");
    }

    for (const Json& item : list)
    {
        asset.objects.push_back(Decode(item));
    }

    return asset;
}

uint32_t Scene::InstantiatePrefab(const PrefabAsset& prefab, const glm::vec3& position)
{
    if (prefab.objects.empty())
    {
        return 0;
    }

    std::unordered_map<uint32_t, uint32_t> idRemap;
    std::vector<uint32_t> createdIds;
    createdIds.reserve(prefab.objects.size());
    uint32_t newRootId = 0;

    // Pass 1: spawn all objects and build oldId -> newId map
    for (std::size_t i = 0; i < prefab.objects.size(); i++)
    {
        GameObject obj = prefab.objects[i];
        const uint32_t oldId = obj.id;
        const uint32_t oldParent = obj.parent;

        if (i == 0)
        {
            obj.parent = 0;
            obj.transform.position = position;
        }
        else
        {
            const std::unordered_map<uint32_t, uint32_t>::const_iterator parentIt = idRemap.find(oldParent);
            obj.parent = (parentIt != idRemap.end()) ? parentIt->second : newRootId;
        }

        obj.id = 0;
        const uint32_t newId = Add(std::move(obj));
        createdIds.push_back(newId);

        if (oldId != 0)
        {
            idRemap[oldId] = newId;
        }
        if (i == 0)
        {
            newRootId = newId;
        }
    }

    // Pass 2: remap internal GameObject references inside scripts
    for (std::size_t i = 0; i < createdIds.size(); i++)
    {
        GameObject* created = Find(createdIds[i]);
        if (created == nullptr)
        {
            continue;
        }

        for (std::pair<const std::string, ObjectFields>& scriptEntry : created->scriptObjects)
        {
            for (std::pair<const std::string, std::uint32_t>& fieldEntry : scriptEntry.second)
            {
                const std::unordered_map<uint32_t, uint32_t>::const_iterator targetIt = idRemap.find(fieldEntry.second);
                if (targetIt != idRemap.end())
                {
                    fieldEntry.second = targetIt->second;
                }
            }
        }

        for (std::pair<const std::string, ScriptFieldMap>& scriptEntry : created->scriptFields)
        {
            for (std::pair<const std::string, ScriptFieldValue>& fieldEntry : scriptEntry.second)
            {
                if (std::holds_alternative<GameObjectReference>(fieldEntry.second))
                {
                    GameObjectReference& ref = std::get<GameObjectReference>(fieldEntry.second);
                    const std::unordered_map<uint32_t, uint32_t>::const_iterator targetIt = idRemap.find(ref.id);
                    if (targetIt != idRemap.end())
                    {
                        ref.id = targetIt->second;
                    }
                }
            }
        }
    }

    return newRootId;
}

void Scene::RebuildIndex()
{
    idToIndex.clear();
    idToIndex.reserve(objects.size());

    for (std::size_t i = 0; i < objects.size(); i++)
    {
        idToIndex[objects[i].id] = i;
    }
    InvalidateWorldCache();
}

const  Scene::WorldMatrixCache& Scene::ResolveWorldMatrix(uint32_t id, int depth) const
{
    //A max cicle depth too long and this shiit will take decades to find something
    if (depth > ZealConstants::Scene::MaxHierarchyDepth)
    {
       throw std::runtime_error("Hierarchy contains a cycle or is nested too deeply");
    }

    const GameObject* object = Find(id);

    if (object == nullptr)
    {
       throw std::runtime_error("Parent reference does not exist.");
    }

    //If it has a parent we go to parent first, we get the matrix y version
    glm::mat4 parentMatrix(1.f);
    uint64_t parentVersion = 0;

    if (object->parent != 0)
    {
        const WorldMatrixCache& parentEntry = ResolveWorldMatrix(object->parent, depth + 1);
        parentMatrix = parentEntry.matrix;
        parentVersion = parentEntry.version;
    }

    // cache for not recalculating everything if it does not move

    WorldMatrixCache& entry = worldCache[id];

    
    const bool needsRecalc = entry.dirty ||
        entry.cachedParent != object->parent ||
        entry.cachePosition != object->transform.position ||
        entry.cacheRotation != object->transform.rotation ||
        entry.cacheScale != object->transform.scale ||
        (object->parent != 0 && entry.parentVersion != parentVersion);


    //If something chaged multiply matrix and up the verwsion
    if (needsRecalc)
    {
        entry.matrix = parentMatrix * object->transform.Matrix();
        entry.cachePosition = object->transform.position;
        entry.cacheRotation = object->transform.rotation;
        entry.cacheScale = object->transform.scale;
        entry.cachedParent = object->parent;
        entry.parentVersion = parentVersion;
        entry.version = nextWorldVersion++;
        entry.dirty = false;
    }

    return entry;

}

void Scene::MarkTransformDirty(uint32_t id) 
{
    const std::unordered_map<uint32_t, WorldMatrixCache>::iterator it = worldCache.find(id);
    if (it != worldCache.end())
    {
        it->second.dirty = true;
    };

}

void Scene::InvalidateWorldCache()
{
    worldCache.clear();
}
