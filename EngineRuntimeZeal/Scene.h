#pragma once
#include <map>
#include "ZealConstants.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <glm.hpp>
#include "EngineExport.h"
#include "ScriptFields.h"
#include "Transform.h"
#include "LightProbes.h"
#include "Particles.h"
#include "Audio.h"
#include "UIComponents.h"
#include "PrefabData.h"
#include "NavMeshComponents.h"
#include "CameraRigComponents.h"
#include "Csg.h"
#include <map>


/*
struct Transform {
    glm::vec3 position{0.f};
    glm::vec3 rotation{0.f};
    glm::vec3 scale{1.f};
    glm::mat4 Matrix() const;
    static std::optional<Transform> FromMatrix(const glm::mat4& matrix);
};
*/

enum class LightType { Directional, Point, Spot };

struct LightComponent {
    LightType type=LightType::Directional;
    glm::vec3 color{1.f};
    float intensity = ZealConstants::Light::DefaultIntensity;
    float range = ZealConstants::Light::DefaultRange;
    float innerAngle = ZealConstants::Light::DefaultInnerAngle;
    float outerAngle = ZealConstants::Light::DefaultOuterAngle;
    bool enabled=true,followCamera=false;
};

struct CameraComponent {
    bool enabled=true,main=true;
    float fov = ZealConstants::Camera::DefaultFov;
    float nearPlane = ZealConstants::Camera::DefaultNearPlane;
    float farPlane = ZealConstants::Camera::DefaultFarPlane;
    float moveSpeed = ZealConstants::Camera::DefaultMoveSpeed;
    bool usePhysicalLens = false;
    float focalLengthMm = ZealConstants::Camera::DefaultFocalLengthMm;
    float sensorHeightMm = ZealConstants::Camera::DefaultSensorHeightMm;
};

enum class ColliderType { Box, Sphere, Capsule, ConvexHull, Mesh };

struct ColliderComponent {
    ColliderType type = ColliderType::Box;
    bool enabled = true;
    bool useMeshBounds = true;
    bool isTrigger = false;
    glm::vec3 center{ 0.0f };
    glm::vec3 size{ 1.0f };
    float radius = ZealConstants::Collider::DefaultRadius;
    float height = ZealConstants::Collider::DefaultHeight;
    std::uint32_t layer = 0;               // Collision layer index (0..31)
    std::uint32_t layerMask = 0xFFFFFFFFu; // Bitmask of layers this collider interacts with
};

struct CharacterControllerComponent
{
    bool enabled = true;
    float radius = 0.35f;
    float height = 1.80f;
    float minHeight = 0.90f;
    float slopeLimit = 50.0f;           // Max walkable slope angle in degrees
    float stepOffset = 0.40f;           // Max automatic stair step-up height (m)
    float stickToFloorDistance = 0.35f; // Max snap-down distance on slopes/stairs (m)
    float skinWidth = 0.02f;            // Character padding (m)
    float mass = 70.0f;                 // Character mass for pushing dynamic bodies (kg)
    float maxPushStrength = 100.0f;     // Max force applied when pushing rigid bodies (N)
    float gravityScale = 1.0f;          // Multiplier over Physics::GetGravity()
    bool useGravity = true;             // Automatically applies gravity when stepped by PhysicsWorld
    bool enableInnerBody = true;        // Adds a Jolt inner rigid body so raycasts/fast bodies see the character
    bool enhancedInternalEdgeRemoval = true;
    glm::vec3 center{ 0.0f };           // Local offset of feet origin
    std::uint32_t layer = 0u;
    std::uint32_t layerMask = 0xFFFFFFFFu;
};

struct PlayerComponent {
    bool enabled=true;
    float radius = ZealConstants::PlayerController::DefaultRadius;
    float height = ZealConstants::PlayerController::DefaultHeight;
    float crouchHeight = ZealConstants::PlayerController::DefaultCrouchHeight;
    float eyeHeight = ZealConstants::PlayerController::DefaultEyeHeight;
    float crouchEyeHeight = ZealConstants::PlayerController::DefaultCrouchEyeHeight;
    float speed = ZealConstants::PlayerController::DefaultSpeed;
    float walkSpeed = ZealConstants::PlayerController::DefaultWalkSpeed;
    float crouchSpeed = ZealConstants::PlayerController::DefaultCrouchSpeed;
    float groundAcceleration = ZealConstants::PlayerController::DefaultGroundAcceleration;
    float airAcceleration = ZealConstants::PlayerController::DefaultAirAcceleration;
    float airSpeedCap = ZealConstants::PlayerController::DefaultAirSpeedCap;
    float friction = ZealConstants::PlayerController::DefaultFriction;
    float stopSpeed = ZealConstants::PlayerController::DefaultStopSpeed;
    float gravity = ZealConstants::PlayerController::DefaultGravity;
    float jumpSpeed = ZealConstants::PlayerController::DefaultJumpSpeed;
    float stepHeight = ZealConstants::PlayerController::DefaultStepHeight;
    float maxSlope = ZealConstants::PlayerController::DefaultMaxSlope;
    float sensitivity = ZealConstants::PlayerController::DefaultSensitivity;
};

enum class BodyType {Static, Kinematic, Dynamic};

struct RigidBodyComponent
{
    BodyType bodyType = BodyType::Dynamic;
    bool enabled = true;
    float mass = 1.0f;
    float linearDamping = ZealConstants::RigidBody::DefaultLinearDamping;
    float angularDamping = ZealConstants::RigidBody::DefaultAngularDamping;
    float gravityScale = 1.0f;
    float friction = ZealConstants::RigidBody::DefaultFriction;
    float restitution = ZealConstants::RigidBody::DefaultRestitution;
    bool useGravity = true;
    bool continuousCollision = false;
    bool freezePosX = false, freezePosY = false, freezePosZ = false;
    bool freezeRotX = false, freezeRotY = false, freezeRotZ = false;
};

enum class JointType { Fixed, Hinge, Slider, Distance, Cone };

struct JointComponent
{
    bool enabled = true;
    JointType type = JointType::Fixed;
    uint32_t connectedBodyId = 0; // 0 = anchored to world static frame
    glm::vec3 anchor{ 0.0f };
    glm::vec3 connectedAnchor{ 0.0f };
    bool autoConfigureConnectedAnchor = true;
    glm::vec3 axis{ 0.0f, 1.0f, 0.0f };
    glm::vec3 secondaryAxis{ 1.0f, 0.0f, 0.0f };
    bool useLimits = false;
    float limitMin = ZealConstants::Joint::DefaultLimitMin; // Degrees for Hinge/Cone, meters for Slider/Distance
    float limitMax = ZealConstants::Joint::DefaultLimitMax;
    bool useSpring = false;
    float springFrequency = ZealConstants::Joint::DefaultSpringFrequency;
    float springDamping = ZealConstants::Joint::DefaultSpringDamping;
    bool useMotor = false;
    float motorTargetVelocity = 0.0f;
    float motorMaxForce = ZealConstants::Joint::DefaultMotorMaxForce;
    float breakForce = 0.0f; // 0 = unbreakable; > 0 breaks when constraint force (N) exceeds threshold
    bool collideConnected = false;
};

// Bitmask flags matching VoronoirShred Anchor faces (Bottom, Top, Left, Right, Front, Back)
enum FractureAnchor : std::uint32_t
{
    AnchorNone   = 0u,
    AnchorLeft   = 1u << 0,
    AnchorRight  = 1u << 1,
    AnchorBottom = 1u << 2,
    AnchorTop    = 1u << 3,
    AnchorFront  = 1u << 4,
    AnchorBack   = 1u << 5
};

struct DestructibleComponent
{
    bool enabled = true;
    std::uint32_t anchor = AnchorBottom;
    int chunks = 24;
    int seed = 1337;
    float density = 50.0f;
    float internalStrength = 100.0f;
    float impactThreshold = 8.0f;
    float forceMultiplier = 1.0f;
    float fractureToughness = 0.0f; // > 0 requires cumulative impact damage before first fracture
    float colliderShrink = 0.99f;
    float maxTimerDestruction = 30.0f; // Seconds before detached debris despawns (0 = keep forever)
    std::string insideMaterial;
    std::string outsideMaterial;
    std::string bakedAsset; // Optional pre-baked .zealfracture cache
    bool inheritTimeScale = true;
    bool debrisCollideWithDebris = false; // False puts detached debris on a BroadPhase layer that skips debris-vs-debris collisions
};

enum class ClothPinningMethod : std::uint8_t
{
    None = 0,
    TopVerticesByY = 1,
    CustomIndices = 2
};

// Multithreaded PBD Cloth component (§13 / PR06) with Graph Coloring, stretching limiter, scene collisions & optional tearing.
struct ClothComponent
{
    bool enabled = true;

    // Procedural plane geometry when GameObject::mesh is empty or "builtin:cloth_plane"
    int gridCols = 20;
    int gridRows = 20;
    glm::vec2 planeSize{ 2.0f, 2.0f };

    // Simulation (matches TearableClothMeshJobs / ClothFabric properties)
    float mass = 0.1f;
    glm::vec3 gravity{ 0.0f, -9.81f, 0.0f };
    float damping = 0.98f;            // Velocity retained over 0.02s
    float stretchDamping = 0.25f;     // Relative stretch velocity removed over 0.02s (does not damp rigid motion)
    int solverIterations = 10;
    int substeps = 1;
    float stiffnessFactor = 0.65f;    // PBD stretch correction per solver iteration
    float maxStretchPercent = 25.0f;  // Hard geometric stretch limit (%)

    // Wind
    glm::vec3 wind{ 0.0f, 0.0f, 0.0f };
    float windTurbulence = 0.35f;

    // Pinning
    ClothPinningMethod pinningType = ClothPinningMethod::TopVerticesByY;
    float topVerticesPinPercentage = 0.05f;
    std::vector<int> customFixedVertexIndices;

    // Scene collisions (Sphere, Box OBB, Capsule)
    bool collideWithScene = true;
    float collisionOffset = 0.015f;
    std::uint32_t collisionLayerMask = 0xFFFFFFFFu;

    // Topological tearing
    bool allowTearing = false;
    float tearStretchRatio = 1.65f;
    float minTearExtension = 0.10f;
    int maxTears = -1; // -1 = unlimited, 0 = disabled, >0 = explicit split cap
};

struct SkinnedMeshRendererComponent
{
    std::vector<float> morphWeights; // Evaluated per instance, never serialized.
    bool enabled = true;
    std::string modelAsset; // Typed .glb / .gltf assets
    std::string texture;
    std::vector<std::string> materials; // Per-submesh .zealmat asset keys (overrides GameObject::materials when set)
    glm::vec4 color{ 1.0f };
};

struct AnimatorClipEvent
{
    std::string clipName; // Empty = applies to any clip
    float time = 0.0f;
    std::string name;
};

struct AnimatorComponent
{
    bool enabled = true;
    bool playing = true;
    bool loop = true;
    float speed = 1.0f;
    float currentTime = 0.0f;
    float defaultCrossFade = ZealConstants::Animator::CrossFadeSeconds;
    std::string clipName;
    std::uint32_t timeChannel = 0; // TimeChannels::World for selective time
    std::vector<AnimatorClipEvent> events;
    std::string animationAsset;
    std::map<std::string, std::string> clipOverrides;
};

struct DecalComponent
{
    bool enabled = true;
    std::string texture;
    glm::vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
    float opacity = 1.0f;
    float normalAngleFade = ZealConstants::Decal::DefaultNormalAngleFade; // Fades decal on steep grazing faces
    int sortOrder = 0;             // Higher sortOrder renders on top of lower ones
};


using FloatFields = std::map<std::string, float>;
using ObjectFields = std::map<std::string, std::uint32_t>;

struct GameObject {
    uint32_t id=0,parent=0;
    std::string name,tag;
    std::string mesh="builtin:cube",texture;
    std::vector<std::string> materials; // .zealmat asset keys indexed in Submesh::materialSlut
    Transform transform;
    std::vector<std::string> scripts;
    std::map<std::string, FloatFields> scriptFloats;
    std::map<std::string, ObjectFields> scriptObjects;
    std::map<std::string, ScriptFieldMap> scriptFields;
    glm::vec4 color{1.f};
    float emission=0.f;
    bool visible=true;
    bool meshVisible=true; // Rendering can be disabled while a collider remains active.
    bool includeInNavMesh=true; // Inherited down hierarchy; set false to exclude decorative meshes from NavMesh bake.
    bool doubleSided=true;
    bool dontDestroyOnLoad=false;
    std::uint32_t timeChannel = 0;
    float timeScale = 1.0f;
    float alphaCutoff=0.f; // Zero disables alpha testing; otherwise discard below this value.
    std::optional<LightComponent> light;
    std::optional<CameraComponent> camera;
    std::optional<CameraBrainComponent> cameraBrain;
    std::optional<VirtualCameraComponent> virtualCamera;
    std::optional<CameraTargetGroupComponent> cameraTargetGroup;
    std::optional<CameraDollyTrackComponent> cameraDollyTrack;
    std::optional<ColliderComponent> collider;
    std::optional<CharacterControllerComponent> characterController;
    std::optional<PlayerComponent> player;
    std::optional<RigidBodyComponent> rigidBody;
    std::optional<JointComponent> joint;
    std::optional<DestructibleComponent> destructible;
    std::optional<ClothComponent> cloth;
    std::optional<SkinnedMeshRendererComponent> skinnedMesh;
    std::optional<AnimatorComponent> animator;
    std::optional<DecalComponent> decal;
    std::optional<LightProbeGroupComponent> lightProbeGroup;
    std::optional<ParticleSystemComponent> particleSystem;
    std::optional<AudioListenerComponent> audioListener;
    std::optional<AudioSourceComponent> audioSource;
    std::optional<UICanvasComponent> uiCanvas;
    std::optional<RectTransformComponent> rectTransform;
    std::optional<UIImageComponent> uiImage;
    std::optional<UITextComponent> uiText;
    std::optional<UIButtonComponent> uiButton;
    std::optional<UISliderComponent> uiSlider;
    std::optional<UIToggleComponent> uiToggle;
    std::optional<NavMeshSurfaceComponent> navMeshSurface;
    std::optional<NavMeshAgentComponent> navMeshAgent;
    std::optional<PrefabInstanceData> prefab;
    std::optional<CsgGroupComponent> csgGroup;
};

struct SceneFog {
    bool enabled = false;
    glm::vec3 color{ 0.60f, 0.70f, 0.84f };
    glm::vec3 sunScatterColor{ 1.0f, 0.88f, 0.68f };
    float density = ZealConstants::SceneFog::DefaultDensity;
    float startDistance = ZealConstants::SceneFog::DefaultStartDistance;
    float heightFalloff = ZealConstants::SceneFog::DefaultHeightFalloff;
    float baseHeight = 0.0f;
    float maxOpacity = ZealConstants::SceneFog::DefaultMaxOpacity;
    float sunScatterIntensity = ZealConstants::SceneFog::DefaultSunScatterIntensity;
    float skyFogBlend = ZealConstants::SceneFog::DefaultSkyFogBlend;

    bool operator==(const SceneFog& o) const {
        return enabled == o.enabled && color == o.color && sunScatterColor == o.sunScatterColor &&
               density == o.density && startDistance == o.startDistance && heightFalloff == o.heightFalloff &&
               baseHeight == o.baseHeight && maxOpacity == o.maxOpacity &&
               sunScatterIntensity == o.sunScatterIntensity && skyFogBlend == o.skyFogBlend;
    }
    bool operator!=(const SceneFog& o) const { return !(*this == o); }
};

struct SceneLighting {
    glm::vec3 position{0.f,0.f,1.f};
    glm::vec3 background{.055f,.075f,.105f};
    glm::vec3 ambientColor{.93f,.97f,1.f};
    float ambientIntensity = ZealConstants::SceneLighting::DefaultAmbientIntensity;
    SceneFog fog;
    bool shadowsEnabled = true;
    bool ssaoEnabled = true;
    bool skyboxEnabled = true;
    bool bloomEnabled = true;
    bool fxaaEnabled = true;
    float exposure = 1.0f;
    float bloomThreshold = 1.0f;
    float bloomIntensity = ZealConstants::Editor::Renderer::DefaultBloomIntensity;
};

struct DayNightCycle {
    bool enabled=false;
    float angle = ZealConstants::DayNightCycle::DefaultAngle;
    float duration = ZealConstants::DayNightCycle::DefaultDuration;
    float radius = ZealConstants::DayNightCycle::DefaultRadius;
    uint32_t sun=0,moon=0,sunVisual=0,moonVisual=0;
};

struct SceneView {
    bool hasCamera=false,showGrid=true,highlightSelection=true,showHelpers=true;
    glm::vec3 position{10.f,8.f,14.f};
    float yaw = ZealConstants::SceneView::DefaultYaw;
    float pitch = ZealConstants::SceneView::DefaultPitch;
    float fov = ZealConstants::SceneView::DefaultFov;
    float nearPlane = ZealConstants::SceneView::DefaultNearPlane;
    float farPlane = ZealConstants::SceneView::DefaultFarPlane;
};

// Prefab data holding a root object and all its descendants
struct PrefabAsset
{
    std::vector<GameObject> objects;
};

class Scene {
public:
    std::vector<GameObject> objects;
    SceneLighting lighting;
    SceneView view;
    DayNightCycle dayNight;
    int maxActiveDebris = 512; // Scene-wide budget for detached fracture debris (shared across all destructibles)

    ENGINE_API uint32_t Add(GameObject object);
    ENGINE_API bool Upsert(GameObject object);
    ENGINE_API void SetIdNamespace(uint32_t peerNamespace);
    uint32_t IdNamespace() const { return idNamespace; }
    ENGINE_API bool Remove(uint32_t id);
    ENGINE_API GameObject* Find(uint32_t id);
    ENGINE_API const GameObject* Find(uint32_t id) const;
    ENGINE_API glm::mat4 WorldMatrix(uint32_t id) const;
    ENGINE_API bool IsVisible(uint32_t id) const;
    ENGINE_API bool SetParent(uint32_t id,uint32_t parent);
    ENGINE_API std::optional<Transform> LocalTransformFromWorld(const GameObject& object, const glm::mat4& world) const;
    ENGINE_API bool SetWorldMatrix(uint32_t id,const glm::mat4& matrix);
    ENGINE_API void UpdateDayNight(float deltaTime);
    ENGINE_API void ValidateHierarchy() const;
    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static Scene Load(const std::filesystem::path& path);
    ENGINE_API std::string ToJsonString() const;
    ENGINE_API static Scene FromJsonString(const std::string& text);
    ENGINE_API static std::string EncodeObjectJson(const GameObject& object);
    ENGINE_API static GameObject DecodeObjectJson(const std::string& text);
    ENGINE_API static void SavePrefab(const GameObject& object,const std::filesystem::path& path);
    ENGINE_API static GameObject LoadPrefab(const std::filesystem::path& path);
    ENGINE_API void SavePrefabSubtree(uint32_t rootId, const std::filesystem::path& path) const;
    ENGINE_API static PrefabAsset LoadPrefabAsset(const std::filesystem::path& path);
    ENGINE_API uint32_t InstantiatePrefab(const PrefabAsset& prefab, const glm::vec3& position);
    ENGINE_API void RebuildIndex();
    ENGINE_API void MarkTransformDirty(uint32_t id);
    ENGINE_API void InvalidateWorldCache();

private:
    uint32_t nextId=1;
    std::unordered_map<uint32_t, std::size_t> idToIndex;
    uint32_t idNamespace=0;
    uint32_t nextScopedCounter=1;

    struct WorldMatrixCache
    {
        glm::mat4 matrix { 1.0f };
        glm::vec3 cachePosition { 0.0f };
        glm::vec3 cacheRotation { 0.0f };
        glm::vec3 cacheScale { 1.0f };
        uint32_t cachedParent = 0;
        uint64_t parentVersion = 0;
        uint64_t version = 0;
        bool dirty = true;

    };

    const WorldMatrixCache& ResolveWorldMatrix(uint32_t id, int depth) const;

    mutable std::unordered_map<uint32_t, WorldMatrixCache> worldCache;
    mutable uint64_t nextWorldVersion = 1;

};

ENGINE_API glm::vec3 DirectionToRotation(const glm::vec3& direction);
