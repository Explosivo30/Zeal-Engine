# Character Controller (Jolt Virtual)

Alongside the built-in FPS `PlayerComponent`, Zeal-Engine provides a script-driven **`CharacterControllerComponent`** backed by JoltPhysics' **`JPH::CharacterVirtual`** (`EngineRuntimeZeal/Scene.h` and `PhysicsWorld.h`). It gives gameplay scripts full control over movement, crouching, moving platforms, pushing dynamic rigid bodies, and parkour ledge detection.

## `CharacterControllerComponent` Fields

| Field | Default | Description |
| --- | --- | --- |
| `radius` | `0.35` | Capsule radius (meters). |
| `height` / `minHeight` | `1.80` / `0.90` | Standing height and minimum crouch height (meters). |
| `slopeLimit` | `50.0` | Maximum walkable slope angle (degrees). |
| `stepOffset` | `0.40` | Maximum automatic stair step-up height (meters). |
| `stickToFloorDistance` | `0.35` | Maximum snap-down distance when walking down slopes or stairs (meters). |
| `skinWidth` | `0.02` | Collision padding around the virtual capsule (meters). |
| `mass` | `70.0` | Character mass used when pushing dynamic rigid bodies (kg). |
| `maxPushStrength` | `100.0` | Maximum force applied when pushing rigid bodies (N). |
| `useGravity` / `gravityScale` | `true` / `1.0` | Applies `Physics::GetGravity() * gravityScale` automatically during `PhysicsWorld::Step()`. |
| `enableInnerBody` | `true` | Creates a synchronized Jolt inner rigid body so raycasts and fast projectiles detect the character. |
| `enhancedInternalEdgeRemoval` | `true` | Prevents snagging on triangle mesh seams. |
| `center` | `(0, 0, 0)` | Local offset of the character's feet origin. |
| `layer` / `layerMask` | `0` / `0xFFFFFFFF` | Collision filtering layer index and interaction mask. |

## Core Capabilities

- **Move & Slide Collision**: `CharacterController::Move()` applies raw displacement while `MoveAndSlide()` moves along velocity and slides smoothly across walls and slopes.
- **Ground, Wall & Ceiling Queries**: Read full contact status in one call with `CharacterController::GetState(id)` (`CharacterGroundState`: `OnGround`, `OnSteepGround`, `NotSupported`, `InAir`), plus `GetGroundNormal()`, `GetWallNormal()`, `GetCeilingNormal()`, and `GetGroundVelocity()` for inheriting moving-platform velocity.
- **Safe Crouch / Stand-Up**: `CharacterController::CanStandUp(id, targetHeight)` and `SetHeight(id, newHeight, checkClearance = true)` prevent clipping into low ceilings when uncrouching.
- **Ledge Detection**: `CharacterController::DetectLedge(id, forwardDir, reachDistance, minLedgeHeight, maxLedgeHeight, outLedge)` probes ahead for climbable ledges, returning `ledgePoint`, `wallNormal`, `topNormal`, `ledgeHeight`, and `wallObjectId`.
- **Non-Alloc Contact Inspection**: `CharacterController::GetContactsNonAlloc()` reads active contacts without heap allocation.

## Gameplay C++ Example

```cpp
#include "Component.h"
#include "Input.h"
#include "PhysicsWorld.h"

namespace {
class ThirdPersonMover : public Component {
public:
    using Component::Component;

    void Update(float dt) override {
        const uint32_t id = gameObject.Id();
        if (!CharacterController::Has(id)) return;

        // Crouch toggle with headroom check
        const bool crouch = Input::GetKey(Key::LeftControl);
        if (crouch) {
            CharacterController::SetHeight(id, 1.0f, false);
        } else if (CharacterController::CanStandUp(id, 1.8f)) {
            CharacterController::SetHeight(id, 1.8f, true);
        }

        Vector3 wishDir = Vector3::Zero();
        if (Input::GetKey(Key::W)) wishDir += transform.Forward();
        if (Input::GetKey(Key::S)) wishDir -= transform.Forward();
        if (Input::GetKey(Key::D)) wishDir += transform.Right();
        if (Input::GetKey(Key::A)) wishDir -= transform.Right();
        if (wishDir.Magnitude() > 0.01f) wishDir = wishDir.Normalized();

        const float speed = crouch ? 2.8f : 6.0f;
        Vector3 vel = CharacterController::GetVelocity(id);
        vel.x = wishDir.x * speed;
        vel.z = wishDir.z * speed;

        if (CharacterController::IsGrounded(id) && Input::GetKeyDown(Key::Space)) {
            vel.y = 7.2f;
        }

        // Ledge check while airborne
        if (!CharacterController::IsGrounded(id)) {
            CharacterLedgeInfo ledge{};
            if (CharacterController::DetectLedge(id, transform.Forward(), 0.7f, 0.5f, 2.2f, ledge)) {
                // Trigger vault/mantle state using ledge.ledgePoint
            }
        }

        CharacterController::MoveAndSlide(id, vel, dt);
    }
};

const bool registered = RegisterScript<ThirdPersonMover>("ThirdPersonMover");
}
```

## Related API Reference

- [CharacterController API](#/en/api/character-controller)
- [Physics (Jolt) & Joints](#/en/manual/physics-jolt)
- [Virtual Cameras & Camera Rig](#/en/manual/camera-rig)
