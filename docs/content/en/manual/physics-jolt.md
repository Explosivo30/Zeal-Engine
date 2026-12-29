# Physics (Jolt) & Joints

Zeal-Engine integrates **JoltPhysics** behind a clean PIMPL boundary (`PhysicsWorld` in `EngineRuntimeZeal/PhysicsWorld.h`) so gameplay scripts never depend on Jolt headers and automatically execute physics jobs on the shared `Zeal::JobSystem` thread pool.

## Colliders & RigidBodies

### `ColliderComponent`

| Field | Values / Default | Description |
| --- | --- | --- |
| `type` | `Box`, `Sphere`, `Capsule`, `ConvexHull`, `Mesh` | Collision shape primitive or triangle/convex hull geometry. |
| `useMeshBounds` | `true` | Fits shape extents automatically to the GameObject's mesh bounds. |
| `isTrigger` | `false` | Turns the collider into a non-solid sensor firing `OnTriggerEnter/Stay/Exit`. |
| `center`, `size`, `radius`, `height` | — | Manual local offset and dimensions when `useMeshBounds` is `false`. |
| `layer` | `0..31` | Collision layer index. |
| `layerMask` | `0xFFFFFFFF` | 32-bit bitmask of layers this collider interacts with. |

### `RigidBodyComponent`

- **`bodyType`**:
  - `Static` — Immovable world geometry (floors, walls, terrain).
  - `Kinematic` — Script-driven movers (elevators, doors) moved via `Physics::MovePosition()`.
  - `Dynamic` — Full rigid-body simulation driven by gravity, forces, impulses, and collisions.
- **Physical Parameters**: `mass`, `linearDamping`, `angularDamping`, `gravityScale`, `friction`, `restitution`, `useGravity`, `continuousCollision` (CCD for fast projectiles).
- **Axis Locks**: `freezePosX/Y/Z` and `freezeRotX/Y/Z`.

## Joints (`JointComponent`)

Connect two rigid bodies—or anchor a body to the static world (`connectedBodyId == 0`)—with five constraint types (`JointType`):

| `JointType` | Use Case |
| --- | --- |
| `Fixed` | Rigidly welds two bodies together until `breakForce` is exceeded. |
| `Hinge` | Single-axis rotation (doors, wheels, levers) with optional angular `useLimits`, `useSpring`, and `useMotor`. |
| `Slider` | Single-axis translation (pistons, sliding doors) with linear limits and motor. |
| `Distance` | Maintains a distance range (`limitMin`–`limitMax`) with optional spring damping. |
| `Cone` | Ball-and-socket swing limit (ragdoll joints, hanging chains). |

At runtime, scripts can dynamically drive motors or snap constraints using `Physics::SetJointMotor(id, enabled, targetVelocity, maxForce)` and `Physics::BreakJoint(id)`.

## Built-in First-Person Character (`PlayerComponent`)

`PlayerComponent` configures a built-in capsule character controller with Source/Quake-style ground and air acceleration (`groundAcceleration`, `airAcceleration`, `airSpeedCap`, `friction`, `stopSpeed`), crouch transitions (`height` / `crouchHeight`, `eyeHeight` / `crouchEyeHeight`), slope/step handling (`stepHeight`, `maxSlope`), jump speed, and mouse sensitivity.

## Selective Time Integration

Physics respects each `GameObject`'s `timeChannel` and `timeScale`. When a channel or object is frozen (`EffectiveScale == 0`), `Physics::IsTimeFrozen(id)` returns `true` and `Physics::GetLogicalVelocity(id)` preserves the pre-freeze velocity for clean resume.

## Gameplay Scripting Example

```cpp
#include "Component.h"
#include "Input.h"
#include "PhysicsWorld.h"
#include "Debug.h"

namespace {
class JumpAndRaycaster : public Component {
public:
    using Component::Component;

    void FixedUpdate(float) override {
        if (Input::GetKeyDown(Key::Space)) {
            Physics::AddImpulse(gameObject.Id(), {0.0f, 8.5f, 0.0f});
        }
    }

    void Update(float) override {
        if (Input::GetButtonDown(MouseButton::Left)) {
            RaycastHit hit{};
            if (Physics::Raycast(transform.GetPosition(), transform.Forward(), 50.0f, hit)) {
                Debug::DrawLine(transform.GetPosition(), hit.point, {1.0f, 0.2f, 0.2f, 1.0f}, 0.5f);
                Physics::AddImpulse(hit.objectId, transform.Forward() * 12.0f);
            }
        }
    }

    void OnCollisionEnter(ScriptGameObject other) override {
        CollisionContact contact{};
        if (Physics::GetCurrentCollision(contact) && contact.impulse > 5.0f) {
            Debug::Log("Hard impact detected");
        }
    }
};

const bool registered = RegisterScript<JumpAndRaycaster>("JumpAndRaycaster");
}
```

## Related API Reference

- [Physics & PhysicsWorld](#/en/api/physics)
- [Destruction (Blast) & PBD Cloth](#/en/manual/destruction-and-cloth)
