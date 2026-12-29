#pragma once

#include "EngineExport.h"
#include "Polar.h"

#include <cstdint>
#include <string>

// Impulse descriptor for 3D / global camera shake & weapon recoil kicks (script-safe)
struct CameraImpulseDesc
{
    Vector3 velocity{ 0.0f, -0.35f, 0.0f };     // Translational kick (meters)
    Vector3 angularKick{ 2.0f, 0.0f, 0.75f };   // Pitch / Yaw / Roll kick (degrees)
    float duration = 0.25f;
    float frequency = 18.0f;
    float decay = 2.0f;
    float dissipationDistance = 0.0f;           // 0 = global; > 0 = 3D distance attenuation radius
};

class CameraRigWorld;

// Script-safe gameplay API for Virtual Cameras, Orbital/Parkour feel, Lock-On, Target Groups, Impulses & Zeal Director
namespace CameraRig
{
    ENGINE_API void Bind(CameraRigWorld* world);
    ENGINE_API void Unbind();

    // Priority & blend control
    ENGINE_API void SetPriority(std::uint32_t vcamObjectId, int priority);
    ENGINE_API int  GetPriority(std::uint32_t vcamObjectId);
    ENGINE_API std::uint32_t GetActiveVirtualCamera();
    ENGINE_API bool IsBlending();
    ENGINE_API float GetBlendProgress();
    ENGINE_API void CutTo(std::uint32_t vcamObjectId);

    // Orbital / POV / Parkour controls
    ENGINE_API void SetOrbitalAngles(std::uint32_t vcamObjectId, float yawDeg, float pitchDeg);
    ENGINE_API Vector2 GetOrbitalAngles(std::uint32_t vcamObjectId);
    ENGINE_API void SetDutchOverride(std::uint32_t vcamObjectId, float dutchDegrees);
    ENGINE_API void ClearDutchOverride(std::uint32_t vcamObjectId);
    ENGINE_API void SetDynamicFovOverride(std::uint32_t vcamObjectId, float extraFovDegrees);
    ENGINE_API void NotifyTargetTeleport(std::uint32_t targetObjectId, const Vector3& positionDelta);

    // Lock-On API
    ENGINE_API void SetLockOnTarget(std::uint32_t vcamObjectId, std::uint32_t enemyObjectId);
    ENGINE_API void ClearLockOn(std::uint32_t vcamObjectId);
    ENGINE_API std::uint32_t GetLockOnTarget(std::uint32_t vcamObjectId);
    ENGINE_API std::uint32_t FindBestLockOnTarget(std::uint32_t vcamObjectId,
                                                  const std::string& tag,
                                                  float maxDistance = 25.0f,
                                                  float maxAngleDeg = 60.0f);

    // Target Group & Dolly Track API
    ENGINE_API void AddTargetGroupMember(std::uint32_t groupObjectId,
                                         std::uint32_t memberId,
                                         float weight = 1.0f,
                                         float radius = 0.5f);
    ENGINE_API void RemoveTargetGroupMember(std::uint32_t groupObjectId, std::uint32_t memberId);
    ENGINE_API void SetDollyPosition(std::uint32_t vcamObjectId, float normalized01);

    // Camera Shake Impulses (Global & 3D Positional) + Weapon Recoil helper
    ENGINE_API void GenerateImpulse(const CameraImpulseDesc& desc);
    ENGINE_API void GenerateImpulseAt(const Vector3& worldOrigin, const CameraImpulseDesc& desc);
    ENGINE_API void AddRecoilKick(float pitchUpDeg, float yawJitterDeg, float rollDeg, float duration = 0.14f);

    // Zeal Director Hook (timeline shot takeover)
    ENGINE_API void SetDirectorShot(std::uint32_t vcamObjectId, float blendSeconds = 0.0f);
    ENGINE_API void ClearDirectorShot();
}

#ifndef ZEAL_SCRIPT_MODULE

#include "CameraRigComponents.h"
#include "CameraView.h"
#include "Scene.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#include <memory>
#include <vector>

class PhysicsWorld;

struct CameraPose
{
    glm::vec3 position{ 0.0f, 2.0f, 5.0f };
    glm::quat orientation{ 1.0f, 0.0f, 0.0f, 0.0f }; // Forward = orientation * (0, 0, -1), Up = orientation * (0, 1, 0)
    float fov = 60.0f;
    float nearPlane = 0.05f;
    float farPlane = 1000.0f;
    float dutchRoll = 0.0f;
    float focusDistance = 10.0f;
    float aperture = 2.8f;

    glm::vec3 Forward() const noexcept { return orientation * glm::vec3(0.0f, 0.0f, -1.0f); }
    glm::vec3 Up() const noexcept { return orientation * glm::vec3(0.0f, 1.0f, 0.0f); }
    glm::vec3 Right() const noexcept { return orientation * glm::vec3(1.0f, 0.0f, 0.0f); }

    CameraView ToCameraView(float aspect, const glm::vec2& viewport, const glm::mat4& prevVP = glm::mat4(1.0f)) const
    {
        return CameraView::FromPose(position, orientation, fov, aspect, nearPlane, farPlane,
                                    focusDistance, aperture, viewport, prevVP);
    }
};

struct CameraTargetGroupBounds
{
    bool valid = false;
    glm::vec3 center{ 0.0f };
    float radius = 0.5f;
    int validMemberCount = 0;
};

struct CameraRigInput
{
    glm::vec2 lookDelta{ 0.0f }; // Mouse pixel delta (or scaled right-stick delta) for Orbital / POV
    bool inputActive = false;    // True when pointer is locked or gamepad right stick is non-zero
};

// Shared runtime Virtual Camera Brain & Solver (used identically by ZealEditor and ZealPlayer)
class CameraRigWorld
{
public:
    ENGINE_API CameraRigWorld();
    ENGINE_API ~CameraRigWorld();

    CameraRigWorld(const CameraRigWorld&) = delete;
    CameraRigWorld& operator=(const CameraRigWorld&) = delete;

    ENGINE_API void PrepareScene(Scene& scene);
    ENGINE_API void Clear();

    ENGINE_API bool HasActiveCamera(const Scene& scene) const;
    ENGINE_API bool Step(Scene& scene,
                         const PhysicsWorld* physics,
                         float rawDt,
                         const CameraRigInput& input = {},
                         float aspectRatio = 16.0f / 9.0f);

    ENGINE_API const CameraPose& OutputPose() const;
    ENGINE_API std::uint32_t ActiveVirtualCameraId() const;
    ENGINE_API bool IsBlending() const;
    ENGINE_API float BlendProgress() const;

    // Editor / Debug / Preview helpers (read-only evaluation without mutating Play state)
    ENGINE_API static CameraPose PreviewPose(const Scene& scene,
                                             std::uint32_t vcamObjectId,
                                             float aspectRatio = 16.0f / 9.0f);
    ENGINE_API static CameraTargetGroupBounds EvaluateTargetGroup(const Scene& scene, std::uint32_t groupObjectId);
    ENGINE_API static glm::vec3 EvaluateDollyTrack(const Scene& scene,
                                                   std::uint32_t trackObjectId,
                                                   float normalizedT,
                                                   glm::vec3* outTangent = nullptr);
    ENGINE_API static float FindClosestDollyPosition(const Scene& scene,
                                                     std::uint32_t trackObjectId,
                                                     const glm::vec3& worldPoint);
    ENGINE_API static float EvaluateBlendCurve(CameraBlendStyle style, float t01);

    // Direct runtime controls (also forwarded from CameraRig::*)
    ENGINE_API void SetPriority(std::uint32_t vcamObjectId, int priority);
    ENGINE_API int  GetPriority(std::uint32_t vcamObjectId) const;
    ENGINE_API void CutTo(std::uint32_t vcamObjectId);
    ENGINE_API void SetOrbitalAngles(std::uint32_t vcamObjectId, float yawDeg, float pitchDeg);
    ENGINE_API Vector2 GetOrbitalAngles(std::uint32_t vcamObjectId) const;
    ENGINE_API void SetDutchOverride(std::uint32_t vcamObjectId, float dutchDegrees);
    ENGINE_API void ClearDutchOverride(std::uint32_t vcamObjectId);
    ENGINE_API void SetDynamicFovOverride(std::uint32_t vcamObjectId, float extraFovDegrees);
    ENGINE_API void NotifyTargetTeleport(std::uint32_t targetObjectId, const Vector3& positionDelta);
    ENGINE_API void SetLockOnTarget(std::uint32_t vcamObjectId, std::uint32_t enemyObjectId);
    ENGINE_API void ClearLockOn(std::uint32_t vcamObjectId);
    ENGINE_API std::uint32_t GetLockOnTarget(std::uint32_t vcamObjectId) const;
    ENGINE_API std::uint32_t FindBestLockOnTarget(std::uint32_t vcamObjectId,
                                                  const std::string& tag,
                                                  float maxDistance = 25.0f,
                                                  float maxAngleDeg = 60.0f) const;
    ENGINE_API void AddTargetGroupMember(std::uint32_t groupObjectId,
                                         std::uint32_t memberId,
                                         float weight = 1.0f,
                                         float radius = 0.5f);
    ENGINE_API void RemoveTargetGroupMember(std::uint32_t groupObjectId, std::uint32_t memberId);
    ENGINE_API void SetDollyPosition(std::uint32_t vcamObjectId, float normalized01);
    ENGINE_API void GenerateImpulse(const CameraImpulseDesc& desc, bool positional = false, const Vector3& worldOrigin = {});
    ENGINE_API void SetDirectorShot(std::uint32_t vcamObjectId, float blendSeconds = 0.0f);
    ENGINE_API void ClearDirectorShot();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

#endif // !ZEAL_SCRIPT_MODULE
