#include "ZealConstants.h"
#include "PhysicsWorld.h"
#include "Debug.h"
#include "JobSystem.h"
#include "ScriptRunner.h"
#include "Assets.h"
#include "ZealTime.h"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/FixedSizeFreeList.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemWithBarrier.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>

#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/ConeConstraint.h>

#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>

#include <gtc/matrix_transform.hpp>
#include <gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <mutex>

namespace {

PhysicsWorld* g_activeWorld = nullptr;
thread_local bool g_hasCurrentCollision = false;
thread_local CollisionContact g_currentCollision{};

uint64_t MakeBodyPairKey(uint32_t a, uint32_t b) noexcept
{
    const uint32_t lo = std::min(a, b);
    const uint32_t hi = std::max(a, b);
    return (static_cast<uint64_t>(lo) << 32) | static_cast<uint64_t>(hi);
}

glm::vec3 SafeNormalize(const glm::vec3& v, const glm::vec3& fallback) noexcept
{
    const float lenSq = glm::dot(v, v);
    if (!std::isfinite(lenSq) || lenSq <= 1e-8f) return fallback;
    return v / std::sqrt(lenSq);
}

glm::vec3 PerpendicularUnit(const glm::vec3& axis) noexcept
{
    const glm::vec3 ref = (std::fabs(axis.x) < 0.9f) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    return SafeNormalize(glm::cross(axis, ref), glm::vec3(0.0f, 0.0f, 1.0f));
}

// Object layers: NonMoving (static floors/walls), Moving (dynamic/kinematic), Debris (detached shards that skip self-collision in BroadPhase).
constexpr JPH::ObjectLayer kLayerNonMoving = 0;
constexpr JPH::ObjectLayer kLayerMoving = 1;
constexpr JPH::ObjectLayer kLayerDebris = 2;
constexpr JPH::uint kNumLayers = 3;
constexpr std::uint32_t kDebrisNoSelfCollisionLayer = 30u;

JPH::ObjectLayer ResolveJoltObjectLayer(BodyType bodyType, std::uint32_t colLayer, std::uint32_t colMask) noexcept
{
    if (bodyType == BodyType::Static)
    {
        return kLayerNonMoving;
    }
    if (colLayer == kDebrisNoSelfCollisionLayer && (colMask & (1u << kDebrisNoSelfCollisionLayer)) == 0u)
    {
        return kLayerDebris;
    }
    return kLayerMoving;
}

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
        if (layer == JPH::BroadPhaseLayer(kLayerNonMoving)) return "NON_MOVING";
        if (layer == JPH::BroadPhaseLayer(kLayerDebris)) return "DEBRIS";
        return "MOVING";
    }
#endif
};

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
    {
        // Static bodies do not collide with static bodies; separated debris skips debris-vs-debris in BroadPhase.
        if (a == kLayerNonMoving && b == kLayerNonMoving) return false;
        if (a == kLayerDebris && b == kLayerDebris) return false;
        return true;
    }
};

class ObjectVsBroadPhaseFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override
    {
        if (a == kLayerNonMoving && b == JPH::BroadPhaseLayer(kLayerNonMoving)) return false;
        if (a == kLayerDebris && b == JPH::BroadPhaseLayer(kLayerDebris)) return false;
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

    // Selective Time (v1.2 §12 / DEC02) per-body physical clock state
    float mass = 1.0f;
    float baseGravityFactor = 1.0f;
    float baseLinearDamping = 0.05f;
    float baseAngularDamping = 0.05f;
    bool isTimeFrozen = false;
    float lastTimeScale = 1.0f;
    glm::vec3 logicalLinearVel{ 0.0f };
    glm::vec3 logicalAngularVel{ 0.0f };
    glm::vec3 storedFrozenImpulse{ 0.0f };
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
    Vector3 point;
    Vector3 normalAB; // World normal pointing from body A toward body B
    float penetrationDepth = 0.0f;
    float impulse = 0.0f;
    Vector3 relativeVelocityAB; // velA - velB
    bool isTrigger = false;
};

struct JointEntry
{
    uint32_t objectId = 0;
    uint32_t connectedBodyId = 0;
    JointType type = JointType::Fixed;
    float breakForce = 0.0f;
    bool collideConnected = false;
    bool broken = false;
    JPH::Ref<JPH::TwoBodyConstraint> constraint;
};

struct CharacterEntry
{
    uint32_t objectId = 0;
    JPH::Ref<JPH::CharacterVirtual> character;
    JPH::BodyID innerBodyId;
    glm::vec3 worldScale{ 1.0f };
    glm::quat worldRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 feetOffset{ 0.0f };
    float radius = 0.35f;
    float currentHeight = 1.80f;
    float minHeight = 0.90f;
    float slopeLimitDeg = 50.0f;
    float stepOffset = 0.40f;
    float stickToFloorDistance = 0.35f;
    float gravityScale = 1.0f;
    bool useGravity = true;
    bool enableInnerBody = true;
    std::uint32_t layer = 0u;
    std::uint32_t layerMask = 0xFFFFFFFFu;
    bool steppedManuallyThisTick = false;
    CharacterState cachedState;
};

JPH::RefConst<JPH::Shape> MakeCharacterCapsuleShape(float radius, float height)
{
    const float safeR = std::clamp(radius, 0.05f, 5.0f);
    const float minH = safeR * 2.0f + 0.02f;
    const float safeH = std::max(height, minH);
    const float halfCylinder = std::max(0.01f, (safeH - 2.0f * safeR) * 0.5f);

    // CharacterVirtual expects the bottom of the capsule at local (0, 0, 0).
    JPH::RotatedTranslatedShapeSettings shapeSettings(
        JPH::Vec3(0.0f, safeH * 0.5f, 0.0f),
        JPH::Quat::sIdentity(),
        new JPH::CapsuleShape(halfCylinder, safeR));
    const JPH::Shape::ShapeResult result = shapeSettings.Create();
    return result.IsValid() ? result.Get() : nullptr;
}

class CharacterBodyFilterImpl final : public JPH::BodyFilter
{
public:
    CharacterBodyFilterImpl(const std::unordered_map<uint32_t, uint32_t>& bodyToObj,
                            const std::unordered_map<uint32_t, BodyEntry>& bodiesMap,
                            const std::unordered_set<uint32_t>& charInnerBodies,
                            JPH::BodyID selfInnerId,
                            std::uint32_t charLayer,
                            std::uint32_t charLayerMask)
        : bodyIdToObjectId(bodyToObj),
          bodies(bodiesMap),
          characterInnerBodyIds(charInnerBodies),
          selfInnerBodyId(selfInnerId),
          layer(charLayer),
          layerMask(charLayerMask)
    {
    }

    bool ShouldCollide(const JPH::BodyID& inBodyID) const override
    {
        if (!selfInnerBodyId.IsInvalid() && inBodyID == selfInnerBodyId)
        {
            return false;
        }
        const uint32_t rawId = inBodyID.GetIndexAndSequenceNumber();
        // Other characters are handled via CharacterVsCharacterCollisionSimple to avoid double hits with inner proxy bodies.
        if (characterInnerBodyIds.find(rawId) != characterInnerBodyIds.end())
        {
            return false;
        }
        const auto objIt = bodyIdToObjectId.find(rawId);
        if (objIt == bodyIdToObjectId.end())
        {
            return true;
        }
        const auto bodyIt = bodies.find(objIt->second);
        if (bodyIt == bodies.end())
        {
            return true;
        }
        if (bodyIt->second.isTrigger)
        {
            return false;
        }
        const bool charHitsBody = (layerMask & (1u << bodyIt->second.layer)) != 0u;
        const bool bodyHitsChar = (bodyIt->second.layerMask & (1u << layer)) != 0u;
        return charHitsBody && bodyHitsChar;
    }

    bool ShouldCollideLocked(const JPH::Body& inBody) const override
    {
        if (inBody.IsSensor())
        {
            return false;
        }
        return ShouldCollide(inBody.GetID());
    }

private:
    const std::unordered_map<uint32_t, uint32_t>& bodyIdToObjectId;
    const std::unordered_map<uint32_t, BodyEntry>& bodies;
    const std::unordered_set<uint32_t>& characterInnerBodyIds;
    JPH::BodyID selfInnerBodyId;
    std::uint32_t layer;
    std::uint32_t layerMask;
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
// When preloadedMesh / preloadedHull are provided, assetManager is not touched so this
// function is safe to invoke concurrently across worker threads.
JPH::RefConst<JPH::Shape> CreateShapeForObject(const GameObject& object,
    const glm::vec3& worldScale,
    const std::filesystem::path& assetRoot,
    AssetManager* assetManager,
    BodyType& inOutBodyType,
    glm::vec3& outMeshBoundsCenter,
    const MeshAsset* preloadedMesh = nullptr,
    const std::vector<glm::vec3>* preloadedHull = nullptr,
    const bool hasPreloadedBounds = false,
    const glm::vec3 preloadedBoundsMin = glm::vec3(-0.5f),
    const glm::vec3 preloadedBoundsMax = glm::vec3(0.5f))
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
    bool loadedRuntimeMesh = false;
    const bool wantsRuntimeMesh = !object.mesh.empty() && object.mesh != "builtin:cube";
    if (wantsRuntimeMesh)
    {
        const std::vector<glm::vec3>* hull = preloadedHull;
        if (hull == nullptr && assetManager != nullptr && type == ColliderType::ConvexHull)
        {
            hull = assetManager->FractureHull(object.mesh);
        }
        if (hull != nullptr && hull->size() >= 4)
        {
            meshPositions = *hull;
            if (hasPreloadedBounds)
            {
                meshMin = preloadedBoundsMin;
                meshMax = preloadedBoundsMax;
            }
            else if (assetManager != nullptr)
            {
                if (const RuntimeSubMeshSlice* slice = assetManager->ResolveRuntimeChunkSlice(object.mesh))
                {
                    meshMin = slice->boundsMin;
                    meshMax = slice->boundsMax;
                }
                else if (const MeshAsset* runtimeMesh = assetManager->GetMeshAsset(object.mesh))
                {
                    meshMin = runtimeMesh->boundsMin;
                    meshMax = runtimeMesh->boundsMax;
                }
            }
            loadedRuntimeMesh = true;
        }
        else
        {
            const MeshAsset* runtimeMesh = preloadedMesh;
            if (runtimeMesh == nullptr && assetManager != nullptr)
            {
                runtimeMesh = assetManager->GetMeshAsset(object.mesh);
            }
            if (runtimeMesh != nullptr && !runtimeMesh->vertices.empty())
            {
                meshMin = runtimeMesh->boundsMin;
                meshMax = runtimeMesh->boundsMax;
                if (type == ColliderType::Box)
                {
                    // Box colliders only need the mesh AABB; skip copying all triangle vertices.
                    loadedRuntimeMesh = true;
                }
                else
                {
                    if (!runtimeMesh->indices.empty())
                    {
                        meshPositions.reserve(runtimeMesh->indices.size());
                        for (std::uint32_t idx : runtimeMesh->indices)
                        {
                            if (idx < runtimeMesh->vertices.size())
                            {
                                meshPositions.push_back(runtimeMesh->vertices[idx].position);
                            }
                        }
                    }
                    else
                    {
                        meshPositions.reserve(runtimeMesh->vertices.size());
                        for (const MeshVertex& v : runtimeMesh->vertices)
                        {
                            meshPositions.push_back(v.position);
                        }
                    }
                    loadedRuntimeMesh = !meshPositions.empty();
                }
            }
        }
    }

    const bool hasCustomMeshFile =
        !object.mesh.empty() && object.mesh != "builtin:cube" && !assetRoot.empty();

    if ((type == ColliderType::ConvexHull || type == ColliderType::Mesh) && (loadedRuntimeMesh || hasCustomMeshFile))
    {
        const bool hasMeshData = loadedRuntimeMesh ||
            LoadCollisionMeshData(assetRoot / std::filesystem::u8path(object.mesh), meshPositions, meshMin, meshMax);
        if (hasMeshData)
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
    else if (loadedRuntimeMesh)
    {
        boxSize = glm::max(meshMax - meshMin, glm::vec3(0.02f));
        outMeshBoundsCenter = (meshMin + meshMax) * 0.5f;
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

// Bridges Jolt's JobSystemWithBarrier onto Zeal's single shared Zeal::JobSystem (DEC04: zero thread oversubscription).
class ZealJoltJobSystem final : public JPH::JobSystemWithBarrier
{
public:
    ZealJoltJobSystem(JPH::uint inMaxJobs, JPH::uint inMaxBarriers)
    {
        JobSystemWithBarrier::Init(inMaxBarriers);
        mJobs.Init(inMaxJobs, inMaxJobs);
    }

    void SetSingleThreaded(bool enabled) noexcept { mSingleThreaded = enabled; }
    bool IsSingleThreaded() const noexcept { return mSingleThreaded; }

    int GetMaxConcurrency() const override
    {
        if (mSingleThreaded) return 1;
        return static_cast<int>(Zeal::JobSystem::TotalConcurrency());
    }

    JobHandle CreateJob(const char* inJobName, JPH::ColorArg inColor,
                        const JobFunction& inJobFunction, JPH::uint32 inNumDependencies = 0) override
    {
        JPH::uint32 index = AvailableJobs::cInvalidObjectIndex;
        for (;;)
        {
            index = mJobs.ConstructObject(inJobName, inColor, this, inJobFunction, inNumDependencies);
            if (index != AvailableJobs::cInvalidObjectIndex)
            {
                break;
            }
            std::this_thread::yield();
        }
        Job* job = &mJobs.Get(index);
        JobHandle handle(job);
        if (inNumDependencies == 0)
        {
            QueueJob(job);
        }
        return handle;
    }

protected:
    static void ExecuteJoltJob(void* userData)
    {
        Job* job = static_cast<Job*>(userData);
        job->Execute();
        job->Release();
    }

    void QueueJob(Job* inJob) override
    {
        if (mSingleThreaded || Zeal::JobSystem::WorkerCount() == 0)
        {
            return; // Jolt BarrierImpl::Wait() executes unqueued jobs inline on the calling thread.
        }
        inJob->AddRef();
        Zeal::JobSystem::Submit(&ExecuteJoltJob, inJob);
    }

    void QueueJobs(Job** inJobs, JPH::uint inNumJobs) override
    {
        if (inNumJobs == 0 || mSingleThreaded || Zeal::JobSystem::WorkerCount() == 0)
        {
            return;
        }
        if (inNumJobs <= 64)
        {
            void* stackBatch[64];
            for (JPH::uint i = 0; i < inNumJobs; ++i)
            {
                inJobs[i]->AddRef();
                stackBatch[i] = inJobs[i];
            }
            Zeal::JobSystem::SubmitBatch(&ExecuteJoltJob, stackBatch, inNumJobs);
        }
        else
        {
            std::vector<void*> heapBatch(inNumJobs);
            for (JPH::uint i = 0; i < inNumJobs; ++i)
            {
                inJobs[i]->AddRef();
                heapBatch[i] = inJobs[i];
            }
            Zeal::JobSystem::SubmitBatch(&ExecuteJoltJob, heapBatch.data(), inNumJobs);
        }
    }

    void FreeJob(Job* inJob) override
    {
        mJobs.DestructObject(inJob);
    }

private:
    using AvailableJobs = JPH::FixedSizeFreeList<Job>;
    AvailableJobs mJobs;
    bool mSingleThreaded = false;
};

struct PhysicsWorld::Impl
{
    BroadPhaseLayerImpl broadPhase;
    ObjectVsBroadPhaseFilterImpl objectVsBroadPhase;
    ObjectLayerPairFilterImpl objectPairFilter;
    JPH::TempAllocatorImpl tempAllocator{ ZealConstants::Physics::TempAllocatorBytes };
    ZealJoltJobSystem jobSystem{ JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers };
    JPH::PhysicsSystem system;

    std::unordered_map<uint32_t, BodyEntry> bodies;
    std::unordered_map<uint32_t, JointEntry> joints;
    std::unordered_map<uint32_t, CharacterEntry> characters;
    std::unordered_set<uint32_t> characterInnerBodyIds;
    JPH::CharacterVsCharacterCollisionSimple charVsCharCollision;
    std::unordered_set<uint64_t> disabledCollisionPairs;
    std::vector<PhysicsCommand> commandQueue;
    std::filesystem::path assetRoot;
    AssetManager* assetManager = nullptr;
    Scene* boundScene = nullptr;
    PhysicsWorld::ContactHookFn contactHook = nullptr;
    void* contactHookUserData = nullptr;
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
            if (idA != 0 && idB != 0 &&
                owner.disabledCollisionPairs.find(MakeBodyPairKey(idA, idB)) != owner.disabledCollisionPairs.end())
            {
                return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
            }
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
            const JPH::ContactManifold& inManifold, JPH::ContactSettings&) override
        {
            const bool isTrigger = inBody1.IsSensor() || inBody2.IsSensor();
            PushManifoldEvent(isTrigger ? ContactEventKind::TriggerEnter : ContactEventKind::CollisionEnter,
                inBody1, inBody2, inManifold, isTrigger);
        }

        void OnContactPersisted(const JPH::Body& inBody1, const JPH::Body& inBody2,
            const JPH::ContactManifold& inManifold, JPH::ContactSettings&) override
        {
            const bool isTrigger = inBody1.IsSensor() || inBody2.IsSensor();
            PushManifoldEvent(isTrigger ? ContactEventKind::TriggerStay : ContactEventKind::CollisionStay,
                inBody1, inBody2, inManifold, isTrigger);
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
            ContactEvent ev;
            ev.kind = isTrigger ? ContactEventKind::TriggerExit : ContactEventKind::CollisionExit;
            ev.objectA = itA->second;
            ev.objectB = itB->second;
            ev.isTrigger = isTrigger;
            PushEvent(ev);
        }

    private:
        void PushManifoldEvent(ContactEventKind kind,
                               const JPH::Body& b1,
                               const JPH::Body& b2,
                               const JPH::ContactManifold& manifold,
                               bool isTrigger)
        {
            const uint32_t idA = static_cast<uint32_t>(b1.GetUserData());
            const uint32_t idB = static_cast<uint32_t>(b2.GetUserData());
            if (idA == 0 || idB == 0) return;

            const JPH::RVec3 cp = !manifold.mRelativeContactPointsOn1.empty()
                ? manifold.GetWorldSpaceContactPointOn1(0)
                : manifold.mBaseOffset;
            const JPH::Vec3 n = manifold.mWorldSpaceNormal;
            const JPH::Vec3 relVel = b1.GetLinearVelocity() - b2.GetLinearVelocity();

            float invMassSum = 0.0f;
            if (b1.IsDynamic()) invMassSum += b1.GetMotionProperties()->GetInverseMass();
            if (b2.IsDynamic()) invMassSum += b2.GetMotionProperties()->GetInverseMass();
            const float closingSpeed = std::max(0.0f, relVel.Dot(n));
            const float estImpulse = (invMassSum > 1e-6f) ? (closingSpeed / invMassSum) : 0.0f;

            ContactEvent ev;
            ev.kind = kind;
            ev.objectA = idA;
            ev.objectB = idB;
            ev.point = Vector3(static_cast<float>(cp.GetX()), static_cast<float>(cp.GetY()), static_cast<float>(cp.GetZ()));
            ev.normalAB = Vector3(n.GetX(), n.GetY(), n.GetZ());
            ev.penetrationDepth = manifold.mPenetrationDepth;
            ev.impulse = estImpulse;
            ev.relativeVelocityAB = Vector3(relVel.GetX(), relVel.GetY(), relVel.GetZ());
            ev.isTrigger = isTrigger;
            PushEvent(ev);
        }

        void PushEvent(const ContactEvent& ev)
        {
            if (ev.objectA == 0 || ev.objectB == 0)
            {
                return;
            }
            std::lock_guard<std::mutex> lock(owner.eventMutex);
            owner.pendingEvents.push_back(ev);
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
        system.SetGravity(JPH::Vec3(0.0f, -ZealConstants::Physics::GravityMagnitude, 0.0f));
        system.SetContactListener(&contactListener);
    }

    ~Impl()
    {
        ClearBodies();
    }

    void ClearJoints()
    {
        for (auto& pair : joints)
        {
            if (pair.second.constraint != nullptr)
            {
                system.RemoveConstraint(pair.second.constraint);
            }
        }
        joints.clear();
        disabledCollisionPairs.clear();
    }

    void RemoveJointForObject(uint32_t objectId)
    {
        const auto it = joints.find(objectId);
        if (it == joints.end()) return;
        if (it->second.constraint != nullptr)
        {
            system.RemoveConstraint(it->second.constraint);
        }
        if (!it->second.collideConnected && it->second.connectedBodyId != 0)
        {
            disabledCollisionPairs.erase(MakeBodyPairKey(objectId, it->second.connectedBodyId));
        }
        joints.erase(it);
    }

    void AddJointForObject(const Scene& scene, const GameObject& object)
    {
        if (!object.joint.has_value() || !object.joint->enabled || !scene.IsVisible(object.id))
        {
            return;
        }
        const auto body1It = bodies.find(object.id);
        if (body1It == bodies.end())
        {
            return;
        }
        const JointComponent& jt = *object.joint;
        const bool connectToWorld = (jt.connectedBodyId == 0);
        auto body2It = bodies.end();
        if (!connectToWorld)
        {
            body2It = bodies.find(jt.connectedBodyId);
            if (body2It == bodies.end() || jt.connectedBodyId == object.id)
            {
                return;
            }
        }

        const glm::mat4 world1 = scene.WorldMatrix(object.id);
        const glm::vec3 worldAnchor1 = glm::vec3(world1 * glm::vec4(jt.anchor, 1.0f));
        glm::vec3 worldAnchor2 = worldAnchor1;
        if (!jt.autoConfigureConnectedAnchor)
        {
            if (connectToWorld)
            {
                worldAnchor2 = jt.connectedAnchor;
            }
            else
            {
                const glm::mat4 world2 = scene.WorldMatrix(jt.connectedBodyId);
                worldAnchor2 = glm::vec3(world2 * glm::vec4(jt.connectedAnchor, 1.0f));
            }
        }

        const glm::mat3 rot1 = glm::mat3_cast(body1It->second.lastWorldRot);
        const glm::vec3 worldAxis = SafeNormalize(rot1 * jt.axis, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::vec3 worldSec = SafeNormalize(rot1 * jt.secondaryAxis, PerpendicularUnit(worldAxis));
        // Ensure worldSec is strictly perpendicular to worldAxis
        worldSec = SafeNormalize(worldSec - worldAxis * glm::dot(worldSec, worldAxis), PerpendicularUnit(worldAxis));

        const JPH::RVec3 p1(worldAnchor1.x, worldAnchor1.y, worldAnchor1.z);
        const JPH::RVec3 p2(worldAnchor2.x, worldAnchor2.y, worldAnchor2.z);
        const JPH::Vec3 jAxis(worldAxis.x, worldAxis.y, worldAxis.z);
        const JPH::Vec3 jNormal(worldSec.x, worldSec.y, worldSec.z);

        auto createWithBodies = [&](const JPH::TwoBodyConstraintSettings& settings) -> JPH::TwoBodyConstraint* {
            if (connectToWorld)
            {
                JPH::BodyLockWrite lock1(system.GetBodyLockInterface(), body1It->second.bodyId);
                if (!lock1.Succeeded()) return nullptr;
                return settings.Create(lock1.GetBody(), JPH::Body::sFixedToWorld);
            }
            JPH::BodyID pairIds[2] = { body1It->second.bodyId, body2It->second.bodyId };
            JPH::BodyLockMultiWrite lock(system.GetBodyLockInterface(), pairIds, 2);
            JPH::Body* b1 = lock.GetBody(0);
            JPH::Body* b2 = lock.GetBody(1);
            if (!b1 || !b2) return nullptr;
            return settings.Create(*b1, *b2);
        };

        JPH::TwoBodyConstraint* rawConstraint = nullptr;
        switch (jt.type)
        {
        case JointType::Fixed:
        {
            JPH::FixedConstraintSettings s;
            s.mSpace = JPH::EConstraintSpace::WorldSpace;
            s.mAutoDetectPoint = jt.autoConfigureConnectedAnchor && glm::dot(jt.anchor, jt.anchor) < 1e-8f;
            s.mPoint1 = p1;
            s.mPoint2 = p2;
            s.mAxisX1 = s.mAxisX2 = jNormal;
            s.mAxisY1 = s.mAxisY2 = jAxis;
            rawConstraint = createWithBodies(s);
            break;
        }
        case JointType::Hinge:
        {
            JPH::HingeConstraintSettings s;
            s.mSpace = JPH::EConstraintSpace::WorldSpace;
            s.mPoint1 = p1;
            s.mPoint2 = p2;
            s.mHingeAxis1 = s.mHingeAxis2 = jAxis;
            s.mNormalAxis1 = s.mNormalAxis2 = jNormal;
            if (jt.useLimits)
            {
                constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
                s.mLimitsMin = std::clamp(jt.limitMin * kDegToRad, -JPH::JPH_PI, 0.0f);
                s.mLimitsMax = std::clamp(jt.limitMax * kDegToRad, 0.0f, JPH::JPH_PI);
            }
            if (jt.useSpring)
            {
                s.mLimitsSpringSettings.mMode = JPH::ESpringMode::FrequencyAndDamping;
                s.mLimitsSpringSettings.mFrequency = std::max(0.0f, jt.springFrequency);
                s.mLimitsSpringSettings.mDamping = std::max(0.0f, jt.springDamping);
            }
            if (jt.useMotor)
            {
                s.mMotorSettings.SetTorqueLimit(std::max(0.0f, jt.motorMaxForce));
            }
            rawConstraint = createWithBodies(s);
            if (rawConstraint && jt.useMotor)
            {
                auto* hinge = static_cast<JPH::HingeConstraint*>(rawConstraint);
                hinge->SetMotorState(JPH::EMotorState::Velocity);
                hinge->SetTargetAngularVelocity(jt.motorTargetVelocity);
            }
            break;
        }
        case JointType::Slider:
        {
            JPH::SliderConstraintSettings s;
            s.mSpace = JPH::EConstraintSpace::WorldSpace;
            s.mAutoDetectPoint = false;
            s.mPoint1 = p1;
            s.mPoint2 = p2;
            s.mSliderAxis1 = s.mSliderAxis2 = jAxis;
            s.mNormalAxis1 = s.mNormalAxis2 = jNormal;
            if (jt.useLimits)
            {
                s.mLimitsMin = std::min(jt.limitMin, 0.0f);
                s.mLimitsMax = std::max(jt.limitMax, 0.0f);
            }
            if (jt.useSpring)
            {
                s.mLimitsSpringSettings.mMode = JPH::ESpringMode::FrequencyAndDamping;
                s.mLimitsSpringSettings.mFrequency = std::max(0.0f, jt.springFrequency);
                s.mLimitsSpringSettings.mDamping = std::max(0.0f, jt.springDamping);
            }
            if (jt.useMotor)
            {
                s.mMotorSettings.SetForceLimit(std::max(0.0f, jt.motorMaxForce));
            }
            rawConstraint = createWithBodies(s);
            if (rawConstraint && jt.useMotor)
            {
                auto* slider = static_cast<JPH::SliderConstraint*>(rawConstraint);
                slider->SetMotorState(JPH::EMotorState::Velocity);
                slider->SetTargetVelocity(jt.motorTargetVelocity);
            }
            break;
        }
        case JointType::Distance:
        {
            JPH::DistanceConstraintSettings s;
            s.mSpace = JPH::EConstraintSpace::WorldSpace;
            s.mPoint1 = p1;
            s.mPoint2 = p2;
            if (jt.useLimits)
            {
                s.mMinDistance = std::max(0.0f, jt.limitMin);
                s.mMaxDistance = std::max(s.mMinDistance, jt.limitMax);
            }
            if (jt.useSpring)
            {
                s.mLimitsSpringSettings.mMode = JPH::ESpringMode::FrequencyAndDamping;
                s.mLimitsSpringSettings.mFrequency = std::max(0.0f, jt.springFrequency);
                s.mLimitsSpringSettings.mDamping = std::max(0.0f, jt.springDamping);
            }
            rawConstraint = createWithBodies(s);
            break;
        }
        case JointType::Cone:
        {
            JPH::ConeConstraintSettings s;
            s.mSpace = JPH::EConstraintSpace::WorldSpace;
            s.mPoint1 = p1;
            s.mPoint2 = p2;
            s.mTwistAxis1 = s.mTwistAxis2 = jAxis;
            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            const float halfDeg = jt.useLimits ? std::max(0.0f, jt.limitMax) : 45.0f;
            s.mHalfConeAngle = std::clamp(halfDeg * kDegToRad, 0.0f, JPH::JPH_PI);
            rawConstraint = createWithBodies(s);
            break;
        }
        }

        if (!rawConstraint) return;
        system.AddConstraint(rawConstraint);

        JointEntry entry;
        entry.objectId = object.id;
        entry.connectedBodyId = jt.connectedBodyId;
        entry.type = jt.type;
        entry.breakForce = jt.breakForce;
        entry.collideConnected = jt.collideConnected;
        entry.constraint = rawConstraint;
        joints[object.id] = std::move(entry);

        if (!jt.collideConnected && jt.connectedBodyId != 0)
        {
            disabledCollisionPairs.insert(MakeBodyPairKey(object.id, jt.connectedBodyId));
        }
    }

    void ClearCharacters()
    {
        for (auto& pair : characters)
        {
            CharacterEntry& ce = pair.second;
            if (ce.character != nullptr)
            {
                charVsCharCollision.Remove(ce.character.GetPtr());
                if (!ce.innerBodyId.IsInvalid())
                {
                    const uint32_t rawId = ce.innerBodyId.GetIndexAndSequenceNumber();
                    characterInnerBodyIds.erase(rawId);
                    bodyIdToObjectId.erase(rawId);
                }
                ce.character = nullptr;
            }
        }
        characters.clear();
        characterInnerBodyIds.clear();
    }

    void RemoveCharacterForObject(uint32_t objectId)
    {
        const auto it = characters.find(objectId);
        if (it == characters.end())
        {
            return;
        }
        if (it->second.character != nullptr)
        {
            charVsCharCollision.Remove(it->second.character.GetPtr());
            if (!it->second.innerBodyId.IsInvalid())
            {
                const uint32_t rawId = it->second.innerBodyId.GetIndexAndSequenceNumber();
                characterInnerBodyIds.erase(rawId);
                bodyIdToObjectId.erase(rawId);
            }
            it->second.character = nullptr;
        }
        characters.erase(it);
    }

    void RefreshCharacterCachedState(CharacterEntry& entry)
    {
        if (entry.character == nullptr)
        {
            entry.cachedState = CharacterState{};
            return;
        }

        const JPH::CharacterVirtual& cv = *entry.character;
        CharacterState st;
        st.valid = true;

        const JPH::RVec3 pos = cv.GetPosition();
        const JPH::Vec3 vel = cv.GetLinearVelocity();
        st.position = Vector3(static_cast<float>(pos.GetX()),
                              static_cast<float>(pos.GetY()),
                              static_cast<float>(pos.GetZ()));
        st.velocity = Vector3(vel.GetX(), vel.GetY(), vel.GetZ());
        st.currentHeight = entry.currentHeight;
        st.currentRadius = entry.radius;

        switch (cv.GetGroundState())
        {
        case JPH::CharacterBase::EGroundState::OnGround:
            st.groundState = CharacterGroundState::OnGround;
            st.isGrounded = true;
            break;
        case JPH::CharacterBase::EGroundState::OnSteepGround:
            st.groundState = CharacterGroundState::OnSteepGround;
            st.isOnSteepSlope = true;
            break;
        case JPH::CharacterBase::EGroundState::NotSupported:
            st.groundState = CharacterGroundState::NotSupported;
            break;
        case JPH::CharacterBase::EGroundState::InAir:
        default:
            st.groundState = CharacterGroundState::InAir;
            break;
        }

        if (cv.IsSupported())
        {
            const JPH::Vec3 gn = cv.GetGroundNormal();
            const JPH::Vec3 gv = cv.GetGroundVelocity();
            const JPH::RVec3 gp = cv.GetGroundPosition();
            st.groundNormal = Vector3(gn.GetX(), gn.GetY(), gn.GetZ());
            st.groundVelocity = Vector3(gv.GetX(), gv.GetY(), gv.GetZ());
            st.groundPoint = Vector3(static_cast<float>(gp.GetX()),
                                     static_cast<float>(gp.GetY()),
                                     static_cast<float>(gp.GetZ()));
            st.groundObjectId = static_cast<uint32_t>(cv.GetGroundUserData());
        }
        else
        {
            st.groundNormal = Vector3(0.0f, 1.0f, 0.0f);
            st.groundVelocity = Vector3(0.0f, 0.0f, 0.0f);
            st.groundPoint = st.position;
            st.groundObjectId = 0u;
        }

        const float cosMaxSlope = cv.GetCosMaxSlopeAngle();
        float bestWallAbsUp = 2.0f;
        float bestCeilingUp = 0.0f;
        for (const JPH::CharacterVirtual::Contact& c : cv.GetActiveContacts())
        {
            if (!c.mHadCollision || c.mWasDiscarded || c.mIsSensorB)
            {
                continue;
            }
            const JPH::Vec3 n = c.mContactNormal;
            const float upDot = n.GetY();
            if (upDot < -0.5f)
            {
                if (!st.isOnCeiling || upDot < bestCeilingUp)
                {
                    st.isOnCeiling = true;
                    bestCeilingUp = upDot;
                    st.ceilingNormal = Vector3(n.GetX(), n.GetY(), n.GetZ());
                    st.ceilingObjectId = static_cast<uint32_t>(c.mUserData);
                }
            }
            else if (upDot < cosMaxSlope - 0.01f)
            {
                const float absUp = std::fabs(upDot);
                if (!st.isOnWall || absUp < bestWallAbsUp)
                {
                    st.isOnWall = true;
                    bestWallAbsUp = absUp;
                    st.wallNormal = Vector3(n.GetX(), n.GetY(), n.GetZ());
                    st.wallObjectId = static_cast<uint32_t>(c.mUserData);
                }
            }
        }

        entry.cachedState = st;
    }

    void SyncCharacterTransformToScene(const CharacterEntry& entry, Scene* scene)
    {
        if (scene == nullptr || entry.character == nullptr || scene->Find(entry.objectId) == nullptr)
        {
            return;
        }
        const JPH::RVec3 jPos = entry.character->GetPosition();
        const glm::vec3 feetWorld(static_cast<float>(jPos.GetX()),
                                  static_cast<float>(jPos.GetY()),
                                  static_cast<float>(jPos.GetZ()));
        const glm::vec3 objWorldPos = feetWorld - entry.worldRotation * (entry.feetOffset * entry.worldScale);

        const glm::mat4 currentWorld = scene->WorldMatrix(entry.objectId);
        const glm::vec3 curScale(
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(currentWorld[0]))),
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(currentWorld[1]))),
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(currentWorld[2]))));
        glm::mat3 curRotMat(1.0f);
        curRotMat[0] = glm::vec3(currentWorld[0]) / curScale.x;
        curRotMat[1] = glm::vec3(currentWorld[1]) / curScale.y;
        curRotMat[2] = glm::vec3(currentWorld[2]) / curScale.z;
        if (glm::determinant(curRotMat) < 0.0f) curRotMat[0] = -curRotMat[0];
        const glm::quat curRot = glm::normalize(glm::quat_cast(curRotMat));

        const glm::mat4 worldMat =
            glm::translate(glm::mat4(1.0f), objWorldPos) *
            glm::mat4_cast(curRot) *
            glm::scale(glm::mat4(1.0f), curScale);
        scene->SetWorldMatrix(entry.objectId, worldMat);
    }

    bool AddCharacterForObject(const Scene& scene, const GameObject& object)
    {
        if (!scene.IsVisible(object.id) || !object.characterController.has_value() || !object.characterController->enabled)
        {
            return false;
        }
        if (characters.find(object.id) != characters.end())
        {
            return true;
        }

        const CharacterControllerComponent& cc = *object.characterController;
        const glm::mat4 world = scene.WorldMatrix(object.id);
        const glm::vec3 worldPos(world[3]);
        const glm::vec3 worldScale(
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[0]))),
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[1]))),
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[2]))));
        glm::mat3 rotMat(1.0f);
        rotMat[0] = glm::vec3(world[0]) / worldScale.x;
        rotMat[1] = glm::vec3(world[1]) / worldScale.y;
        rotMat[2] = glm::vec3(world[2]) / worldScale.z;
        if (glm::determinant(rotMat) < 0.0f) rotMat[0] = -rotMat[0];
        const glm::quat worldRot = glm::normalize(glm::quat_cast(rotMat));

        const float safeRadius = std::clamp(cc.radius, 0.05f, 5.0f);
        const float minAllowedHeight = safeRadius * 2.0f + 0.02f;
        const float safeHeight = std::max(cc.height, minAllowedHeight);
        const float safeMinHeight = std::clamp(cc.minHeight, minAllowedHeight, safeHeight);
        const float safeSlopeDeg = std::clamp(cc.slopeLimit, 1.0f, 89.0f);

        const JPH::RefConst<JPH::Shape> shape = MakeCharacterCapsuleShape(safeRadius, safeHeight);
        if (shape == nullptr)
        {
            return false;
        }

        JPH::CharacterVirtualSettings settings;
        settings.mUp = JPH::Vec3::sAxisY();
        settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -safeRadius);
        settings.mMaxSlopeAngle = JPH::DegreesToRadians(safeSlopeDeg);
        settings.mEnhancedInternalEdgeRemoval = cc.enhancedInternalEdgeRemoval;
        settings.mShape = shape;
        settings.mMass = std::max(1.0f, cc.mass);
        settings.mMaxStrength = std::max(0.0f, cc.maxPushStrength);
        settings.mCharacterPadding = std::clamp(cc.skinWidth, 0.002f, 0.25f);
        settings.mPredictiveContactDistance = std::max(0.05f, settings.mCharacterPadding * 4.0f);
        settings.mPenetrationRecoverySpeed = 1.0f;
        if (cc.enableInnerBody)
        {
            settings.mInnerBodyShape = shape;
            settings.mInnerBodyLayer = kLayerMoving;
        }

        const glm::vec3 feetWorld = worldPos + worldRot * (cc.center * worldScale);
        JPH::Ref<JPH::CharacterVirtual> cv = new JPH::CharacterVirtual(
            &settings,
            JPH::RVec3(feetWorld.x, feetWorld.y, feetWorld.z),
            JPH::Quat::sIdentity(),
            static_cast<JPH::uint64>(object.id),
            &system);
        cv->SetCharacterVsCharacterCollision(&charVsCharCollision);
        charVsCharCollision.Add(cv.GetPtr());

        CharacterEntry entry;
        entry.objectId = object.id;
        entry.character = cv;
        entry.innerBodyId = cv->GetInnerBodyID();
        entry.worldScale = worldScale;
        entry.worldRotation = worldRot;
        entry.feetOffset = cc.center;
        entry.radius = safeRadius;
        entry.currentHeight = safeHeight;
        entry.minHeight = safeMinHeight;
        entry.slopeLimitDeg = safeSlopeDeg;
        entry.stepOffset = std::max(0.0f, cc.stepOffset);
        entry.stickToFloorDistance = std::max(0.0f, cc.stickToFloorDistance);
        entry.gravityScale = cc.gravityScale;
        entry.useGravity = cc.useGravity;
        entry.enableInnerBody = cc.enableInnerBody;
        entry.layer = cc.layer;
        entry.layerMask = cc.layerMask;

        if (!entry.innerBodyId.IsInvalid())
        {
            const uint32_t rawId = entry.innerBodyId.GetIndexAndSequenceNumber();
            characterInnerBodyIds.insert(rawId);
            bodyIdToObjectId[rawId] = object.id;
        }

        const JPH::DefaultBroadPhaseLayerFilter bpFilter(objectVsBroadPhase, kLayerMoving);
        const JPH::DefaultObjectLayerFilter objFilter(objectPairFilter, kLayerMoving);
        const CharacterBodyFilterImpl bodyFilter(bodyIdToObjectId, bodies, characterInnerBodyIds,
                                                 entry.innerBodyId, entry.layer, entry.layerMask);
        const JPH::ShapeFilter shapeFilter;
        cv->RefreshContacts(bpFilter, objFilter, bodyFilter, shapeFilter, tempAllocator);
        RefreshCharacterCachedState(entry);

        characters.emplace(object.id, std::move(entry));
        return true;
    }

    void ClearBodies()
    {
        ++buildGeneration;
        ClearCharacters();
        ClearJoints();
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

    bool PrepareBodyForObject(const Scene& scene,
                              const GameObject& object,
                              BodyEntry& outEntry,
                              JPH::EActivation& outActivation,
                              const JPH::RefConst<JPH::Shape>& prebuiltShape = nullptr,
                              const glm::vec3& prebuiltBoundsCenter = glm::vec3(0.0f),
                              const BodyType* prebuiltBodyType = nullptr)
    {
        if (!scene.IsVisible(object.id))
        {
            return false;
        }

        // CharacterController owns its own JPH::CharacterVirtual (and optional inner proxy body).
        if (object.characterController.has_value() && object.characterController->enabled)
        {
            return false;
        }

        const bool hasRb = object.rigidBody.has_value() && object.rigidBody->enabled;
        const bool hasCol = object.collider.has_value() && object.collider->enabled;
        if (!hasRb && !hasCol)
        {
            return false;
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
        if (prebuiltBodyType != nullptr)
        {
            rb.bodyType = *prebuiltBodyType;
        }

        const glm::mat4 world = scene.WorldMatrix(object.id);
        const glm::vec3 worldPos(world[3]);
        const glm::vec3 worldScale(
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[0]))),
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[1]))),
            std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[2])))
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

        glm::vec3 meshBoundsCenter = prebuiltBoundsCenter;
        JPH::RefConst<JPH::Shape> shape = prebuiltShape;
        if (shape == nullptr)
        {
            shape = CreateShapeForObject(object, worldScale, assetRoot, assetManager, rb.bodyType, meshBoundsCenter);
        }
        if (shape == nullptr)
        {
            Debug::LogWarning(("PhysicsWorld: invalid shape for " + object.name).c_str());
            return false;
        }
        const glm::vec3 colliderCenter = (hasCol ? object.collider->center : glm::vec3(0.0f)) + meshBoundsCenter;

        const glm::vec3 bodyPos = worldPos + worldRot * (colliderCenter * worldScale);
        const JPH::RVec3 joltPos(bodyPos.x, bodyPos.y, bodyPos.z);
        const JPH::Quat joltRot(worldRot.x, worldRot.y, worldRot.z, worldRot.w);

        JPH::EMotionType motionType = JPH::EMotionType::Static;
        JPH::ObjectLayer joltLayer = kLayerNonMoving;
        JPH::EActivation activation = JPH::EActivation::DontActivate;

        const std::uint32_t colLayer = hasCol ? object.collider->layer : 0u;
        const std::uint32_t colMask = hasCol ? object.collider->layerMask : 0xFFFFFFFFu;
        if (rb.bodyType == BodyType::Dynamic)
        {
            motionType = JPH::EMotionType::Dynamic;
            joltLayer = ResolveJoltObjectLayer(rb.bodyType, colLayer, colMask);
            activation = JPH::EActivation::Activate;
        }
        else if (rb.bodyType == BodyType::Kinematic)
        {
            motionType = JPH::EMotionType::Kinematic;
            joltLayer = ResolveJoltObjectLayer(rb.bodyType, colLayer, colMask);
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
            settings.mMassPropertiesOverride.mMass = std::max(ZealConstants::Physics::MinMass, rb.mass);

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
        else if (hasRb && motionType == JPH::EMotionType::Static && shape->GetType() != JPH::EShapeType::Mesh)
        {
            // Allow Static rigidbodies (e.g. supported Voronoi fracture chunks) to promote cleanly to Dynamic/Kinematic
            settings.mAllowDynamicOrKinematic = true;
            settings.mLinearDamping = rb.linearDamping;
            settings.mAngularDamping = rb.angularDamping;
            settings.mGravityFactor = rb.useGravity ? rb.gravityScale : 0.0f;
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = std::max(ZealConstants::Physics::MinMass, rb.mass);
        }

        JPH::BodyInterface& bodyInterface = system.GetBodyInterface();
        JPH::Body* created = bodyInterface.CreateBody(settings);
        if (created == nullptr)
        {
            Debug::LogWarning(("PhysicsWorld: failed to create body for " + object.name).c_str());
            return false;
        }

        outEntry = BodyEntry{};
        outEntry.objectId = object.id;
        outEntry.bodyId = created->GetID();
        outEntry.bodyType = rb.bodyType;
        outEntry.worldScale = worldScale;
        outEntry.colliderCenter = colliderCenter;
        outEntry.layer = hasCol ? object.collider->layer : 0u;
        outEntry.layerMask = hasCol ? object.collider->layerMask : 0xFFFFFFFFu;
        outEntry.isTrigger = isTrigger;
        outEntry.lastWorldPos = worldPos;
        outEntry.lastWorldRot = worldRot;
        outEntry.mass = std::max(0.001f, rb.mass);
        outEntry.baseGravityFactor = rb.useGravity ? rb.gravityScale : 0.0f;
        outEntry.baseLinearDamping = rb.linearDamping;
        outEntry.baseAngularDamping = rb.angularDamping;
        outEntry.isTimeFrozen = false;
        outEntry.lastTimeScale = 1.0f;
        outActivation = activation;
        return true;
    }

    void AddBodiesBatched(const Scene& scene, const std::vector<const GameObject*>& targets)
    {
        if (targets.empty()) return;

        std::vector<JPH::BodyID> staticBatch;
        std::vector<JPH::BodyID> movingBatch;
        staticBatch.reserve(targets.size());
        movingBatch.reserve(targets.size());

        // Pre-build Jolt collision shapes (especially MeshShape BVHs) in parallel across Zeal::JobSystem.
        // Read-only MeshAsset/FractureHull pointers are resolved on the main thread first so AssetManager
        // is never accessed concurrently.
        struct ShapeWorkItem
        {
            const GameObject* obj = nullptr;
            glm::vec3 worldScale{ 1.0f };
            BodyType bodyType = BodyType::Static;
            const MeshAsset* preloadedMesh = nullptr;
            const std::vector<glm::vec3>* preloadedHull = nullptr;
            bool hasPreloadedBounds = false;
            glm::vec3 boundsMin{ -0.5f };
            glm::vec3 boundsMax{ 0.5f };
            JPH::RefConst<JPH::Shape> shape;
            glm::vec3 meshBoundsCenter{ 0.0f };
        };

        std::vector<ShapeWorkItem> workItems;
        if (!jobSystem.IsSingleThreaded() && targets.size() >= 8)
        {
            workItems.reserve(targets.size());
            for (const GameObject* obj : targets)
            {
                if (!obj || !scene.IsVisible(obj->id)) continue;
                if (obj->characterController.has_value() && obj->characterController->enabled) continue;
                const bool hasRb = obj->rigidBody.has_value() && obj->rigidBody->enabled;
                const bool hasCol = obj->collider.has_value() && obj->collider->enabled;
                if (!hasRb && !hasCol) continue;

                ShapeWorkItem item;
                item.obj = obj;
                item.bodyType = hasRb ? obj->rigidBody->bodyType : BodyType::Static;
                const glm::mat4 world = scene.WorldMatrix(obj->id);
                item.worldScale = glm::vec3(
                    std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[0]))),
                    std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[1]))),
                    std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[2])))
                );

                const ColliderType colType = hasCol ? obj->collider->type : ColliderType::Box;
                if (assetManager != nullptr && !obj->mesh.empty() && obj->mesh != "builtin:cube" &&
                    colType != ColliderType::Sphere && colType != ColliderType::Capsule)
                {
                    if (colType == ColliderType::ConvexHull)
                    {
                        item.preloadedHull = assetManager->FractureHull(obj->mesh);
                        if (item.preloadedHull != nullptr && item.preloadedHull->size() >= 4)
                        {
                            if (const RuntimeSubMeshSlice* slice = assetManager->ResolveRuntimeChunkSlice(obj->mesh))
                            {
                                item.hasPreloadedBounds = true;
                                item.boundsMin = slice->boundsMin;
                                item.boundsMax = slice->boundsMax;
                            }
                            else if (const MeshAsset* rm = assetManager->GetMeshAsset(obj->mesh))
                            {
                                item.hasPreloadedBounds = true;
                                item.boundsMin = rm->boundsMin;
                                item.boundsMax = rm->boundsMax;
                            }
                        }
                    }
                    if (item.preloadedHull == nullptr)
                    {
                        item.preloadedMesh = assetManager->GetMeshAsset(obj->mesh);
                    }
                }
                workItems.push_back(std::move(item));
            }

            if (workItems.size() >= 2)
            {
                Zeal::JobSystem::ParallelFor(workItems.size(), 1, [&](std::size_t idx, std::size_t)
                {
                    ShapeWorkItem& item = workItems[idx];
                    item.shape = CreateShapeForObject(
                        *item.obj,
                        item.worldScale,
                        assetRoot,
                        nullptr,
                        item.bodyType,
                        item.meshBoundsCenter,
                        item.preloadedMesh,
                        item.preloadedHull,
                        item.hasPreloadedBounds,
                        item.boundsMin,
                        item.boundsMax);
                });
            }
        }

        if (!workItems.empty())
        {
            for (const ShapeWorkItem& item : workItems)
            {
                BodyEntry entry;
                JPH::EActivation activation = JPH::EActivation::DontActivate;
                if (!PrepareBodyForObject(scene, *item.obj, entry, activation,
                                          item.shape, item.meshBoundsCenter, &item.bodyType))
                {
                    continue;
                }
                if (activation == JPH::EActivation::Activate)
                {
                    movingBatch.push_back(entry.bodyId);
                }
                else
                {
                    staticBatch.push_back(entry.bodyId);
                }
                bodies[entry.objectId] = entry;
                bodyIdToObjectId[entry.bodyId.GetIndexAndSequenceNumber()] = entry.objectId;
            }
        }
        else
        {
            for (const GameObject* obj : targets)
            {
                if (!obj) continue;
                BodyEntry entry;
                JPH::EActivation activation = JPH::EActivation::DontActivate;
                if (!PrepareBodyForObject(scene, *obj, entry, activation))
                {
                    continue;
                }
                if (activation == JPH::EActivation::Activate)
                {
                    movingBatch.push_back(entry.bodyId);
                }
                else
                {
                    staticBatch.push_back(entry.bodyId);
                }
                bodies[entry.objectId] = entry;
                bodyIdToObjectId[entry.bodyId.GetIndexAndSequenceNumber()] = entry.objectId;
            }
        }

        JPH::BodyInterface& bodyInterface = system.GetBodyInterface();
        if (!staticBatch.empty())
        {
            const JPH::BodyInterface::AddState state =
                bodyInterface.AddBodiesPrepare(staticBatch.data(), static_cast<int>(staticBatch.size()));
            bodyInterface.AddBodiesFinalize(
                staticBatch.data(), static_cast<int>(staticBatch.size()), state, JPH::EActivation::DontActivate);
        }
        if (!movingBatch.empty())
        {
            const JPH::BodyInterface::AddState state =
                bodyInterface.AddBodiesPrepare(movingBatch.data(), static_cast<int>(movingBatch.size()));
            bodyInterface.AddBodiesFinalize(
                movingBatch.data(), static_cast<int>(movingBatch.size()), state, JPH::EActivation::Activate);
        }
    }

    void SyncSceneTopology(const Scene& scene)
    {
        JPH::BodyInterface& bodyInterface = system.GetBodyInterface();

        //Remove bodies whose GameObject was destroyed or disabled during Play
        std::vector<uint32_t> toRemove;
        for (const auto& pair : bodies)
        {
            const GameObject* obj = scene.Find(pair.first);
            const bool hasCharCtrl = obj != nullptr && obj->characterController.has_value() && obj->characterController->enabled;
            const bool alive = obj != nullptr && scene.IsVisible(obj->id) && !hasCharCtrl &&
                ((obj->rigidBody.has_value() && obj->rigidBody->enabled) ||
                    (obj->collider.has_value() && obj->collider->enabled));
            if (!alive)
            {
                toRemove.push_back(pair.first);
            }
        }
        for (std::size_t i = 0; i < toRemove.size(); i++)
        {
            RemoveJointForObject(toRemove[i]);
            // Also remove any joint whose connectedBodyId points to the removed body
            std::vector<uint32_t> dependentJoints;
            for (const auto& jp : joints)
            {
                if (jp.second.connectedBodyId == toRemove[i])
                {
                    dependentJoints.push_back(jp.first);
                }
            }
            for (uint32_t depId : dependentJoints)
            {
                RemoveJointForObject(depId);
            }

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
                std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[0]))),
                std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[1]))),
                std::max(ZealConstants::Physics::MinWorldScale, glm::length(glm::vec3(world[2])))
            );
            glm::mat3 rm(1.0f);
            rm[0] = glm::vec3(world[0]) / ws.x;
            rm[1] = glm::vec3(world[1]) / ws.y;
            rm[2] = glm::vec3(world[2]) / ws.z;
            if (glm::determinant(rm) < 0.0f) rm[0] = -rm[0];
            const glm::quat wRot = glm::normalize(glm::quat_cast(rm));

            const bool movedInScene =
                glm::length(worldPos - entry.lastWorldPos) > 1e-4f ||
                std::abs(glm::dot(wRot, entry.lastWorldRot)) < ZealConstants::Physics::RotationDotThreshold;
            if (movedInScene)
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

        // Add bodies for newly instantiated objects during Play (batched when multiple appear)
        std::vector<const GameObject*> newlyAdded;
        for (std::size_t i = 0; i < scene.objects.size(); i++)
        {
            const GameObject& obj = scene.objects[i];
            if (bodies.find(obj.id) == bodies.end())
            {
                newlyAdded.push_back(&obj);
            }
        }
        if (!newlyAdded.empty())
        {
            AddBodiesBatched(scene, newlyAdded);
        }

        // Sync joints for objects whose joint component was added or removed during Play
        std::vector<uint32_t> staleJoints;
        for (const auto& jp : joints)
        {
            const GameObject* obj = scene.Find(jp.first);
            if (!obj || !obj->joint.has_value() || !obj->joint->enabled || !scene.IsVisible(obj->id))
            {
                staleJoints.push_back(jp.first);
            }
        }
        for (uint32_t id : staleJoints)
        {
            RemoveJointForObject(id);
        }
        for (std::size_t i = 0; i < scene.objects.size(); i++)
        {
            const GameObject& obj = scene.objects[i];
            if (obj.joint.has_value() && obj.joint->enabled && joints.find(obj.id) == joints.end())
            {
                AddJointForObject(scene, obj);
            }
        }

        // Sync CharacterControllers added or removed dynamically during Play
        std::vector<uint32_t> staleCharacters;
        for (const auto& cp : characters)
        {
            const GameObject* obj = scene.Find(cp.first);
            if (!obj || !obj->characterController.has_value() || !obj->characterController->enabled || !scene.IsVisible(obj->id))
            {
                staleCharacters.push_back(cp.first);
            }
        }
        for (uint32_t id : staleCharacters)
        {
            RemoveCharacterForObject(id);
        }
        for (std::size_t i = 0; i < scene.objects.size(); i++)
        {
            const GameObject& obj = scene.objects[i];
            if (obj.characterController.has_value() && obj.characterController->enabled &&
                characters.find(obj.id) == characters.end())
            {
                AddCharacterForObject(scene, obj);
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

void PhysicsWorld::SetAssetManager(AssetManager* assets)
{
    impl->assetManager = assets;
}

void PhysicsWorld::BindScene(Scene* scene)
{
    impl->boundScene = scene;
}

void PhysicsWorld::SetContactHook(ContactHookFn hook, void* userData)
{
    impl->contactHook = hook;
    impl->contactHookUserData = userData;
}

void PhysicsWorld::BuildFromScene(const Scene& scene, const std::filesystem::path& assetRoot)
{
    impl->ClearBodies();
    impl->assetRoot = assetRoot;

    std::vector<const GameObject*> targets;
    targets.reserve(scene.objects.size());
    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        targets.push_back(&scene.objects[i]);
    }
    impl->AddBodiesBatched(scene, targets);

    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        if (scene.objects[i].joint.has_value() && scene.objects[i].joint->enabled)
        {
            impl->AddJointForObject(scene, scene.objects[i]);
        }
    }

    impl->system.OptimizeBroadPhase();

    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        if (scene.objects[i].characterController.has_value() && scene.objects[i].characterController->enabled)
        {
            impl->AddCharacterForObject(scene, scene.objects[i]);
        }
    }
}

void PhysicsWorld::SetSingleThreaded(bool singleThreaded)
{
    impl->jobSystem.SetSingleThreaded(singleThreaded);
}

bool PhysicsWorld::IsSingleThreaded() const
{
    return impl->jobSystem.IsSingleThreaded();
}

int PhysicsWorld::GetMaxConcurrency() const
{
    return impl->jobSystem.GetMaxConcurrency();
}

void PhysicsWorld::Step(Scene& scene, float fixedDeltaTime, ScriptRunner* runner)
{
    if (!std::isfinite(fixedDeltaTime) || fixedDeltaTime <= 0.0f)
    {
        return;
    }

    impl->boundScene = &scene;
    impl->SyncSceneTopology(scene);
    JPH::BodyInterface& bodyInterface = impl->system.GetBodyInterface();

    // Selective Time (v1.2 §12 / DEC02): synchronize per-body timeChannel * timeScale before commands & step
    constexpr float kFreezeScaleThreshold = 0.02f;
    for (auto& pair : impl->bodies)
    {
        BodyEntry& entry = pair.second;
        if (entry.bodyType != BodyType::Dynamic) continue;
        const GameObject* obj = scene.Find(entry.objectId);
        if (!obj) continue;

        const float s = std::max(0.0f, Time::EffectiveScale(obj->timeChannel, obj->timeScale));
        if (s <= kFreezeScaleThreshold)
        {
            if (!entry.isTimeFrozen)
            {
                const float invPrev = (entry.lastTimeScale > kFreezeScaleThreshold) ? (1.0f / entry.lastTimeScale) : 1.0f;
                const JPH::Vec3 jv = bodyInterface.GetLinearVelocity(entry.bodyId);
                const JPH::Vec3 jw = bodyInterface.GetAngularVelocity(entry.bodyId);
                entry.logicalLinearVel = glm::vec3(jv.GetX(), jv.GetY(), jv.GetZ()) * invPrev;
                entry.logicalAngularVel = glm::vec3(jw.GetX(), jw.GetY(), jw.GetZ()) * invPrev;
                bodyInterface.SetLinearAndAngularVelocity(entry.bodyId, JPH::Vec3::sZero(), JPH::Vec3::sZero());
                bodyInterface.SetMotionType(entry.bodyId, JPH::EMotionType::Kinematic, JPH::EActivation::DontActivate);
                entry.isTimeFrozen = true;
                entry.lastTimeScale = 0.0f;
            }
        }
        else
        {
            if (entry.isTimeFrozen)
            {
                entry.isTimeFrozen = false;
                bodyInterface.SetMotionType(entry.bodyId, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
                entry.logicalLinearVel += entry.storedFrozenImpulse / std::max(0.001f, entry.mass);
                entry.storedFrozenImpulse = glm::vec3(0.0f);

                const glm::vec3 jv = entry.logicalLinearVel * s;
                const glm::vec3 jw = entry.logicalAngularVel * s;
                bodyInterface.SetLinearAndAngularVelocity(
                    entry.bodyId, JPH::Vec3(jv.x, jv.y, jv.z), JPH::Vec3(jw.x, jw.y, jw.z));
                bodyInterface.SetGravityFactor(entry.bodyId, entry.baseGravityFactor * s * s);
                {
                    JPH::BodyLockWrite lock(impl->system.GetBodyLockInterface(), entry.bodyId);
                    if (lock.Succeeded() && lock.GetBody().GetMotionProperties())
                    {
                        lock.GetBody().GetMotionProperties()->SetLinearDamping(entry.baseLinearDamping * s);
                        lock.GetBody().GetMotionProperties()->SetAngularDamping(entry.baseAngularDamping * s);
                    }
                }
                entry.lastTimeScale = s;
            }
            else if (std::fabs(s - entry.lastTimeScale) > 1e-4f)
            {
                const float invPrev = (entry.lastTimeScale > kFreezeScaleThreshold) ? (1.0f / entry.lastTimeScale) : 1.0f;
                const JPH::Vec3 curV = bodyInterface.GetLinearVelocity(entry.bodyId);
                const JPH::Vec3 curW = bodyInterface.GetAngularVelocity(entry.bodyId);
                entry.logicalLinearVel = glm::vec3(curV.GetX(), curV.GetY(), curV.GetZ()) * invPrev;
                entry.logicalAngularVel = glm::vec3(curW.GetX(), curW.GetY(), curW.GetZ()) * invPrev;

                const glm::vec3 jv = entry.logicalLinearVel * s;
                const glm::vec3 jw = entry.logicalAngularVel * s;
                bodyInterface.SetLinearAndAngularVelocity(
                    entry.bodyId, JPH::Vec3(jv.x, jv.y, jv.z), JPH::Vec3(jw.x, jw.y, jw.z));
                bodyInterface.SetGravityFactor(entry.bodyId, entry.baseGravityFactor * s * s);
                {
                    JPH::BodyLockWrite lock(impl->system.GetBodyLockInterface(), entry.bodyId);
                    if (lock.Succeeded() && lock.GetBody().GetMotionProperties())
                    {
                        lock.GetBody().GetMotionProperties()->SetLinearDamping(entry.baseLinearDamping * s);
                        lock.GetBody().GetMotionProperties()->SetAngularDamping(entry.baseAngularDamping * s);
                    }
                }
                bodyInterface.ActivateBody(entry.bodyId);
                entry.lastTimeScale = s;
            }
        }
    }

    // Flush queued physics commands on the physics boundary before stepping Jolt
    for (std::size_t i = 0; i < impl->commandQueue.size(); i++)
    {
        const PhysicsCommand& cmd = impl->commandQueue[i];
        const auto it = impl->bodies.find(cmd.objectId);
        if (it == impl->bodies.end())
        {
            continue;
        }

        BodyEntry& entry = it->second;
        const JPH::Vec3 v(cmd.value.x, cmd.value.y, cmd.value.z);
        const float ts = entry.lastTimeScale;

        switch (cmd.kind)
        {
        case PhysicsCommandKind::AddForce:
            if (entry.bodyType == BodyType::Dynamic)
            {
                if (entry.isTimeFrozen)
                {
                    entry.storedFrozenImpulse += glm::vec3(cmd.value.x, cmd.value.y, cmd.value.z) * fixedDeltaTime;
                }
                else
                {
                    bodyInterface.AddForce(entry.bodyId, v * (ts * ts));
                    bodyInterface.ActivateBody(entry.bodyId);
                }
            }
            break;
        case PhysicsCommandKind::AddImpulse:
            if (entry.bodyType == BodyType::Dynamic)
            {
                if (entry.isTimeFrozen)
                {
                    entry.storedFrozenImpulse += glm::vec3(cmd.value.x, cmd.value.y, cmd.value.z);
                }
                else
                {
                    bodyInterface.AddImpulse(entry.bodyId, v * ts);
                    bodyInterface.ActivateBody(entry.bodyId);
                }
            }
            break;
        case PhysicsCommandKind::SetVelocity:
            if (entry.bodyType == BodyType::Dynamic)
            {
                entry.logicalLinearVel = glm::vec3(cmd.value.x, cmd.value.y, cmd.value.z);
                if (!entry.isTimeFrozen)
                {
                    bodyInterface.SetLinearVelocity(entry.bodyId, v * ts);
                    bodyInterface.ActivateBody(entry.bodyId);
                }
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

    // Check breakable joints (applied constraint force = |lambdaPosition| / fixedDeltaTime)
    std::vector<JointBreakEvent> brokenJoints;
    for (auto& jp : impl->joints)
    {
        JointEntry& je = jp.second;
        if (je.broken || je.breakForce <= 0.0f || je.constraint == nullptr) continue;

        float impulseMag = 0.0f;
        switch (je.type)
        {
        case JointType::Fixed:
            impulseMag = static_cast<const JPH::FixedConstraint*>(je.constraint.GetPtr())->GetTotalLambdaPosition().Length();
            break;
        case JointType::Hinge:
            impulseMag = static_cast<const JPH::HingeConstraint*>(je.constraint.GetPtr())->GetTotalLambdaPosition().Length();
            break;
        case JointType::Slider:
        {
            const auto* sc = static_cast<const JPH::SliderConstraint*>(je.constraint.GetPtr());
            const auto lam = sc->GetTotalLambdaPosition();
            const float lim = sc->GetTotalLambdaPositionLimits();
            impulseMag = std::sqrt(lam[0] * lam[0] + lam[1] * lam[1] + lim * lim);
            break;
        }
        case JointType::Distance:
            impulseMag = std::fabs(static_cast<const JPH::DistanceConstraint*>(je.constraint.GetPtr())->GetTotalLambdaPosition());
            break;
        case JointType::Cone:
            impulseMag = static_cast<const JPH::ConeConstraint*>(je.constraint.GetPtr())->GetTotalLambdaPosition().Length();
            break;
        }
        const float appliedForce = impulseMag / fixedDeltaTime;
        if (appliedForce > je.breakForce)
        {
            je.broken = true;
            impl->system.RemoveConstraint(je.constraint);
            je.constraint = nullptr;
            if (!je.collideConnected && je.connectedBodyId != 0)
            {
                impl->disabledCollisionPairs.erase(MakeBodyPairKey(je.objectId, je.connectedBodyId));
            }
            brokenJoints.push_back({ je.objectId, je.connectedBodyId, appliedForce });
        }
    }

    // Sync Dynamic and Kinematic body transforms back to the Scene
    for (auto& pair : impl->bodies)
    {
        BodyEntry& entry = pair.second;
        if (entry.bodyType == BodyType::Static || entry.isTimeFrozen)
        {
            continue;
        }
        if (entry.bodyType == BodyType::Dynamic && !bodyInterface.IsActive(entry.bodyId))
        {
            continue; // Sleeping Jolt body: skip transform write-back & scene cache invalidation
        }
        if (scene.Find(entry.objectId) == nullptr)
        {
            continue;
        }

        if (entry.bodyType == BodyType::Dynamic && entry.lastTimeScale > kFreezeScaleThreshold)
        {
            const float invS = 1.0f / entry.lastTimeScale;
            const JPH::Vec3 jv = bodyInterface.GetLinearVelocity(entry.bodyId);
            const JPH::Vec3 jw = bodyInterface.GetAngularVelocity(entry.bodyId);
            entry.logicalLinearVel = glm::vec3(jv.GetX(), jv.GetY(), jv.GetZ()) * invS;
            entry.logicalAngularVel = glm::vec3(jw.GetX(), jw.GetY(), jw.GetZ()) * invS;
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

    // Step CharacterVirtual controllers that were not explicitly moved by a script this tick,
    // keeping passive characters grounded on moving platforms and affected by gravity.
    for (auto& pair : impl->characters)
    {
        CharacterEntry& entry = pair.second;
        if (entry.character == nullptr) continue;

        if (entry.steppedManuallyThisTick)
        {
            entry.steppedManuallyThisTick = false;
            entry.character->UpdateGroundVelocity();
            impl->RefreshCharacterCachedState(entry);
            impl->SyncCharacterTransformToScene(entry, &scene);
            continue;
        }

        const GameObject* obj = scene.Find(entry.objectId);
        const float timeScale = obj ? std::max(0.0f, Time::EffectiveScale(obj->timeChannel, obj->timeScale)) : 1.0f;
        const float charDt = fixedDeltaTime * timeScale;
        if (charDt <= 1e-6f) continue;

        entry.character->UpdateGroundVelocity();
        JPH::Vec3 currentVel = entry.character->GetLinearVelocity();
        const JPH::Vec3 gravity = impl->system.GetGravity() * entry.gravityScale;
        const bool onGround = (entry.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround);
        if (onGround)
        {
            const JPH::Vec3 groundVel = entry.character->GetGroundVelocity();
            if (currentVel.GetY() <= groundVel.GetY() + 0.05f)
            {
                currentVel = groundVel;
            }
            else if (entry.useGravity)
            {
                currentVel += gravity * charDt;
            }
        }
        else if (entry.useGravity)
        {
            currentVel += gravity * charDt;
        }

        entry.character->SetLinearVelocity(currentVel);

        JPH::CharacterVirtual::ExtendedUpdateSettings extSettings;
        const bool rising = (currentVel.GetY() > 0.1f && !onGround) ||
                            (onGround && currentVel.GetY() > entry.character->GetGroundVelocity().GetY() + 0.1f);
        extSettings.mStickToFloorStepDown = rising
            ? JPH::Vec3::sZero()
            : JPH::Vec3(0.0f, -entry.stickToFloorDistance, 0.0f);
        extSettings.mWalkStairsStepUp = JPH::Vec3(0.0f, entry.stepOffset, 0.0f);

        const JPH::DefaultBroadPhaseLayerFilter bpFilter(impl->objectVsBroadPhase, kLayerMoving);
        const JPH::DefaultObjectLayerFilter objFilter(impl->objectPairFilter, kLayerMoving);
        const CharacterBodyFilterImpl bodyFilter(impl->bodyIdToObjectId, impl->bodies, impl->characterInnerBodyIds,
                                                 entry.innerBodyId, entry.layer, entry.layerMask);
        const JPH::ShapeFilter shapeFilter;

        entry.character->ExtendedUpdate(charDt, gravity, extSettings, bpFilter, objFilter, bodyFilter, shapeFilter, impl->tempAllocator);
        impl->RefreshCharacterCachedState(entry);
        impl->SyncCharacterTransformToScene(entry, &scene);
    }

    //Dispatch queued contact or trigger callbacks on main thread.
    std::vector<ContactEvent> events;
    {
        std::lock_guard<std::mutex> lock(impl->eventMutex);
        events.swap(impl->pendingEvents);
    }

    // Invoke optional internal contact hook (e.g. DestructionWorld automatic impact triggers)
    if (impl->contactHook != nullptr && !events.empty())
    {
        for (const ContactEvent& ev : events)
        {
            if (ev.kind != ContactEventKind::CollisionEnter || ev.isTrigger) continue;
            CollisionContact contactA{};
            contactA.otherObjectId = ev.objectB;
            contactA.point = ev.point;
            contactA.normal = ev.normalAB * -1.0f;
            contactA.penetrationDepth = ev.penetrationDepth;
            contactA.impulse = ev.impulse;
            contactA.relativeVelocity = ev.relativeVelocityAB;
            contactA.isTrigger = false;
            impl->contactHook(ev.objectA, ev.objectB, contactA, impl->contactHookUserData);
        }
    }

    ScriptRunner* activeRunner = (runner != nullptr) ? runner : ScriptRunner::Active();
    if (activeRunner != nullptr && (!events.empty() || !brokenJoints.empty()))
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

        auto notify = [&](uint32_t targetId, uint32_t otherId, const ContactEvent& ev, bool isFirstBody) -> bool {
            if (impl->buildGeneration != stepBuildGen || activeRunner->Generation() != stepRunnerGen)
            {
                return false;
            }
            if (scene.Find(targetId) == nullptr || scene.Find(otherId) == nullptr)
            {
                return true;
            }
            CollisionContact contact{};
            contact.otherObjectId = otherId;
            contact.point = ev.point;
            // Jolt mWorldSpaceNormal points from body1 -> body2; surface normal acting on body1 is -normalAB.
            contact.normal = isFirstBody ? (ev.normalAB * -1.0f) : ev.normalAB;
            contact.penetrationDepth = ev.penetrationDepth;
            contact.impulse = ev.impulse;
            contact.relativeVelocity = isFirstBody ? ev.relativeVelocityAB : (ev.relativeVelocityAB * -1.0f);
            contact.isTrigger = ev.isTrigger;

            struct ScopedCurrentCollision {
                bool prevHas;
                CollisionContact prevVal;
                explicit ScopedCurrentCollision(const CollisionContact& c)
                    : prevHas(g_hasCurrentCollision), prevVal(g_currentCollision) {
                    g_hasCurrentCollision = true;
                    g_currentCollision = c;
                }
                ~ScopedCurrentCollision() {
                    g_hasCurrentCollision = prevHas;
                    g_currentCollision = prevVal;
                }
            } collisionScope(contact);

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
                switch (ev.kind)
                {
                case ContactEventKind::CollisionEnter:
                    comp->OnCollisionEnter(otherHandle);
                    comp->OnEvent("Physics.CollisionEnter", &contact);
                    break;
                case ContactEventKind::CollisionStay:
                    comp->OnCollisionStay(otherHandle);
                    comp->OnEvent("Physics.CollisionStay", &contact);
                    break;
                case ContactEventKind::CollisionExit:
                    comp->OnCollisionExit(otherHandle);
                    comp->OnEvent("Physics.CollisionExit", &contact);
                    break;
                case ContactEventKind::TriggerEnter:
                    comp->OnTriggerEnter(otherHandle);
                    break;
                case ContactEventKind::TriggerStay:
                    comp->OnTriggerStay(otherHandle);
                    break;
                case ContactEventKind::TriggerExit:
                    comp->OnTriggerExit(otherHandle);
                    break;
                }
            }
            return impl->buildGeneration == stepBuildGen && activeRunner->Generation() == stepRunnerGen;
        };

        for (std::size_t i = 0; i < events.size(); i++)
        {
            if (!notify(events[i].objectA, events[i].objectB, events[i], true)) break;
            if (!notify(events[i].objectB, events[i].objectA, events[i], false)) break;
        }

        for (const JointBreakEvent& jb : brokenJoints)
        {
            if (impl->buildGeneration != stepBuildGen || activeRunner->Generation() != stepRunnerGen) break;
            const std::vector<Component*> comps = activeRunner->GetComponents(jb.objectId);
            for (Component* comp : comps)
            {
                if (comp && comp->IsEnabled())
                {
                    comp->OnEvent("Physics.JointBreak", &jb);
                }
            }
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

std::size_t PhysicsWorld::JointCount() const
{
    std::size_t active = 0;
    for (const auto& jp : impl->joints)
    {
        if (!jp.second.broken && jp.second.constraint != nullptr) ++active;
    }
    return active;
}

std::size_t PhysicsWorld::CharacterCount() const
{
    return impl->characters.size();
}

bool PhysicsWorld::HasCharacter(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return it != impl->characters.end() && it->second.character != nullptr;
}

bool PhysicsWorld::MoveCharacter(uint32_t objectId, const Vector3& displacement, float deltaTime, Scene* scene)
{
    if (!std::isfinite(deltaTime) || deltaTime <= 1e-6f)
    {
        return false;
    }
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr)
    {
        return false;
    }

    CharacterEntry& entry = it->second;
    const JPH::Vec3 moveVel(displacement.x / deltaTime, displacement.y / deltaTime, displacement.z / deltaTime);
    const JPH::Vec3 gravity = impl->system.GetGravity() * entry.gravityScale;
    entry.character->SetLinearVelocity(moveVel);

    const JPH::DefaultBroadPhaseLayerFilter bpFilter(impl->objectVsBroadPhase, kLayerMoving);
    const JPH::DefaultObjectLayerFilter objFilter(impl->objectPairFilter, kLayerMoving);
    const CharacterBodyFilterImpl bodyFilter(impl->bodyIdToObjectId, impl->bodies, impl->characterInnerBodyIds,
                                             entry.innerBodyId, entry.layer, entry.layerMask);
    const JPH::ShapeFilter shapeFilter;

    entry.character->Update(deltaTime, gravity, bpFilter, objFilter, bodyFilter, shapeFilter, impl->tempAllocator);
    entry.steppedManuallyThisTick = true;
    impl->RefreshCharacterCachedState(entry);
    impl->SyncCharacterTransformToScene(entry, scene != nullptr ? scene : impl->boundScene);
    return true;
}

bool PhysicsWorld::MoveAndSlideCharacter(uint32_t objectId, const Vector3& velocity, float deltaTime, Scene* scene)
{
    if (!std::isfinite(deltaTime) || deltaTime <= 1e-6f)
    {
        return false;
    }
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr)
    {
        return false;
    }

    CharacterEntry& entry = it->second;
    entry.character->UpdateGroundVelocity();

    const JPH::Vec3 gravity = impl->system.GetGravity() * entry.gravityScale;
    const bool onGround = (entry.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround);
    const JPH::Vec3 groundVel = onGround ? entry.character->GetGroundVelocity() : JPH::Vec3::sZero();

    JPH::Vec3 desiredVel(velocity.x, velocity.y, velocity.z);
    if (onGround)
    {
        // Inherit moving platform velocity while preserving explicit jump velocity.
        desiredVel += JPH::Vec3(groundVel.GetX(), 0.0f, groundVel.GetZ());
        if (desiredVel.GetY() <= 0.05f)
        {
            desiredVel.SetY(std::min(desiredVel.GetY(), 0.0f) + groundVel.GetY());
        }
        else if (groundVel.GetY() > 0.0f)
        {
            desiredVel.SetY(desiredVel.GetY() + groundVel.GetY());
        }
    }

    entry.character->SetLinearVelocity(desiredVel);

    JPH::CharacterVirtual::ExtendedUpdateSettings extSettings;
    const bool rising = (velocity.y > 0.1f);
    extSettings.mStickToFloorStepDown = rising
        ? JPH::Vec3::sZero()
        : JPH::Vec3(0.0f, -entry.stickToFloorDistance, 0.0f);
    extSettings.mWalkStairsStepUp = JPH::Vec3(0.0f, entry.stepOffset, 0.0f);

    const JPH::DefaultBroadPhaseLayerFilter bpFilter(impl->objectVsBroadPhase, kLayerMoving);
    const JPH::DefaultObjectLayerFilter objFilter(impl->objectPairFilter, kLayerMoving);
    const CharacterBodyFilterImpl bodyFilter(impl->bodyIdToObjectId, impl->bodies, impl->characterInnerBodyIds,
                                             entry.innerBodyId, entry.layer, entry.layerMask);
    const JPH::ShapeFilter shapeFilter;

    entry.character->ExtendedUpdate(deltaTime, gravity, extSettings, bpFilter, objFilter, bodyFilter, shapeFilter, impl->tempAllocator);
    entry.steppedManuallyThisTick = true;
    impl->RefreshCharacterCachedState(entry);
    impl->SyncCharacterTransformToScene(entry, scene != nullptr ? scene : impl->boundScene);
    return true;
}

void PhysicsWorld::SetCharacterVelocity(uint32_t objectId, const Vector3& velocity)
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return;
    it->second.character->SetLinearVelocity(JPH::Vec3(velocity.x, velocity.y, velocity.z));
    it->second.cachedState.velocity = velocity;
}

Vector3 PhysicsWorld::GetCharacterVelocity(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return Vector3{};
    const JPH::Vec3 v = it->second.character->GetLinearVelocity();
    return Vector3(v.GetX(), v.GetY(), v.GetZ());
}

void PhysicsWorld::AddCharacterImpulse(uint32_t objectId, const Vector3& impulse)
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return;
    const JPH::Vec3 cur = it->second.character->GetLinearVelocity();
    const JPH::Vec3 next = cur + JPH::Vec3(impulse.x, impulse.y, impulse.z);
    it->second.character->SetLinearVelocity(next);
    it->second.cachedState.velocity = Vector3(next.GetX(), next.GetY(), next.GetZ());
}

void PhysicsWorld::TeleportCharacter(uint32_t objectId, const Vector3& worldFeetPosition, Scene* scene)
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return;

    CharacterEntry& entry = it->second;
    entry.character->SetPosition(JPH::RVec3(worldFeetPosition.x, worldFeetPosition.y, worldFeetPosition.z));

    const JPH::DefaultBroadPhaseLayerFilter bpFilter(impl->objectVsBroadPhase, kLayerMoving);
    const JPH::DefaultObjectLayerFilter objFilter(impl->objectPairFilter, kLayerMoving);
    const CharacterBodyFilterImpl bodyFilter(impl->bodyIdToObjectId, impl->bodies, impl->characterInnerBodyIds,
                                             entry.innerBodyId, entry.layer, entry.layerMask);
    const JPH::ShapeFilter shapeFilter;
    entry.character->RefreshContacts(bpFilter, objFilter, bodyFilter, shapeFilter, impl->tempAllocator);
    impl->RefreshCharacterCachedState(entry);
    impl->SyncCharacterTransformToScene(entry, scene != nullptr ? scene : impl->boundScene);
}

bool PhysicsWorld::SetCharacterHeight(uint32_t objectId, float newHeight, bool checkClearance)
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return false;

    CharacterEntry& entry = it->second;
    const float minAllowed = std::max(entry.minHeight, entry.radius * 2.0f + 0.02f);
    const float targetH = std::max(newHeight, minAllowed);
    if (std::fabs(targetH - entry.currentHeight) <= 1e-4f)
    {
        return true;
    }

    const JPH::RefConst<JPH::Shape> newShape = MakeCharacterCapsuleShape(entry.radius, targetH);
    if (newShape == nullptr) return false;

    const JPH::DefaultBroadPhaseLayerFilter bpFilter(impl->objectVsBroadPhase, kLayerMoving);
    const JPH::DefaultObjectLayerFilter objFilter(impl->objectPairFilter, kLayerMoving);
    const CharacterBodyFilterImpl bodyFilter(impl->bodyIdToObjectId, impl->bodies, impl->characterInnerBodyIds,
                                             entry.innerBodyId, entry.layer, entry.layerMask);
    const JPH::ShapeFilter shapeFilter;

    const float maxPenetration = (checkClearance && targetH > entry.currentHeight)
        ? 0.02f
        : FLT_MAX;
    if (!entry.character->SetShape(newShape, maxPenetration, bpFilter, objFilter, bodyFilter, shapeFilter, impl->tempAllocator))
    {
        return false;
    }

    if (entry.enableInnerBody && !entry.innerBodyId.IsInvalid())
    {
        entry.character->SetInnerBodyShape(newShape);
    }
    entry.currentHeight = targetH;
    entry.character->RefreshContacts(bpFilter, objFilter, bodyFilter, shapeFilter, impl->tempAllocator);
    impl->RefreshCharacterCachedState(entry);
    return true;
}

float PhysicsWorld::GetCharacterHeight(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return 0.0f;
    return it->second.currentHeight;
}

bool PhysicsWorld::CanStandUpCharacter(uint32_t objectId, float targetHeight) const
{
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return false;

    const CharacterEntry& entry = it->second;
    const float minAllowed = std::max(entry.minHeight, entry.radius * 2.0f + 0.02f);
    const float clampedH = std::max(targetHeight, minAllowed);
    if (clampedH <= entry.currentHeight + 1e-4f)
    {
        return true;
    }

    const JPH::RefConst<JPH::Shape> candidateShape = MakeCharacterCapsuleShape(entry.radius, clampedH);
    if (candidateShape == nullptr) return false;

    const JPH::DefaultBroadPhaseLayerFilter bpFilter(impl->objectVsBroadPhase, kLayerMoving);
    const JPH::DefaultObjectLayerFilter objFilter(impl->objectPairFilter, kLayerMoving);
    const CharacterBodyFilterImpl bodyFilter(impl->bodyIdToObjectId, impl->bodies, impl->characterInnerBodyIds,
                                             entry.innerBodyId, entry.layer, entry.layerMask);
    const JPH::ShapeFilter shapeFilter;

    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const JPH::RVec3 pos = entry.character->GetPosition();
    entry.character->CheckCollision(
        pos, entry.character->GetRotation(), JPH::Vec3::sAxisY(), 0.0f,
        candidateShape, pos, collector, bpFilter, objFilter, bodyFilter, shapeFilter);
    for (const JPH::CollideShapeResult& hit : collector.mHits)
    {
        if (hit.mPenetrationDepth > 0.02f)
        {
            return false;
        }
    }
    return true;
}

bool PhysicsWorld::IsCharacterGrounded(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return it != impl->characters.end() && it->second.cachedState.isGrounded;
}

bool PhysicsWorld::IsCharacterOnWall(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return it != impl->characters.end() && it->second.cachedState.isOnWall;
}

bool PhysicsWorld::IsCharacterOnCeiling(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return it != impl->characters.end() && it->second.cachedState.isOnCeiling;
}

Vector3 PhysicsWorld::GetCharacterGroundNormal(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return (it != impl->characters.end()) ? it->second.cachedState.groundNormal : Vector3(0.0f, 1.0f, 0.0f);
}

Vector3 PhysicsWorld::GetCharacterWallNormal(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return (it != impl->characters.end()) ? it->second.cachedState.wallNormal : Vector3{};
}

Vector3 PhysicsWorld::GetCharacterCeilingNormal(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return (it != impl->characters.end()) ? it->second.cachedState.ceilingNormal : Vector3{};
}

Vector3 PhysicsWorld::GetCharacterGroundVelocity(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return (it != impl->characters.end()) ? it->second.cachedState.groundVelocity : Vector3{};
}

CharacterState PhysicsWorld::GetCharacterState(uint32_t objectId) const
{
    const auto it = impl->characters.find(objectId);
    return (it != impl->characters.end()) ? it->second.cachedState : CharacterState{};
}

std::size_t PhysicsWorld::GetCharacterContactsNonAlloc(uint32_t objectId,
    CharacterContactInfo* outContacts, std::size_t maxContacts) const
{
    if (outContacts == nullptr || maxContacts == 0) return 0u;
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return 0u;

    std::size_t written = 0;
    for (const JPH::CharacterVirtual::Contact& c : it->second.character->GetActiveContacts())
    {
        if (!c.mHadCollision || c.mWasDiscarded) continue;
        if (written >= maxContacts) break;
        CharacterContactInfo& dst = outContacts[written++];
        dst.otherObjectId = static_cast<uint32_t>(c.mUserData);
        dst.point = Vector3(static_cast<float>(c.mPosition.GetX()),
                            static_cast<float>(c.mPosition.GetY()),
                            static_cast<float>(c.mPosition.GetZ()));
        dst.normal = Vector3(c.mContactNormal.GetX(), c.mContactNormal.GetY(), c.mContactNormal.GetZ());
        dst.surfaceNormal = Vector3(c.mSurfaceNormal.GetX(), c.mSurfaceNormal.GetY(), c.mSurfaceNormal.GetZ());
        dst.velocity = Vector3(c.mLinearVelocity.GetX(), c.mLinearVelocity.GetY(), c.mLinearVelocity.GetZ());
        dst.distance = c.mDistance;
        dst.isSensor = c.mIsSensorB;
    }
    return written;
}

bool PhysicsWorld::DetectCharacterLedge(uint32_t objectId, const Vector3& forwardDir,
    float reachDistance, float minLedgeHeight, float maxLedgeHeight,
    CharacterLedgeInfo& outLedge) const
{
    outLedge = CharacterLedgeInfo{};
    const auto it = impl->characters.find(objectId);
    if (it == impl->characters.end() || it->second.character == nullptr) return false;

    const CharacterEntry& entry = it->second;
    const glm::vec3 flatFwd = SafeNormalize(glm::vec3(forwardDir.x, 0.0f, forwardDir.z), glm::vec3(0.0f));
    if (glm::dot(flatFwd, flatFwd) < 0.5f) return false;

    const float reach = std::max(0.15f, reachDistance);
    const float minH = std::max(0.2f, minLedgeHeight);
    const float maxH = std::max(minH + 0.1f, maxLedgeHeight);
    const Vector3 feet = entry.cachedState.position;

    // 1. Cast forward at mid-ledge height to detect the wall face in front of the character.
    const float wallProbeY = feet.y + std::clamp((minH + maxH) * 0.5f, minH, maxH - 0.05f);
    const Vector3 wallOrigin(feet.x, wallProbeY, feet.z);
    const Vector3 fwdVec(flatFwd.x, 0.0f, flatFwd.z);
    RaycastHit wallHit;
    if (!Raycast(wallOrigin, fwdVec, entry.radius + reach, wallHit, entry.layerMask, true, objectId))
    {
        // Retry slightly lower in case the ledge is near minLedgeHeight.
        const Vector3 lowOrigin(feet.x, feet.y + minH, feet.z);
        if (!Raycast(lowOrigin, fwdVec, entry.radius + reach, wallHit, entry.layerMask, true, objectId))
        {
            return false;
        }
    }

    // Must be a vertical/climbable wall surface (not a floor or ceiling).
    if (std::fabs(wallHit.normal.y) > 0.35f)
    {
        return false;
    }

    const glm::vec3 wallNormFlat = SafeNormalize(glm::vec3(wallHit.normal.x, 0.0f, wallHit.normal.z), -flatFwd);

    // 2. Probe downward just inside the ledge top from maxLedgeHeight to minLedgeHeight.
    const float inset = std::max(0.12f, entry.radius * 0.5f);
    const Vector3 topProbeOrigin(
        wallHit.point.x - wallNormFlat.x * inset,
        feet.y + maxH + 0.10f,
        wallHit.point.z - wallNormFlat.z * inset);
    const float downDist = (maxH - minH) + 0.25f;
    RaycastHit topHit;
    if (!Raycast(topProbeOrigin, Vector3(0.0f, -1.0f, 0.0f), downDist, topHit, entry.layerMask, true, objectId))
    {
        return false;
    }

    const float ledgeH = topHit.point.y - feet.y;
    const float cosMaxSlope = entry.character->GetCosMaxSlopeAngle();
    if (ledgeH < minH - 0.05f || ledgeH > maxH + 0.05f || topHit.normal.y < cosMaxSlope)
    {
        return false;
    }

    // 3. Verify open clearance above the ledge edge so the character isn't grabbing into a low ceiling.
    const Vector3 clearanceOrigin(topHit.point.x, topHit.point.y + 0.15f, topHit.point.z);
    RaycastHit ceilingHit;
    const float neededClearance = std::max(0.5f, entry.minHeight - 0.15f);
    if (Raycast(clearanceOrigin, Vector3(0.0f, 1.0f, 0.0f), neededClearance, ceilingHit, entry.layerMask, true, objectId))
    {
        return false;
    }

    outLedge.detected = true;
    outLedge.ledgePoint = Vector3(wallHit.point.x, topHit.point.y, wallHit.point.z);
    outLedge.wallNormal = wallHit.normal;
    outLedge.topNormal = topHit.normal;
    outLedge.ledgeHeight = ledgeH;
    outLedge.wallObjectId = wallHit.objectId;
    return true;
}

void PhysicsWorld::BreakJoint(uint32_t objectId)
{
    const auto it = impl->joints.find(objectId);
    if (it == impl->joints.end() || it->second.broken) return;
    if (it->second.constraint != nullptr)
    {
        impl->system.RemoveConstraint(it->second.constraint);
        it->second.constraint = nullptr;
    }
    if (!it->second.collideConnected && it->second.connectedBodyId != 0)
    {
        impl->disabledCollisionPairs.erase(MakeBodyPairKey(objectId, it->second.connectedBodyId));
    }
    it->second.broken = true;
}

void PhysicsWorld::SetJointMotor(uint32_t objectId, bool enabled, float targetVelocity, float maxForce)
{
    const auto it = impl->joints.find(objectId);
    if (it == impl->joints.end() || it->second.broken || it->second.constraint == nullptr) return;

    if (it->second.type == JointType::Hinge)
    {
        auto* hinge = static_cast<JPH::HingeConstraint*>(it->second.constraint.GetPtr());
        hinge->GetMotorSettings().SetTorqueLimit(std::max(0.0f, maxForce));
        hinge->SetMotorState(enabled ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
        hinge->SetTargetAngularVelocity(targetVelocity);
    }
    else if (it->second.type == JointType::Slider)
    {
        auto* slider = static_cast<JPH::SliderConstraint*>(it->second.constraint.GetPtr());
        slider->GetMotorSettings().SetForceLimit(std::max(0.0f, maxForce));
        slider->SetMotorState(enabled ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
        slider->SetTargetVelocity(targetVelocity);
    }

    const auto bodyIt = impl->bodies.find(objectId);
    if (bodyIt != impl->bodies.end())
    {
        impl->system.GetBodyInterface().ActivateBody(bodyIt->second.bodyId);
    }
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

Vector3 PhysicsWorld::GetLogicalVelocity(uint32_t objectId) const
{
    const auto it = impl->bodies.find(objectId);
    if (it == impl->bodies.end())
    {
        return {};
    }
    if (it->second.isTimeFrozen || it->second.lastTimeScale != 1.0f)
    {
        return Vector3(it->second.logicalLinearVel.x, it->second.logicalLinearVel.y, it->second.logicalLinearVel.z);
    }
    const JPH::Vec3 v = impl->system.GetBodyInterface().GetLinearVelocity(it->second.bodyId);
    return Vector3(v.GetX(), v.GetY(), v.GetZ());
}

bool PhysicsWorld::IsTimeFrozen(uint32_t objectId) const
{
    const auto it = impl->bodies.find(objectId);
    return (it != impl->bodies.end()) && it->second.isTimeFrozen;
}

void PhysicsWorld::SetBodyMotionType(uint32_t objectId, BodyType type)
{
    const auto it = impl->bodies.find(objectId);
    if (it == impl->bodies.end()) return;
    BodyEntry& entry = it->second;
    if (entry.bodyType == type) return;

    if (type != BodyType::Static)
    {
        JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), entry.bodyId);
        if (!lock.Succeeded() || lock.GetBody().GetMotionPropertiesUnchecked() == nullptr)
        {
            return; // Pure static collider without MotionProperties cannot become Dynamic/Kinematic
        }
    }

    entry.bodyType = type;

    JPH::BodyInterface& bodyInterface = impl->system.GetBodyInterface();
    if (type == BodyType::Dynamic)
    {
        bodyInterface.SetMotionType(entry.bodyId, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
        bodyInterface.SetObjectLayer(entry.bodyId, ResolveJoltObjectLayer(type, entry.layer, entry.layerMask));
    }
    else if (type == BodyType::Kinematic)
    {
        bodyInterface.SetMotionType(entry.bodyId, JPH::EMotionType::Kinematic, JPH::EActivation::Activate);
        bodyInterface.SetObjectLayer(entry.bodyId, ResolveJoltObjectLayer(type, entry.layer, entry.layerMask));
    }
    else
    {
        bodyInterface.SetLinearAndAngularVelocity(entry.bodyId, JPH::Vec3::sZero(), JPH::Vec3::sZero());
        bodyInterface.SetMotionType(entry.bodyId, JPH::EMotionType::Static, JPH::EActivation::DontActivate);
        bodyInterface.SetObjectLayer(entry.bodyId, kLayerNonMoving);
    }
}

void PhysicsWorld::SetBodyCollisionFilter(uint32_t objectId, std::uint32_t layer, std::uint32_t layerMask)
{
    const auto it = impl->bodies.find(objectId);
    if (it == impl->bodies.end()) return;
    BodyEntry& entry = it->second;
    entry.layer = std::min<std::uint32_t>(layer, 31u);
    entry.layerMask = layerMask;
    const JPH::ObjectLayer targetLayer = ResolveJoltObjectLayer(entry.bodyType, entry.layer, entry.layerMask);
    impl->system.GetBodyInterface().SetObjectLayer(entry.bodyId, targetLayer);
}

bool PhysicsWorld::Raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers, std::uint32_t ignoreObjectId) const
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
        RaycastBodyFilter(const PhysicsWorld::Impl& worldImpl, std::uint32_t mask, bool skipTriggers, std::uint32_t ignoreId)
            : world(worldImpl), mask(mask), ignoreTriggers(skipTriggers), ignoreObjectId(ignoreId) {
        }

        bool ShouldCollide(const JPH::BodyID& inBodyID) const override
        {
            const auto idIt = world.bodyIdToObjectId.find(inBodyID.GetIndexAndSequenceNumber());
            if (idIt == world.bodyIdToObjectId.end()) return false;
            if (ignoreObjectId != 0u && idIt->second == ignoreObjectId) return false;
            const auto bodyIt = world.bodies.find(idIt->second);
            if (bodyIt == world.bodies.end()) return false;
            if (ignoreTriggers && bodyIt->second.isTrigger) return false;
            return (mask & (1u << bodyIt->second.layer)) != 0u;
        }

    private:
        const PhysicsWorld::Impl& world;
        std::uint32_t mask;
        bool ignoreTriggers;
        std::uint32_t ignoreObjectId;
    };

    const Vector3 dirNorm = direction * (1.0f / dirLen);
    const JPH::RVec3 jOrigin(origin.x, origin.y, origin.z);
    const JPH::Vec3 jRayVec(dirNorm.x * maxDistance, dirNorm.y * maxDistance, dirNorm.z * maxDistance);
    const JPH::RRayCast ray(jOrigin, jRayVec);

    JPH::RayCastSettings raySettings;
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
    const RaycastBodyFilter bodyFilter(*impl, layerMask, ignoreTriggers, ignoreObjectId);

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

namespace {

class LayerAndTriggerBodyFilter final : public JPH::BodyFilter
{
public:
    LayerAndTriggerBodyFilter(const std::unordered_map<uint32_t, uint32_t>& idMap,
                              const std::unordered_map<uint32_t, BodyEntry>& bodiesMap,
                              std::uint32_t mask,
                              bool skipTriggers,
                              std::uint32_t ignoreId = 0u)
        : bodyIdToObjectId(idMap), bodies(bodiesMap), layerMask(mask), ignoreTriggers(skipTriggers), ignoreObjectId(ignoreId) {}

    bool ShouldCollide(const JPH::BodyID& inBodyID) const override
    {
        const auto idIt = bodyIdToObjectId.find(inBodyID.GetIndexAndSequenceNumber());
        if (idIt == bodyIdToObjectId.end()) return false;
        if (ignoreObjectId != 0u && idIt->second == ignoreObjectId) return false;
        const auto bodyIt = bodies.find(idIt->second);
        if (bodyIt == bodies.end()) return false;
        if (ignoreTriggers && bodyIt->second.isTrigger) return false;
        return (layerMask & (1u << bodyIt->second.layer)) != 0u;
    }

private:
    const std::unordered_map<uint32_t, uint32_t>& bodyIdToObjectId;
    const std::unordered_map<uint32_t, BodyEntry>& bodies;
    std::uint32_t layerMask;
    bool ignoreTriggers;
    std::uint32_t ignoreObjectId;
};

bool CastShapeClosest(const JPH::PhysicsSystem& system,
                      const std::unordered_map<uint32_t, uint32_t>& idMap,
                      const std::unordered_map<uint32_t, BodyEntry>& bodiesMap,
                      const JPH::Shape* shape,
                      const JPH::RMat44& startTransform,
                      const Vector3& direction,
                      float maxDistance,
                      RaycastHit& outHit,
                      std::uint32_t layerMask,
                      bool ignoreTriggers,
                      std::uint32_t ignoreObjectId = 0u)
{
    const float dirLen = direction.Magnitude();
    if (!shape || !std::isfinite(dirLen) || dirLen <= 1e-5f || !std::isfinite(maxDistance) || maxDistance <= 0.0f)
    {
        return false;
    }
    const Vector3 dirNorm = direction * (1.0f / dirLen);
    const JPH::Vec3 castVec(dirNorm.x * maxDistance, dirNorm.y * maxDistance, dirNorm.z * maxDistance);
    const JPH::RShapeCast shapeCast = JPH::RShapeCast::sFromWorldTransform(
        shape, JPH::Vec3::sReplicate(1.0f), startTransform, castVec);

    JPH::ShapeCastSettings settings;
    settings.mReturnDeepestPoint = true;
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
    const LayerAndTriggerBodyFilter filter(idMap, bodiesMap, layerMask, ignoreTriggers, ignoreObjectId);
    const JPH::RVec3 baseOffset = startTransform.GetTranslation();

    system.GetNarrowPhaseQuery().CastShape(shapeCast, settings, baseOffset, collector, {}, {}, filter);
    if (!collector.HadHit()) return false;

    const JPH::ShapeCastResult& res = collector.mHit;
    const JPH::RVec3 worldPoint = baseOffset + res.mContactPointOn2;
    const JPH::Vec3 pen = res.mPenetrationAxis;
    const float penLen = pen.Length();
    const JPH::Vec3 normal = (penLen > 1e-6f) ? (-pen / penLen) : JPH::Vec3(0.0f, 1.0f, 0.0f);

    outHit.distance = res.mFraction * maxDistance;
    outHit.point = Vector3(static_cast<float>(worldPoint.GetX()),
                           static_cast<float>(worldPoint.GetY()),
                           static_cast<float>(worldPoint.GetZ()));
    outHit.normal = Vector3(normal.GetX(), normal.GetY(), normal.GetZ());
    outHit.objectId = 0;

    const auto idIt = idMap.find(res.mBodyID2.GetIndexAndSequenceNumber());
    if (idIt != idMap.end()) outHit.objectId = idIt->second;
    return true;
}

std::size_t OverlapShapeNonAllocImpl(const JPH::PhysicsSystem& system,
                                     const std::unordered_map<uint32_t, uint32_t>& idMap,
                                     const std::unordered_map<uint32_t, BodyEntry>& bodiesMap,
                                     const JPH::Shape* shape,
                                     const JPH::RMat44& transform,
                                     uint32_t* outObjectIds,
                                     std::size_t maxResults,
                                     std::uint32_t layerMask,
                                     bool ignoreTriggers)
{
    if (!shape || !outObjectIds || maxResults == 0) return 0;

    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const LayerAndTriggerBodyFilter filter(idMap, bodiesMap, layerMask, ignoreTriggers);
    const JPH::RVec3 baseOffset = transform.GetTranslation();

    system.GetNarrowPhaseQuery().CollideShape(
        shape, JPH::Vec3::sReplicate(1.0f), transform, settings, baseOffset, collector, {}, {}, filter);

    std::size_t written = 0;
    for (const JPH::CollideShapeResult& hit : collector.mHits)
    {
        const auto idIt = idMap.find(hit.mBodyID2.GetIndexAndSequenceNumber());
        if (idIt == idMap.end()) continue;
        const uint32_t objId = idIt->second;
        bool duplicate = false;
        for (std::size_t k = 0; k < written; ++k)
        {
            if (outObjectIds[k] == objId)
            {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        outObjectIds[written++] = objId;
        if (written >= maxResults) break;
    }
    return written;
}

} // namespace

std::size_t PhysicsWorld::RaycastAllNonAlloc(const Vector3& origin, const Vector3& direction, float maxDistance,
    RaycastHit* outHits, std::size_t maxHits, std::uint32_t layerMask, bool ignoreTriggers) const
{
    const float dirLen = direction.Magnitude();
    if (!outHits || maxHits == 0 || !std::isfinite(dirLen) || dirLen <= 1e-5f || !std::isfinite(maxDistance) || maxDistance <= 0.0f)
    {
        return 0;
    }
    const Vector3 dirNorm = direction * (1.0f / dirLen);
    const JPH::RVec3 jOrigin(origin.x, origin.y, origin.z);
    const JPH::Vec3 jRayVec(dirNorm.x * maxDistance, dirNorm.y * maxDistance, dirNorm.z * maxDistance);
    const JPH::RRayCast ray(jOrigin, jRayVec);

    JPH::RayCastSettings raySettings;
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
    const LayerAndTriggerBodyFilter bodyFilter(impl->bodyIdToObjectId, impl->bodies, layerMask, ignoreTriggers);

    impl->system.GetNarrowPhaseQuery().CastRay(ray, raySettings, collector, {}, {}, bodyFilter);
    if (collector.mHits.empty()) return 0;

    collector.Sort();
    const std::size_t count = std::min<std::size_t>(maxHits, collector.mHits.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        const JPH::RayCastResult& h = collector.mHits[i];
        const JPH::RVec3 hitPos = ray.GetPointOnRay(h.mFraction);
        RaycastHit& out = outHits[i];
        out.distance = h.mFraction * maxDistance;
        out.point = Vector3(static_cast<float>(hitPos.GetX()),
                            static_cast<float>(hitPos.GetY()),
                            static_cast<float>(hitPos.GetZ()));
        out.normal = Vector3(0.0f, 1.0f, 0.0f);
        out.objectId = 0;

        JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), h.mBodyID);
        if (lock.Succeeded())
        {
            const JPH::Body& body = lock.GetBody();
            const JPH::Vec3 n = body.GetWorldSpaceSurfaceNormal(h.mSubShapeID2, hitPos);
            out.normal = Vector3(n.GetX(), n.GetY(), n.GetZ());
            out.objectId = static_cast<uint32_t>(body.GetUserData());
        }
    }
    return count;
}

bool PhysicsWorld::SphereCast(const Vector3& origin, float radius, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers, std::uint32_t ignoreObjectId) const
{
    if (!std::isfinite(radius) || radius <= ZealConstants::Physics::MinQueryRadius) return false;
    const JPH::SphereShape shape(radius);
    const JPH::RMat44 start = JPH::RMat44::sTranslation(JPH::RVec3(origin.x, origin.y, origin.z));
    return CastShapeClosest(impl->system, impl->bodyIdToObjectId, impl->bodies, &shape,
                            start, direction, maxDistance, outHit, layerMask, ignoreTriggers, ignoreObjectId);
}

bool PhysicsWorld::CapsuleCast(const Vector3& point1, const Vector3& point2, float radius,
    const Vector3& direction, float maxDistance, RaycastHit& outHit,
    std::uint32_t layerMask, bool ignoreTriggers) const
{
    if (!std::isfinite(radius) || radius <= ZealConstants::Physics::MinQueryRadius) return false;
    const glm::vec3 p1(point1.x, point1.y, point1.z);
    const glm::vec3 p2(point2.x, point2.y, point2.z);
    const glm::vec3 seg = p2 - p1;
    const float segLen = glm::length(seg);
    const glm::vec3 mid = (p1 + p2) * 0.5f;
    if (segLen < 1e-4f)
    {
        return SphereCast(Vector3(mid.x, mid.y, mid.z), radius, direction, maxDistance, outHit, layerMask, ignoreTriggers);
    }

    const glm::vec3 up = seg / segLen;
    glm::quat rot(1.0f, 0.0f, 0.0f, 0.0f);
    const float d = glm::dot(glm::vec3(0.0f, 1.0f, 0.0f), up);
    if (d < -0.9999f)
    {
        rot = glm::angleAxis(3.14159265358979323846f, glm::vec3(1.0f, 0.0f, 0.0f));
    }
    else if (d < 0.9999f)
    {
        const glm::vec3 c = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), up);
        rot = glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
    }

    const JPH::CapsuleShape shape(segLen * 0.5f, radius);
    const JPH::RMat44 start = JPH::RMat44::sRotationTranslation(
        JPH::Quat(rot.x, rot.y, rot.z, rot.w), JPH::RVec3(mid.x, mid.y, mid.z));
    return CastShapeClosest(impl->system, impl->bodyIdToObjectId, impl->bodies, &shape,
                            start, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}

bool PhysicsWorld::BoxCast(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
    const Vector3& direction, float maxDistance, RaycastHit& outHit,
    std::uint32_t layerMask, bool ignoreTriggers) const
{
    const float hx = std::max(ZealConstants::Physics::MinHalfExtent, std::fabs(halfExtents.x));
    const float hy = std::max(ZealConstants::Physics::MinHalfExtent, std::fabs(halfExtents.y));
    const float hz = std::max(ZealConstants::Physics::MinHalfExtent, std::fabs(halfExtents.z));
    const JPH::BoxShape shape(JPH::Vec3(hx, hy, hz), std::min({ hx, hy, hz, 0.05f }) * 0.5f);
    const glm::quat q = glm::normalize(glm::quat(orientation.w, orientation.x, orientation.y, orientation.z));
    const JPH::RMat44 start = JPH::RMat44::sRotationTranslation(
        JPH::Quat(q.x, q.y, q.z, q.w), JPH::RVec3(center.x, center.y, center.z));
    return CastShapeClosest(impl->system, impl->bodyIdToObjectId, impl->bodies, &shape,
                            start, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}

std::size_t PhysicsWorld::OverlapSphereNonAlloc(const Vector3& center, float radius,
    uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask, bool ignoreTriggers) const
{
    if (!std::isfinite(radius) || radius <= ZealConstants::Physics::MinQueryRadius) return 0;
    const JPH::SphereShape shape(radius);
    const JPH::RMat44 xform = JPH::RMat44::sTranslation(JPH::RVec3(center.x, center.y, center.z));
    return OverlapShapeNonAllocImpl(impl->system, impl->bodyIdToObjectId, impl->bodies, &shape,
                                    xform, outObjectIds, maxResults, layerMask, ignoreTriggers);
}

std::size_t PhysicsWorld::OverlapBoxNonAlloc(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
    uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask, bool ignoreTriggers) const
{
    const float hx = std::max(ZealConstants::Physics::MinHalfExtent, std::fabs(halfExtents.x));
    const float hy = std::max(ZealConstants::Physics::MinHalfExtent, std::fabs(halfExtents.y));
    const float hz = std::max(ZealConstants::Physics::MinHalfExtent, std::fabs(halfExtents.z));
    const JPH::BoxShape shape(JPH::Vec3(hx, hy, hz), std::min({ hx, hy, hz, 0.05f }) * 0.5f);
    const glm::quat q = glm::normalize(glm::quat(orientation.w, orientation.x, orientation.y, orientation.z));
    const JPH::RMat44 xform = JPH::RMat44::sRotationTranslation(
        JPH::Quat(q.x, q.y, q.z, q.w), JPH::RVec3(center.x, center.y, center.z));
    return OverlapShapeNonAllocImpl(impl->system, impl->bodyIdToObjectId, impl->bodies, &shape,
                                    xform, outObjectIds, maxResults, layerMask, ignoreTriggers);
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

Vector3 Physics::GetLogicalVelocity(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetLogicalVelocity(objectId) : Vector3{};
}

bool Physics::IsTimeFrozen(uint32_t objectId)
{
    return (g_activeWorld != nullptr) && g_activeWorld->IsTimeFrozen(objectId);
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
    return (g_activeWorld != nullptr) ? g_activeWorld->GetGravity() : Vector3(0.0f, -ZealConstants::Physics::GravityMagnitude, 0.0f);
}

void Physics::BreakJoint(uint32_t objectId)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->BreakJoint(objectId);
    }
}

void Physics::SetJointMotor(uint32_t objectId, bool enabled, float targetVelocity, float maxForce)
{
    if (g_activeWorld != nullptr)
    {
        g_activeWorld->SetJointMotor(objectId, enabled, targetVelocity, maxForce);
    }
}

bool Physics::GetCurrentCollision(CollisionContact& outContact)
{
    if (!g_hasCurrentCollision) return false;
    outContact = g_currentCollision;
    return true;
}

bool Physics::Raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers)
{
    return g_activeWorld != nullptr
        && g_activeWorld->Raycast(origin, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}

std::size_t Physics::RaycastAllNonAlloc(const Vector3& origin, const Vector3& direction, float maxDistance,
    RaycastHit* outHits, std::size_t maxHits, std::uint32_t layerMask, bool ignoreTriggers)
{
    return (g_activeWorld != nullptr)
        ? g_activeWorld->RaycastAllNonAlloc(origin, direction, maxDistance, outHits, maxHits, layerMask, ignoreTriggers)
        : 0u;
}

bool Physics::SphereCast(const Vector3& origin, float radius, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers)
{
    return g_activeWorld != nullptr
        && g_activeWorld->SphereCast(origin, radius, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}

bool Physics::CapsuleCast(const Vector3& point1, const Vector3& point2, float radius, const Vector3& direction, float maxDistance,
    RaycastHit& outHit, std::uint32_t layerMask, bool ignoreTriggers)
{
    return g_activeWorld != nullptr
        && g_activeWorld->CapsuleCast(point1, point2, radius, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}

bool Physics::BoxCast(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
    const Vector3& direction, float maxDistance, RaycastHit& outHit,
    std::uint32_t layerMask, bool ignoreTriggers)
{
    return g_activeWorld != nullptr
        && g_activeWorld->BoxCast(center, halfExtents, orientation, direction, maxDistance, outHit, layerMask, ignoreTriggers);
}

std::size_t Physics::OverlapSphereNonAlloc(const Vector3& center, float radius,
    uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask, bool ignoreTriggers)
{
    return (g_activeWorld != nullptr)
        ? g_activeWorld->OverlapSphereNonAlloc(center, radius, outObjectIds, maxResults, layerMask, ignoreTriggers)
        : 0u;
}

std::size_t Physics::OverlapBoxNonAlloc(const Vector3& center, const Vector3& halfExtents, const Quaternion& orientation,
    uint32_t* outObjectIds, std::size_t maxResults, std::uint32_t layerMask, bool ignoreTriggers)
{
    return (g_activeWorld != nullptr)
        ? g_activeWorld->OverlapBoxNonAlloc(center, halfExtents, orientation, outObjectIds, maxResults, layerMask, ignoreTriggers)
        : 0u;
}

// Static CharacterController gameplay API

bool CharacterController::Has(uint32_t objectId)
{
    return g_activeWorld != nullptr && g_activeWorld->HasCharacter(objectId);
}

bool CharacterController::Move(uint32_t objectId, const Vector3& displacement, float deltaTime)
{
    return g_activeWorld != nullptr && g_activeWorld->MoveCharacter(objectId, displacement, deltaTime);
}

bool CharacterController::MoveAndSlide(uint32_t objectId, const Vector3& velocity, float deltaTime)
{
    return g_activeWorld != nullptr && g_activeWorld->MoveAndSlideCharacter(objectId, velocity, deltaTime);
}

void CharacterController::SetVelocity(uint32_t objectId, const Vector3& velocity)
{
    if (g_activeWorld != nullptr) g_activeWorld->SetCharacterVelocity(objectId, velocity);
}

Vector3 CharacterController::GetVelocity(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterVelocity(objectId) : Vector3{};
}

void CharacterController::AddImpulse(uint32_t objectId, const Vector3& impulse)
{
    if (g_activeWorld != nullptr) g_activeWorld->AddCharacterImpulse(objectId, impulse);
}

void CharacterController::Teleport(uint32_t objectId, const Vector3& worldFeetPosition)
{
    if (g_activeWorld != nullptr) g_activeWorld->TeleportCharacter(objectId, worldFeetPosition);
}

bool CharacterController::SetHeight(uint32_t objectId, float newHeight, bool checkClearance)
{
    return g_activeWorld != nullptr && g_activeWorld->SetCharacterHeight(objectId, newHeight, checkClearance);
}

float CharacterController::GetHeight(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterHeight(objectId) : 0.0f;
}

bool CharacterController::CanStandUp(uint32_t objectId, float targetHeight)
{
    return g_activeWorld != nullptr && g_activeWorld->CanStandUpCharacter(objectId, targetHeight);
}

bool CharacterController::IsGrounded(uint32_t objectId)
{
    return g_activeWorld != nullptr && g_activeWorld->IsCharacterGrounded(objectId);
}

bool CharacterController::IsOnWall(uint32_t objectId)
{
    return g_activeWorld != nullptr && g_activeWorld->IsCharacterOnWall(objectId);
}

bool CharacterController::IsOnCeiling(uint32_t objectId)
{
    return g_activeWorld != nullptr && g_activeWorld->IsCharacterOnCeiling(objectId);
}

Vector3 CharacterController::GetGroundNormal(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterGroundNormal(objectId) : Vector3(0.0f, 1.0f, 0.0f);
}

Vector3 CharacterController::GetWallNormal(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterWallNormal(objectId) : Vector3{};
}

Vector3 CharacterController::GetCeilingNormal(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterCeilingNormal(objectId) : Vector3{};
}

Vector3 CharacterController::GetGroundVelocity(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterGroundVelocity(objectId) : Vector3{};
}

CharacterState CharacterController::GetState(uint32_t objectId)
{
    return (g_activeWorld != nullptr) ? g_activeWorld->GetCharacterState(objectId) : CharacterState{};
}

std::size_t CharacterController::GetContactsNonAlloc(uint32_t objectId,
    CharacterContactInfo* outContacts, std::size_t maxContacts)
{
    return (g_activeWorld != nullptr)
        ? g_activeWorld->GetCharacterContactsNonAlloc(objectId, outContacts, maxContacts)
        : 0u;
}

bool CharacterController::DetectLedge(uint32_t objectId, const Vector3& forwardDir,
    float reachDistance, float minLedgeHeight, float maxLedgeHeight,
    CharacterLedgeInfo& outLedge)
{
    return g_activeWorld != nullptr &&
        g_activeWorld->DetectCharacterLedge(objectId, forwardDir, reachDistance, minLedgeHeight, maxLedgeHeight, outLedge);
}
