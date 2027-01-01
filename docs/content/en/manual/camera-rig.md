# Virtual Cameras & Camera Rig

Zeal-Engine includes a **Cinemachine-inspired Virtual Camera system** (`EngineRuntimeZeal/CameraRigComponents.h` and `VirtualCamera.h`) shared identically between `ZealEditor` Play Mode and standalone `ZealPlayer` builds. It drives smooth camera transitions, orbital/parkour cameras, target lock-on, group framing, spline dolly tracks, obstacle avoidance, dynamic FOV, and procedural shake impulses.

## Components

| Component | Attached To | Purpose |
| --- | --- | --- |
| `CameraBrainComponent` | Main Camera | Selects the highest-priority active Virtual Camera and blends between shots (`defaultBlend`, `customBlends`, `ignoreTimeScale`). Auto-synthesized if omitted when virtual cameras exist in the scene. |
| `VirtualCameraComponent` | Shot / Rig Object | Defines lens settings, `priority`, follow/look-at targets, Body mode, Aim mode, obstacle collision pull-in, dynamic FOV, and procedural noise/impulse reception. |
| `CameraTargetGroupComponent` | Group Anchor | Weighted bounding sphere of multiple targets (`CameraTargetGroupMember{ targetId, weight, radius }`) for boss fights, combat, or multiplayer framing. |
| `CameraDollyTrackComponent` | Rail Object | Catmull-Rom spline track (`waypoints`, `looped`) used by `TrackedDolly` virtual cameras and cutscene rails. |

## Body Modes (`CameraBodyMode`)

| Mode | Behavior |
| --- | --- |
| `None` | Keeps the camera's own transform position untouched. |
| `HardLock` | Snaps directly to `followTargetId` without damping. |
| `Transposer` | Maintains `followOffset` relative to the target using `bindingMode` (`WorldSpace`, `LockToTarget`, `LockToTargetNoRoll`, `LockToTargetWithWorldUp`) and per-axis `followDamping`. |
| `FramingTransposer` | Positions along the camera axis at `cameraDistance` with screen-space dead/soft zone framing. |
| `Orbital` | Orbits around the target at `orbitalRadius` controlled by mouse/right-stick input (`useInputAxis`, `minPitch`/`maxPitch`, `yawSpeed`, `pitchSpeed`, `invertY`, optional `recenterToTargetHeading`). |
| `TrackedDolly` | Rides along a `CameraDollyTrackComponent` spline at normalized `pathPosition` (`0..1`), with optional `autoDolly` tracking the follow target's closest spline point. |

## Aim Modes (`CameraAimMode`)

| Mode | Behavior |
| --- | --- |
| `None` | Preserves the camera's own rotation. |
| `HardLookAt` | Aims directly at `lookAtTargetId` + `trackedObjectOffset`. |
| `Composer` | Smoothly tracks the target inside configurable screen-space `deadZoneWidth/Height` and `softZoneWidth/Height`, with velocity-based lookahead (`lookaheadTime`, `lookaheadSmoothing`, `lookaheadIgnoreY`). |
| `POV` | Direct first-person/turret yaw-pitch look driven by input delta. |
| `LockOn` | Blends aiming between the player's view and `lockOnTargetId` (`lockOnBlendWeight`, `lockOnShoulderOffset`, `lockOnMaxDistance`, `lockOnDamping`). |

## Blends, Lens, Obstacles & Shake

- **Blend Curves (`CameraBlendStyle`)**: `Cut`, `EaseInOut`, `EaseIn`, `EaseOut`, `Linear`, `HardIn`, and `HardOut`. Define per-shot-pair rules via `CameraBlendOverride{ fromName, toName, blend }`.
- **Cinema Lens Parameters**: Standard vertical `fov` or physical lens (`usePhysicalLens`, `focalLengthMm`, `sensorHeightMm`), plus `dutchRoll`, `focusDistance`, and `aperture`.
- **Obstacle Avoidance**: When `avoidObstacles = true`, a `SphereCast` (`collisionRadius`, `collisionBuffer`, `minCollisionDistance`, `collisionLayerMask`) pulls the camera forward around walls with asymmetric `collisionDampingIn` / `collisionDampingOut`.
- **Dynamic FOV & Procedural Noise**: Speed-reactive FOV (`dynamicFovEnabled`, `dynamicFovMaxAdd`, `dynamicFovReferenceSpeed`, `dynamicFovDamping`) and built-in noise presets (`HandheldMild`, `Handheld`, `SprintBob`, `Earthquake`).
- **Director Shot Takeover**: `CameraRig::SetDirectorShot(vcamId, blendSeconds)` temporarily overrides priority for timeline/cutscene shots.

## Gameplay C++ Example

```cpp
#include "Component.h"
#include "Input.h"
#include "VirtualCamera.h"

namespace {
class PlayerCameraController : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Header("Virtual Cameras");
        fields.Object("exploreCam", "Explore VCam", exploreCam);
        fields.Object("aimCam", "Aim VCam", aimCam);
    }

    void Update(float) override {
        const bool aiming = Input::GetButton(MouseButton::Right);
        CameraRig::SetPriority(aimCam.id, aiming ? 20 : 5);

        if (Input::GetKeyDown(Key::Tab)) {
            if (CameraRig::GetLockOnTarget(exploreCam.id) != 0) {
                CameraRig::ClearLockOn(exploreCam.id);
            } else {
                const uint32_t enemy = CameraRig::FindBestLockOnTarget(exploreCam.id, "Enemy", 25.0f, 60.0f);
                if (enemy != 0) CameraRig::SetLockOnTarget(exploreCam.id, enemy);
            }
        }

        if (Input::GetButtonDown(MouseButton::Left)) {
            CameraRig::AddRecoilKick(1.6f, 0.35f, 0.4f, 0.14f);
        }

        if (Input::GetKeyDown(Key::G)) {
            CameraImpulseDesc shake{};
            shake.velocity = {0.0f, -0.4f, 0.0f};
            shake.angularKick = {3.0f, 1.5f, 1.0f};
            shake.duration = 0.35f;
            shake.dissipationDistance = 20.0f;
            CameraRig::GenerateImpulseAt(transform.GetPosition(), shake);
        }
    }

private:
    GameObjectReference exploreCam;
    GameObjectReference aimCam;
};

const bool registered = RegisterScript<PlayerCameraController>("PlayerCameraController");
}
```

## Related API Reference

- [CameraRig & CameraRigWorld](#/en/api/camera-rig)
- [Character Controller (Jolt Virtual)](#/en/manual/character-controller)
