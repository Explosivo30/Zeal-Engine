#include "PhysicsWorld.h"
#include "Debug.h"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <gtc/matrix_transform.hpp>
#include <gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

PhysicsWorld* g_activeWorld = nullptr;

// Object layers: NonMoving (static floors/walls) vs Moving (kinematic/dynamic rigidbodies).
constexpr JPH::ObjectLayer kLayerNonMoving = 0;
constexpr JPH::ObjectLayer kLayerMoving = 1;
constexpr JPH::uint kNumLayers = 2;

struct JoltRuntimeGuard
{
    JoltRuntimeGuard()
    {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }

    ~JoltRuntimeGuard()
    {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
};

void EnsureJoltInitialized()
{
    static JoltRuntimeGuard guard;
}

class BroadPhaseLayerImpl final : public JPH::BroadPhaseLayerInterface
{
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return kNumLayers; }

    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
    {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
    }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override
    {
        return (layer == JPH::BroadPhaseLayer(kLayerNonMoving)) ? "NON_MOVING" : "MOVING";
    }
#endif
};

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
    {
        // Static bodies do not need to collide with other static bodies.
        if (a == kLayerNonMoving && b == kLayerNonMoving)
        {
            return false;
        }
        return true;
    }
};

class ObjectVsBroadPhaseFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override
    {
        if (a == kLayerNonMoving && b == JPH::BroadPhaseLayer(kLayerNonMoving))
        {
            return false;
        }
        return true;
    }
};

enum class PhysicsCommandKind
{
    AddForce,
    AddImpulse,
    SetVelocity,
    MovePosition
};

struct PhysicsCommand
{
    PhysicsCommandKind kind = PhysicsCommandKind::AddForce;
    uint32_t objectId = 0;
    Vector3 value;
};

struct BodyEntry
{
    uint32_t objectId = 0;
    JPH::BodyID bodyId;
    BodyType bodyType = BodyType::Static;
    glm::vec3 worldScale{ 1.0f };
    glm::vec3 colliderCenter{ 0.0f };
};

JPH::EAllowedDOFs BuildAllowedDOFs(const RigidBodyComponent& rb)
{
    JPH::EAllowedDOFs dofs = JPH::EAllowedDOFs::None;
    if (!rb.freezePosX) dofs |= JPH::EAllowedDOFs::TranslationX;
    if (!rb.freezePosY) dofs |= JPH::EAllowedDOFs::TranslationY;
    if (!rb.freezePosZ) dofs |= JPH::EAllowedDOFs::TranslationZ;
    if (!rb.freezeRotX) dofs |= JPH::EAllowedDOFs::RotationX;
    if (!rb.freezeRotY) dofs |= JPH::EAllowedDOFs::RotationY;
    if (!rb.freezeRotZ) dofs |= JPH::EAllowedDOFs::RotationZ;
    return dofs;
}

} // namespace

struct PhysicsWorld::Impl
{
    BroadPhaseLayerImpl broadPhase;
    ObjectVsBroadPhaseFilterImpl objectVsBroadPhase;
    ObjectLayerPairFilterImpl objectPairFilter;
    JPH::TempAllocatorImpl tempAllocator{ 16 * 1024 * 1024 };
    JPH::JobSystemThreadPool jobSystem{
        JPH::cMaxPhysicsJobs,
        JPH::cMaxPhysicsBarriers,
        std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1)
    };
    JPH::PhysicsSystem system;

    std::unordered_map<uint32_t, BodyEntry> bodies;
    std::vector<PhysicsCommand> commandQueue;

    Impl()
    {
        constexpr JPH::uint maxBodies = 8192;
        constexpr JPH::uint numBodyMutexes = 0;
        constexpr JPH::uint maxBodyPairs = 16384;
        constexpr JPH::uint maxContactConstraints = 16384;
        system.Init(maxBodies, numBodyMutexes, maxBodyPairs, maxContactConstraints,
                    broadPhase, objectVsBroadPhase, objectPairFilter);
        system.SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));
    }

    ~Impl()
    {
        ClearBodies();
    }

    void ClearBodies()
    {
        JPH::BodyInterface& bodyInterface = system.GetBodyInterface();
        for (const auto& pair : bodies)
        {
            const JPH::BodyID id = pair.second.bodyId;
            if (!id.IsInvalid())
            {
                bodyInterface.RemoveBody(id);
                bodyInterface.DestroyBody(id);
            }
        }
        bodies.clear();
        commandQueue.clear();
    }
};

PhysicsWorld::PhysicsWorld()
{
    // Must register Jolt's allocator BEFORE constructing Impl (TempAllocatorImpl calls JPH::Allocate).
    EnsureJoltInitialized();
    impl = std::make_unique<Impl>();
}
PhysicsWorld::~PhysicsWorld()
{
    if (g_activeWorld == this)
    {
        g_activeWorld = nullptr;
    }
}

void PhysicsWorld::Clear()
{
    impl->ClearBodies();
}

void PhysicsWorld::BuildFromScene(const Scene& scene)
{
    impl->ClearBodies();

    JPH::BodyInterface& bodyInterface = impl->system.GetBodyInterface();

    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        const GameObject& object = scene.objects[i];
        if (!scene.IsVisible(object.id))
        {
            continue;
        }

        const bool hasRb = object.rigidBody.has_value() && object.rigidBody->enabled;
        const bool hasCol = object.collider.has_value() && object.collider->enabled;
        if (!hasRb && !hasCol)
        {
            continue;
        }

        // Objects with only a Collider default to Static bodies (floors, walls, ramps).
        RigidBodyComponent rb;
        if (hasRb)
        {
            rb = *object.rigidBody;
        }
        else
        {
            rb.bodyType = BodyType::Static;
        }

        // Decompose world transform into position, orthonormal rotation, and scale.
        const glm::mat4 world = scene.WorldMatrix(object.id);
        const glm::vec3 worldPos(world[3]);
        const glm::vec3 worldScale(
            std::max(0.001f, glm::length(glm::vec3(world[0]))),
            std::max(0.001f, glm::length(glm::vec3(world[1]))),
            std::max(0.001f, glm::length(glm::vec3(world[2])))
        );

        glm::mat3 rotMat(1.0f);
        rotMat[0] = glm::vec3(world[0]) / worldScale.x;
        rotMat[1] = glm::vec3(world[1]) / worldScale.y;
        rotMat[2] = glm::vec3(world[2]) / worldScale.z;
        const glm::quat worldRot = glm::normalize(glm::quat_cast(rotMat));

        // Compute box half-extents from ColliderComponent (or unit cube default).
        glm::vec3 boxSize(1.0f);
        glm::vec3 colliderCenter(0.0f);
        if (hasCol && !object.collider->useMeshBounds)
        {
            boxSize = object.collider->size;
            colliderCenter = object.collider->center;
        }
        else if (hasCol)
        {
            colliderCenter = object.collider->center;
        }

        const glm::vec3 halfExtents(
            std::max(0.01f, std::fabs(boxSize.x * worldScale.x) * 0.5f),
            std::max(0.01f, std::fabs(boxSize.y * worldScale.y) * 0.5f),
            std::max(0.01f, std::fabs(boxSize.z * worldScale.z) * 0.5f)
        );

        JPH::BoxShapeSettings boxSettings(JPH::Vec3(halfExtents.x, halfExtents.y, halfExtents.z));
        const JPH::ShapeSettings::ShapeResult shapeResult = boxSettings.Create();
        if (shapeResult.HasError())
        {
            Debug::LogWarning(("PhysicsWorld: invalid shape for " + object.name).c_str());
            continue;
        }

        // Apply optional local collider offset in world space.
        const glm::vec3 bodyPos = worldPos + worldRot * (colliderCenter * worldScale);
        const JPH::RVec3 joltPos(bodyPos.x, bodyPos.y, bodyPos.z);
        const JPH::Quat joltRot(worldRot.x, worldRot.y, worldRot.z, worldRot.w);

        JPH::EMotionType motionType = JPH::EMotionType::Static;
        JPH::ObjectLayer layer = kLayerNonMoving;
        JPH::EActivation activation = JPH::EActivation::DontActivate;

        if (rb.bodyType == BodyType::Dynamic)
        {
            motionType = JPH::EMotionType::Dynamic;
            layer = kLayerMoving;
            activation = JPH::EActivation::Activate;
        }
        else if (rb.bodyType == BodyType::Kinematic)
        {
            motionType = JPH::EMotionType::Kinematic;
            layer = kLayerMoving;
            activation = JPH::EActivation::Activate;
        }

        JPH::BodyCreationSettings settings(shapeResult.Get(), joltPos, joltRot, motionType, layer);
        settings.mUserData = static_cast<JPH::uint64>(object.id);
        settings.mFriction = rb.friction;
        settings.mRestitution = rb.restitution;

        if (motionType == JPH::EMotionType::Dynamic)
        {
            settings.mLinearDamping = rb.linearDamping;
            settings.mAngularDamping = rb.angularDamping;
            settings.mGravityFactor = rb.useGravity ? rb.gravityScale : 0.0f;
            settings.mMotionQuality = rb.continuousCollision
                ? JPH::EMotionQuality::LinearCast
                : JPH::EMotionQuality::Discrete;
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = std::max(0.001f, rb.mass);

            const JPH::EAllowedDOFs dofs = BuildAllowedDOFs(rb);
            if (dofs == JPH::EAllowedDOFs::None)
            {
                // All 6 axes frozen: treat as Kinematic so Jolt does not assert on zero DOFs.
                settings.mMotionType = JPH::EMotionType::Kinematic;
            }
            else
            {
                settings.mAllowedDOFs = dofs;
            }
        }

        const JPH::BodyID bodyId = bodyInterface.CreateAndAddBody(settings, activation);
        if (bodyId.IsInvalid())
        {
            Debug::LogWarning(("PhysicsWorld: failed to create body for " + object.name).c_str());
            continue;
        }

        BodyEntry entry;
        entry.objectId = object.id;
        entry.bodyId = bodyId;
        entry.bodyType = rb.bodyType;
        entry.worldScale = worldScale;
        entry.colliderCenter = colliderCenter;
        impl->bodies[object.id] = entry;
    }

    impl->system.OptimizeBroadPhase();
}

void PhysicsWorld::Step(Scene& scene, float fixedDeltaTime)
{
    if (!std::isfinite(fixedDeltaTime) || fixedDeltaTime <= 0.0f)
    {
        return;
    }

    JPH::BodyInterface& bodyInterface = impl->system.GetBodyInterface();

    // 1. Flush queued physics commands on the physics boundary before stepping Jolt.
    for (std::size_t i = 0; i < impl->commandQueue.size(); i++)
    {
        const PhysicsCommand& cmd = impl->commandQueue[i];
        const auto it = impl->bodies.find(cmd.objectId);
        if (it == impl->bodies.end())
        {
            continue;
        }

        const BodyEntry& entry = it->second;
        const JPH::Vec3 v(cmd.value.x, cmd.value.y, cmd.value.z);

        switch (cmd.kind)
        {
        case PhysicsCommandKind::AddForce:
            if (entry.bodyType == BodyType::Dynamic)
            {
                bodyInterface.AddForce(entry.bodyId, v);
                bodyInterface.ActivateBody(entry.bodyId);
            }
            break;
        case PhysicsCommandKind::AddImpulse:
            if (entry.bodyType == BodyType::Dynamic)
            {
                bodyInterface.AddImpulse(entry.bodyId, v);
                bodyInterface.ActivateBody(entry.bodyId);
            }
            break;
        case PhysicsCommandKind::SetVelocity:
            if (entry.bodyType == BodyType::Dynamic)
            {
                bodyInterface.SetLinearVelocity(entry.bodyId, v);
                bodyInterface.ActivateBody(entry.bodyId);
            }
            break;
        case PhysicsCommandKind::MovePosition:
            if (entry.bodyType == BodyType::Kinematic)
            {
                const JPH::Quat currentRot = bodyInterface.GetRotation(entry.bodyId);
                bodyInterface.MoveKinematic(entry.bodyId, JPH::RVec3(v.GetX(), v.GetY(), v.GetZ()),
                                            currentRot, fixedDeltaTime);
            }
            else if (entry.bodyType == BodyType::Dynamic)
            {
                bodyInterface.SetPosition(entry.bodyId, JPH::RVec3(v.GetX(), v.GetY(), v.GetZ()),
                                          JPH::EActivation::Activate);
            }
            break;
        }
    }
    impl->commandQueue.clear();

    // 2. Step Jolt simulation by fixedDeltaTime.
    impl->system.Update(fixedDeltaTime, 1, &impl->tempAllocator, &impl->jobSystem);

    // 3. Sync Dynamic and Kinematic body transforms back to the Scene.
    for (const auto& pair : impl->bodies)
    {
        const BodyEntry& entry = pair.second;
        if (entry.bodyType == BodyType::Static)
        {
            continue;
        }
        if (scene.Find(entry.objectId) == nullptr)
        {
            continue;
        }

        const JPH::RVec3 jPos = bodyInterface.GetPosition(entry.bodyId);
        const JPH::Quat jRot = bodyInterface.GetRotation(entry.bodyId);

        const glm::quat gRot(jRot.GetW(), jRot.GetX(), jRot.GetY(), jRot.GetZ());
        const glm::vec3 bodyPos(static_cast<float>(jPos.GetX()),
                                static_cast<float>(jPos.GetY()),
                                static_cast<float>(jPos.GetZ()));
        const glm::vec3 worldPos = bodyPos - gRot * (entry.colliderCenter * entry.worldScale);

        const glm::mat4 worldMat =
            glm::translate(glm::mat4(1.0f), worldPos) *
            glm::mat4_cast(gRot) *
            glm::scale(glm::mat4(1.0f), entry.worldScale);

        scene.SetWorldMatrix(entry.objectId, worldMat);
    }
}

void PhysicsWorld::SetGravity(const Vector3& gravity)
{
    impl->system.SetGravity(JPH::Vec3(gravity.x, gravity.y, gravity.z));
}

Vector3 PhysicsWorld::GetGravity() const
{
    const JPH::Vec3 g = impl->system.GetGravity();
    return Vector3(g.GetX(), g.GetY(), g.GetZ());
}

std::size_t PhysicsWorld::BodyCount() const
{
    return impl->bodies.size();
}

void PhysicsWorld::QueueAddForce(uint32_t objectId, const Vector3& force)
{
    impl->commandQueue.push_back({ PhysicsCommandKind::AddForce, objectId, force });
}

void PhysicsWorld::QueueAddImpulse(uint32_t objectId, const Vector3& impulse)
{
    impl->commandQueue.push_back({ PhysicsCommandKind::AddImpulse, objectId, impulse });
}

void PhysicsWorld::QueueSetVelocity(uint32_t objectId, const Vector3& velocity)
{
    impl->commandQueue.push_back({ PhysicsCommandKind::SetVelocity, objectId, velocity });
}

void PhysicsWorld::QueueMovePosition(uint32_t objectId, const Vector3& position)
{
    impl->commandQueue.push_back({ PhysicsCommandKind::MovePosition, objectId, position });
}

Vector3 PhysicsWorld::GetVelocity(uint32_t objectId) const
{
    const auto it = impl->bodies.find(objectId);
    if (it == impl->bodies.end())
    {
        return {};
    }
    const JPH::Vec3 v = impl->system.GetBodyInterface().GetLinearVelocity(it->second.bodyId);
    return Vector3(v.GetX(), v.GetY(), v.GetZ());
}

// --- Static Physics gameplay API ---

void Physics::SetActiveWorld(PhysicsWorld* world)
{
    g_activeWorld = world;
}

PhysicsWorld* Physics::ActiveWorld()
{
    return g_activeWorld;
}

void Physics::AddForce(uint32_t objectId, const Vector3& force)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->QueueAddForce(objectId, force);
    }
}

void Physics::AddImpulse(uint32_t objectId, const Vector3& impulse)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->QueueAddImpulse(objectId, impulse);
    }
}

void Physics::SetVelocity(uint32_t objectId, const Vector3& velocity)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->QueueSetVelocity(objectId, velocity);
    }
}

Vector3 Physics::GetVelocity(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetVelocity(objectId) : Vector3{};
}

void Physics::MovePosition(uint32_t objectId, const Vector3& position)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->QueueMovePosition(objectId, position);
    }
}

void Physics::SetGravity(const Vector3& gravity)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->SetGravity(gravity);
    }
}

Vector3 Physics::GetGravity()
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetGravity() : Vector3(0.0f, -9.81f, 0.0f);
}
