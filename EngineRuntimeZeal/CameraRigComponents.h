#pragma once

#include "ZealConstants.h"
#include "ZealTime.h"

#include <glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

// Blend curve styles for virtual camera transitions (Cinemachine-style + Zeal Director)
enum class CameraBlendStyle : std::uint8_t
{
    Cut = 0,
    EaseInOut = 1,
    EaseIn = 2,
    EaseOut = 3,
    Linear = 4,
    HardIn = 5,
    HardOut = 6
};

struct CameraBlendDefinition
{
    CameraBlendStyle style = CameraBlendStyle::EaseInOut;
    float duration = 0.55f;
};

struct CameraBlendOverride
{
    std::string fromName;
    std::string toName;
    CameraBlendDefinition blend{};
};

// Optional Brain component attached to the Main Camera (auto-synthesized if omitted when VCams exist)
struct CameraBrainComponent
{
    bool enabled = true;
    CameraBlendDefinition defaultBlend{};
    std::vector<CameraBlendOverride> customBlends;
    bool ignoreTimeScale = true;
};

enum class CameraBodyMode : std::uint8_t
{
    None = 0,
    HardLock = 1,
    Transposer = 2,
    FramingTransposer = 3,
    Orbital = 4,
    TrackedDolly = 5
};

enum class CameraBindingMode : std::uint8_t
{
    WorldSpace = 0,
    LockToTarget = 1,
    LockToTargetNoRoll = 2,
    LockToTargetWithWorldUp = 3
};

enum class CameraAimMode : std::uint8_t
{
    None = 0,
    HardLookAt = 1,
    Composer = 2,
    POV = 3,
    LockOn = 4
};

enum class CameraNoisePreset : std::uint8_t
{
    None = 0,
    HandheldMild = 1,
    Handheld = 2,
    SprintBob = 3,
    Earthquake = 4
};

// Virtual Camera component (Cinemachine-inspired + Zeal Director shot foundation)
struct VirtualCameraComponent
{
    bool enabled = true;
    int priority = 10;
    std::uint32_t followTargetId = 0;
    std::uint32_t lookAtTargetId = 0;
    std::uint32_t timeChannel = TimeChannels::World;

    // Lens & cinema parameters
    float fov = ZealConstants::Camera::DefaultFov;
    bool usePhysicalLens = false;
    float focalLengthMm = ZealConstants::Camera::DefaultFocalLengthMm;
    float sensorHeightMm = ZealConstants::Camera::DefaultSensorHeightMm;
    float nearPlane = ZealConstants::Camera::DefaultNearPlane;
    float farPlane = ZealConstants::Camera::DefaultFarPlane;
    float dutchRoll = 0.0f;
    float focusDistance = ZealConstants::CameraView::DefaultFocusDistance;
    float aperture = ZealConstants::CameraView::DefaultAperture;

    // Body (follow, damping, orbital, tracked dolly)
    CameraBodyMode bodyMode = CameraBodyMode::Transposer;
    CameraBindingMode bindingMode = CameraBindingMode::LockToTargetWithWorldUp;
    glm::vec3 followOffset{ 0.0f, 2.0f, -5.0f };
    glm::vec3 followDamping{ 0.25f, 0.25f, 0.25f };
    float cameraDistance = 4.5f;

    // Orbital / POV input parameters
    bool useInputAxis = true;
    float orbitalRadius = 4.5f;
    float orbitalYaw = 0.0f;
    float orbitalPitch = 15.0f;
    float minPitch = -40.0f;
    float maxPitch = 75.0f;
    float yawSpeed = 0.16f;
    float pitchSpeed = 0.14f;
    bool invertY = false;
    bool recenterToTargetHeading = false;
    float recenterWaitTime = 1.5f;
    float recenterTime = 0.8f;

    // Dolly Track parameters
    std::uint32_t dollyTrackId = 0;
    float pathPosition = 0.0f; // 0..1 normalized arc-length
    bool autoDolly = false;
    float autoDollyOffset = 0.0f;

    // Aim (Composer, Lookahead, Lock-On, Target Group auto-framing)
    CameraAimMode aimMode = CameraAimMode::Composer;
    glm::vec3 trackedObjectOffset{ 0.0f, 1.4f, 0.0f };
    float horizontalDamping = 0.15f;
    float verticalDamping = 0.15f;
    float screenX = 0.5f;
    float screenY = 0.5f;
    float deadZoneWidth = 0.12f;
    float deadZoneHeight = 0.12f;
    float softZoneWidth = 0.65f;
    float softZoneHeight = 0.65f;
    float lookaheadTime = 0.15f;
    float lookaheadSmoothing = 6.0f;
    bool lookaheadIgnoreY = true;

    // Lock-On parameters
    std::uint32_t lockOnTargetId = 0;
    float lockOnBlendWeight = 0.55f;
    glm::vec3 lockOnShoulderOffset{ 0.85f, 1.8f, -4.2f };
    float lockOnMaxDistance = 25.0f;
    float lockOnDamping = 0.12f;

    // Target Group framing parameters
    bool autoFrameTargetGroup = true;
    float groupFramingSize = 0.72f;
    float groupMinFov = 35.0f;
    float groupMaxFov = 80.0f;
    float groupMinDistance = 2.5f;
    float groupMaxDistance = 25.0f;

    // Obstacle avoidance (SphereCast pull-in)
    bool avoidObstacles = true;
    float collisionRadius = 0.25f;
    float collisionBuffer = 0.12f;
    float minCollisionDistance = 0.6f;
    float collisionDampingIn = 0.04f;
    float collisionDampingOut = 0.35f;
    std::uint32_t collisionLayerMask = 0xFFFFFFFFu;

    // Dynamic FOV (speed-reactive) & procedural shake/noise
    bool dynamicFovEnabled = false;
    float dynamicFovMaxAdd = 18.0f;
    float dynamicFovReferenceSpeed = 16.0f;
    float dynamicFovDamping = 0.2f;
    CameraNoisePreset noisePreset = CameraNoisePreset::None;
    float noiseAmplitude = 0.5f;
    float noiseFrequency = 1.0f;
    bool receiveImpulses = true;
};

struct CameraTargetGroupMember
{
    std::uint32_t targetId = 0;
    float weight = 1.0f;
    float radius = 0.5f;
};

// Weighted group of targets for combat / multiplayer / boss framing
struct CameraTargetGroupComponent
{
    bool enabled = true;
    std::vector<CameraTargetGroupMember> members;
};

// Catmull-Rom spline track for rail cameras & Zeal Director dolly shots
struct CameraDollyTrackComponent
{
    bool enabled = true;
    bool looped = false;
    std::vector<glm::vec3> waypoints{
        glm::vec3(-4.0f, 1.5f, 0.0f),
        glm::vec3( 0.0f, 2.0f, 2.5f),
        glm::vec3( 4.0f, 1.5f, 0.0f)
    };
};
