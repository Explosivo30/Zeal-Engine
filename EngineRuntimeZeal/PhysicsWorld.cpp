#include "PhysicsWorld.h"
#include "Debug.h"
#include "ScriptRunner.h"
#include "Assets.h"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>

#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>

#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>

#include <gtc/matrix_transform.hpp>
#include <gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <thread>
#include <unordered_map>
#include <vector>
#include <mutex>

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
    uint32_t layer = 0;
    uint32_t layerMask = 0xFFFFFFFFu;
    bool isTrigger = false;
    glm::vec3 lastWorldPos{ 0.0f };
    glm::quat lastWorldRot{ 1.0f, 0.0f, 0.0f, 0.0f };
};

enum class ContactEventKind
{
    CollisionEnter,
    CollisionStay,
    CollisionExit,
    TriggerEnter,
    TriggerStay,
    TriggerExit
};

struct ContactEvent
{
    ContactEventKind kind = ContactEventKind::CollisionEnter;
    uint32_t objectA = 0;
    uint32_t objectB = 0;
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

// Loads triangle positions and local AABB from .obj, .gltf, or .glb for physics colliders.
bool LoadCollisionMeshData(const std::filesystem::path& meshPath,
                           std::vector<glm::vec3>& outPositions,
                           glm::vec3& outBoundsMin,
                           glm::vec3& outBoundsMax)
{
    std::error_code ec;
    if (!std::filesystem::is_regular_file(meshPath, ec))
    {
        return false;
    }

    std::string ext = meshPath.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });

    outPositions.clear();
    if (ext == ".gltf" || ext == ".glb")
    {
        try
        {
            const MeshAsset asset = LoadGltfMeshAsset(meshPath);
            if (!asset.vertices.empty())
            {
                if (!asset.indices.empty())
                {
                    outPositions.reserve(asset.indices.size());
                    for (std::uint32_t idx : asset.indices)
                    {
                        if (idx < asset.vertices.size())
                        {
                            outPositions.push_back(asset.vertices[idx].position);
                        }
                    }
                }
                else
                {
                    outPositions.reserve(asset.vertices.size());
                    for (const MeshVertex& v : asset.vertices)
                    {
                        outPositions.push_back(v.position);
                    }
                }
            }
        }
        catch (const std::exception&)
        {
            return false;
        }
    }
    else if (ext == ".obj")
    {
        const std::vector<Vertex> verts = ReadOBJ(meshPath, NormalsMode::Preserve);
        outPositions.reserve(verts.size());
        for (const Vertex& v : verts)
        {
            outPositions.push_back(v.position);
        }
    }
    else
    {
        return false;
    }

    if (outPositions.empty())
    {
        return false;
    }

    outBoundsMin = outPositions[0];
    outBoundsMax = outPositions[0];
    for (const glm::vec3& p : outPositions)
    {
        outBoundsMin = glm::min(outBoundsMin, p);
        outBoundsMax = glm::max(outBoundsMax, p);
    }
    return true;
}

// Builds the matching Jolt Shape for Box, Sphere, Capsule, ConvexHull, or Static Mesh.
JPH::RefConst<JPH::Shape> CreateShapeForObject(const GameObject& object,
    const glm::vec3& worldScale,
    const std::filesystem::path& assetRoot,
    BodyType& inOutBodyType,
    glm::vec3& outMeshBoundsCenter)
{
    outMeshBoundsCenter = glm::vec3(0.0f);
    const bool hasCol = object.collider.has_value() && object.collider->enabled;
    const ColliderType type = hasCol ? object.collider->type : ColliderType::Box;

    if (type == ColliderType::Sphere)
    {
        const float maxScale = std::max({ std::fabs(worldScale.x), std::fabs(worldScale.y), std::fabs(worldScale.z) });
        const float radius = std::max(0.01f, object.collider->radius * maxScale);
        const JPH::SphereShapeSettings settings(radius);
        const auto res = settings.Create();
        return res.HasError() ? nullptr : res.Get();
    }

    if (type == ColliderType::Capsule)
    {
        const float horizScale = std::max(std::fabs(worldScale.x), std::fabs(worldScale.z));
        const float radius = std::max(0.01f, object.collider->radius * horizScale);
        const float totalHeight = std::max(radius * 2.0f + 0.02f, object.collider->height * std::fabs(worldScale.y));
        // Jolt CapsuleShape takes the half-height of the inner cylinder (excluding the two hemispheres).
        const float halfCylinder = std::max(0.01f, (totalHeight - 2.0f * radius) * 0.5f);
        const JPH::CapsuleShapeSettings settings(halfCylinder, radius);
        const auto res = settings.Create();
        return res.HasError() ? nullptr : res.Get();
    }

    std::vector<glm::vec3> meshPositions;
    glm::vec3 meshMin(-0.5f);
    glm::vec3 meshMax(0.5f);
    const bool hasCustomMeshFile =
        !object.mesh.empty() && object.mesh != "builtin:cube" && !assetRoot.empty();

    if ((type == ColliderType::ConvexHull || type == ColliderType::Mesh) && hasCustomMeshFile)
    {
        const std::filesystem::path meshPath = assetRoot / std::filesystem::u8path(object.mesh);
        if (LoadCollisionMeshData(meshPath, meshPositions, meshMin, meshMax))
        {
            if (type == ColliderType::Mesh && meshPositions.size() >= 3)
            {
                // Jolt MeshShape is static-only.
                inOutBodyType = BodyType::Static;
                JPH::TriangleList triangles;
                triangles.reserve(meshPositions.size() / 3);
                for (std::size_t i = 0; i + 2 < meshPositions.size(); i += 3)
                {
                    const glm::vec3 a = meshPositions[i] * worldScale;
                    const glm::vec3 b = meshPositions[i + 1] * worldScale;
                    const glm::vec3 c = meshPositions[i + 2] * worldScale;
                    triangles.emplace_back(JPH::Float3(a.x, a.y, a.z),
                        JPH::Float3(b.x, b.y, b.z),
                        JPH::Float3(c.x, c.y, c.z));
                }
                const JPH::MeshShapeSettings settings(triangles);
                const auto res = settings.Create();
                return res.HasError() ? nullptr : res.Get();
            }
            if (type == ColliderType::ConvexHull && meshPositions.size() >= 4)
            {
                JPH::Array<JPH::Vec3> points;
                points.reserve(meshPositions.size());
                for (const glm::vec3& pos : meshPositions)
                {
                    const glm::vec3 p = pos * worldScale;
                    points.push_back(JPH::Vec3(p.x, p.y, p.z));
                }
                JPH::ConvexHullShapeSettings settings(points);
                settings.mMaxConvexRadius = 0.01f;
                const auto res = settings.Create();
                return res.HasError() ? nullptr : res.Get();
            }
        }
    }

    // Default / fallback: BoxShape
    glm::vec3 boxSize(1.0f);
    if (hasCol && !object.collider->useMeshBounds)
    {
        boxSize = object.collider->size;
    }
    else if (hasCustomMeshFile)
    {
        const std::filesystem::path meshPath = assetRoot / std::filesystem::u8path(object.mesh);
        if (LoadCollisionMeshData(meshPath, meshPositions, meshMin, meshMax))
        {
            boxSize = glm::max(meshMax - meshMin, glm::vec3(0.02f));
            outMeshBoundsCenter = (meshMin + meshMax) * 0.5f;
        }
    }
    const glm::vec3 halfExtents(
        std::max(0.01f, std::fabs(boxSize.x * worldScale.x) * 0.5f),
        std::max(0.01f, std::fabs(boxSize.y * worldScale.y) * 0.5f),
        std::max(0.01f, std::fabs(boxSize.z * worldScale.z) * 0.5f)
    );
    const JPH::BoxShapeSettings boxSettings(JPH::Vec3(halfExtents.x, halfExtents.y, halfExtents.z));
    const auto res = boxSettings.Create();
    return res.HasError() ? nullptr : res.Get();
}


} 
//End namespace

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
    std::filesystem::path assetRoot;
    std::unordered_map<uint32_t, uint32_t> bodyIdToObjectId;

    std::mutex eventMutex;
    std::vector<ContactEvent> pendingEvents;

    class ContactListenerImpl final : public JPH::ContactListener
    {
    public:
        explicit ContactListenerImpl(PhysicsWorld::Impl& ownerImpl) : owner(ownerImpl) {}

        JPH::ValidateResult OnContactValidate(const JPH::Body& inBody1, const JPH::Body& inBody2,
            JPH::RVec3Arg,
            const JPH::CollideShapeResult&) override
        {
            const uint32_t idA = static_cast<uint32_t>(inBody1.GetUserData());
            const uint32_t idB = static_cast<uint32_t>(inBody2.GetUserData());
            const auto itA = owner.bodies.find(idA);
            const auto itB = owner.bodies.find(idB);
            if (itA != owner.bodies.end() && itB != owner.bodies.end())
            {
                const bool aHitsB = (itA->second.layerMask & (1u << itB->second.layer)) != 0u;
                const bool bHitsA = (itB->second.layerMask & (1u << itA->second.layer)) != 0u;
                if (!aHitsB || !bHitsA)
                {
                    return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
                }
            }
            return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
        }

        void OnContactAdded(const JPH::Body& inBody1, const JPH::Body& inBody2,
            const JPH::ContactManifold&, JPH::ContactSettings&) override
        {
            const bool isTrigger = inBody1.IsSensor() || inBody2.IsSensor();
            PushEvent(isTrigger ? ContactEventKind::TriggerEnter : ContactEventKind::CollisionEnter,
                static_cast<uint32_t>(inBody1.GetUserData()),
                static_cast<uint32_t>(inBody2.GetUserData()));
        }

        void OnContactPersisted(const JPH::Body& inBody1, const JPH::Body& inBody2,
            const JPH::ContactManifold&, JPH::ContactSettings&) override
        {
            const bool isTrigger = inBody1.IsSensor() || inBody2.IsSensor();
            PushEvent(isTrigger ? ContactEventKind::TriggerStay : ContactEventKind::CollisionStay,
                static_cast<uint32_t>(inBody1.GetUserData()),
                static_cast<uint32_t>(inBody2.GetUserData()));
        }

        void OnContactRemoved(const JPH::SubShapeIDPair& inSubShapePair) override
        {
            const auto itA = owner.bodyIdToObjectId.find(inSubShapePair.GetBody1ID().GetIndexAndSequenceNumber());
            const auto itB = owner.bodyIdToObjectId.find(inSubShapePair.GetBody2ID().GetIndexAndSequenceNumber());
            if (itA == owner.bodyIdToObjectId.end() || itB == owner.bodyIdToObjectId.end())
            {
                return;
            }
            const auto bA = owner.bodies.find(itA->second);
            const auto bB = owner.bodies.find(itB->second);
            const bool isTrigger = (bA != owner.bodies.end() && bA->second.isTrigger) ||
                (bB != owner.bodies.end() && bB->second.isTrigger);
            PushEvent(isTrigger ? ContactEventKind::TriggerExit : ContactEventKind::CollisionExit,
                itA->second, itB->second);
        }

    private:
        void PushEvent(ContactEventKind kind, uint32_t a, uint32_t b)
        {
            if (a == 0 || b == 0)
            {
                return;
            }
            std::lock_guard<std::mutex> lock(owner.eventMutex);
            owner.pendingEvents.push_back({ kind, a, b });
        }

        PhysicsWorld::Impl& owner;
    };

    ContactListenerImpl contactListener{ *this };
    uint64_t buildGeneration = 0;

    Impl()
    {
        constexpr JPH::uint maxBodies = 8192;
        constexpr JPH::uint numBodyMutexes = 0;
        constexpr JPH::uint maxBodyPairs = 16384;
        constexpr JPH::uint maxContactConstraints = 16384;
        system.Init(maxBodies, numBodyMutexes, maxBodyPairs, maxContactConstraints,
                    broadPhase, objectVsBroadPhase, objectPairFilter);
        system.SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));
        system.SetContactListener(&contactListener);
    }

    ~Impl()
    {
        ClearBodies();
    }

    void ClearBodies()
    {
        ++buildGeneration;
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
        bodyIdToObjectId.clear();
        commandQueue.clear();
        std::lock_guard<std::mutex> lock(eventMutex);
        pendingEvents.clear();
    }

    void AddBodyForObject(const Scene& scene, const GameObject& object)
    {
        if (!scene.IsVisible(object.id))
        {
            return;
        }

        const bool hasRb = object.rigidBody.has_value() && object.rigidBody->enabled;
        const bool hasCol = object.collider.has_value() && object.collider->enabled;
        if (!hasRb && !hasCol)
        {
            return;
        }

        RigidBodyComponent rb;
        if (hasRb)
        {
            rb = *object.rigidBody;
        }
        else
        {
            rb.bodyType = BodyType::Static;
        }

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
        if (glm::determinant(rotMat) < 0.0f)
        {
            rotMat[0] = -rotMat[0];
        }
        const glm::quat worldRot = glm::normalize(glm::quat_cast(rotMat));

        glm::vec3 meshBoundsCenter(0.0f);
        const JPH::RefConst<JPH::Shape> shape =
            CreateShapeForObject(object, worldScale, assetRoot, rb.bodyType, meshBoundsCenter);
        if (shape == nullptr)
        {
            Debug::LogWarning(("PhysicsWorld: invalid shape for " + object.name).c_str());
            return;
        }
        const glm::vec3 colliderCenter = (hasCol ? object.collider->center : glm::vec3(0.0f)) + meshBoundsCenter;

        const glm::vec3 bodyPos = worldPos + worldRot * (colliderCenter * worldScale);
        const JPH::RVec3 joltPos(bodyPos.x, bodyPos.y, bodyPos.z);
        const JPH::Quat joltRot(worldRot.x, worldRot.y, worldRot.z, worldRot.w);

        JPH::EMotionType motionType = JPH::EMotionType::Static;
        JPH::ObjectLayer joltLayer = kLayerNonMoving;
        JPH::EActivation activation = JPH::EActivation::DontActivate;

        if (rb.bodyType == BodyType::Dynamic)
        {
            motionType = JPH::EMotionType::Dynamic;
            joltLayer = kLayerMoving;
            activation = JPH::EActivation::Activate;
        }
        else if (rb.bodyType == BodyType::Kinematic)
        {
            motionType = JPH::EMotionType::Kinematic;
            joltLayer = kLayerMoving;
            activation = JPH::EActivation::Activate;
        }

        const bool isTrigger = hasCol && object.collider->isTrigger;
        JPH::BodyCreationSettings settings(shape, joltPos, joltRot, motionType, joltLayer);
        settings.mUserData = static_cast<JPH::uint64>(object.id);
        settings.mFriction = rb.friction;
        settings.mRestitution = rb.restitution;
        settings.mIsSensor = isTrigger;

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
                settings.mMotionType = JPH::EMotionType::Kinematic;
                rb.bodyType = BodyType::Kinematic;
            }
            else
            {
                settings.mAllowedDOFs = dofs;
            }
        }

        JPH::BodyInterface& bodyInterface = system.GetBodyInterface();
        const JPH::BodyID bodyId = bodyInterface.CreateAndAddBody(settings, activation);
        if (bodyId.IsInvalid())
        {
            Debug::LogWarning(("PhysicsWorld: failed to create body for " + object.name).c_str());
            return;
        }

        BodyEntry entry;
        entry.objectId = object.id;
        entry.bodyId = bodyId;
        entry.bodyType = rb.bodyType;
        entry.worldScale = worldScale;
        entry.colliderCenter = colliderCenter;
        entry.layer = hasCol ? object.collider->layer : 0u;
        entry.layerMask = hasCol ? object.collider->layerMask : 0xFFFFFFFFu;
        entry.isTrigger = isTrigger;
        entry.lastWorldPos = worldPos;
        entry.lastWorldRot = worldRot;

        bodies[object.id] = entry;
        bodyIdToObjectId[bodyId.GetIndexAndSequenceNumber()] = object.id;
    }

    void SyncSceneTopology(const Scene& scene)
    {
        JPH::BodyInterface& bodyInterface = system.GetBodyInterface();

        //Remove bodies whose GameObject was destroyed or disabled during Play
        std::vector<uint32_t> toRemove;
        for (const auto& pair : bodies)
        {
            const GameObject* obj = scene.Find(pair.first);
            const bool alive = obj != nullptr && scene.IsVisible(obj->id) &&
                ((obj->rigidBody.has_value() && obj->rigidBody->enabled) ||
                    (obj->collider.has_value() && obj->collider->enabled));
            if (!alive)
            {
                toRemove.push_back(pair.first);
            }
        }
        for (std::size_t i = 0; i < toRemove.size(); i++)
        {
            const auto it = bodies.find(toRemove[i]);
            if (it != bodies.end())
            {
                const JPH::BodyID id = it->second.bodyId;
                bodyInterface.RemoveBody(id);
                bodyInterface.DestroyBody(id);
                bodyIdToObjectId.erase(id.GetIndexAndSequenceNumber());
                bodies.erase(it);
            }
        }

        // Sync transform changes on Static and script/NavMesh-moved Kinematic bodies into Jolt
        for (auto& pair : bodies)
        {
            BodyEntry& entry = pair.second;
            if (entry.bodyType == BodyType::Dynamic) continue;
            const GameObject* obj = scene.Find(entry.objectId);
            if (!obj) continue;
            const glm::mat4 world = scene.WorldMatrix(obj->id);
            const glm::vec3 worldPos(world[3]);
            const glm::vec3 ws(
                std::max(0.001f, glm::length(glm::vec3(world[0]))),
                std::max(0.001f, glm::length(glm::vec3(world[1]))),
                std::max(0.001f, glm::length(glm::vec3(world[2])))
            );
            glm::mat3 rm(1.0f);
            rm[0] = glm::vec3(world[0]) / ws.x;
            rm[1] = glm::vec3(world[1]) / ws.y;
            rm[2] = glm::vec3(world[2]) / ws.z;
            if (glm::determinant(rm) < 0.0f) rm[0] = -rm[0];
            const glm::quat wRot = glm::normalize(glm::quat_cast(rm));

            const bool movedInScene =
                glm::length(worldPos - entry.lastWorldPos) > 1e-4f ||
                std::abs(glm::dot(wRot, entry.lastWorldRot)) < 0.99999f;
            if (entry.bodyType == BodyType::Static || movedInScene)
            {
                const glm::vec3 bodyPos = worldPos + wRot * (entry.colliderCenter * entry.worldScale);
                bodyInterface.SetPositionAndRotationWhenChanged(
                    entry.bodyId,
                    JPH::RVec3(bodyPos.x, bodyPos.y, bodyPos.z),
                    JPH::Quat(wRot.x, wRot.y, wRot.z, wRot.w),
                    entry.bodyType == BodyType::Kinematic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
                entry.lastWorldPos = worldPos;
                entry.lastWorldRot = wRot;
            }
        }

        // Add bodies for newly instantiated objects during Play
        for (std::size_t i = 0; i < scene.objects.size(); i++)
        {
            const GameObject& obj = scene.objects[i];
            if (bodies.find(obj.id) == bodies.end())
            {
                AddBodyForObject(scene, obj);
            }
        }
    }

};

PhysicsWorld::PhysicsWorld()
{
    //Must register Jolt's allocator BEFORE constructing Impl (TempAllocatorImpl calls JPH::Allocate)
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

void PhysicsWorld::BuildFromScene(const Scene& scene, const std::filesystem::path& assetRoot)
{
    impl->ClearBodies();
    impl->assetRoot = assetRoot;

    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        impl->AddBodyForObject(scene, scene.objects[i]);
    }

    impl->system.OptimizeBroadPhase();
}

void PhysicsWorld::Step(Scene& scene, float fixedDeltaTime, ScriptRunner* runner)
{
    if (!std::isfinite(fixedDeltaTime) || fixedDeltaTime <= 0.0f)
    {
        return;
    }

    impl->SyncSceneTopology(scene);
    JPH::BodyInterface& bodyInterface = impl->system.GetBodyInterface();

    // Flush queued physics commands on the physics boundary before stepping Jolt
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
                const glm::quat gRot(currentRot.GetW(), currentRot.GetX(), currentRot.GetY(), currentRot.GetZ());
                const glm::vec3 targetPos = cmd.value + gRot * (entry.colliderCenter * entry.worldScale);
                bodyInterface.MoveKinematic(entry.bodyId, JPH::RVec3(targetPos.x, targetPos.y, targetPos.z),
                                            currentRot, fixedDeltaTime);
            }
            else if (entry.bodyType == BodyType::Dynamic)
            {
                const JPH::Quat currentRot = bodyInterface.GetRotation(entry.bodyId);
                const glm::quat gRot(currentRot.GetW(), currentRot.GetX(), currentRot.GetY(), currentRot.GetZ());
                const glm::vec3 targetPos = cmd.value + gRot * (entry.colliderCenter * entry.worldScale);
                bodyInterface.SetPosition(entry.bodyId, JPH::RVec3(targetPos.x, targetPos.y, targetPos.z),
                                          JPH::EActivation::Activate);
            }
            break;
        }
    }
    impl->commandQueue.clear();

    // Step Jolt simulation by fixedDeltaTime
    impl->system.Update(fixedDeltaTime, 1, &impl->tempAllocator, &impl->jobSystem);

    // Sync Dynamic and Kinematic body transforms back to the Scene
    for (auto& pair : impl->bodies)
    {
        BodyEntry& entry = pair.second;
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
        entry.lastWorldPos = worldPos;
        entry.lastWorldRot = gRot;
    }

    //Dispatch queued contact or trigger callbacks on main thread.
    std::vector<ContactEvent> events;
    {
        std::lock_guard<std::mutex> lock(impl->eventMutex);
        events.swap(impl->pendingEvents);
    }

    ScriptRunner* activeRunner = (runner != nullptr) ? runner : ScriptRunner::Active();
    if (activeRunner != nullptr && !events.empty())
    {
        struct ScopedPhysicsScriptRunner {
            ScriptRunner* prev;
            explicit ScopedPhysicsScriptRunner(ScriptRunner* r) : prev(ScriptRunner::Active()) {
                ScriptRunner::SetActive(r);
            }
            ~ScopedPhysicsScriptRunner() { ScriptRunner::SetActive(prev); }
        };
        const ScopedPhysicsScriptRunner runnerScope(activeRunner);
        const uint64_t stepBuildGen = impl->buildGeneration;
        const uint64_t stepRunnerGen = activeRunner->Generation();

        auto notify = [&](uint32_t targetId, uint32_t otherId, ContactEventKind kind) -> bool {
            if (impl->buildGeneration != stepBuildGen || activeRunner->Generation() != stepRunnerGen)
            {
                return false;
            }
            if (scene.Find(targetId) == nullptr || scene.Find(otherId) == nullptr)
            {
                return true;
            }
            const std::vector<Component*> comps = activeRunner->GetComponents(targetId);
            const ScriptGameObject otherHandle(scene, otherId);
            for (std::size_t c = 0; c < comps.size(); c++)
            {
                if (impl->buildGeneration != stepBuildGen || activeRunner->Generation() != stepRunnerGen)
                {
                    return false;
                }
                Component* comp = comps[c];
                if (comp == nullptr || !comp->IsEnabled()) continue;
                switch (kind)
                {
                case ContactEventKind::CollisionEnter: comp->OnCollisionEnter(otherHandle); break;
                case ContactEventKind::CollisionStay:  comp->OnCollisionStay(otherHandle);  break;
                case ContactEventKind::CollisionExit:  comp->OnCollisionExit(otherHandle);  break;
                case ContactEventKind::TriggerEnter:   comp->OnTriggerEnter(otherHandle);   break;
                case ContactEventKind::TriggerStay:    comp->OnTriggerStay(otherHandle);    break;
                case ContactEventKind::TriggerExit:    comp->OnTriggerExit(otherHandle);    break;
                }
            }
            return impl->buildGeneration == stepBuildGen && activeRunner->Generation() == stepRunnerGen;
        };

        for (std::size_t i = 0; i < events.size(); i++)
        {
            if (!notify(events[i].objectA, events[i].objectB, events[i].kind)) break;
            if (!notify(events[i].objectB, events[i].objectA, events[i].kind)) break;
        }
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

bool PhysicsWorld::Raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers) const
{
    const float dirLen = direction.Magnitude();
    if (!std::isfinite(dirLen) || dirLen <= 0.00001f || !std::isfinite(maxDistance) || maxDistance <= 0.0f)
    {
        return false;
    }

    // Custom Jolt filter to check layerMask and optionally skip trigger volumes
    class RaycastBodyFilter final : public JPH::BodyFilter
    {
    public:
        RaycastBodyFilter(const PhysicsWorld::Impl& worldImpl, std::uint32_t mask, bool skipTriggers)
            : world(worldImpl), mask(mask), ignoreTriggers(skipTriggers) {
        }

        bool ShouldCollide(const JPH::BodyID& inBodyID) const override
        {
            const auto idIt = world.bodyIdToObjectId.find(inBodyID.GetIndexAndSequenceNumber());
            if (idIt == world.bodyIdToObjectId.end()) return false;
            const auto bodyIt = world.bodies.find(idIt->second);
            if (bodyIt == world.bodies.end()) return false;
            if (ignoreTriggers && bodyIt->second.isTrigger) return false;
            return (mask & (1u << bodyIt->second.layer)) != 0u;
        }

    private:
        const PhysicsWorld::Impl& world;
        std::uint32_t mask;
        bool ignoreTriggers;
    };

    const Vector3 dirNorm = direction * (1.0f / dirLen);
    const JPH::RVec3 jOrigin(origin.x, origin.y, origin.z);
    const JPH::Vec3 jRayVec(dirNorm.x * maxDistance, dirNorm.y * maxDistance, dirNorm.z * maxDistance);
    const JPH::RRayCast ray(jOrigin, jRayVec);

    JPH::RayCastSettings raySettings;
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
    const RaycastBodyFilter bodyFilter(*impl, layerMask, ignoreTriggers);

    impl->system.GetNarrowPhaseQuery().CastRay(ray, raySettings, collector, {}, {}, bodyFilter);
    if (!collector.HadHit())
    {
        return false;
    }

    const JPH::RayCastResult& hit = collector.mHit;
    const JPH::RVec3 hitPos = ray.GetPointOnRay(hit.mFraction);

    outHit.distance = hit.mFraction * maxDistance;
    outHit.point = Vector3(static_cast<float>(hitPos.GetX()),
        static_cast<float>(hitPos.GetY()),
        static_cast<float>(hitPos.GetZ()));
    outHit.normal = Vector3(0.0f, 1.0f, 0.0f);
    outHit.objectId = 0;

    // Lock the hit body briefly to read its exact surface normal and Zeal objectId
    JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), hit.mBodyID);
    if (lock.Succeeded())
    {
        const JPH::Body& body = lock.GetBody();
        const JPH::Vec3 n = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPos);
        outHit.normal = Vector3(n.GetX(), n.GetY(), n.GetZ());
        outHit.objectId = static_cast<uint32_t>(body.GetUserData());
    }

    return true;
}

// Static Physics gameplay API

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

bool Physics::Raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers)
{
    return g_activeWorld != nullptr
        && g_activeWorld->Raycast(origin, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}