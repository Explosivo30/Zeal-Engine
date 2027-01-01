# CharacterController

**Headers:** `#include "PhysicsWorld.h"`, `#include "Scene.h"` · **Module:** `EngineRuntimeZeal`

Static gameplay API controlling `CharacterControllerComponent` entities backed by JoltPhysics' `JPH::CharacterVirtual`. Also documents the new `ignoreObjectId` optional parameter added to `PhysicsWorld::Raycast()` and `SphereCast()`.

## Structs & Enums

```cpp
enum class CharacterGroundState : std::uint8_t {
    OnGround = 0,
    OnSteepGround = 1,
    NotSupported = 2,
    InAir = 3
};

struct CharacterContactInfo {
    uint32_t otherObjectId = 0;
    Vector3 point;
    Vector3 normal;
    Vector3 surfaceNormal;
    Vector3 velocity;
    float distance = 0.0f;
    bool isSensor = false;
};

struct CharacterLedgeInfo {
    bool detected = false;
    Vector3 ledgePoint;
    Vector3 wallNormal;
    Vector3 topNormal;
    float ledgeHeight = 0.0f;
    uint32_t wallObjectId = 0;
};

struct CharacterState {
    bool valid = false;
    CharacterGroundState groundState = CharacterGroundState::InAir;
    bool isGrounded = false;
    bool isOnSteepSlope = false;
    bool isOnWall = false;
    bool isOnCeiling = false;
    Vector3 position;
    Vector3 velocity;
    Vector3 groundNormal{ 0.0f, 1.0f, 0.0f };
    Vector3 groundVelocity;
    Vector3 groundPoint;
    uint32_t groundObjectId = 0;
    Vector3 wallNormal;
    uint32_t wallObjectId = 0;
    Vector3 ceilingNormal;
    uint32_t ceilingObjectId = 0;
    float currentHeight = 1.80f;
    float currentRadius = 0.35f;
};
```

## `CharacterController` Static Methods

| Signature | Description |
| --- | --- |
| `static bool Has(uint32_t objectId)` | Returns `true` if `objectId` has an active virtual character instance. |
| `static bool Move(uint32_t objectId, const Vector3& displacement, float deltaTime)` | Applies a direct displacement with collision resolution. |
| `static bool MoveAndSlide(uint32_t objectId, const Vector3& velocity, float deltaTime)` | Moves along `velocity` and slides along walls and slopes. |
| `static void SetVelocity(uint32_t objectId, const Vector3& velocity)` / `GetVelocity(objectId)` | Sets or reads the character's linear velocity. |
| `static void AddImpulse(uint32_t objectId, const Vector3& impulse)` | Adds an instantaneous velocity impulse. |
| `static void Teleport(uint32_t objectId, const Vector3& worldFeetPosition)` | Teleports the character capsule feet immediately to `worldFeetPosition`. |
| `static bool SetHeight(uint32_t objectId, float newHeight, bool checkClearance = true)` / `GetHeight(objectId)` | Resizes capsule height (e.g. crouch/stand); aborts if blocked when `checkClearance == true`. |
| `static bool CanStandUp(uint32_t objectId, float targetHeight)` | Tests overhead clearance for `targetHeight`. |
| `static bool IsGrounded(objectId)` / `IsOnWall(objectId)` / `IsOnCeiling(objectId)` | Convenience contact booleans. |
| `static Vector3 GetGroundNormal(objectId)` / `GetWallNormal(objectId)` / `GetCeilingNormal(objectId)` | Surface normals of active contacts. |
| `static Vector3 GetGroundVelocity(objectId)` | Linear velocity of the supporting surface (for moving platforms). |
| `static CharacterState GetState(uint32_t objectId)` | Returns a full `CharacterState` snapshot. |
| `static std::size_t GetContactsNonAlloc(uint32_t objectId, CharacterContactInfo* outContacts, std::size_t maxContacts)` | Writes active character contacts into caller storage without heap allocation. |
| `static bool DetectLedge(uint32_t objectId, const Vector3& forwardDir, float reachDistance, float minLedgeHeight, float maxLedgeHeight, CharacterLedgeInfo& outLedge)` | Probes forward and downward to detect climbable ledges. |

## Related `PhysicsWorld` Updates

- `BindScene(Scene* scene)` — Allows immediate `CharacterController` moves to sync back to `Scene` right away.
- `CharacterCount() const` — Number of active virtual character controllers.
- `Raycast(..., uint32_t ignoreObjectId = 0u)` and `SphereCast(..., uint32_t ignoreObjectId = 0u)` — Added optional self-ignore ID parameter.

## See Also

- [Character Controller (Jolt Virtual)](#/en/manual/character-controller)
- [Physics & PhysicsWorld](#/en/api/physics)
