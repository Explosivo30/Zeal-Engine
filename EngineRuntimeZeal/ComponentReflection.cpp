#include "ZealConstants.h"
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

Vector2 ToVector2(const glm::vec2& v) {
    return Vector2{v.x, v.y};
}

glm::vec2 FromVector2(const Vector2& v) {
    return glm::vec2(v.x, v.y);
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

    fields.FloatRange("intensity", "Intensity", light.intensity, ZealConstants::Light::MinIntensity, ZealConstants::Light::Inspector::MaxIntensity);
    if (light.type != LightType::Directional) {
        fields.FloatRange("range", "Range", light.range, ZealConstants::Light::MinRange, ZealConstants::Light::Inspector::MaxRange);
    }
    if (light.type == LightType::Spot) {
        const float maxInner = std::min(light.outerAngle, 89.8f);
        fields.FloatRange("innerAngle", "Inner Cone", light.innerAngle, ZealConstants::Light::MinInnerAngle, maxInner);
        fields.FloatRange("outerAngle", "Outer Cone", light.outerAngle, light.innerAngle, ZealConstants::Light::MaxOuterAngle);
        fields.Bool("followCamera", "Follow Cam", light.followCamera);
    }
}

void ReflectComponent(FieldVisual& fields, CameraComponent& camera) {
    fields.Bool("main", "Main Camera", camera.main);
    fields.Bool("usePhysicalLens", "Physical Lens (mm)", camera.usePhysicalLens);
    if (camera.usePhysicalLens) {
        fields.FloatRange("focalLengthMm", "Focal Length (mm)", camera.focalLengthMm, ZealConstants::Camera::Inspector::MinFocalLengthMm, ZealConstants::Camera::Inspector::MaxFocalLengthMm);
        fields.FloatRange("sensorHeightMm", "Sensor Height (mm)", camera.sensorHeightMm, ZealConstants::Camera::Inspector::MinSensorHeightMm, ZealConstants::Camera::Inspector::MaxSensorHeightMm);
    } else {
        fields.FloatRange("fov", "Field of View", camera.fov, ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
    }
    fields.FloatRange("moveSpeed", "Move Speed", camera.moveSpeed, ZealConstants::Camera::MinMoveSpeed, ZealConstants::Camera::MaxMoveSpeed);

    const float maxNear = std::max(0.02f, camera.farPlane - 0.1f);
    fields.FloatRange("nearPlane", "Near Plane", camera.nearPlane, ZealConstants::Camera::Inspector::MinNearPlane, maxNear);
    const float minFar = camera.nearPlane + 0.1f;
    fields.FloatRange("farPlane", "Far Plane", camera.farPlane, minFar, ZealConstants::Camera::Inspector::MaxFarPlane);
}

void ReflectComponent(FieldVisual& fields, DecalComponent& decal) {
    AssetReference texRef{decal.texture, AssetRefKind::Texture};
    fields.Asset("texture", "Texture", texRef);
    decal.texture = texRef.key;

    Color col = ToColor(decal.color);
    fields.ColorField("color", "Color", col);
    decal.color = ToVec4Color(col);

    fields.FloatRange("opacity", "Opacity", decal.opacity, ZealConstants::Decal::MinOpacity, ZealConstants::Decal::MaxOpacity);
    fields.FloatRange("normalAngleFade", "Angle Fade", decal.normalAngleFade, ZealConstants::Decal::Inspector::MinNormalAngleFade, ZealConstants::Decal::Inspector::MaxNormalAngleFade);
    fields.Int("sortOrder", "Sort Order", decal.sortOrder);
}

void ReflectComponent(FieldVisual& fields, RigidBodyComponent& rb) {
    static const char* kBodyTypes[] = {"Static", "Kinematic", "Dynamic"};
    int bodyIdx = static_cast<int>(rb.bodyType);
    fields.EnumField("bodyType", "Body Type", bodyIdx, kBodyTypes, 3);
    rb.bodyType = static_cast<BodyType>(std::clamp(bodyIdx, 0, 2));

    fields.FloatRange("friction", "Friction", rb.friction, ZealConstants::RigidBody::MinFriction, ZealConstants::RigidBody::MaxFriction);
    fields.FloatRange("restitution", "Restitution", rb.restitution, ZealConstants::RigidBody::MinRestitution, ZealConstants::RigidBody::MaxRestitution);

    if (rb.bodyType == BodyType::Dynamic) {
        fields.FloatRange("mass", "Mass", rb.mass, ZealConstants::RigidBody::Inspector::MinMass, ZealConstants::RigidBody::MaxMass);
        fields.FloatRange("linearDamping", "Linear Damp", rb.linearDamping, ZealConstants::RigidBody::MinLinearDamping, ZealConstants::RigidBody::MaxLinearDamping);
        fields.FloatRange("angularDamping", "Angular Damp", rb.angularDamping, ZealConstants::RigidBody::MinAngularDamping, ZealConstants::RigidBody::MaxAngularDamping);
        fields.Bool("useGravity", "Use Gravity", rb.useGravity);
        if (rb.useGravity) {
            fields.FloatRange("gravityScale", "Gravity Scale", rb.gravityScale, ZealConstants::RigidBody::MinGravityScale, ZealConstants::RigidBody::MaxGravityScale);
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

void ReflectComponent(FieldVisual& fields, JointComponent& joint) {
    static const char* kJointTypes[] = {"Fixed", "Hinge", "Slider", "Distance", "Cone"};
    int typeIdx = static_cast<int>(joint.type);
    fields.EnumField("type", "Joint Type", typeIdx, kJointTypes, 5);
    joint.type = static_cast<JointType>(std::clamp(typeIdx, 0, 4));

    GameObjectReference connectedRef{ joint.connectedBodyId };
    fields.Object("connectedBodyId", "Connected Body", connectedRef);
    joint.connectedBodyId = connectedRef.id;

    Vector3 anchor = ToVector3(joint.anchor);
    fields.Vector3Field("anchor", "Anchor (Local)", anchor);
    joint.anchor = FromVector3(anchor);

    fields.Bool("autoConfigureConnectedAnchor", "Auto Connected Anchor", joint.autoConfigureConnectedAnchor);
    if (!joint.autoConfigureConnectedAnchor) {
        Vector3 connAnchor = ToVector3(joint.connectedAnchor);
        fields.Vector3Field("connectedAnchor", "Connected Anchor", connAnchor);
        joint.connectedAnchor = FromVector3(connAnchor);
    }

    if (joint.type == JointType::Hinge || joint.type == JointType::Slider || joint.type == JointType::Cone) {
        Vector3 axis = ToVector3(joint.axis);
        fields.Vector3Field("axis", "Axis", axis);
        joint.axis = FromVector3(axis);
    }

    if (joint.type != JointType::Fixed) {
        fields.Bool("useLimits", "Use Limits", joint.useLimits);
        if (joint.useLimits) {
            fields.Float("limitMin", "Limit Min", joint.limitMin);
            fields.Float("limitMax", "Limit Max", joint.limitMax);
        }
    }

    if (joint.type == JointType::Hinge || joint.type == JointType::Slider || joint.type == JointType::Distance) {
        fields.Bool("useSpring", "Use Spring", joint.useSpring);
        if (joint.useSpring) {
            fields.FloatRange("springFrequency", "Spring Freq (Hz)", joint.springFrequency, ZealConstants::Joint::MinSpringFrequency, ZealConstants::Joint::Inspector::MaxSpringFrequency);
            fields.FloatRange("springDamping", "Spring Damping", joint.springDamping, ZealConstants::Joint::MinSpringDamping, ZealConstants::Joint::Inspector::MaxSpringDamping);
        }
    }

    if (joint.type == JointType::Hinge || joint.type == JointType::Slider) {
        fields.Bool("useMotor", "Use Motor", joint.useMotor);
        if (joint.useMotor) {
            fields.Float("motorTargetVelocity", "Target Velocity", joint.motorTargetVelocity);
            fields.FloatRange("motorMaxForce", "Max Force / Torque", joint.motorMaxForce, ZealConstants::Joint::MinMotorMaxForce, ZealConstants::Joint::Inspector::MaxMotorMaxForce);
        }
    }

    fields.FloatRange("breakForce", "Break Force (0=None)", joint.breakForce, ZealConstants::Joint::MinBreakForce, ZealConstants::Joint::Inspector::MaxBreakForce);
    fields.Bool("collideConnected", "Collide Connected", joint.collideConnected);
}

void ReflectComponent(FieldVisual& fields, DestructibleComponent& ds) {
    fields.Int("chunks", "Chunks (Voronoi)", ds.chunks);
    ds.chunks = std::clamp(ds.chunks, 2, 512);
    fields.Int("seed", "Seed", ds.seed);
    fields.FloatRange("density", "Density", ds.density, 0.1f, 10000.0f);
    fields.FloatRange("internalStrength", "Internal Strength", ds.internalStrength, 0.0f, 100000.0f);
    fields.FloatRange("impactThreshold", "Impact Threshold", ds.impactThreshold, 0.0f, 100000.0f);
    fields.FloatRange("forceMultiplier", "Force Multiplier", ds.forceMultiplier, 0.0f, 20.0f);
    fields.FloatRange("fractureToughness", "Toughness (0=Instant)", ds.fractureToughness, 0.0f, 100000.0f);
    fields.FloatRange("colliderShrink", "Collider Shrink", ds.colliderShrink, 0.90f, 1.0f);
    fields.FloatRange("maxTimerDestruction", "Debris Lifetime (s)", ds.maxTimerDestruction, 0.0f, 600.0f);
    fields.Bool("inheritTimeScale", "Inherit TimeScale", ds.inheritTimeScale);
    fields.Bool("debrisCollideWithDebris", "Debris Self-Collide", ds.debrisCollideWithDebris);

    AssetReference inMat{ ds.insideMaterial, AssetRefKind::Material };
    fields.Asset("insideMaterial", "Inside Material", inMat);
    ds.insideMaterial = inMat.key;

    AssetReference outMat{ ds.outsideMaterial, AssetRefKind::Material };
    fields.Asset("outsideMaterial", "Outside Material", outMat);
    ds.outsideMaterial = outMat.key;

    fields.String("bakedAsset", "Baked (.zealfracture)", ds.bakedAsset);
}

void ReflectComponent(FieldVisual& fields, ClothComponent& cl) {
    fields.Header("Geometry (when using builtin:cloth_plane)");
    fields.IntRange("gridCols", "Grid Columns", cl.gridCols, 2, 128);
    fields.IntRange("gridRows", "Grid Rows", cl.gridRows, 2, 128);
    Vector2 pSize(cl.planeSize.x, cl.planeSize.y);
    fields.Vector2Field("planeSize", "Plane Size (m)", pSize);
    cl.planeSize = { std::clamp(pSize.x, 0.1f, 200.0f), std::clamp(pSize.y, 0.1f, 200.0f) };

    fields.Header("Simulation");
    fields.FloatRange("mass", "Mass", cl.mass, 0.001f, 100.0f);
    Vector3 grav(cl.gravity.x, cl.gravity.y, cl.gravity.z);
    fields.Vector3Field("gravity", "Gravity", grav);
    cl.gravity = { grav.x, grav.y, grav.z };
    fields.FloatRange("damping", "Damping", cl.damping, 0.0f, 1.0f);
    fields.FloatRange("stretchDamping", "Stretch Damping", cl.stretchDamping, 0.0f, 1.0f);
    fields.IntRange("solverIterations", "Solver Iterations", cl.solverIterations, 1, 64);
    fields.IntRange("substeps", "Substeps", cl.substeps, 1, 8);
    fields.FloatRange("stiffnessFactor", "Stiffness", cl.stiffnessFactor, 0.0f, 1.0f);
    fields.FloatRange("maxStretchPercent", "Max Stretch (%)", cl.maxStretchPercent, 0.0f, 300.0f);

    fields.Header("Wind");
    Vector3 w(cl.wind.x, cl.wind.y, cl.wind.z);
    fields.Vector3Field("wind", "Wind Velocity", w);
    cl.wind = { w.x, w.y, w.z };
    fields.FloatRange("windTurbulence", "Turbulence", cl.windTurbulence, 0.0f, 5.0f);

    fields.Header("Pinning");
    static const char* kPinOptions[] = { "None", "Top Vertices (Y)", "Custom Indices" };
    int pinIdx = static_cast<int>(cl.pinningType);
    fields.EnumField("pinningType", "Pinning Mode", pinIdx, kPinOptions, 3);
    cl.pinningType = static_cast<ClothPinningMethod>(std::clamp(pinIdx, 0, 2));
    fields.FloatRange("topVerticesPinPercentage", "Top Pin (%)", cl.topVerticesPinPercentage, 0.0f, 1.0f);

    fields.Header("Collisions");
    fields.Bool("collideWithScene", "Collide With Scene", cl.collideWithScene);
    fields.FloatRange("collisionOffset", "Collision Offset", cl.collisionOffset, 0.0f, 1.0f);

    fields.Header("Tearing");
    fields.Bool("allowTearing", "Allow Tearing", cl.allowTearing);
    fields.FloatRange("tearStretchRatio", "Tear Stretch Ratio", cl.tearStretchRatio, 1.01f, 5.0f);
    fields.FloatRange("minTearExtension", "Min Tear Extension", cl.minTearExtension, 0.0f, 2.0f);
    fields.IntRange("maxTears", "Max Tears (-1=Inf)", cl.maxTears, -1, 10000);
}

void ReflectComponent(FieldVisual& fields, CameraBrainComponent& br) {
    static const char* kBlendStyles[] = { "Cut", "Ease In Out", "Ease In", "Ease Out", "Linear", "Hard In", "Hard Out" };
    int styleIdx = static_cast<int>(br.defaultBlend.style);
    fields.EnumField("defaultBlendStyle", "Default Blend", styleIdx, kBlendStyles, 7);
    br.defaultBlend.style = static_cast<CameraBlendStyle>(std::clamp(styleIdx, 0, 6));
    fields.FloatRange("defaultBlendDuration", "Blend Duration (s)", br.defaultBlend.duration, 0.0f, 10.0f);
    fields.Bool("ignoreTimeScale", "Ignore Time Scale", br.ignoreTimeScale);
}

void ReflectComponent(FieldVisual& fields, VirtualCameraComponent& vc) {
    fields.IntRange("priority", "Priority", vc.priority, -1000, 1000);
    GameObjectReference followRef{ vc.followTargetId };
    fields.Object("followTargetId", "Follow Target", followRef);
    vc.followTargetId = followRef.id;
    GameObjectReference lookRef{ vc.lookAtTargetId };
    fields.Object("lookAtTargetId", "Look At Target", lookRef);
    vc.lookAtTargetId = lookRef.id;

    static const char* kTimeChannels[] = { "World", "Player", "Enemies", "Effects", "UI / Unscaled" };
    int chIdx = static_cast<int>(vc.timeChannel);
    fields.EnumField("timeChannel", "Time Channel", chIdx, kTimeChannels, 5);
    vc.timeChannel = static_cast<std::uint32_t>(std::clamp(chIdx, 0, 4));

    fields.Header("Lens");
    fields.Bool("usePhysicalLens", "Physical Lens (mm)", vc.usePhysicalLens);
    if (vc.usePhysicalLens) {
        fields.FloatRange("focalLengthMm", "Focal Length (mm)", vc.focalLengthMm, 8.0f, 300.0f);
        fields.FloatRange("sensorHeightMm", "Sensor Height (mm)", vc.sensorHeightMm, 6.0f, 70.0f);
    } else {
        fields.FloatRange("fov", "Field of View", vc.fov, ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
    }
    fields.FloatRange("dutchRoll", "Dutch Roll (deg)", vc.dutchRoll, -180.0f, 180.0f);
    fields.FloatRange("nearPlane", "Near Plane", vc.nearPlane, 0.01f, 50.0f);
    fields.FloatRange("farPlane", "Far Plane", vc.farPlane, std::max(vc.nearPlane + 1.0f, 5.0f), 10000.0f);
    fields.FloatRange("focusDistance", "Focus Distance", vc.focusDistance, 0.1f, 500.0f);
    fields.FloatRange("aperture", "Aperture (f-stop)", vc.aperture, 1.0f, 32.0f);

    fields.Header("Body");
    static const char* kBodyModes[] = { "None (Transform)", "Hard Lock", "Transposer", "Framing Transposer", "Orbital", "Tracked Dolly" };
    int bodyIdx = static_cast<int>(vc.bodyMode);
    fields.EnumField("bodyMode", "Body Mode", bodyIdx, kBodyModes, 6);
    vc.bodyMode = static_cast<CameraBodyMode>(std::clamp(bodyIdx, 0, 5));

    if (vc.bodyMode == CameraBodyMode::Transposer || vc.bodyMode == CameraBodyMode::HardLock) {
        static const char* kBindModes[] = { "World Space", "Lock To Target", "Lock No Roll", "Lock With World Up" };
        int bindIdx = static_cast<int>(vc.bindingMode);
        fields.EnumField("bindingMode", "Binding Mode", bindIdx, kBindModes, 4);
        vc.bindingMode = static_cast<CameraBindingMode>(std::clamp(bindIdx, 0, 3));
        Vector3 fo = ToVector3(vc.followOffset);
        fields.Vector3Field("followOffset", "Follow Offset", fo);
        vc.followOffset = FromVector3(fo);
    }
    if (vc.bodyMode == CameraBodyMode::Transposer || vc.bodyMode == CameraBodyMode::FramingTransposer) {
        Vector3 fd = ToVector3(vc.followDamping);
        fields.Vector3Field("followDamping", "Follow Damping (XYZ)", fd);
        vc.followDamping = glm::clamp(FromVector3(fd), glm::vec3(0.0f), glm::vec3(10.0f));
    }
    if (vc.bodyMode == CameraBodyMode::FramingTransposer) {
        fields.FloatRange("cameraDistance", "Camera Distance", vc.cameraDistance, 0.5f, 100.0f);
    }
    if (vc.bodyMode == CameraBodyMode::Orbital) {
        fields.Bool("useInputAxis", "Read Mouse/Stick Input", vc.useInputAxis);
        fields.FloatRange("orbitalRadius", "Orbit Radius", vc.orbitalRadius, 0.5f, 100.0f);
        fields.FloatRange("orbitalYaw", "Initial Yaw", vc.orbitalYaw, -360.0f, 360.0f);
        fields.FloatRange("orbitalPitch", "Initial Pitch", vc.orbitalPitch, -85.0f, 85.0f);
        fields.FloatRange("minPitch", "Min Pitch", vc.minPitch, -85.0f, 85.0f);
        fields.FloatRange("maxPitch", "Max Pitch", vc.maxPitch, vc.minPitch, 85.0f);
        fields.FloatRange("yawSpeed", "Yaw Sensitivity", vc.yawSpeed, 0.01f, 5.0f);
        fields.FloatRange("pitchSpeed", "Pitch Sensitivity", vc.pitchSpeed, 0.01f, 5.0f);
        fields.Bool("invertY", "Invert Y", vc.invertY);
        fields.Bool("recenterToTargetHeading", "Auto Recenter", vc.recenterToTargetHeading);
        if (vc.recenterToTargetHeading) {
            fields.FloatRange("recenterWaitTime", "Recenter Wait (s)", vc.recenterWaitTime, 0.0f, 10.0f);
            fields.FloatRange("recenterTime", "Recenter Time (s)", vc.recenterTime, 0.05f, 10.0f);
        }
        Vector3 fd = ToVector3(vc.followDamping);
        fields.Vector3Field("followDamping", "Follow Damping (XYZ)", fd);
        vc.followDamping = glm::clamp(FromVector3(fd), glm::vec3(0.0f), glm::vec3(10.0f));
    }
    if (vc.bodyMode == CameraBodyMode::TrackedDolly) {
        GameObjectReference trackRef{ vc.dollyTrackId };
        fields.Object("dollyTrackId", "Dolly Track", trackRef);
        vc.dollyTrackId = trackRef.id;
        fields.FloatRange("pathPosition", "Path Position (0-1)", vc.pathPosition, 0.0f, 1.0f);
        fields.Bool("autoDolly", "Auto Dolly (Follow)", vc.autoDolly);
        if (vc.autoDolly) {
            fields.FloatRange("autoDollyOffset", "Auto Dolly Offset", vc.autoDollyOffset, -0.5f, 0.5f);
        }
        Vector3 fd = ToVector3(vc.followDamping);
        fields.Vector3Field("followDamping", "Dolly Damping (XYZ)", fd);
        vc.followDamping = glm::clamp(FromVector3(fd), glm::vec3(0.0f), glm::vec3(10.0f));
    }

    fields.Header("Aim");
    static const char* kAimModes[] = { "None (Transform)", "Hard Look At", "Composer", "POV (First Person)", "Lock-On" };
    int aimIdx = static_cast<int>(vc.aimMode);
    fields.EnumField("aimMode", "Aim Mode", aimIdx, kAimModes, 5);
    vc.aimMode = static_cast<CameraAimMode>(std::clamp(aimIdx, 0, 4));

    if (vc.aimMode != CameraAimMode::None && vc.aimMode != CameraAimMode::POV) {
        Vector3 to = ToVector3(vc.trackedObjectOffset);
        fields.Vector3Field("trackedObjectOffset", "Tracked Offset", to);
        vc.trackedObjectOffset = FromVector3(to);
    }
    if (vc.aimMode == CameraAimMode::Composer) {
        fields.FloatRange("horizontalDamping", "Horizontal Damping", vc.horizontalDamping, 0.0f, 5.0f);
        fields.FloatRange("verticalDamping", "Vertical Damping", vc.verticalDamping, 0.0f, 5.0f);
        fields.FloatRange("screenX", "Screen X", vc.screenX, 0.1f, 0.9f);
        fields.FloatRange("screenY", "Screen Y", vc.screenY, 0.1f, 0.9f);
        fields.FloatRange("deadZoneWidth", "Dead Zone Width", vc.deadZoneWidth, 0.0f, 0.9f);
        fields.FloatRange("deadZoneHeight", "Dead Zone Height", vc.deadZoneHeight, 0.0f, 0.9f);
        fields.FloatRange("softZoneWidth", "Soft Zone Width", vc.softZoneWidth, std::max(vc.deadZoneWidth, 0.05f), 1.0f);
        fields.FloatRange("softZoneHeight", "Soft Zone Height", vc.softZoneHeight, std::max(vc.deadZoneHeight, 0.05f), 1.0f);
        fields.FloatRange("lookaheadTime", "Lookahead Time (s)", vc.lookaheadTime, 0.0f, 1.5f);
        fields.FloatRange("lookaheadSmoothing", "Lookahead Smooth", vc.lookaheadSmoothing, 0.5f, 20.0f);
        fields.Bool("lookaheadIgnoreY", "Lookahead Ignore Y", vc.lookaheadIgnoreY);
    } else if (vc.aimMode == CameraAimMode::POV) {
        fields.Bool("useInputAxis", "Read Mouse/Stick Input", vc.useInputAxis);
        fields.FloatRange("minPitch", "Min Pitch", vc.minPitch, -85.0f, 85.0f);
        fields.FloatRange("maxPitch", "Max Pitch", vc.maxPitch, vc.minPitch, 85.0f);
        fields.FloatRange("yawSpeed", "Yaw Sensitivity", vc.yawSpeed, 0.01f, 5.0f);
        fields.FloatRange("pitchSpeed", "Pitch Sensitivity", vc.pitchSpeed, 0.01f, 5.0f);
        fields.Bool("invertY", "Invert Y", vc.invertY);
    } else if (vc.aimMode == CameraAimMode::LockOn) {
        GameObjectReference lockRef{ vc.lockOnTargetId };
        fields.Object("lockOnTargetId", "Lock-On Enemy", lockRef);
        vc.lockOnTargetId = lockRef.id;
        fields.FloatRange("lockOnBlendWeight", "Enemy Focus Weight", vc.lockOnBlendWeight, 0.0f, 1.0f);
        Vector3 sh = ToVector3(vc.lockOnShoulderOffset);
        fields.Vector3Field("lockOnShoulderOffset", "Shoulder Offset", sh);
        vc.lockOnShoulderOffset = FromVector3(sh);
        fields.FloatRange("lockOnMaxDistance", "Max Lock Distance", vc.lockOnMaxDistance, 2.0f, 200.0f);
        fields.FloatRange("lockOnDamping", "Lock-On Damping", vc.lockOnDamping, 0.0f, 5.0f);
    }

    fields.Header("Target Group Framing");
    fields.Bool("autoFrameTargetGroup", "Auto-Frame Group", vc.autoFrameTargetGroup);
    if (vc.autoFrameTargetGroup) {
        fields.FloatRange("groupFramingSize", "Framing Fill", vc.groupFramingSize, 0.2f, 0.95f);
        fields.FloatRange("groupMinFov", "Group Min FOV", vc.groupMinFov, 15.0f, 120.0f);
        fields.FloatRange("groupMaxFov", "Group Max FOV", vc.groupMaxFov, vc.groupMinFov, 140.0f);
    }

    fields.Header("Obstacle Avoidance");
    fields.Bool("avoidObstacles", "Avoid Obstacles (SphereCast)", vc.avoidObstacles);
    if (vc.avoidObstacles) {
        fields.FloatRange("collisionRadius", "Sphere Radius", vc.collisionRadius, 0.05f, 1.5f);
        fields.FloatRange("collisionBuffer", "Wall Buffer", vc.collisionBuffer, 0.0f, 1.0f);
        fields.FloatRange("minCollisionDistance", "Min Distance", vc.minCollisionDistance, 0.1f, 10.0f);
        fields.FloatRange("collisionDampingIn", "Pull-In Damping", vc.collisionDampingIn, 0.0f, 2.0f);
        fields.FloatRange("collisionDampingOut", "Pull-Out Damping", vc.collisionDampingOut, 0.0f, 3.0f);
    }

    fields.Header("Dynamic FOV & Shake");
    fields.Bool("dynamicFovEnabled", "Dynamic Speed FOV", vc.dynamicFovEnabled);
    if (vc.dynamicFovEnabled) {
        fields.FloatRange("dynamicFovMaxAdd", "Max FOV Delta", vc.dynamicFovMaxAdd, -30.0f, 50.0f);
        fields.FloatRange("dynamicFovReferenceSpeed", "Max Speed Ref (m/s)", vc.dynamicFovReferenceSpeed, 1.0f, 100.0f);
        fields.FloatRange("dynamicFovDamping", "FOV Damping", vc.dynamicFovDamping, 0.02f, 5.0f);
    }
    static const char* kNoisePresets[] = { "None", "Handheld Mild", "Handheld", "Sprint Bob", "Earthquake" };
    int noiseIdx = static_cast<int>(vc.noisePreset);
    fields.EnumField("noisePreset", "Procedural Noise", noiseIdx, kNoisePresets, 5);
    vc.noisePreset = static_cast<CameraNoisePreset>(std::clamp(noiseIdx, 0, 4));
    if (vc.noisePreset != CameraNoisePreset::None) {
        fields.FloatRange("noiseAmplitude", "Noise Amplitude", vc.noiseAmplitude, 0.0f, 5.0f);
        fields.FloatRange("noiseFrequency", "Noise Frequency", vc.noiseFrequency, 0.1f, 5.0f);
    }
    fields.Bool("receiveImpulses", "Receive Shake Impulses", vc.receiveImpulses);
}

void ReflectComponent(FieldVisual& fields, CameraTargetGroupComponent& tg) {
    int count = static_cast<int>(tg.members.size());
    fields.Header("Weighted Targets");
    (void)count;
}

void ReflectComponent(FieldVisual& fields, CameraDollyTrackComponent& dt) {
    fields.Bool("looped", "Looped Spline", dt.looped);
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
        fields.FloatRange("radius", "Radius", collider.radius, ZealConstants::Collider::MinRadius, ZealConstants::Collider::MaxRadius);
    } else if (collider.type == ColliderType::Capsule) {
        fields.FloatRange("radius", "Radius", collider.radius, ZealConstants::Collider::MinRadius, ZealConstants::Collider::MaxRadius);
        const float minH = std::max(0.02f, collider.radius * 2.0f + 0.02f);
        fields.FloatRange("height", "Height", collider.height, minH, ZealConstants::Collider::MaxHeight);
    }
}

void ReflectComponent(FieldVisual& fields, ParticleSystemComponent& ps) {
    fields.Bool("playing", "Playing", ps.playing);
    fields.Bool("loop", "Loop", ps.loop);
    fields.FloatRange("emissionRate", "Rate / sec", ps.emissionRate, ZealConstants::ParticleSystem::MinEmissionRate, ZealConstants::ParticleSystem::Inspector::MaxEmissionRate);
    fields.Int("maxParticles", "Max Particles", ps.maxParticles);
    ps.maxParticles = std::clamp(ps.maxParticles, 1, ZealConstants::ParticleSystem::CapacityLimit);

    static const char* kShapes[] = {"Point", "Sphere", "Cone", "Box"};
    int shapeIdx = static_cast<int>(ps.shape);
    fields.EnumField("shape", "Shape", shapeIdx, kShapes, 4);
    ps.shape = static_cast<EmitterShape>(std::clamp(shapeIdx, 0, 3));

    if (ps.shape == EmitterShape::Sphere || ps.shape == EmitterShape::Cone) {
        fields.FloatRange("shapeRadius", "Radius", ps.shapeRadius, ZealConstants::ParticleSystem::MinShapeRadius, ZealConstants::ParticleSystem::Inspector::MaxShapeRadius);
    }
    if (ps.shape == EmitterShape::Cone) {
        fields.FloatRange("shapeAngleDegrees", "Cone Angle", ps.shapeAngleDegrees, ZealConstants::ParticleSystem::MinShapeAngleDegrees, ZealConstants::ParticleSystem::MaxShapeAngleDegrees);
    }
    if (ps.shape == EmitterShape::Box) {
        Vector3 box = ToVector3(ps.shapeBoxExtents);
        fields.Vector3Field("shapeBoxExtents", "Box Size", box);
        ps.shapeBoxExtents = glm::clamp(FromVector3(box), glm::vec3(0.01f), glm::vec3(50.0f));
    }

    fields.FloatRange("startLifetimeMin", "Min Lifetime", ps.startLifetimeMin, ZealConstants::ParticleSystem::Inspector::MinStartLifetimeMin, ZealConstants::ParticleSystem::Inspector::MaxStartLifetimeMin);
    fields.FloatRange("startLifetimeMax", "Max Lifetime", ps.startLifetimeMax, ps.startLifetimeMin, ZealConstants::ParticleSystem::Inspector::MaxStartLifetimeMax);
    fields.FloatRange("startSpeedMin", "Min Speed", ps.startSpeedMin, ZealConstants::ParticleSystem::MinStartSpeedMin, ZealConstants::ParticleSystem::MaxStartSpeedMin);
    fields.FloatRange("startSpeedMax", "Max Speed", ps.startSpeedMax, ps.startSpeedMin, ZealConstants::ParticleSystem::MaxStartSpeedMax);
    fields.FloatRange("gravity", "Gravity", ps.gravity, ZealConstants::ParticleSystem::Inspector::MinGravity, ZealConstants::ParticleSystem::Inspector::MaxGravity);
    fields.FloatRange("startSize", "Start Size", ps.startSize, ZealConstants::ParticleSystem::Inspector::MinStartSize, ZealConstants::ParticleSystem::Inspector::MaxStartSize);
    fields.FloatRange("endSize", "End Size", ps.endSize, ZealConstants::ParticleSystem::Inspector::MinEndSize, ZealConstants::ParticleSystem::Inspector::MaxEndSize);

    Color startCol = ToColor(ps.startColor);
    fields.ColorField("startColor", "Start Color", startCol);
    ps.startColor = ToVec4Color(startCol);

    Color endCol = ToColor(ps.endColor);
    fields.ColorField("endColor", "End Color", endCol);
    ps.endColor = ToVec4Color(endCol);

    fields.FloatRange("emissiveBoost", "HDR Glow", ps.emissiveBoost, ZealConstants::ParticleSystem::MinEmissiveBoost, ZealConstants::ParticleSystem::Inspector::MaxEmissiveBoost);
    fields.Bool("additiveBlend", "Additive", ps.additiveBlend);

    AssetReference texRef{ps.texture, AssetRefKind::Texture};
    fields.Asset("texture", "Texture", texRef);
    ps.texture = texRef.key;

    fields.Int("flipbookCols", "Flipbook Cols", ps.flipbookCols);
    fields.Int("flipbookRows", "Flipbook Rows", ps.flipbookRows);
    ps.flipbookCols = std::clamp(ps.flipbookCols, 1, 16);
    ps.flipbookRows = std::clamp(ps.flipbookRows, 1, 16);
}

void ReflectComponent(FieldVisual& fields, CharacterControllerComponent& cc) {
    fields.FloatRange("radius", "Radius", cc.radius, 0.05f, 3.0f);
    const float minCapH = 2.0f * cc.radius + 0.02f;
    cc.height = std::max(cc.height, minCapH);
    fields.FloatRange("height", "Height", cc.height, minCapH, 10.0f);
    cc.minHeight = std::clamp(cc.minHeight, minCapH, cc.height);
    fields.FloatRange("minHeight", "Min Height", cc.minHeight, minCapH, cc.height);
    fields.FloatRange("slopeLimit", "Slope Limit", cc.slopeLimit, 1.0f, 89.0f);
    fields.FloatRange("stepOffset", "Step Offset", cc.stepOffset, 0.0f, 2.0f);
    fields.FloatRange("stickToFloorDistance", "Stick To Floor", cc.stickToFloorDistance, 0.0f, 2.0f);
    fields.FloatRange("skinWidth", "Skin Width", cc.skinWidth, 0.002f, 0.2f);
    fields.FloatRange("mass", "Mass (kg)", cc.mass, 1.0f, 5000.0f);
    fields.FloatRange("maxPushStrength", "Push Force (N)", cc.maxPushStrength, 0.0f, 10000.0f);
    fields.Bool("useGravity", "Use Gravity", cc.useGravity);
    fields.FloatRange("gravityScale", "Gravity Scale", cc.gravityScale, -5.0f, 5.0f);
    fields.Bool("enableInnerBody", "Inner Body", cc.enableInnerBody);
    fields.Bool("enhancedInternalEdgeRemoval", "Smooth Edges", cc.enhancedInternalEdgeRemoval);

    Vector3 center = ToVector3(cc.center);
    fields.Vector3Field("center", "Feet Offset", center);
    cc.center = FromVector3(center);

    int layer = static_cast<int>(cc.layer);
    fields.Int("layer", "Layer", layer);
    cc.layer = static_cast<std::uint32_t>(std::clamp(layer, 0, 31));
}

void ReflectComponent(FieldVisual& fields, PlayerComponent& p) {
    fields.FloatRange("speed", "Speed", p.speed, ZealConstants::PlayerController::MinSpeed, ZealConstants::PlayerController::MaxSpeed);
    p.walkSpeed = std::min(p.walkSpeed, p.speed);
    p.crouchSpeed = std::min(p.crouchSpeed, p.speed);
    fields.FloatRange("walkSpeed", "Walk (Shift)", p.walkSpeed, ZealConstants::PlayerController::MinWalkSpeed, p.speed);
    fields.FloatRange("crouchSpeed", "Crouch (Ctrl)", p.crouchSpeed, ZealConstants::PlayerController::MinCrouchSpeed, p.speed);
    fields.FloatRange("jumpSpeed", "Jump", p.jumpSpeed, ZealConstants::PlayerController::MinJumpSpeed, ZealConstants::PlayerController::MaxJumpSpeed);
    fields.FloatRange("sensitivity", "Sensitivity", p.sensitivity, ZealConstants::PlayerController::MinSensitivity, ZealConstants::PlayerController::MaxSensitivity);

    fields.FloatRange("gravity", "Gravity", p.gravity, ZealConstants::PlayerController::MinGravity, ZealConstants::PlayerController::MaxGravity);
    fields.FloatRange("groundAcceleration", "Ground Accel", p.groundAcceleration, ZealConstants::PlayerController::MinGroundAcceleration, ZealConstants::PlayerController::MaxGroundAcceleration);
    fields.FloatRange("airAcceleration", "Air Accel", p.airAcceleration, ZealConstants::PlayerController::MinAirAcceleration, ZealConstants::PlayerController::MaxAirAcceleration);
    fields.FloatRange("airSpeedCap", "Air Speed Cap", p.airSpeedCap, ZealConstants::PlayerController::MinAirSpeedCap, ZealConstants::PlayerController::MaxAirSpeedCap);
    fields.FloatRange("friction", "Friction", p.friction, ZealConstants::PlayerController::MinFriction, ZealConstants::PlayerController::MaxFriction);
    fields.FloatRange("stopSpeed", "Stop Speed", p.stopSpeed, ZealConstants::PlayerController::MinStopSpeed, ZealConstants::PlayerController::MaxStopSpeed);
    fields.FloatRange("stepHeight", "Max Step", p.stepHeight, ZealConstants::PlayerController::MinStepHeight, ZealConstants::PlayerController::MaxStepHeight);
    fields.FloatRange("maxSlope", "Max Slope", p.maxSlope, ZealConstants::PlayerController::SlopeFloor, ZealConstants::PlayerController::SlopeCeiling);

    fields.FloatRange("radius", "Radius", p.radius, ZealConstants::PlayerController::MinRadius, ZealConstants::PlayerController::Inspector::MaxRadius);
    const float minHeight = 2.0f * p.radius + 0.02f;
    p.height = std::max(p.height, minHeight);
    fields.FloatRange("height", "Height", p.height, minHeight, ZealConstants::PlayerController::MaxHeight);
    p.crouchHeight = std::clamp(p.crouchHeight, minHeight, p.height);
    fields.FloatRange("crouchHeight", "Crouch Height", p.crouchHeight, minHeight, p.height);
    p.eyeHeight = std::min(p.eyeHeight, p.height - 0.05f);
    p.crouchEyeHeight = std::min(p.crouchEyeHeight, p.crouchHeight - 0.05f);
    fields.FloatRange("eyeHeight", "Eye Height", p.eyeHeight, ZealConstants::PlayerController::MinEyeHeight, p.height - 0.05f);
    fields.FloatRange("crouchEyeHeight", "Crouch Eyes", p.crouchEyeHeight, ZealConstants::PlayerController::MinCrouchEyeHeight, p.crouchHeight - 0.05f);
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
    fields.FloatRange("masterGain", "Master Gain", listener.masterGain, ZealConstants::AudioListener::MinMasterGain, ZealConstants::AudioListener::MaxMasterGain);
}

void ReflectComponent(FieldVisual& fields, AudioSourceComponent& src) {
    AssetReference clipRef{src.clip, AssetRefKind::Audio};
    fields.Asset("clip", "Audio Clip", clipRef);
    src.clip = clipRef.key;

    static const char* kBuses[] = {"Master", "SFX", "Music", "Voice"};
    int busIdx = static_cast<int>(src.bus);
    fields.EnumField("bus", "Bus", busIdx, kBuses, 4);
    src.bus = static_cast<AudioBus>(std::clamp(busIdx, 0, 3));
    fields.String("mixerGroup", "Mixer Group", src.mixerGroup);

    static const char* kModes[] = {"Memory (SFX)", "Stream (Music)"};
    int modeIdx = static_cast<int>(src.loadMode);
    fields.EnumField("loadMode", "Load Mode", modeIdx, kModes, 2);
    src.loadMode = static_cast<AudioLoadMode>(std::clamp(modeIdx, 0, 1));

    fields.Int("priority", "Priority (0=High)", src.priority);
    src.priority = std::clamp(src.priority, 0, ZealConstants::Audio::LowestPriority);

    fields.FloatRange("volume", "Volume", src.volume, ZealConstants::AudioSource::MinVolume, ZealConstants::AudioSource::MaxVolume);
    fields.FloatRange("pitch", "Pitch", src.pitch, ZealConstants::AudioSource::MinPitch, ZealConstants::AudioSource::MaxPitch);
    fields.Bool("loop", "Loop", src.loop);
    fields.Bool("playOnAwake", "Play On Awake", src.playOnAwake);

    fields.FloatRange("spatialBlend", "Spatial (2D-3D)", src.spatialBlend, ZealConstants::AudioSource::MinSpatialBlend, ZealConstants::AudioSource::MaxSpatialBlend);
    if (src.spatialBlend > 0.001f) {
        fields.FloatRange("minDistance", "Min Distance", src.minDistance, ZealConstants::AudioSource::NearDistanceFloor, ZealConstants::AudioSource::Inspector::NearDistanceCeiling);
        const float minMax = src.minDistance + 0.01f;
        fields.FloatRange("maxDistance", "Max Distance", src.maxDistance, minMax, ZealConstants::AudioSource::FarDistanceCeiling);

        static const char* kRolloffs[] = {"Inverse", "Linear", "Exponential"};
        int rollIdx = static_cast<int>(src.rolloff);
        fields.EnumField("rolloff", "Rolloff", rollIdx, kRolloffs, 3);
        src.rolloff = static_cast<AudioRolloff>(std::clamp(rollIdx, 0, 2));

        fields.Bool("occlusionEnabled", "Raycast Occlusion", src.occlusionEnabled);
        if (src.occlusionEnabled) {
            fields.FloatRange("occlusionVolumeScale", "Occluded Gain", src.occlusionVolumeScale, ZealConstants::AudioSource::MinOcclusionVolumeScale, ZealConstants::AudioSource::MaxOcclusionVolumeScale);
        }
    }
}

void ReflectComponent(FieldVisual& fields, UICanvasComponent& canvas) {
    static const char* kScaleModes[] = {"Constant Pixel Size", "Scale With Screen Size"};
    int modeIdx = static_cast<int>(canvas.scaleMode);
    fields.EnumField("scaleMode", "Scale Mode", modeIdx, kScaleModes, 2);
    canvas.scaleMode = static_cast<UICanvasScaleMode>(std::clamp(modeIdx, 0, 1));

    if (canvas.scaleMode == UICanvasScaleMode::ScaleWithScreenSize) {
        Vector2 refRes = ToVector2(canvas.referenceResolution);
        fields.Vector2Field("referenceResolution", "Reference Resolution", refRes);
        canvas.referenceResolution = glm::max(glm::vec2(320.0f, 200.0f), FromVector2(refRes));
        fields.FloatRange("matchWidthOrHeight", "Match Width/Height", canvas.matchWidthOrHeight, ZealConstants::Canvas::MinMatchWidthOrHeight, ZealConstants::Canvas::MaxMatchWidthOrHeight);
    }

    fields.Int("sortOrder", "Sort Order", canvas.sortOrder);
    canvas.sortOrder = std::clamp(canvas.sortOrder, -1000, 1000);
    fields.Bool("blocksGameplayInput", "Blocks Gameplay Input", canvas.blocksGameplayInput);
}

void ReflectComponent(FieldVisual& fields, RectTransformComponent& rt) {
    Vector2 anchorMin = ToVector2(rt.anchorMin);
    fields.Vector2Field("anchorMin", "Anchor Min", anchorMin);
    rt.anchorMin = glm::clamp(FromVector2(anchorMin), glm::vec2(0.0f), glm::vec2(1.0f));

    Vector2 anchorMax = ToVector2(rt.anchorMax);
    fields.Vector2Field("anchorMax", "Anchor Max", anchorMax);
    rt.anchorMax = glm::clamp(FromVector2(anchorMax), glm::vec2(0.0f), glm::vec2(1.0f));

    Vector2 pivot = ToVector2(rt.pivot);
    fields.Vector2Field("pivot", "Pivot", pivot);
    rt.pivot = glm::clamp(FromVector2(pivot), glm::vec2(0.0f), glm::vec2(1.0f));

    Vector2 pos = ToVector2(rt.anchoredPosition);
    fields.Vector2Field("anchoredPosition", "Position", pos);
    rt.anchoredPosition = FromVector2(pos);

    Vector2 size = ToVector2(rt.sizeDelta);
    fields.Vector2Field("sizeDelta", "Size", size);
    rt.sizeDelta = FromVector2(size);
}

void ReflectComponent(FieldVisual& fields, UIImageComponent& img) {
    AssetReference texRef{img.texture, AssetRefKind::Texture};
    fields.Asset("texture", "Texture", texRef);
    img.texture = texRef.key;

    Color col = ToColor(img.color);
    fields.ColorField("color", "Color", col);
    img.color = ToVec4Color(col);

    fields.FloatRange("cornerRadius", "Corner Radius", img.cornerRadius, ZealConstants::Image::MinCornerRadius, ZealConstants::Image::MaxCornerRadius);
    fields.FloatRange("borderWidth", "Border Width", img.borderWidth, ZealConstants::Image::MinBorderWidth, ZealConstants::Image::MaxBorderWidth);
    if (img.borderWidth > 0.001f) {
        Color borderCol = ToColor(img.borderColor);
        fields.ColorField("borderColor", "Border Color", borderCol);
        img.borderColor = ToVec4Color(borderCol);
    }

    static const char* kFillMethods[] = {"None", "Horizontal", "Vertical"};
    int fillIdx = static_cast<int>(img.fillMethod);
    fields.EnumField("fillMethod", "Fill Method", fillIdx, kFillMethods, 3);
    img.fillMethod = static_cast<UIFillMethod>(std::clamp(fillIdx, 0, 2));
    if (img.fillMethod != UIFillMethod::None) {
        fields.FloatRange("fillAmount", "Fill Amount", img.fillAmount, ZealConstants::Image::MinFillAmount, ZealConstants::Image::MaxFillAmount);
    }

    fields.Bool("raycastTarget", "Raycast Target", img.raycastTarget);
}

void ReflectComponent(FieldVisual& fields, UITextComponent& txt) {
    fields.String("text", "Text", txt.text);
    fields.String("fontAsset", "Font Path", txt.fontAsset);
    fields.FloatRange("fontSize", "Font Size", txt.fontSize, ZealConstants::Text::MinFontSize, ZealConstants::Text::MaxFontSize);

    Color col = ToColor(txt.color);
    fields.ColorField("color", "Color", col);
    txt.color = ToVec4Color(col);

    static const char* kAligns[] = {"Left", "Center", "Right"};
    int alignIdx = static_cast<int>(txt.alignment);
    fields.EnumField("alignment", "Alignment", alignIdx, kAligns, 3);
    txt.alignment = static_cast<UITextAlign>(std::clamp(alignIdx, 0, 2));
    fields.Bool("wordWrap", "Word Wrap", txt.wordWrap);
}

void ReflectComponent(FieldVisual& fields, UIButtonComponent& btn) {
    fields.Bool("interactable", "Interactable", btn.interactable);

    Color normal = ToColor(btn.normalColor);
    fields.ColorField("normalColor", "Normal Color", normal);
    btn.normalColor = ToVec4Color(normal);

    Color hover = ToColor(btn.hoverColor);
    fields.ColorField("hoverColor", "Hover Color", hover);
    btn.hoverColor = ToVec4Color(hover);

    Color pressed = ToColor(btn.pressedColor);
    fields.ColorField("pressedColor", "Pressed Color", pressed);
    btn.pressedColor = ToVec4Color(pressed);

    Color disabled = ToColor(btn.disabledColor);
    fields.ColorField("disabledColor", "Disabled Color", disabled);
    btn.disabledColor = ToVec4Color(disabled);

    fields.String("actionId", "Action ID", btn.actionId);
}

void ReflectComponent(FieldVisual& fields, UISliderComponent& slider) {
    fields.Bool("interactable", "Interactable", slider.interactable);
    fields.Float("minValue", "Min Value", slider.minValue);
    fields.Float("maxValue", "Max Value", slider.maxValue);
    if (slider.maxValue <= slider.minValue) {
        slider.maxValue = slider.minValue + 0.01f;
    }
    fields.FloatRange("value", "Value", slider.value, slider.minValue, slider.maxValue);
    fields.Bool("wholeNumbers", "Whole Numbers", slider.wholeNumbers);

    Color track = ToColor(slider.trackColor);
    fields.ColorField("trackColor", "Track Color", track);
    slider.trackColor = ToVec4Color(track);

    Color fill = ToColor(slider.fillColor);
    fields.ColorField("fillColor", "Fill Color", fill);
    slider.fillColor = ToVec4Color(fill);

    Color handle = ToColor(slider.handleColor);
    fields.ColorField("handleColor", "Handle Color", handle);
    slider.handleColor = ToVec4Color(handle);

    fields.String("settingKey", "Setting Key", slider.settingKey);
}

void ReflectComponent(FieldVisual& fields, UIToggleComponent& toggle) {
    fields.Bool("interactable", "Interactable", toggle.interactable);
    fields.Bool("isOn", "Is On", toggle.isOn);

    Color offCol = ToColor(toggle.offColor);
    fields.ColorField("offColor", "Off Color", offCol);
    toggle.offColor = ToVec4Color(offCol);

    Color onCol = ToColor(toggle.onColor);
    fields.ColorField("onColor", "On Color", onCol);
    toggle.onColor = ToVec4Color(onCol);

    Color checkCol = ToColor(toggle.checkColor);
    fields.ColorField("checkColor", "Check Color", checkCol);
    toggle.checkColor = ToVec4Color(checkCol);

    fields.String("settingKey", "Setting Key", toggle.settingKey);
}

void ReflectComponent(FieldVisual& fields, NavMeshSurfaceComponent& surface) {
    fields.FloatRange("agentRadius", "Agent Radius", surface.agentRadius, ZealConstants::NavMeshSurface::MinAgentRadius, ZealConstants::NavMeshSurface::MaxAgentRadius);
    fields.FloatRange("agentHeight", "Agent Height", surface.agentHeight, ZealConstants::NavMeshSurface::MinAgentHeight, ZealConstants::NavMeshSurface::MaxAgentHeight);
    fields.FloatRange("maxSlope", "Max Slope (deg)", surface.maxSlope, ZealConstants::NavMeshSurface::SlopeFloor, ZealConstants::NavMeshSurface::SlopeCeiling);
    fields.FloatRange("maxClimb", "Max Step Height", surface.maxClimb, ZealConstants::NavMeshSurface::ClimbFloor, ZealConstants::NavMeshSurface::ClimbCeiling);
    fields.FloatRange("cellSize", "Cell Size", surface.cellSize, ZealConstants::NavMeshSurface::MinCellSize, ZealConstants::NavMeshSurface::MaxCellSize);
    fields.FloatRange("cellHeight", "Cell Height", surface.cellHeight, ZealConstants::NavMeshSurface::MinCellHeight, ZealConstants::NavMeshSurface::MaxCellHeight);
    fields.Bool("useBounds", "Limit To Bounds", surface.useBounds);
    if (surface.useBounds) {
        Vector3 center = ToVector3(surface.boundsCenter);
        fields.Vector3Field("boundsCenter", "Bounds Center", center);
        surface.boundsCenter = FromVector3(center);

        Vector3 size = ToVector3(surface.boundsSize);
        fields.Vector3Field("boundsSize", "Bounds Size", size);
        surface.boundsSize = glm::max(glm::vec3(1.0f), FromVector3(size));
    }
    fields.Bool("showDebugMesh", "Show Debug Mesh", surface.showDebugMesh);
    fields.String("bakedAsset", "Baked NavMesh", surface.bakedAsset);
}

void ReflectComponent(FieldVisual& fields, NavMeshAgentComponent& agent) {
    fields.FloatRange("speed", "Speed", agent.speed, ZealConstants::NavMeshAgent::MinSpeed, ZealConstants::NavMeshAgent::MaxSpeed);
    fields.FloatRange("acceleration", "Acceleration", agent.acceleration, ZealConstants::NavMeshAgent::MinAcceleration, ZealConstants::NavMeshAgent::MaxAcceleration);
    fields.FloatRange("angularSpeed", "Angular Speed", agent.angularSpeed, ZealConstants::NavMeshAgent::MinAngularSpeed, ZealConstants::NavMeshAgent::MaxAngularSpeed);
    fields.FloatRange("radius", "Radius", agent.radius, ZealConstants::NavMeshAgent::MinRadius, ZealConstants::NavMeshAgent::MaxRadius);
    fields.FloatRange("height", "Height", agent.height, ZealConstants::NavMeshAgent::MinHeight, ZealConstants::NavMeshAgent::MaxHeight);
    fields.FloatRange("stoppingDistance", "Stopping Distance", agent.stoppingDistance, ZealConstants::NavMeshAgent::MinStoppingDistance, ZealConstants::NavMeshAgent::MaxStoppingDistance);
    fields.Bool("autoBraking", "Auto Braking", agent.autoBraking);
    fields.Bool("updateRotation", "Update Rotation", agent.updateRotation);

    static const char* kAvoidance[] = {"None", "Low", "Medium", "High"};
    int qual = std::clamp(agent.avoidanceQuality, 0, 3);
    fields.EnumField("avoidanceQuality", "Obstacle Avoidance", qual, kAvoidance, 4);
    agent.avoidanceQuality = std::clamp(qual, 0, 3);

    static const char* kChannels[] = {"World", "Player", "Enemies", "Effects", "UI"};
    int ch = std::clamp(static_cast<int>(agent.timeChannel), 0, 4);
    fields.EnumField("timeChannel", "Time Channel", ch, kChannels, 5);
    agent.timeChannel = static_cast<std::uint32_t>(std::clamp(ch, 0, 4));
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
