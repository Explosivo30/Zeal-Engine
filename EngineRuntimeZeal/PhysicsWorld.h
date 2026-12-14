#pragma once

#include "EngineExport.h"
#include "Scene.h"
#include "Vector3.h"

#include <cstdint>
#include <memory>

// Session-owned Jolt physics world (PIMPL hides all Jolt headers from scripts and Editor).
class PhysicsWorld
{
public:
    ENGINE_API PhysicsWorld();
    ENGINE_API ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // Builds Jolt bodies from all active objects with a Rigidbody or Collider.
    ENGINE_API void BuildFromScene(const Scene& scene);
    ENGINE_API void Clear();

    // Flushes queued commands, steps Jolt by fixedDeltaTime, and syncs Dynamic bodies back to Scene.
    ENGINE_API void Step(Scene& scene, float fixedDeltaTime);

    ENGINE_API void SetGravity(const Vector3& gravity);
    ENGINE_API Vector3 GetGravity() const;
    ENGINE_API std::size_t BodyCount() const;

    // Boundary-safe command queue applied right before each physics step.
    ENGINE_API void QueueAddForce(uint32_t objectId, const Vector3& force);
    ENGINE_API void QueueAddImpulse(uint32_t objectId, const Vector3& impulse);
    ENGINE_API void QueueSetVelocity(uint32_t objectId, const Vector3& velocity);
    ENGINE_API void QueueMovePosition(uint32_t objectId, const Vector3& position);
    ENGINE_API Vector3 GetVelocity(uint32_t objectId) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Static gameplay API for C++ scripts (e.g. Physics::AddImpulse(gameObject.Id(), {0, 10, 0})).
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
    ENGINE_API static void MovePosition(uint32_t objectId, const Vector3& position);

    ENGINE_API static void SetGravity(const Vector3& gravity);
    ENGINE_API static Vector3 GetGravity();
};
