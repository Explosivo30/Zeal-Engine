# Physics & PhysicsWorld

**Header:** `#include "PhysicsWorld.h"` · **Module:** `EngineRuntimeZeal`

`Physics` is the static gameplay facade bound to the active `PhysicsWorld` (JoltPhysics). All mutation methods (`AddForce`, `AddImpulse`, `SetVelocity`, `MovePosition`) enqueue boundary-safe commands applied right before each physics step.

## Structs

```cpp
struct RaycastHit {
    Vector3 point;
    Vector3 normal;
    float distance = 0.0f;
    uint32_t objectId = 0;
};

struct CollisionContact {
    uint32_t otherObjectId = 0;
    Vector3 point;
    Vector3 normal;
    float penetrationDepth = 0.0f;
    float impulse = 0.0f;
    Vector3 relativeVelocity;
    bool isTrigger = false;
};
```

## Rigid Body & Joint Controls (`Physics::`)

| Signature | Description |
| --- | --- |
| `static void AddForce(uint32_t objectId, const Vector3& force)` | Applies a continuous force (Newtons) on the next physics step. |
| `static void AddImpulse(uint32_t objectId, const Vector3& impulse)` | Applies an instantaneous momentum change (`kg·m/s`). |
| `static void SetVelocity(uint32_t objectId, const Vector3& velocity)` | Sets linear velocity directly. |
| `static Vector3 GetVelocity(uint32_t objectId)` | Returns current simulated Jolt linear velocity. |
| `static Vector3 GetLogicalVelocity(uint32_t objectId)` | Returns logical velocity preserved even while time-frozen. |
| `static bool IsTimeFrozen(uint32_t objectId)` | Returns `true` if the body is frozen via Selective Time. |
| `static void MovePosition(uint32_t objectId, const Vector3& position)` | Moves a `Kinematic` or dynamic body to `position`. |
| `static void SetGravity(const Vector3& gravity)` / `GetGravity()` | Sets or queries world gravity vector. |
| `static void BreakJoint(uint32_t objectId)` | Breaks the active `JointComponent` attached to `objectId`. |
| `static void SetJointMotor(uint32_t objectId, bool enabled, float targetVelocity, float maxForce = 50.0f)` | Drives or disables a hinge/slider joint motor at runtime. |
| `static bool GetCurrentCollision(CollisionContact& outContact)` | Populates contact details; valid inside `OnCollisionEnter/Stay/Exit` and `OnTriggerEnter/Stay/Exit`. |

## Spatial Queries (`Physics::`)

All queries accept optional `layerMask` (default `0xFFFFFFFFu`) and `ignoreTriggers` (default `true`). `NonAlloc` multi-hit variants write into caller-provided buffers for zero heap allocation and ABI safety.

| Signature | Description |
| --- | --- |
| `static bool Raycast(const Vector3& origin, const Vector3& direction, float maxDistance, RaycastHit& outHit, uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true)` | Closest ray intersection. |
| `static size_t RaycastAllNonAlloc(origin, direction, maxDistance, RaycastHit* outHits, size_t maxHits, layerMask = 0xFFFFFFFFu, ignoreTriggers = true)` | Writes up to `maxHits` intersections along a ray; returns hit count. |
| `static bool SphereCast(origin, float radius, direction, maxDistance, RaycastHit& outHit, ...)` | Sweeps a sphere along `direction`. |
| `static bool CapsuleCast(point1, point2, float radius, direction, maxDistance, RaycastHit& outHit, ...)` | Sweeps a capsule defined by endpoints `point1`, `point2`. |
| `static bool BoxCast(center, halfExtents, const Quaternion& orientation, direction, maxDistance, RaycastHit& outHit, ...)` | Sweeps an oriented box. |
| `static size_t OverlapSphereNonAlloc(center, float radius, uint32_t* outObjectIds, size_t maxResults, ...)` | Finds all colliders overlapping a sphere. |
| `static size_t OverlapBoxNonAlloc(center, halfExtents, orientation, uint32_t* outObjectIds, size_t maxResults, ...)` | Finds all colliders overlapping an oriented box. |

## Example: Explosion Blast Query

```cpp
uint32_t hitIds[32];
const std::size_t count = Physics::OverlapSphereNonAlloc(center, 5.0f, hitIds, 32);
for (std::size_t i = 0; i < count; ++i) {
    Physics::AddImpulse(hitIds[i], {0.0f, 10.0f, 0.0f});
}
```
