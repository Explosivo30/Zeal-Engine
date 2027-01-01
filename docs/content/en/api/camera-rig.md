# CameraRig & CameraRigWorld

**Headers:** `#include "VirtualCamera.h"`, `#include "CameraRigComponents.h"`, `#include "CameraView.h"` · **Module:** `EngineRuntimeZeal`

Static gameplay facade (`CameraRig::`) and shared runtime brain/solver (`CameraRigWorld`) for virtual cameras, priority blending, orbital/parkour controls, lock-on targeting, target groups, dolly spline tracks, shake impulses, and Zeal Director shot overrides.

## Impulse Descriptor (`CameraImpulseDesc`)

```cpp
struct CameraImpulseDesc {
    Vector3 velocity{ 0.0f, -0.35f, 0.0f };     // Translational kick (meters)
    Vector3 angularKick{ 2.0f, 0.0f, 0.75f };   // Pitch / Yaw / Roll kick (degrees)
    float duration = 0.25f;
    float frequency = 18.0f;
    float decay = 2.0f;
    float dissipationDistance = 0.0f;           // 0 = global; > 0 = 3D distance attenuation radius
};
```

## `CameraRig::` Namespace (Gameplay Script Facade)

### Priority, Transitions & Director Takeover

| Signature | Description |
| --- | --- |
| `void CameraRig::SetPriority(uint32_t vcamObjectId, int priority)` / `GetPriority(vcamObjectId)` | Sets or reads a `VirtualCameraComponent`'s priority. Highest active priority wins. |
| `uint32_t CameraRig::GetActiveVirtualCamera()` | Returns the object ID of the currently active virtual camera. |
| `bool CameraRig::IsBlending()` / `float CameraRig::GetBlendProgress()` | Returns whether a shot transition is active and its normalized progress (`0..1`). |
| `void CameraRig::CutTo(uint32_t vcamObjectId)` | Performs an instant cut to `vcamObjectId`, skipping blend duration. |
| `void CameraRig::SetDirectorShot(uint32_t vcamObjectId, float blendSeconds = 0.0f)` | Temporarily overrides the active camera for timeline/cutscene playback. |
| `void CameraRig::ClearDirectorShot()` | Releases the Director override back to normal priority selection. |

### Orbital, POV & Parkour Feel

| Signature | Description |
| --- | --- |
| `void CameraRig::SetOrbitalAngles(uint32_t vcamObjectId, float yawDeg, float pitchDeg)` / `Vector2 GetOrbitalAngles(vcamObjectId)` | Sets or reads orbital yaw/pitch angles in degrees. |
| `void CameraRig::SetDutchOverride(uint32_t vcamObjectId, float dutchDegrees)` / `ClearDutchOverride(vcamObjectId)` | Overrides camera roll tilt (e.g. wall-running). |
| `void CameraRig::SetDynamicFovOverride(uint32_t vcamObjectId, float extraFovDegrees)` | Adds a temporary speed/dash FOV boost. |
| `void CameraRig::NotifyTargetTeleport(uint32_t targetObjectId, const Vector3& positionDelta)` | Warps camera damping history with a teleported target so the camera doesn't whip across the map. |

### Lock-On, Target Groups & Dolly Tracks

| Signature | Description |
| --- | --- |
| `void CameraRig::SetLockOnTarget(uint32_t vcamObjectId, uint32_t enemyObjectId)` / `ClearLockOn(vcamObjectId)` / `GetLockOnTarget(vcamObjectId)` | Assigns, clears, or queries the active lock-on target. |
| `uint32_t CameraRig::FindBestLockOnTarget(uint32_t vcamObjectId, const std::string& tag, float maxDistance = 25.0f, float maxAngleDeg = 60.0f)` | Finds the closest/most centered object matching `tag` inside the camera cone. |
| `void CameraRig::AddTargetGroupMember(uint32_t groupObjectId, uint32_t memberId, float weight = 1.0f, float radius = 0.5f)` | Adds a member to a `CameraTargetGroupComponent`. |
| `void CameraRig::RemoveTargetGroupMember(uint32_t groupObjectId, uint32_t memberId)` | Removes a member from a target group. |
| `void CameraRig::SetDollyPosition(uint32_t vcamObjectId, float normalized01)` | Moves a `TrackedDolly` camera along its spline (`0.0..1.0`). |

### Shake Impulses & Weapon Recoil

| Signature | Description |
| --- | --- |
| `void CameraRig::GenerateImpulse(const CameraImpulseDesc& desc)` | Emits a global camera shake impulse to all cameras with `receiveImpulses == true`. |
| `void CameraRig::GenerateImpulseAt(const Vector3& worldOrigin, const CameraImpulseDesc& desc)` | Emits a 3D distance-attenuated impulse originating at `worldOrigin`. |
| `void CameraRig::AddRecoilKick(float pitchUpDeg, float yawJitterDeg, float rollDeg, float duration = 0.14f)` | Convenience helper for weapon firing recoil kicks. |

## `CameraRigWorld` & `CameraView::FromPose`

- **`CameraRigWorld`** (engine-side): `PrepareScene(scene)`, `Clear()`, `HasActiveCamera(scene)`, `Step(scene, physics, rawDt, input, aspectRatio)`, `OutputPose()`, `ActiveVirtualCameraId()`, `IsBlending()`, `BlendProgress()`.
- **Read-only Helpers**: `static PreviewPose(scene, vcamId, aspect)`, `static EvaluateTargetGroup(scene, groupId)`, `static EvaluateDollyTrack(scene, trackId, normalizedT, outTangent)`, `static FindClosestDollyPosition(scene, trackId, worldPoint)`, `static EvaluateBlendCurve(style, t01)`.
- **`CameraView::FromPose(...)`** (`CameraView.h`): Constructs a full `CameraView` directly from `position`, `glm::quat orientation`, `fovDeg`, `aspect`, `nearP`, `farP`, `focusDist`, and `apertureF`.

## See Also

- [Virtual Cameras & Camera Rig](#/en/manual/camera-rig)
