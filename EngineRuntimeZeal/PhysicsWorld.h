#pragma once

#include "EngineExport.h"
#include "Quaternion.h"
#include "Scene.h"
#include "Vector3.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <filesystem>

class AssetManager;
class ScriptRunner;

struct RaycastHit
{
    Vector3 point;
    Vector3 normal;
    float distance = 0.0f;
    uint32_t objectId = 0;
};

struct CollisionContact
{
    uint32_t otherObjectId = 0;
    Vector3 point;
    Vector3 normal;
    float penetrationDepth = 0.0f;
    float impulse = 0.0f;
    Vector3 relativeVelocity;
    bool isTrigger = false;
};

struct JointBreakEvent
{
    uint32_t objectId = 0;
    uint32_t connectedBodyId = 0;
    float appliedForce = 0.0f;
};

enum class CharacterGroundState : std::uint8_t
{
    OnGround = 0,
    OnSteepGround = 1,
    NotSupported = 2,
    InAir = 3
};

struct CharacterContactInfo
{
    uint32_t otherObjectId = 0;
    Vector3 point;
    Vector3 normal;
    Vector3 surfaceNormal;
    Vector3 velocity;
    float distance = 0.0f;
    bool isSensor = false;
};

struct CharacterLedgeInfo
{
    bool detected = false;
    Vector3 ledgePoint;
    Vector3 wallNormal;
    Vector3 topNormal;
    float ledgeHeight = 0.0f;
    uint32_t wallObjectId = 0;
};

struct CharacterState
{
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

// Jolt physics world PIMPL hide Jolt headers from scripts and Editor
class PhysicsWorld
{
public:
    ENGINE_API PhysicsWorld();
    ENGINE_API ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // Optional AssetManager reference for runtime-generated meshes (e.g. Voronoi fracture chunks).
    ENGINE_API void SetAssetManager(AssetManager* assets);

    // Optional active Scene pointer so immediate CharacterController moves update transforms right away.
    ENGINE_API void BindScene(Scene* scene);

    // Builds Jolt bodies from all active objects with a Rigidbody, Collider, or CharacterController
    ENGINE_API void BuildFromScene(const Scene& scene, const std::filesystem::path& assetRoot = {});
    ENGINE_API void Clear();

    // Flushes queued commands steps Jolt by fixedDeltaTime and syncs Dynamic bodies back to Scene
    ENGINE_API void Step(Scene& scene, float fixedDeltaTime, ScriptRunner* runner = nullptr);

    // Optional contact listener hook for runtime subsystems (e.g. DestructionWorld automatic impact triggers).
    using ContactHookFn = void (*)(uint32_t objectA, uint32_t objectB, const CollisionContact& contactA, void* userData);
    ENGINE_API void SetContactHook(ContactHookFn hook, void* userData = nullptr);

    ENGINE_API void SetGravity(const Vector3& gravity);
    ENGINE_API Vector3 GetGravity() const;
    ENGINE_API std::size_t BodyCount() const;
    ENGINE_API std::size_t JointCount() const;
    ENGINE_API std::size_t CharacterCount() const;

    // CharacterController (JPH::CharacterVirtual) API
    ENGINE_API bool HasCharacter(uint32_t objectId) const;
    ENGINE_API bool MoveCharacter(uint32_t objectId, const Vector3& displacement, float deltaTime, Scene* scene = nullptr);
    ENGINE_API bool MoveAndSlideCharacter(uint32_t objectId, const Vector3& velocity, float deltaTime, Scene* scene = nullptr);
    ENGINE_API void SetCharacterVelocity(uint32_t objectId, const Vector3& velocity);
    ENGINE_API Vector3 GetCharacterVelocity(uint32_t objectId) const;
    ENGINE_API void AddCharacterImpulse(uint32_t objectId, const Vector3& impulse);
    ENGINE_API void TeleportCharacter(uint32_t objectId, const Vector3& worldFeetPosition, Scene* scene = nullptr);
    ENGINE_API bool SetCharacterHeight(uint32_t objectId, float newHeight, bool checkClearance = true);
    ENGINE_API float GetCharacterHeight(uint32_t objectId) const;
    ENGINE_API bool CanStandUpCharacter(uint32_t objectId, float targetHeight) const;
    ENGINE_API bool IsCharacterGrounded(uint32_t objectId) const;
    ENGINE_API bool IsCharacterOnWall(uint32_t objectId) const;
    ENGINE_API bool IsCharacterOnCeiling(uint32_t objectId) const;
    ENGINE_API Vector3 GetCharacterGroundNormal(uint32_t objectId) const;
    ENGINE_API Vector3 GetCharacterWallNormal(uint32_t objectId) const;
    ENGINE_API Vector3 GetCharacterCeilingNormal(uint32_t objectId) const;
    ENGINE_API Vector3 GetCharacterGroundVelocity(uint32_t objectId) const;
    ENGINE_API CharacterState GetCharacterState(uint32_t objectId) const;
    ENGINE_API std::size_t GetCharacterContactsNonAlloc(uint32_t objectId,
        CharacterContactInfo* outContacts, std::size_t maxContacts) const;
    ENGINE_API bool DetectCharacterLedge(uint32_t objectId, const Vector3& forwardDir,
        float reachDistance, float minLedgeHeight, float maxLedgeHeight,
        CharacterLedgeInfo& outLedge) const;

    // Controls whether this PhysicsWorld executes Jolt jobs on the shared Zeal::JobSystem
    // (singleThreaded = false) or strictly on the calling thread (singleThreaded = true, for 1 vs N benchmarks).
    ENGINE_API void SetSingleThreaded(bool singleThreaded);
    ENGINE_API bool IsSingleThreaded() const;
    ENGINE_API int GetMaxConcurrency() const;

    // Boundary safe command queue applied right before each physics step.
    ENGINE_API void QueueAddForce(uint32_t objectId, const Vector3& force);
    ENGINE_API void QueueAddImpulse(uint32_t objectId, const Vector3& impulse);
    ENGINE_API void QueueSetVelocity(uint32_t objectId, const Vector3& velocity);
    ENGINE_API void QueueMovePosition(uint32_t objectId, const Vector3& position);
    ENGINE_API Vector3 GetVelocity(uint32_t objectId) const;
    ENGINE_API Vector3 GetLogicalVelocity(uint32_t objectId) const;
    ENGINE_API bool IsTimeFrozen(uint32_t objectId) const;
    ENGINE_API void SetBodyMotionType(uint32_t objectId, BodyType type);
    ENGINE_API void SetBodyCollisionFilter(uint32_t objectId, std::uint32_t layer, std::uint32_t layerMask);

    // Runtime joint controls
    ENGINE_API void BreakJoint(uint32_t objectId);
    ENGINE_API void SetJointMotor(uint32_t objectId, bool enabled, float targetVelocity, float maxForce = 50.0f);

    // Spatial queries (closest hit & ABI-safe NonAlloc multi-hit)
    ENGINE_API bool Raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
        RaycastHit& outHit, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true,
        std::uint32_t ignoreObjectId = 0u) const;
    ENGINE_API std::size_t RaycastAllNonAlloc(const Vector3& origin, const Vector3& direction, float maxDistance,
        RaycastHit* outHits, std::size_t maxHits, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true) const;

    ENGINE_API bool SphereCast(const Vector3& origin, float radius, const Vector3& direction, float maxDistance,
        RaycastHit& outHit, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true,
        std::uint32_t ignoreObjectId = 0u) const;
    ENGINE_API bool CapsuleCast(const Vector3& point1, const Vector3& point2, float radius, const Vector3& direction, float maxDistance,
        RaycastHit& outHit, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true) const;
    ENGINE_API bool BoxCast(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
        const Vector3& direction, float maxDistance, RaycastHit& outHit,
        std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true) const;

    ENGINE_API std::size_t OverlapSphereNonAlloc(const Vector3& center, float radius,
        uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true) const;
    ENGINE_API std::size_t OverlapBoxNonAlloc(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
        uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true) const;
 
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Static gameplay API for C++ scripts examp Physics::AddImpulse(gameObject.Id(), {0, 10, 0}
class Physics
{
public:
    Physics() = delete;

    ENGINE_API static void SetActiveWorld(PhysicsWorld* world);
    ENGINE_API static PhysicsWorld* ActiveWorld();

    ENGINE_API static void AddForce(uint32_t objectId, const Vector3& force);
    ENGINE_API static void AddImpulse(uint32_t objectId, const Vector3& impulse);
    ENGINE_API static void SetVelocity(uint32_t objectId, const Vector3& velocity);
    ENGINE_API static Vector3 GetVelocity(uint32_t objectId);
    ENGINE_API static Vector3 GetLogicalVelocity(uint32_t objectId);
    ENGINE_API static bool IsTimeFrozen(uint32_t objectId);
    ENGINE_API static void MovePosition(uint32_t objectId, const Vector3& position);

    ENGINE_API static void SetGravity(const Vector3& gravity);
    ENGINE_API static Vector3 GetGravity();

    ENGINE_API static void BreakJoint(uint32_t objectId);
    ENGINE_API static void SetJointMotor(uint32_t objectId, bool enabled, float targetVelocity, float maxForce = 50.0f);

    // Valid during OnCollisionEnter/Stay/Exit and OnTriggerEnter/Stay/Exit callbacks on the main thread.
    ENGINE_API static bool GetCurrentCollision(CollisionContact& outContact);

    ENGINE_API static bool Raycast(const Vector3& origin, const Vector3& direction, float maxDistance, RaycastHit& outHit,
        std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);
    ENGINE_API static std::size_t RaycastAllNonAlloc(const Vector3& origin, const Vector3& direction, float maxDistance,
        RaycastHit* outHits, std::size_t maxHits, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);

    ENGINE_API static bool SphereCast(const Vector3& origin, float radius, const Vector3& direction, float maxDistance,
        RaycastHit& outHit, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);
    ENGINE_API static bool CapsuleCast(const Vector3& point1, const Vector3& point2, float radius, const Vector3& direction, float maxDistance,
        RaycastHit& outHit, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);
    ENGINE_API static bool BoxCast(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
        const Vector3& direction, float maxDistance, RaycastHit& outHit,
        std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);

    ENGINE_API static std::size_t OverlapSphereNonAlloc(const Vector3& center, float radius,
        uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);
    ENGINE_API static std::size_t OverlapBoxNonAlloc(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
        uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true);
};

// Static gameplay API for C++ scripts controlling CharacterControllerComponent (JPH::CharacterVirtual)
class CharacterController
{
public:
    CharacterController() = delete;

    ENGINE_API static bool Has(uint32_t objectId);
    ENGINE_API static bool Move(uint32_t objectId, const Vector3& displacement, float deltaTime);
    ENGINE_API static bool MoveAndSlide(uint32_t objectId, const Vector3& velocity, float deltaTime);
    ENGINE_API static void SetVelocity(uint32_t objectId, const Vector3& velocity);
    ENGINE_API static Vector3 GetVelocity(uint32_t objectId);
    ENGINE_API static void AddImpulse(uint32_t objectId, const Vector3& impulse);
    ENGINE_API static void Teleport(uint32_t objectId, const Vector3& worldFeetPosition);
    ENGINE_API static bool SetHeight(uint32_t objectId, float newHeight, bool checkClearance = true);
    ENGINE_API static float GetHeight(uint32_t objectId);
    ENGINE_API static bool CanStandUp(uint32_t objectId, float targetHeight);
    ENGINE_API static bool IsGrounded(uint32_t objectId);
    ENGINE_API static bool IsOnWall(uint32_t objectId);
    ENGINE_API static bool IsOnCeiling(uint32_t objectId);
    ENGINE_API static Vector3 GetGroundNormal(uint32_t objectId);
    ENGINE_API static Vector3 GetWallNormal(uint32_t objectId);
    ENGINE_API static Vector3 GetCeilingNormal(uint32_t objectId);
    ENGINE_API static Vector3 GetGroundVelocity(uint32_t objectId);
    ENGINE_API static CharacterState GetState(uint32_t objectId);
    ENGINE_API static std::size_t GetContactsNonAlloc(uint32_t objectId,
        CharacterContactInfo* outContacts, std::size_t maxContacts);
    ENGINE_API static bool DetectLedge(uint32_t objectId, const Vector3& forwardDir,
        float reachDistance, float minLedgeHeight, float maxLedgeHeight,
        CharacterLedgeInfo& outLedge);
};
