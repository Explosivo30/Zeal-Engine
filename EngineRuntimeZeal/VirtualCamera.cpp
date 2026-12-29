#include "VirtualCamera.h"
#include "PhysicsWorld.h"
#include "ZealTime.h"

#include <gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace {

CameraRigWorld* g_activeCameraRig = nullptr;

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kTeleportThreshold = 5.0f;
constexpr std::size_t kMaxImpulses = 32u;

float ExpDampAlpha(float dt, float dampingSeconds) noexcept
{
    if (dampingSeconds <= 1e-4f) return 1.0f;
    if (dt <= 0.0f) return 0.0f;
    return 1.0f - std::exp(-dt / dampingSeconds);
}

glm::vec3 SafeNormalize(const glm::vec3& v, const glm::vec3& fallback) noexcept
{
    const float lenSq = glm::dot(v, v);
    if (!std::isfinite(lenSq) || lenSq <= 1e-10f) return fallback;
    return v * (1.0f / std::sqrt(lenSq));
}

float WrapAngleDegrees(float deg) noexcept
{
    deg = std::fmod(deg + 180.0f, 360.0f);
    if (deg < 0.0f) deg += 360.0f;
    return deg - 180.0f;
}

float DeltaAngleDegrees(float current, float target) noexcept
{
    return WrapAngleDegrees(target - current);
}

// Build camera orientation quaternion where local -Z looks along `forward`, local +Y aligns with `worldUp`, then applies Dutch roll
glm::quat LookOrientation(const glm::vec3& forward, float dutchRollDeg = 0.0f, const glm::vec3& worldUp = { 0.0f, 1.0f, 0.0f }) noexcept
{
    const glm::vec3 fwd = SafeNormalize(forward, glm::vec3(0.0f, 0.0f, -1.0f));
    glm::vec3 upRef = SafeNormalize(worldUp, glm::vec3(0.0f, 1.0f, 0.0f));
    if (std::fabs(glm::dot(fwd, upRef)) > 0.998f)
    {
        upRef = std::fabs(fwd.y) > 0.95f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    }
    const glm::vec3 right = SafeNormalize(glm::cross(fwd, upRef), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::vec3 up = SafeNormalize(glm::cross(right, fwd), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat3 basis(right, up, -fwd);
    glm::quat q = glm::normalize(glm::quat_cast(basis));
    if (std::fabs(dutchRollDeg) > 1e-4f)
    {
        q = glm::normalize(glm::angleAxis(glm::radians(dutchRollDeg), fwd) * q);
    }
    return q;
}

// Extract clean rotation matrix (removing scale) from a world transform
glm::quat ExtractWorldRotation(const glm::mat4& world) noexcept
{
    glm::vec3 c0(world[0]);
    glm::vec3 c1(world[1]);
    glm::vec3 c2(world[2]);
    c0 = SafeNormalize(c0, glm::vec3(1.0f, 0.0f, 0.0f));
    c1 = SafeNormalize(c1, glm::vec3(0.0f, 1.0f, 0.0f));
    c2 = SafeNormalize(c2, glm::vec3(0.0f, 0.0f, 1.0f));
    // Re-orthogonalize in case of non-uniform parent scale
    c2 = SafeNormalize(glm::cross(c0, c1), c2);
    c1 = SafeNormalize(glm::cross(c2, c0), c1);
    return glm::normalize(glm::quat_cast(glm::mat3(c0, c1, c2)));
}

glm::vec3 ResolveBindingOffset(const glm::vec3& localOffset, const glm::mat4& targetWorld, CameraBindingMode mode) noexcept
{
    if (mode == CameraBindingMode::WorldSpace)
    {
        return localOffset;
    }
    const glm::quat targetRot = ExtractWorldRotation(targetWorld);
    if (mode == CameraBindingMode::LockToTarget)
    {
        return targetRot * localOffset;
    }
    const glm::vec3 targetFwd = targetRot * glm::vec3(0.0f, 0.0f, -1.0f);
    if (mode == CameraBindingMode::LockToTargetNoRoll)
    {
        return LookOrientation(targetFwd, 0.0f) * localOffset;
    }
    // LockToTargetWithWorldUp (yaw-only horizontal heading)
    const glm::vec3 flatFwd = SafeNormalize(glm::vec3(targetFwd.x, 0.0f, targetFwd.z), glm::vec3(0.0f, 0.0f, -1.0f));
    return LookOrientation(flatFwd, 0.0f) * localOffset;
}

float ResolveLensFov(const VirtualCameraComponent& vc) noexcept
{
    if (vc.usePhysicalLens)
    {
        return std::clamp(FocalLengthToFovDegrees(vc.focalLengthMm, vc.sensorHeightMm),
                          ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
    }
    return std::clamp(vc.fov, ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
}

// Deterministic 1D smooth value noise for procedural handheld/bob/earthquake camera profiles
float Hash1D(int i) noexcept
{
    std::uint32_t x = static_cast<std::uint32_t>(i) * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    x = (x >> 22u) ^ x;
    return static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x00FFFFFFu) * 2.0f - 1.0f;
}

float SmoothNoise1D(float t) noexcept
{
    const int i = static_cast<int>(std::floor(t));
    const float f = t - static_cast<float>(i);
    const float u = f * f * (3.0f - 2.0f * f);
    return glm::mix(Hash1D(i), Hash1D(i + 1), u);
}

float Fbm1D(float t, float seedOffset) noexcept
{
    return SmoothNoise1D(t + seedOffset) * 0.65f +
           SmoothNoise1D(t * 2.13f + seedOffset * 1.7f) * 0.25f +
           SmoothNoise1D(t * 4.31f + seedOffset * 2.9f) * 0.10f;
}

void EvaluateNoisePreset(CameraNoisePreset preset,
                         float timeSec,
                         float amp,
                         float freq,
                         glm::vec3& outLocalPos,
                         glm::vec3& outEulerDeg) noexcept
{
    outLocalPos = glm::vec3(0.0f);
    outEulerDeg = glm::vec3(0.0f);
    if (preset == CameraNoisePreset::None || amp <= 1e-5f || freq <= 1e-5f) return;

    const float t = timeSec * freq;
    switch (preset)
    {
    case CameraNoisePreset::HandheldMild:
        outLocalPos = glm::vec3(Fbm1D(t * 0.7f, 11.0f) * 0.015f,
                                Fbm1D(t * 0.8f, 29.0f) * 0.020f,
                                0.0f) * amp;
        outEulerDeg = glm::vec3(Fbm1D(t * 0.65f, 47.0f) * 0.35f,
                                Fbm1D(t * 0.55f, 71.0f) * 0.35f,
                                Fbm1D(t * 0.45f, 97.0f) * 0.25f) * amp;
        break;
    case CameraNoisePreset::Handheld:
        outLocalPos = glm::vec3(Fbm1D(t * 1.2f, 13.0f) * 0.04f,
                                Fbm1D(t * 1.4f, 37.0f) * 0.05f,
                                Fbm1D(t * 0.9f, 59.0f) * 0.02f) * amp;
        outEulerDeg = glm::vec3(Fbm1D(t * 1.1f, 83.0f) * 1.1f,
                                Fbm1D(t * 1.0f, 107.0f) * 0.9f,
                                Fbm1D(t * 0.85f, 131.0f) * 0.8f) * amp;
        break;
    case CameraNoisePreset::SprintBob:
        outLocalPos = glm::vec3(std::sin(t * 6.0f) * 0.03f,
                                std::cos(t * 12.0f) * 0.045f,
                                0.0f) * amp;
        outEulerDeg = glm::vec3(std::sin(t * 12.0f) * 0.6f,
                                0.0f,
                                std::sin(t * 6.0f) * 1.1f) * amp;
        break;
    case CameraNoisePreset::Earthquake:
        outLocalPos = glm::vec3(Fbm1D(t * 9.5f, 17.0f) * 0.14f,
                                Fbm1D(t * 11.0f, 41.0f) * 0.18f,
                                Fbm1D(t * 8.5f, 73.0f) * 0.10f) * amp;
        outEulerDeg = glm::vec3(Fbm1D(t * 10.0f, 101.0f) * 2.4f,
                                Fbm1D(t * 9.0f, 137.0f) * 1.8f,
                                Fbm1D(t * 8.0f, 163.0f) * 2.8f) * amp;
        break;
    default:
        break;
    }
}

// Centripetal Catmull-Rom spline evaluation
glm::vec3 CatmullRom(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t) noexcept
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

glm::vec3 EvalSplineRaw(const std::vector<glm::vec3>& pts, bool looped, float u) noexcept
{
    const std::size_t n = pts.size();
    if (n == 0) return glm::vec3(0.0f);
    if (n == 1) return pts[0];
    if (n == 2) return glm::mix(pts[0], pts[1], std::clamp(u, 0.0f, 1.0f));

    const std::size_t segCount = looped ? n : (n - 1u);
    const float scaled = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(segCount);
    std::size_t seg = static_cast<std::size_t>(std::floor(scaled));
    if (seg >= segCount) seg = segCount - 1u;
    const float localT = std::clamp(scaled - static_cast<float>(seg), 0.0f, 1.0f);

    auto getPt = [&](std::ptrdiff_t idx) -> glm::vec3 {
        if (looped)
        {
            const std::ptrdiff_t m = static_cast<std::ptrdiff_t>(n);
            return pts[static_cast<std::size_t>((idx % m + m) % m)];
        }
        return pts[static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(idx, 0, static_cast<std::ptrdiff_t>(n) - 1))];
    };

    const std::ptrdiff_t s = static_cast<std::ptrdiff_t>(seg);
    return CatmullRom(getPt(s - 1), getPt(s), getPt(s + 1), getPt(s + 2), localT);
}

// Arc-length parameterized evaluation for uniform dolly camera velocity
glm::vec3 EvalTrackWorldUniform(const CameraDollyTrackComponent& track,
                                const glm::mat4& trackWorld,
                                float normalizedT,
                                glm::vec3* outTangent)
{
    const std::size_t n = track.waypoints.size();
    if (n == 0)
    {
        if (outTangent) *outTangent = glm::vec3(0.0f, 0.0f, -1.0f);
        return glm::vec3(trackWorld[3]);
    }
    if (n == 1)
    {
        if (outTangent) *outTangent = SafeNormalize(glm::mat3(trackWorld) * glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 0.0f, -1.0f));
        return glm::vec3(trackWorld * glm::vec4(track.waypoints[0], 1.0f));
    }

    const int samples = std::min(512, std::max(32, static_cast<int>(n) * 32));
    std::vector<glm::vec3> worldPts;
    std::vector<float> cumLen;
    worldPts.reserve(static_cast<std::size_t>(samples) + 1u);
    cumLen.reserve(static_cast<std::size_t>(samples) + 1u);

    float totalLen = 0.0f;
    for (int i = 0; i <= samples; ++i)
    {
        const float u = static_cast<float>(i) / static_cast<float>(samples);
        const glm::vec3 wp = glm::vec3(trackWorld * glm::vec4(EvalSplineRaw(track.waypoints, track.looped, u), 1.0f));
        if (i > 0) totalLen += glm::length(wp - worldPts.back());
        worldPts.push_back(wp);
        cumLen.push_back(totalLen);
    }

    const float tClamped = track.looped ? (normalizedT - std::floor(normalizedT)) : std::clamp(normalizedT, 0.0f, 1.0f);
    if (totalLen <= 1e-6f)
    {
        if (outTangent) *outTangent = glm::vec3(0.0f, 0.0f, -1.0f);
        return worldPts.front();
    }

    const float targetDist = tClamped * totalLen;
    auto it = std::lower_bound(cumLen.begin(), cumLen.end(), targetDist);
    std::size_t hi = static_cast<std::size_t>(std::distance(cumLen.begin(), it));
    if (hi == 0) hi = 1;
    if (hi >= cumLen.size()) hi = cumLen.size() - 1u;
    const std::size_t lo = hi - 1u;
    const float segLen = std::max(1e-6f, cumLen[hi] - cumLen[lo]);
    const float frac = std::clamp((targetDist - cumLen[lo]) / segLen, 0.0f, 1.0f);

    if (outTangent)
    {
        *outTangent = SafeNormalize(worldPts[hi] - worldPts[lo], glm::vec3(0.0f, 0.0f, -1.0f));
    }
    return glm::mix(worldPts[lo], worldPts[hi], frac);
}

struct ActiveImpulse
{
    bool active = false;
    bool positional = false;
    glm::vec3 origin{ 0.0f };
    CameraImpulseDesc desc{};
    float elapsed = 0.0f;
    float phaseOffset = 0.0f;
};

struct VCamRuntimeState
{
    bool initialized = false;
    glm::vec3 dampedPosition{ 0.0f };
    glm::vec3 dampedAimPoint{ 0.0f };
    glm::quat dampedOrientation{ 1.0f, 0.0f, 0.0f, 0.0f };

    // Orbital / POV state
    float yaw = 0.0f;
    float pitch = 15.0f;
    float timeSinceInput = 0.0f;
    bool anglesInitialized = false;

    // Velocity estimation (for Lookahead & Dynamic FOV)
    bool hasLastTargetPos = false;
    glm::vec3 lastFollowPos{ 0.0f };
    glm::vec3 smoothedFollowVel{ 0.0f };
    bool hasLastAimPos = false;
    glm::vec3 lastAimTargetPos{ 0.0f };
    glm::vec3 smoothedLookahead{ 0.0f };

    // Obstacle avoidance smoothed distance
    bool hasCollisionDist = false;
    float smoothedCollisionDist = 4.5f;

    // Dynamic FOV & script overrides
    float currentDynamicFovAdd = 0.0f;
    bool hasDynamicFovOverride = false;
    float dynamicFovOverride = 0.0f;
    bool hasDutchOverride = false;
    float dutchOverride = 0.0f;

    // Dolly state
    float currentDollyPos = 0.0f;
    bool dollyInitialized = false;

    // Noise clock
    float noiseClock = 0.0f;

    // Cached last evaluated pose
    CameraPose lastPose{};
};

CameraPose LerpPose(const CameraPose& a, const CameraPose& b, float alpha) noexcept
{
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    CameraPose out;
    out.position = glm::mix(a.position, b.position, t);
    out.orientation = glm::normalize(glm::slerp(a.orientation, b.orientation, t));
    out.fov = glm::mix(a.fov, b.fov, t);
    out.nearPlane = glm::mix(a.nearPlane, b.nearPlane, t);
    out.farPlane = glm::mix(a.farPlane, b.farPlane, t);
    out.dutchRoll = glm::mix(a.dutchRoll, b.dutchRoll, t);
    out.focusDistance = glm::mix(a.focusDistance, b.focusDistance, t);
    out.aperture = glm::mix(a.aperture, b.aperture, t);
    return out;
}

} // namespace

struct CameraRigWorld::Impl
{
    Scene* boundScene = nullptr;
    std::unordered_map<std::uint32_t, VCamRuntimeState> states;
    std::array<ActiveImpulse, kMaxImpulses> impulses{};
    std::size_t nextImpulseSlot = 0;

    std::uint32_t activeVcamId = 0;
    std::uint32_t previousVcamId = 0;
    CameraPose outputPose{};

    // Blend state (supports mid-blend interruption without popping)
    bool blending = false;
    CameraPose blendFromPose{};
    CameraBlendDefinition activeBlend{};
    float blendElapsed = 0.0f;

    // Zeal Director shot override
    std::uint32_t directorShotId = 0;
    bool hasDirectorBlendOverride = false;
    float directorBlendSeconds = 0.0f;
    bool forceCutNextStep = false;

    const CameraBrainComponent* FindBrain(const Scene& scene) const
    {
        for (const GameObject& obj : scene.objects)
        {
            if (obj.cameraBrain && obj.cameraBrain->enabled && scene.IsVisible(obj.id))
            {
                return &(*obj.cameraBrain);
            }
        }
        return nullptr;
    }

    CameraBlendDefinition ResolveBlend(const Scene& scene, std::uint32_t fromId, std::uint32_t toId) const
    {
        if (forceCutNextStep)
        {
            return { CameraBlendStyle::Cut, 0.0f };
        }
        if (hasDirectorBlendOverride)
        {
            return { directorBlendSeconds > 1e-4f ? CameraBlendStyle::EaseInOut : CameraBlendStyle::Cut,
                     std::max(0.0f, directorBlendSeconds) };
        }
        const CameraBrainComponent* brain = FindBrain(scene);
        if (!brain) return CameraBlendDefinition{};

        const GameObject* fromObj = scene.Find(fromId);
        const GameObject* toObj = scene.Find(toId);
        const std::string fromName = fromObj ? fromObj->name : std::string();
        const std::string toName = toObj ? toObj->name : std::string();

        for (const CameraBlendOverride& ov : brain->customBlends)
        {
            const bool fromMatch = ov.fromName.empty() || ov.fromName == "*" || ov.fromName == fromName;
            const bool toMatch = ov.toName.empty() || ov.toName == "*" || ov.toName == toName;
            if (fromMatch && toMatch)
            {
                return ov.blend;
            }
        }
        return brain->defaultBlend;
    }

    std::uint32_t PickHighestPriorityVCam(const Scene& scene) const
    {
        if (directorShotId != 0)
        {
            const GameObject* dirObj = scene.Find(directorShotId);
            if (dirObj && dirObj->virtualCamera && dirObj->virtualCamera->enabled && scene.IsVisible(dirObj->id))
            {
                return dirObj->id;
            }
        }

        std::uint32_t bestId = 0;
        int bestPriority = std::numeric_limits<int>::min();
        for (const GameObject& obj : scene.objects)
        {
            if (!obj.virtualCamera || !obj.virtualCamera->enabled || !scene.IsVisible(obj.id)) continue;
            if (obj.virtualCamera->priority > bestPriority)
            {
                bestPriority = obj.virtualCamera->priority;
                bestId = obj.id;
            }
        }
        return bestId;
    }

    // Resolve either a normal GameObject or a CameraTargetGroupComponent as a world target position + optional bounds
    bool ResolveTargetPoint(const Scene& scene,
                            std::uint32_t targetId,
                            glm::vec3& outWorldPos,
                            glm::mat4& outWorldMat,
                            CameraTargetGroupBounds* outGroupBounds = nullptr) const
    {
        if (targetId == 0) return false;
        const GameObject* obj = scene.Find(targetId);
        if (!obj || !scene.IsVisible(obj->id)) return false;

        if (obj->cameraTargetGroup && obj->cameraTargetGroup->enabled)
        {
            const CameraTargetGroupBounds gb = CameraRigWorld::EvaluateTargetGroup(scene, obj->id);
            if (gb.valid)
            {
                outWorldPos = gb.center;
                outWorldMat = glm::translate(glm::mat4(1.0f), gb.center);
                if (outGroupBounds) *outGroupBounds = gb;
                return true;
            }
        }

        outWorldMat = scene.WorldMatrix(obj->id);
        outWorldPos = glm::vec3(outWorldMat[3]);
        return true;
    }

    CameraPose EvaluateVCam(Scene& scene,
                            GameObject& vcamObj,
                            VCamRuntimeState& st,
                            const PhysicsWorld* physics,
                            float dt,
                            const CameraRigInput& input,
                            float aspectRatio,
                            bool previewOnly)
    {
        VirtualCameraComponent& vc = *vcamObj.virtualCamera;
        const glm::mat4 vcamWorld = scene.WorldMatrix(vcamObj.id);
        const glm::vec3 vcamWorldPos(vcamWorld[3]);
        const glm::quat vcamWorldRot = ExtractWorldRotation(vcamWorld);

        if (!st.anglesInitialized)
        {
            st.yaw = vc.orbitalYaw;
            st.pitch = std::clamp(vc.orbitalPitch, vc.minPitch, vc.maxPitch);
            st.anglesInitialized = true;
        }
        if (!st.dollyInitialized)
        {
            st.currentDollyPos = vc.pathPosition;
            st.dollyInitialized = true;
        }

        // Resolve follow target
        glm::vec3 followPos = vcamWorldPos;
        glm::mat4 followWorld = vcamWorld;
        CameraTargetGroupBounds followGroup{};
        const bool hasFollow = ResolveTargetPoint(scene, vc.followTargetId, followPos, followWorld, &followGroup);

        // Estimate follow target velocity (with teleport guard > 5m)
        float horizontalSpeed = 0.0f;
        if (hasFollow && !previewOnly && dt > 1e-5f)
        {
            if (st.hasLastTargetPos)
            {
                const glm::vec3 disp = followPos - st.lastFollowPos;
                if (glm::length(disp) > kTeleportThreshold)
                {
                    // Treat huge single-frame jump as a teleport
                    st.dampedPosition += disp;
                    st.dampedAimPoint += disp;
                    st.smoothedFollowVel = glm::vec3(0.0f);
                }
                else
                {
                    const glm::vec3 instVel = disp / dt;
                    const float velAlpha = ExpDampAlpha(dt, 0.08f);
                    st.smoothedFollowVel = glm::mix(st.smoothedFollowVel, instVel, velAlpha);
                    horizontalSpeed = glm::length(glm::vec2(st.smoothedFollowVel.x, st.smoothedFollowVel.z));
                }
            }
            st.lastFollowPos = followPos;
            st.hasLastTargetPos = true;
        }

        // Check active Lock-On validity
        glm::vec3 lockEnemyPos(0.0f);
        glm::mat4 lockEnemyMat(1.0f);
        bool lockOnActive = false;
        if (vc.aimMode == CameraAimMode::LockOn && vc.lockOnTargetId != 0)
        {
            if (ResolveTargetPoint(scene, vc.lockOnTargetId, lockEnemyPos, lockEnemyMat))
            {
                const float distToEnemy = glm::length(lockEnemyPos - followPos);
                if (distToEnemy <= vc.lockOnMaxDistance)
                {
                    lockOnActive = true;
                }
                else if (!previewOnly)
                {
                    vc.lockOnTargetId = 0; // Auto-unlock when target leaves max range
                }
            }
            else if (!previewOnly)
            {
                vc.lockOnTargetId = 0; // Auto-unlock when target is destroyed/hidden
            }
        }

        // Update Orbital / POV look angles from input
        if (!previewOnly && (vc.bodyMode == CameraBodyMode::Orbital || vc.aimMode == CameraAimMode::POV))
        {
            if (vc.useInputAxis && input.inputActive && glm::dot(input.lookDelta, input.lookDelta) > 1e-8f)
            {
                const float ySign = vc.invertY ? -1.0f : 1.0f;
                st.yaw = WrapAngleDegrees(st.yaw + input.lookDelta.x * vc.yawSpeed);
                st.pitch = std::clamp(st.pitch + input.lookDelta.y * vc.pitchSpeed * ySign, vc.minPitch, vc.maxPitch);
                st.timeSinceInput = 0.0f;
            }
            else
            {
                st.timeSinceInput += dt;
                if (vc.bodyMode == CameraBodyMode::Orbital && vc.recenterToTargetHeading && hasFollow &&
                    !lockOnActive && st.timeSinceInput >= vc.recenterWaitTime)
                {
                    const glm::vec3 targetFwd = ExtractWorldRotation(followWorld) * glm::vec3(0.0f, 0.0f, -1.0f);
                    const glm::vec3 moveDir = (horizontalSpeed > 0.5f)
                        ? SafeNormalize(glm::vec3(st.smoothedFollowVel.x, 0.0f, st.smoothedFollowVel.z), targetFwd)
                        : SafeNormalize(glm::vec3(targetFwd.x, 0.0f, targetFwd.z), glm::vec3(0.0f, 0.0f, -1.0f));
                    const float desiredYaw = glm::degrees(std::atan2(moveDir.x, -moveDir.z));
                    const float deltaYaw = DeltaAngleDegrees(st.yaw, desiredYaw);
                    st.yaw = WrapAngleDegrees(st.yaw + deltaYaw * ExpDampAlpha(dt, vc.recenterTime));
                }
            }
        }

        // ======================== 1. BODY STAGE ========================
        glm::vec3 desiredPos = vcamWorldPos;
        glm::vec3 collisionPivot = hasFollow ? (followPos + vc.trackedObjectOffset) : vcamWorldPos;

        if (lockOnActive && hasFollow)
        {
            // Over-the-shoulder Lock-On positioning behind the player -> enemy vector
            const glm::vec3 toEnemy = SafeNormalize(glm::vec3(lockEnemyPos.x - followPos.x, 0.0f, lockEnemyPos.z - followPos.z),
                                                    glm::vec3(0.0f, 0.0f, -1.0f));
            const glm::quat lockFrame = LookOrientation(toEnemy, 0.0f);
            desiredPos = followPos + lockFrame * vc.lockOnShoulderOffset;
            if (!st.initialized || previewOnly)
            {
                st.dampedPosition = desiredPos;
            }
            else
            {
                st.dampedPosition = glm::mix(st.dampedPosition, desiredPos, ExpDampAlpha(dt, vc.lockOnDamping));
            }
        }
        else if (vc.bodyMode == CameraBodyMode::None || !hasFollow)
        {
            if (vc.bodyMode == CameraBodyMode::TrackedDolly && vc.dollyTrackId != 0)
            {
                const float pathPos = previewOnly ? vc.pathPosition : st.currentDollyPos;
                desiredPos = CameraRigWorld::EvaluateDollyTrack(scene, vc.dollyTrackId, pathPos);
            }
            else
            {
                desiredPos = vcamWorldPos;
            }
            st.dampedPosition = desiredPos;
        }
        else if (vc.bodyMode == CameraBodyMode::HardLock)
        {
            desiredPos = followPos + ResolveBindingOffset(vc.followOffset, followWorld, vc.bindingMode);
            st.dampedPosition = desiredPos;
        }
        else if (vc.bodyMode == CameraBodyMode::Transposer)
        {
            desiredPos = followPos + ResolveBindingOffset(vc.followOffset, followWorld, vc.bindingMode);
            if (!st.initialized || previewOnly)
            {
                st.dampedPosition = desiredPos;
            }
            else
            {
                // Per-axis exponential damping in world or target-local space
                const glm::quat frame = (vc.bindingMode == CameraBindingMode::WorldSpace)
                    ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                    : (vc.bindingMode == CameraBindingMode::LockToTarget
                           ? ExtractWorldRotation(followWorld)
                           : LookOrientation(SafeNormalize(glm::vec3((ExtractWorldRotation(followWorld) * glm::vec3(0, 0, -1)).x, 0.0f,
                                                                     (ExtractWorldRotation(followWorld) * glm::vec3(0, 0, -1)).z),
                                                           glm::vec3(0, 0, -1))));
                const glm::quat invFrame = glm::conjugate(frame);
                const glm::vec3 localCur = invFrame * (st.dampedPosition - followPos);
                const glm::vec3 localDst = invFrame * (desiredPos - followPos);
                const glm::vec3 localNext(
                    glm::mix(localCur.x, localDst.x, ExpDampAlpha(dt, vc.followDamping.x)),
                    glm::mix(localCur.y, localDst.y, ExpDampAlpha(dt, vc.followDamping.y)),
                    glm::mix(localCur.z, localDst.z, ExpDampAlpha(dt, vc.followDamping.z)));
                st.dampedPosition = followPos + frame * localNext;
            }
        }
        else if (vc.bodyMode == CameraBodyMode::FramingTransposer)
        {
            const glm::vec3 camFwd = vcamWorldRot * glm::vec3(0.0f, 0.0f, -1.0f);
            const glm::vec3 camRight = vcamWorldRot * glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 camUp = vcamWorldRot * glm::vec3(0.0f, 1.0f, 0.0f);
            const float halfH = std::tan(glm::radians(ResolveLensFov(vc)) * 0.5f) * vc.cameraDistance;
            const float halfW = halfH * std::max(0.2f, aspectRatio);
            const float offsetX = (0.5f - vc.screenX) * 2.0f * halfW;
            const float offsetY = (vc.screenY - 0.5f) * 2.0f * halfH;
            desiredPos = followPos + vc.trackedObjectOffset - camFwd * vc.cameraDistance + camRight * offsetX + camUp * offsetY;
            if (!st.initialized || previewOnly)
            {
                st.dampedPosition = desiredPos;
            }
            else
            {
                st.dampedPosition.x = glm::mix(st.dampedPosition.x, desiredPos.x, ExpDampAlpha(dt, vc.followDamping.x));
                st.dampedPosition.y = glm::mix(st.dampedPosition.y, desiredPos.y, ExpDampAlpha(dt, vc.followDamping.y));
                st.dampedPosition.z = glm::mix(st.dampedPosition.z, desiredPos.z, ExpDampAlpha(dt, vc.followDamping.z));
            }
        }
        else if (vc.bodyMode == CameraBodyMode::Orbital)
        {
            const float yawRad = glm::radians(previewOnly ? vc.orbitalYaw : st.yaw);
            const float pitchRad = glm::radians(previewOnly ? vc.orbitalPitch : st.pitch);
            const float cp = std::cos(pitchRad);
            const glm::vec3 orbitDir(std::sin(yawRad) * cp, std::sin(pitchRad), std::cos(yawRad) * cp);
            const glm::vec3 pivot = followPos + vc.trackedObjectOffset;
            desiredPos = pivot + orbitDir * vc.orbitalRadius;
            if (!st.initialized || previewOnly)
            {
                st.dampedPosition = desiredPos;
            }
            else
            {
                st.dampedPosition.x = glm::mix(st.dampedPosition.x, desiredPos.x, ExpDampAlpha(dt, vc.followDamping.x));
                st.dampedPosition.y = glm::mix(st.dampedPosition.y, desiredPos.y, ExpDampAlpha(dt, vc.followDamping.y));
                st.dampedPosition.z = glm::mix(st.dampedPosition.z, desiredPos.z, ExpDampAlpha(dt, vc.followDamping.z));
            }
        }
        else if (vc.bodyMode == CameraBodyMode::TrackedDolly)
        {
            float pathPos = previewOnly ? vc.pathPosition : st.currentDollyPos;
            if (vc.dollyTrackId != 0)
            {
                if (vc.autoDolly && hasFollow)
                {
                    const float closest = CameraRigWorld::FindClosestDollyPosition(scene, vc.dollyTrackId, followPos);
                    pathPos = std::clamp(closest + vc.autoDollyOffset, 0.0f, 1.0f);
                    if (!previewOnly) st.currentDollyPos = pathPos;
                }
                desiredPos = CameraRigWorld::EvaluateDollyTrack(scene, vc.dollyTrackId, pathPos);
            }
            if (!st.initialized || previewOnly)
            {
                st.dampedPosition = desiredPos;
            }
            else
            {
                st.dampedPosition.x = glm::mix(st.dampedPosition.x, desiredPos.x, ExpDampAlpha(dt, vc.followDamping.x));
                st.dampedPosition.y = glm::mix(st.dampedPosition.y, desiredPos.y, ExpDampAlpha(dt, vc.followDamping.y));
                st.dampedPosition.z = glm::mix(st.dampedPosition.z, desiredPos.z, ExpDampAlpha(dt, vc.followDamping.z));
            }
        }

        // ======================== 2. OBSTACLE AVOIDANCE (SphereCast) ========================
        glm::vec3 finalPos = st.dampedPosition;
        if (vc.avoidObstacles && physics != nullptr && !previewOnly && hasFollow &&
            vc.bodyMode != CameraBodyMode::None && vc.bodyMode != CameraBodyMode::HardLock)
        {
            const glm::vec3 toCam = finalPos - collisionPivot;
            const float desiredDist = glm::length(toCam);
            if (desiredDist > 0.05f)
            {
                const glm::vec3 dir = toCam / desiredDist;
                RaycastHit hit{};
                float targetDist = desiredDist;
                const bool blocked = physics->SphereCast(
                    Vector3(collisionPivot.x, collisionPivot.y, collisionPivot.z),
                    vc.collisionRadius,
                    Vector3(dir.x, dir.y, dir.z),
                    desiredDist,
                    hit,
                    vc.collisionLayerMask,
                    true,
                    vc.followTargetId);
                if (blocked)
                {
                    targetDist = std::clamp(hit.distance - vc.collisionBuffer,
                                            std::min(vc.minCollisionDistance, desiredDist),
                                            desiredDist);
                }
                if (!st.hasCollisionDist)
                {
                    st.smoothedCollisionDist = targetDist;
                    st.hasCollisionDist = true;
                }
                else
                {
                    const float damp = (targetDist < st.smoothedCollisionDist) ? vc.collisionDampingIn : vc.collisionDampingOut;
                    st.smoothedCollisionDist = glm::mix(st.smoothedCollisionDist, targetDist, ExpDampAlpha(dt, damp));
                }
                finalPos = collisionPivot + dir * std::min(st.smoothedCollisionDist, desiredDist);
            }
        }

        // ======================== 3. AIM STAGE ========================
        glm::vec3 aimPos = followPos + vc.trackedObjectOffset;
        glm::mat4 aimWorld = followWorld;
        CameraTargetGroupBounds aimGroup = followGroup;
        bool hasAim = false;
        if (vc.lookAtTargetId != 0)
        {
            hasAim = ResolveTargetPoint(scene, vc.lookAtTargetId, aimPos, aimWorld, &aimGroup);
            if (hasAim) aimPos += vc.trackedObjectOffset;
        }
        else if (hasFollow && vc.aimMode != CameraAimMode::None && vc.aimMode != CameraAimMode::POV)
        {
            hasAim = true;
            aimPos = followPos + vc.trackedObjectOffset;
        }

        if (lockOnActive && hasFollow)
        {
            aimPos = glm::mix(followPos + vc.trackedObjectOffset, lockEnemyPos + glm::vec3(0.0f, 1.0f, 0.0f), vc.lockOnBlendWeight);
            hasAim = true;
        }

        // Velocity-driven lookahead for Composer
        if (hasAim && vc.aimMode == CameraAimMode::Composer && vc.lookaheadTime > 1e-4f && !previewOnly && dt > 1e-5f)
        {
            if (st.hasLastAimPos)
            {
                const glm::vec3 aimDisp = aimPos - st.lastAimTargetPos;
                if (glm::length(aimDisp) < kTeleportThreshold)
                {
                    glm::vec3 rawLead = (aimDisp / dt) * vc.lookaheadTime;
                    if (vc.lookaheadIgnoreY) rawLead.y = 0.0f;
                    const float laAlpha = 1.0f - std::exp(-vc.lookaheadSmoothing * dt);
                    st.smoothedLookahead = glm::mix(st.smoothedLookahead, rawLead, laAlpha);
                }
                else
                {
                    st.smoothedLookahead = glm::vec3(0.0f);
                }
            }
            st.lastAimTargetPos = aimPos;
            st.hasLastAimPos = true;
            aimPos += st.smoothedLookahead;
        }

        // Compute base FOV (+ Target Group auto-framing + speed-reactive Dynamic FOV)
        float finalFov = ResolveLensFov(vc);
        if (vc.autoFrameTargetGroup && aimGroup.valid && aimGroup.validMemberCount > 1)
        {
            const float dist = std::max(0.25f, glm::length(aimGroup.center - finalPos));
            const float neededHalfAngleRad = std::atan2(aimGroup.radius, dist * std::max(0.2f, vc.groupFramingSize * 0.5f));
            const float groupFov = glm::degrees(neededHalfAngleRad * 2.0f);
            finalFov = std::clamp(groupFov, vc.groupMinFov, vc.groupMaxFov);
        }

        if (!previewOnly)
        {
            float targetFovDelta = 0.0f;
            if (vc.dynamicFovEnabled && vc.dynamicFovReferenceSpeed > 0.1f)
            {
                const float ratio = std::clamp(horizontalSpeed / vc.dynamicFovReferenceSpeed, 0.0f, 1.0f);
                targetFovDelta = vc.dynamicFovMaxAdd * ratio;
            }
            if (st.hasDynamicFovOverride)
            {
                targetFovDelta += st.dynamicFovOverride;
            }
            st.currentDynamicFovAdd = glm::mix(st.currentDynamicFovAdd, targetFovDelta, ExpDampAlpha(dt, vc.dynamicFovDamping));
            finalFov = std::clamp(finalFov + st.currentDynamicFovAdd, ZealConstants::Camera::MinFov, ZealConstants::Camera::MaxFov);
        }

        const float activeDutch = st.hasDutchOverride ? st.dutchOverride : vc.dutchRoll;
        glm::quat finalOrientation = vcamWorldRot;

        if (vc.aimMode == CameraAimMode::POV)
        {
            const float yawRad = glm::radians(previewOnly ? vc.orbitalYaw : st.yaw);
            const float pitchRad = glm::radians(previewOnly ? vc.orbitalPitch : st.pitch);
            const float cp = std::cos(pitchRad);
            const glm::vec3 fwd(-std::sin(yawRad) * cp, -std::sin(pitchRad), -std::cos(yawRad) * cp);
            finalOrientation = LookOrientation(fwd, activeDutch);
            st.dampedOrientation = finalOrientation;
        }
        else if (vc.aimMode == CameraAimMode::None || !hasAim)
        {
            finalOrientation = LookOrientation(vcamWorldRot * glm::vec3(0.0f, 0.0f, -1.0f), activeDutch);
            st.dampedOrientation = finalOrientation;
        }
        else if (vc.aimMode == CameraAimMode::HardLookAt)
        {
            finalOrientation = LookOrientation(aimPos - finalPos, activeDutch);
            st.dampedOrientation = finalOrientation;
            st.dampedAimPoint = aimPos;
        }
        else if (vc.aimMode == CameraAimMode::LockOn)
        {
            const glm::quat desiredOrient = LookOrientation(aimPos - finalPos, 0.0f);
            if (!st.initialized || previewOnly)
            {
                st.dampedOrientation = desiredOrient;
            }
            else
            {
                st.dampedOrientation = glm::normalize(glm::slerp(st.dampedOrientation, desiredOrient, ExpDampAlpha(dt, vc.lockOnDamping)));
            }
            const glm::vec3 curFwd = st.dampedOrientation * glm::vec3(0.0f, 0.0f, -1.0f);
            finalOrientation = LookOrientation(curFwd, activeDutch);
            st.dampedAimPoint = aimPos;
        }
        else // CameraAimMode::Composer (Dead Zone + Soft Zone + Screen Composition)
        {
            // Screen offset shifts target from screen center (0.5, 0.5) to (screenX, screenY)
            const float halfFovRad = glm::radians(finalFov) * 0.5f;
            const float tanHalfV = std::tan(halfFovRad);
            const float tanHalfH = tanHalfV * std::max(0.2f, aspectRatio);

            const glm::vec3 rawDir = SafeNormalize(aimPos - finalPos, glm::vec3(0.0f, 0.0f, -1.0f));
            glm::quat targetOrient = LookOrientation(rawDir, 0.0f);
            // Offset orientation so the target sits at (screenX, screenY) on screen
            const float desiredYawOff = std::atan((0.5f - vc.screenX) * 2.0f * tanHalfH);
            const float desiredPitchOff = std::atan((vc.screenY - 0.5f) * 2.0f * tanHalfV);
            targetOrient = glm::normalize(targetOrient *
                                          glm::angleAxis(desiredYawOff, glm::vec3(0.0f, 1.0f, 0.0f)) *
                                          glm::angleAxis(desiredPitchOff, glm::vec3(1.0f, 0.0f, 0.0f)));

            if (!st.initialized || previewOnly)
            {
                st.dampedOrientation = targetOrient;
                st.dampedAimPoint = aimPos;
            }
            else
            {
                // Project aim point into current damped camera space to evaluate Dead Zone & Soft Zone
                const glm::vec3 localTarget = glm::conjugate(st.dampedOrientation) * (aimPos - finalPos);
                if (localTarget.z < -0.05f)
                {
                    const float ndcX = (localTarget.x / (-localTarget.z)) / std::max(1e-4f, tanHalfH); // -1..1
                    const float ndcY = (localTarget.y / (-localTarget.z)) / std::max(1e-4f, tanHalfV); // -1..1
                    const float screenPosX = ndcX * 0.5f + 0.5f;
                    const float screenPosY = 0.5f - ndcY * 0.5f;

                    const float errX = screenPosX - vc.screenX;
                    const float errY = screenPosY - vc.screenY;
                    const float dzHalfX = vc.deadZoneWidth * 0.5f;
                    const float dzHalfY = vc.deadZoneHeight * 0.5f;
                    const float szHalfX = std::max(dzHalfX, vc.softZoneWidth * 0.5f);
                    const float szHalfY = std::max(dzHalfY, vc.softZoneHeight * 0.5f);

                    float alphaX = 0.0f;
                    if (std::fabs(errX) > szHalfX) alphaX = 1.0f;
                    else if (std::fabs(errX) > dzHalfX) alphaX = ExpDampAlpha(dt, vc.horizontalDamping);

                    float alphaY = 0.0f;
                    if (std::fabs(errY) > szHalfY) alphaY = 1.0f;
                    else if (std::fabs(errY) > dzHalfY) alphaY = ExpDampAlpha(dt, vc.verticalDamping);

                    const float blend = std::max(alphaX, alphaY);
                    if (blend > 0.0f)
                    {
                        st.dampedOrientation = glm::normalize(glm::slerp(st.dampedOrientation, targetOrient, blend));
                    }
                }
                else
                {
                    // Target is behind camera: rotate smoothly toward it
                    st.dampedOrientation = glm::normalize(glm::slerp(st.dampedOrientation, targetOrient,
                                                                     ExpDampAlpha(dt, std::min(vc.horizontalDamping, vc.verticalDamping))));
                }
                st.dampedAimPoint = aimPos;
            }

            const glm::vec3 curFwd = st.dampedOrientation * glm::vec3(0.0f, 0.0f, -1.0f);
            finalOrientation = LookOrientation(curFwd, activeDutch);
        }

        // ======================== 4. NOISE & 3D IMPULSES ========================
        if (!previewOnly)
        {
            st.noiseClock += dt;
            glm::vec3 noisePos(0.0f);
            glm::vec3 noiseEuler(0.0f);
            EvaluateNoisePreset(vc.noisePreset, st.noiseClock, vc.noiseAmplitude, vc.noiseFrequency, noisePos, noiseEuler);

            if (vc.receiveImpulses)
            {
                for (const ActiveImpulse& imp : impulses)
                {
                    if (!imp.active || imp.desc.duration <= 1e-4f) continue;
                    const float normT = std::clamp(imp.elapsed / imp.desc.duration, 0.0f, 1.0f);
                    const float env = std::pow(1.0f - normT, std::max(0.25f, imp.desc.decay));
                    float atten = 1.0f;
                    if (imp.positional && imp.desc.dissipationDistance > 1e-3f)
                    {
                        const float dist = glm::length(finalPos - imp.origin);
                        atten = std::clamp(1.0f - (dist / imp.desc.dissipationDistance), 0.0f, 1.0f);
                        atten *= atten;
                    }
                    if (atten <= 1e-4f) continue;

                    const float wave = std::cos(imp.elapsed * imp.desc.frequency * kTwoPi);
                    const float kick = env * atten * (0.25f + 0.75f * wave);
                    noisePos += glm::vec3(imp.desc.velocity.x, imp.desc.velocity.y, imp.desc.velocity.z) * kick;
                    noiseEuler += glm::vec3(imp.desc.angularKick.x, imp.desc.angularKick.y, imp.desc.angularKick.z) * kick;
                }
            }

            if (glm::dot(noisePos, noisePos) > 1e-10f)
            {
                finalPos += finalOrientation * noisePos;
            }
            if (glm::dot(noiseEuler, noiseEuler) > 1e-10f)
            {
                const glm::quat shakeQ =
                    glm::angleAxis(glm::radians(noiseEuler.y), glm::vec3(0.0f, 1.0f, 0.0f)) *
                    glm::angleAxis(glm::radians(noiseEuler.x), glm::vec3(1.0f, 0.0f, 0.0f)) *
                    glm::angleAxis(glm::radians(noiseEuler.z), glm::vec3(0.0f, 0.0f, 1.0f));
                finalOrientation = glm::normalize(finalOrientation * shakeQ);
            }
        }

        st.initialized = true;

        CameraPose pose;
        pose.position = finalPos;
        pose.orientation = finalOrientation;
        pose.fov = finalFov;
        pose.nearPlane = vc.nearPlane;
        pose.farPlane = vc.farPlane;
        pose.dutchRoll = activeDutch;
        pose.focusDistance = vc.focusDistance;
        pose.aperture = vc.aperture;
        st.lastPose = pose;
        return pose;
    }
};

// =========================================================================
// CameraRigWorld public methods
// =========================================================================

CameraRigWorld::CameraRigWorld() : impl(std::make_unique<Impl>()) {}
CameraRigWorld::~CameraRigWorld()
{
    if (g_activeCameraRig == this) g_activeCameraRig = nullptr;
}

void CameraRigWorld::PrepareScene(Scene& scene)
{
    Clear();
    impl->boundScene = &scene;
    impl->activeVcamId = impl->PickHighestPriorityVCam(scene);
    if (impl->activeVcamId != 0)
    {
        if (GameObject* obj = scene.Find(impl->activeVcamId))
        {
            VCamRuntimeState& st = impl->states[obj->id];
            impl->outputPose = impl->EvaluateVCam(scene, *obj, st, nullptr, 0.0f, {}, 16.0f / 9.0f, false);
        }
    }
}

void CameraRigWorld::Clear()
{
    impl->boundScene = nullptr;
    impl->states.clear();
    impl->impulses.fill(ActiveImpulse{});
    impl->nextImpulseSlot = 0;
    impl->activeVcamId = 0;
    impl->previousVcamId = 0;
    impl->blending = false;
    impl->blendElapsed = 0.0f;
    impl->directorShotId = 0;
    impl->hasDirectorBlendOverride = false;
    impl->directorBlendSeconds = 0.0f;
    impl->forceCutNextStep = false;
}

bool CameraRigWorld::HasActiveCamera(const Scene& scene) const
{
    return impl->PickHighestPriorityVCam(scene) != 0;
}

bool CameraRigWorld::Step(Scene& scene,
                          const PhysicsWorld* physics,
                          float rawDt,
                          const CameraRigInput& input,
                          float aspectRatio)
{
    impl->boundScene = &scene;
    const float safeRawDt = std::clamp(std::isfinite(rawDt) ? rawDt : 0.0f, 0.0f, 0.1f);

    // Advance impulses using unscaled time so shakes decay cleanly even during hitstop/slow-mo
    for (ActiveImpulse& imp : impl->impulses)
    {
        if (!imp.active) continue;
        imp.elapsed += safeRawDt;
        if (imp.elapsed >= imp.desc.duration)
        {
            imp.active = false;
        }
    }

    const std::uint32_t nextVcamId = impl->PickHighestPriorityVCam(scene);
    if (nextVcamId == 0)
    {
        impl->activeVcamId = 0;
        impl->blending = false;
        return false;
    }

    if (nextVcamId != impl->activeVcamId)
    {
        const bool hadPrevious = (impl->activeVcamId != 0);
        impl->previousVcamId = impl->activeVcamId;
        impl->activeVcamId = nextVcamId;

        if (hadPrevious)
        {
            // Snapshot current live pose (even mid-blend -> zero camera pop on interruption!)
            impl->blendFromPose = impl->outputPose;
            impl->activeBlend = impl->ResolveBlend(scene, impl->previousVcamId, impl->activeVcamId);
            impl->blendElapsed = 0.0f;
            impl->blending = (impl->activeBlend.style != CameraBlendStyle::Cut && impl->activeBlend.duration > 1e-4f);
        }
        else
        {
            impl->blending = false;
        }
        impl->forceCutNextStep = false;
    }

    GameObject* activeObj = scene.Find(impl->activeVcamId);
    if (!activeObj || !activeObj->virtualCamera) return false;

    const VirtualCameraComponent& vc = *activeObj->virtualCamera;
    const float effScale = (vc.timeChannel == TimeChannels::UI)
        ? 1.0f
        : std::max(0.0f, Time::EffectiveScale(vc.timeChannel, activeObj->timeScale));
    const float vcamDt = safeRawDt * effScale;

    VCamRuntimeState& st = impl->states[activeObj->id];
    const CameraPose targetPose = impl->EvaluateVCam(scene, *activeObj, st, physics, vcamDt, input, aspectRatio, false);

    if (impl->blending)
    {
        const CameraBrainComponent* brain = impl->FindBrain(scene);
        const bool ignoreScale = brain ? brain->ignoreTimeScale : true;
        const float blendDt = ignoreScale ? safeRawDt : vcamDt;
        impl->blendElapsed += blendDt;
        const float normT = std::clamp(impl->blendElapsed / std::max(1e-4f, impl->activeBlend.duration), 0.0f, 1.0f);
        const float shaped = EvaluateBlendCurve(impl->activeBlend.style, normT);
        impl->outputPose = LerpPose(impl->blendFromPose, targetPose, shaped);
        if (normT >= 1.0f)
        {
            impl->blending = false;
        }
    }
    else
    {
        impl->outputPose = targetPose;
    }

    return true;
}

const CameraPose& CameraRigWorld::OutputPose() const { return impl->outputPose; }
std::uint32_t CameraRigWorld::ActiveVirtualCameraId() const { return impl->activeVcamId; }
bool CameraRigWorld::IsBlending() const { return impl->blending; }
float CameraRigWorld::BlendProgress() const
{
    if (!impl->blending || impl->activeBlend.duration <= 1e-4f) return 1.0f;
    return std::clamp(impl->blendElapsed / impl->activeBlend.duration, 0.0f, 1.0f);
}

CameraPose CameraRigWorld::PreviewPose(const Scene& scene, std::uint32_t vcamObjectId, float aspectRatio)
{
    CameraRigWorld temp;
    Scene& mutableScene = const_cast<Scene&>(scene);
    GameObject* obj = mutableScene.Find(vcamObjectId);
    if (!obj || !obj->virtualCamera) return CameraPose{};
    VCamRuntimeState st;
    return temp.impl->EvaluateVCam(mutableScene, *obj, st, nullptr, 0.0f, {}, aspectRatio, true);
}

CameraTargetGroupBounds CameraRigWorld::EvaluateTargetGroup(const Scene& scene, std::uint32_t groupObjectId)
{
    CameraTargetGroupBounds out{};
    const GameObject* groupObj = scene.Find(groupObjectId);
    if (!groupObj || !groupObj->cameraTargetGroup || !groupObj->cameraTargetGroup->enabled) return out;

    const CameraTargetGroupComponent& tg = *groupObj->cameraTargetGroup;
    struct ValidItem { glm::vec3 pos; float weight; float radius; };
    std::vector<ValidItem> items;
    items.reserve(tg.members.size());

    float totalWeight = 0.0f;
    glm::vec3 weightedSum(0.0f);
    for (const CameraTargetGroupMember& m : tg.members)
    {
        if (m.targetId == 0 || m.weight <= 0.0f) continue;
        const GameObject* memberObj = scene.Find(m.targetId);
        if (!memberObj || !scene.IsVisible(memberObj->id)) continue;
        const glm::vec3 pos(scene.WorldMatrix(memberObj->id)[3]);
        items.push_back({ pos, m.weight, std::max(0.0f, m.radius) });
        weightedSum += pos * m.weight;
        totalWeight += m.weight;
    }
    if (items.empty() || totalWeight <= 1e-6f) return out;

    out.valid = true;
    out.validMemberCount = static_cast<int>(items.size());
    out.center = weightedSum / totalWeight;
    float maxRadius = 0.1f;
    for (const ValidItem& it : items)
    {
        maxRadius = std::max(maxRadius, glm::length(it.pos - out.center) + it.radius);
    }
    out.radius = maxRadius;
    return out;
}

glm::vec3 CameraRigWorld::EvaluateDollyTrack(const Scene& scene,
                                             std::uint32_t trackObjectId,
                                             float normalizedT,
                                             glm::vec3* outTangent)
{
    const GameObject* obj = scene.Find(trackObjectId);
    if (!obj || !obj->cameraDollyTrack)
    {
        if (outTangent) *outTangent = glm::vec3(0.0f, 0.0f, -1.0f);
        return glm::vec3(0.0f);
    }
    return EvalTrackWorldUniform(*obj->cameraDollyTrack, scene.WorldMatrix(obj->id), normalizedT, outTangent);
}

float CameraRigWorld::FindClosestDollyPosition(const Scene& scene,
                                               std::uint32_t trackObjectId,
                                               const glm::vec3& worldPoint)
{
    const GameObject* obj = scene.Find(trackObjectId);
    if (!obj || !obj->cameraDollyTrack || obj->cameraDollyTrack->waypoints.size() < 2u) return 0.0f;

    const int coarseSteps = 48;
    float bestT = 0.0f;
    float bestDistSq = std::numeric_limits<float>::max();
    for (int i = 0; i <= coarseSteps; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(coarseSteps);
        const glm::vec3 p = EvaluateDollyTrack(scene, trackObjectId, t);
        const glm::vec3 diff = p - worldPoint;
        const float dSq = glm::dot(diff, diff);
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestT = t;
        }
    }
    // Refine locally via ternary search
    float lo = std::max(0.0f, bestT - 1.0f / static_cast<float>(coarseSteps));
    float hi = std::min(1.0f, bestT + 1.0f / static_cast<float>(coarseSteps));
    for (int iter = 0; iter < 8; ++iter)
    {
        const float m1 = lo + (hi - lo) / 3.0f;
        const float m2 = hi - (hi - lo) / 3.0f;
        const glm::vec3 diff1 = EvaluateDollyTrack(scene, trackObjectId, m1) - worldPoint;
        const glm::vec3 diff2 = EvaluateDollyTrack(scene, trackObjectId, m2) - worldPoint;
        const float d1 = glm::dot(diff1, diff1);
        const float d2 = glm::dot(diff2, diff2);
        if (d1 < d2) hi = m2;
        else lo = m1;
    }
    return 0.5f * (lo + hi);
}

float CameraRigWorld::EvaluateBlendCurve(CameraBlendStyle style, float t01)
{
    const float t = std::clamp(t01, 0.0f, 1.0f);
    switch (style)
    {
    case CameraBlendStyle::Cut:       return 1.0f;
    case CameraBlendStyle::Linear:    return t;
    case CameraBlendStyle::EaseIn:    return t * t;
    case CameraBlendStyle::EaseOut:   return 1.0f - (1.0f - t) * (1.0f - t);
    case CameraBlendStyle::EaseInOut: return t * t * (3.0f - 2.0f * t);
    case CameraBlendStyle::HardIn:    return t * t * t * t;
    case CameraBlendStyle::HardOut:   return 1.0f - std::pow(1.0f - t, 4.0f);
    }
    return t;
}

void CameraRigWorld::SetPriority(std::uint32_t vcamObjectId, int priority)
{
    if (!impl->boundScene) return;
    if (GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
    {
        obj->virtualCamera->priority = std::clamp(priority, -10000, 10000);
    }
}

int CameraRigWorld::GetPriority(std::uint32_t vcamObjectId) const
{
    if (!impl->boundScene) return 0;
    if (const GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
    {
        return obj->virtualCamera->priority;
    }
    return 0;
}

void CameraRigWorld::CutTo(std::uint32_t vcamObjectId)
{
    if (!impl->boundScene) return;
    GameObject* target = impl->boundScene->Find(vcamObjectId);
    if (!target || !target->virtualCamera) return;

    int highest = target->virtualCamera->priority;
    for (const GameObject& obj : impl->boundScene->objects)
    {
        if (obj.id != vcamObjectId && obj.virtualCamera && obj.virtualCamera->enabled)
        {
            highest = std::max(highest, obj.virtualCamera->priority + 1);
        }
    }
    target->virtualCamera->enabled = true;
    target->virtualCamera->priority = highest;
    impl->forceCutNextStep = true;
}

void CameraRigWorld::SetOrbitalAngles(std::uint32_t vcamObjectId, float yawDeg, float pitchDeg)
{
    VCamRuntimeState& st = impl->states[vcamObjectId];
    float minP = -85.0f;
    float maxP = 85.0f;
    if (impl->boundScene)
    {
        if (GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
        {
            minP = obj->virtualCamera->minPitch;
            maxP = obj->virtualCamera->maxPitch;
            obj->virtualCamera->orbitalYaw = WrapAngleDegrees(yawDeg);
            obj->virtualCamera->orbitalPitch = std::clamp(pitchDeg, minP, maxP);
        }
    }
    st.yaw = WrapAngleDegrees(yawDeg);
    st.pitch = std::clamp(pitchDeg, minP, maxP);
    st.anglesInitialized = true;
    st.timeSinceInput = 0.0f;
}

Vector2 CameraRigWorld::GetOrbitalAngles(std::uint32_t vcamObjectId) const
{
    if (const auto it = impl->states.find(vcamObjectId); it != impl->states.end() && it->second.anglesInitialized)
    {
        return Vector2(it->second.yaw, it->second.pitch);
    }
    if (impl->boundScene)
    {
        if (const GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
        {
            return Vector2(obj->virtualCamera->orbitalYaw, obj->virtualCamera->orbitalPitch);
        }
    }
    return Vector2(0.0f, 0.0f);
}

void CameraRigWorld::SetDutchOverride(std::uint32_t vcamObjectId, float dutchDegrees)
{
    VCamRuntimeState& st = impl->states[vcamObjectId];
    st.hasDutchOverride = true;
    st.dutchOverride = std::clamp(dutchDegrees, -180.0f, 180.0f);
}

void CameraRigWorld::ClearDutchOverride(std::uint32_t vcamObjectId)
{
    if (const auto it = impl->states.find(vcamObjectId); it != impl->states.end())
    {
        it->second.hasDutchOverride = false;
    }
}

void CameraRigWorld::SetDynamicFovOverride(std::uint32_t vcamObjectId, float extraFovDegrees)
{
    VCamRuntimeState& st = impl->states[vcamObjectId];
    st.hasDynamicFovOverride = true;
    st.dynamicFovOverride = std::clamp(extraFovDegrees, -40.0f, 60.0f);
}

void CameraRigWorld::NotifyTargetTeleport(std::uint32_t targetObjectId, const Vector3& positionDelta)
{
    if (!impl->boundScene) return;
    const glm::vec3 delta(positionDelta.x, positionDelta.y, positionDelta.z);
    for (auto& pair : impl->states)
    {
        const GameObject* obj = impl->boundScene->Find(pair.first);
        if (!obj || !obj->virtualCamera) continue;
        const VirtualCameraComponent& vc = *obj->virtualCamera;
        if (vc.followTargetId == targetObjectId || vc.lookAtTargetId == targetObjectId)
        {
            pair.second.dampedPosition += delta;
            pair.second.dampedAimPoint += delta;
            pair.second.lastFollowPos += delta;
            pair.second.lastAimTargetPos += delta;
            pair.second.smoothedFollowVel = glm::vec3(0.0f);
            pair.second.smoothedLookahead = glm::vec3(0.0f);
        }
    }
    if (impl->blending)
    {
        impl->blendFromPose.position += delta;
    }
    impl->outputPose.position += delta;
}

void CameraRigWorld::SetLockOnTarget(std::uint32_t vcamObjectId, std::uint32_t enemyObjectId)
{
    if (!impl->boundScene) return;
    if (GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
    {
        obj->virtualCamera->lockOnTargetId = enemyObjectId;
        if (enemyObjectId != 0) obj->virtualCamera->aimMode = CameraAimMode::LockOn;
    }
}

void CameraRigWorld::ClearLockOn(std::uint32_t vcamObjectId)
{
    if (!impl->boundScene) return;
    if (GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
    {
        obj->virtualCamera->lockOnTargetId = 0;
    }
}

std::uint32_t CameraRigWorld::GetLockOnTarget(std::uint32_t vcamObjectId) const
{
    if (!impl->boundScene) return 0;
    if (const GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
    {
        return obj->virtualCamera->lockOnTargetId;
    }
    return 0;
}

std::uint32_t CameraRigWorld::FindBestLockOnTarget(std::uint32_t vcamObjectId,
                                                   const std::string& tag,
                                                   float maxDistance,
                                                   float maxAngleDeg) const
{
    if (!impl->boundScene) return 0;
    const GameObject* vcamObj = impl->boundScene->Find(vcamObjectId);
    if (!vcamObj || !vcamObj->virtualCamera) return 0;

    const glm::vec3 refPos = impl->outputPose.position;
    const glm::vec3 refFwd = impl->outputPose.Forward();
    const float cosLimit = std::cos(glm::radians(std::clamp(maxAngleDeg, 1.0f, 180.0f)));
    const std::uint32_t followId = vcamObj->virtualCamera->followTargetId;

    std::uint32_t bestId = 0;
    float bestScore = std::numeric_limits<float>::max();
    for (const GameObject& cand : impl->boundScene->objects)
    {
        if (cand.id == vcamObjectId || cand.id == followId || !impl->boundScene->IsVisible(cand.id)) continue;
        if (!tag.empty() && cand.tag != tag) continue;
        const glm::vec3 cPos(impl->boundScene->WorldMatrix(cand.id)[3]);
        const glm::vec3 toCand = cPos - refPos;
        const float dist = glm::length(toCand);
        if (dist < 0.1f || dist > maxDistance) continue;
        const float dot = glm::dot(toCand / dist, refFwd);
        if (dot < cosLimit) continue;
        // Prefer targets closer to screen center and nearer to the camera
        const float score = dist * (2.0f - dot);
        if (score < bestScore)
        {
            bestScore = score;
            bestId = cand.id;
        }
    }
    return bestId;
}

void CameraRigWorld::AddTargetGroupMember(std::uint32_t groupObjectId,
                                          std::uint32_t memberId,
                                          float weight,
                                          float radius)
{
    if (!impl->boundScene || memberId == 0) return;
    GameObject* obj = impl->boundScene->Find(groupObjectId);
    if (!obj || !obj->cameraTargetGroup) return;
    for (CameraTargetGroupMember& m : obj->cameraTargetGroup->members)
    {
        if (m.targetId == memberId)
        {
            m.weight = std::max(0.0f, weight);
            m.radius = std::max(0.0f, radius);
            return;
        }
    }
    obj->cameraTargetGroup->members.push_back({ memberId, std::max(0.0f, weight), std::max(0.0f, radius) });
}

void CameraRigWorld::RemoveTargetGroupMember(std::uint32_t groupObjectId, std::uint32_t memberId)
{
    if (!impl->boundScene) return;
    GameObject* obj = impl->boundScene->Find(groupObjectId);
    if (!obj || !obj->cameraTargetGroup) return;
    auto& members = obj->cameraTargetGroup->members;
    members.erase(std::remove_if(members.begin(), members.end(),
                                 [memberId](const CameraTargetGroupMember& m) { return m.targetId == memberId; }),
                  members.end());
}

void CameraRigWorld::SetDollyPosition(std::uint32_t vcamObjectId, float normalized01)
{
    const float clamped = std::clamp(normalized01, 0.0f, 1.0f);
    VCamRuntimeState& st = impl->states[vcamObjectId];
    st.currentDollyPos = clamped;
    st.dollyInitialized = true;
    if (impl->boundScene)
    {
        if (GameObject* obj = impl->boundScene->Find(vcamObjectId); obj && obj->virtualCamera)
        {
            obj->virtualCamera->pathPosition = clamped;
        }
    }
}

void CameraRigWorld::GenerateImpulse(const CameraImpulseDesc& desc, bool positional, const Vector3& worldOrigin)
{
    ActiveImpulse& slot = impl->impulses[impl->nextImpulseSlot];
    impl->nextImpulseSlot = (impl->nextImpulseSlot + 1u) % kMaxImpulses;
    slot.active = true;
    slot.positional = positional;
    slot.origin = glm::vec3(worldOrigin.x, worldOrigin.y, worldOrigin.z);
    slot.desc = desc;
    slot.desc.duration = std::max(0.01f, desc.duration);
    slot.elapsed = 0.0f;
    slot.phaseOffset = static_cast<float>(impl->nextImpulseSlot) * 1.618f;
}

void CameraRigWorld::SetDirectorShot(std::uint32_t vcamObjectId, float blendSeconds)
{
    impl->directorShotId = vcamObjectId;
    impl->hasDirectorBlendOverride = true;
    impl->directorBlendSeconds = std::max(0.0f, blendSeconds);
}

void CameraRigWorld::ClearDirectorShot()
{
    impl->directorShotId = 0;
    impl->hasDirectorBlendOverride = false;
    impl->directorBlendSeconds = 0.0f;
}

// =========================================================================
// Script-safe CameraRig::* namespace forwarding
// =========================================================================

namespace CameraRig
{
    void Bind(CameraRigWorld* world) { g_activeCameraRig = world; }
    void Unbind() { g_activeCameraRig = nullptr; }

    void SetPriority(std::uint32_t vcamObjectId, int priority) { if (g_activeCameraRig) g_activeCameraRig->SetPriority(vcamObjectId, priority); }
    int  GetPriority(std::uint32_t vcamObjectId) { return g_activeCameraRig ? g_activeCameraRig->GetPriority(vcamObjectId) : 0; }
    std::uint32_t GetActiveVirtualCamera() { return g_activeCameraRig ? g_activeCameraRig->ActiveVirtualCameraId() : 0u; }
    bool IsBlending() { return g_activeCameraRig && g_activeCameraRig->IsBlending(); }
    float GetBlendProgress() { return g_activeCameraRig ? g_activeCameraRig->BlendProgress() : 1.0f; }
    void CutTo(std::uint32_t vcamObjectId) { if (g_activeCameraRig) g_activeCameraRig->CutTo(vcamObjectId); }

    void SetOrbitalAngles(std::uint32_t vcamObjectId, float yawDeg, float pitchDeg) { if (g_activeCameraRig) g_activeCameraRig->SetOrbitalAngles(vcamObjectId, yawDeg, pitchDeg); }
    Vector2 GetOrbitalAngles(std::uint32_t vcamObjectId) { return g_activeCameraRig ? g_activeCameraRig->GetOrbitalAngles(vcamObjectId) : Vector2{}; }
    void SetDutchOverride(std::uint32_t vcamObjectId, float dutchDegrees) { if (g_activeCameraRig) g_activeCameraRig->SetDutchOverride(vcamObjectId, dutchDegrees); }
    void ClearDutchOverride(std::uint32_t vcamObjectId) { if (g_activeCameraRig) g_activeCameraRig->ClearDutchOverride(vcamObjectId); }
    void SetDynamicFovOverride(std::uint32_t vcamObjectId, float extraFovDegrees) { if (g_activeCameraRig) g_activeCameraRig->SetDynamicFovOverride(vcamObjectId, extraFovDegrees); }
    void NotifyTargetTeleport(std::uint32_t targetObjectId, const Vector3& positionDelta) { if (g_activeCameraRig) g_activeCameraRig->NotifyTargetTeleport(targetObjectId, positionDelta); }

    void SetLockOnTarget(std::uint32_t vcamObjectId, std::uint32_t enemyObjectId) { if (g_activeCameraRig) g_activeCameraRig->SetLockOnTarget(vcamObjectId, enemyObjectId); }
    void ClearLockOn(std::uint32_t vcamObjectId) { if (g_activeCameraRig) g_activeCameraRig->ClearLockOn(vcamObjectId); }
    std::uint32_t GetLockOnTarget(std::uint32_t vcamObjectId) { return g_activeCameraRig ? g_activeCameraRig->GetLockOnTarget(vcamObjectId) : 0u; }
    std::uint32_t FindBestLockOnTarget(std::uint32_t vcamObjectId, const std::string& tag, float maxDistance, float maxAngleDeg)
    {
        return g_activeCameraRig ? g_activeCameraRig->FindBestLockOnTarget(vcamObjectId, tag, maxDistance, maxAngleDeg) : 0u;
    }

    void AddTargetGroupMember(std::uint32_t groupObjectId, std::uint32_t memberId, float weight, float radius)
    {
        if (g_activeCameraRig) g_activeCameraRig->AddTargetGroupMember(groupObjectId, memberId, weight, radius);
    }
    void RemoveTargetGroupMember(std::uint32_t groupObjectId, std::uint32_t memberId)
    {
        if (g_activeCameraRig) g_activeCameraRig->RemoveTargetGroupMember(groupObjectId, memberId);
    }
    void SetDollyPosition(std::uint32_t vcamObjectId, float normalized01)
    {
        if (g_activeCameraRig) g_activeCameraRig->SetDollyPosition(vcamObjectId, normalized01);
    }

    void GenerateImpulse(const CameraImpulseDesc& desc)
    {
        if (g_activeCameraRig) g_activeCameraRig->GenerateImpulse(desc, false, {});
    }
    void GenerateImpulseAt(const Vector3& worldOrigin, const CameraImpulseDesc& desc)
    {
        if (g_activeCameraRig) g_activeCameraRig->GenerateImpulse(desc, true, worldOrigin);
    }
    void AddRecoilKick(float pitchUpDeg, float yawJitterDeg, float rollDeg, float duration)
    {
        if (!g_activeCameraRig) return;
        CameraImpulseDesc desc{};
        desc.velocity = Vector3(0.0f, 0.0f, 0.04f);
        desc.angularKick = Vector3(pitchUpDeg, yawJitterDeg, rollDeg);
        desc.duration = std::max(0.04f, duration);
        desc.frequency = 12.0f;
        desc.decay = 1.6f;
        g_activeCameraRig->GenerateImpulse(desc, false, {});
    }

    void SetDirectorShot(std::uint32_t vcamObjectId, float blendSeconds)
    {
        if (g_activeCameraRig) g_activeCameraRig->SetDirectorShot(vcamObjectId, blendSeconds);
    }
    void ClearDirectorShot()
    {
        if (g_activeCameraRig) g_activeCameraRig->ClearDirectorShot();
    }
}
