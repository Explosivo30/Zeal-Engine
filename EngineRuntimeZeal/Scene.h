#pragma once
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
    float intensity=1.f,range=15.f,innerAngle=10.f,outerAngle=15.f;
    bool enabled=true,followCamera=false;
};

struct CameraComponent {
    bool enabled=true,main=true;
    float fov=60.f,nearPlane=.1f,farPlane=100.f,moveSpeed=3.f;
    bool usePhysicalLens = false;
    float focalLengthMm = 35.0f;
    float sensorHeightMm = 24.0f;
};

enum class ColliderType { Box, Sphere, Capsule, ConvexHull, Mesh };

struct ColliderComponent {
    ColliderType type = ColliderType::Box;
    bool enabled = true;
    bool useMeshBounds = true;
    bool isTrigger = false;
    glm::vec3 center{ 0.0f };
    glm::vec3 size{ 1.0f };
    float radius = 0.5f;
    float height = 2.0f;
    std::uint32_t layer = 0;               // Collision layer index (0..31)
    std::uint32_t layerMask = 0xFFFFFFFFu; // Bitmask of layers this collider interacts with
};

struct PlayerComponent {
    bool enabled=true;
    float radius=.34f,height=1.8f,crouchHeight=1.1f,eyeHeight=1.62f,crouchEyeHeight=1.f;
    float speed=6.35f,walkSpeed=2.8f,crouchSpeed=1.9f,groundAcceleration=10.f;
    float airAcceleration=12.f,airSpeedCap=.76f,friction=5.2f,stopSpeed=2.f;
    float gravity=20.32f,jumpSpeed=6.8f,stepHeight=.3f,maxSlope=46.f,sensitivity=.16f;
};

enum class BodyType {Static, Kinematic, Dynamic};

struct RigidBodyComponent
{
    BodyType bodyType = BodyType::Dynamic;
    bool enabled = true;
    float mass = 1.0f;
    float linearDamping = 0.05f;
    float angularDamping = 0.05f;
    float gravityScale = 1.0f;
    float friction = 0.5f;
    float restitution = 0.1f;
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
    float limitMin = -45.0f; // Degrees for Hinge/Cone, meters for Slider/Distance
    float limitMax = 45.0f;
    bool useSpring = false;
    float springFrequency = 2.0f;
    float springDamping = 0.5f;
    bool useMotor = false;
    float motorTargetVelocity = 0.0f;
    float motorMaxForce = 50.0f;
    float breakForce = 0.0f; // 0 = unbreakable; > 0 breaks when constraint force (N) exceeds threshold
    bool collideConnected = false;
};

struct SkinnedMeshRendererComponent
{
    bool enabled = true;
    std::string modelAsset; //Typed .glb .gltf assets .fbx
    std::string texture;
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
    float defaultCrossFade = 0.15f;
    std::string clipName;
    std::uint32_t timeChannel = 0; // TimeChannels::World for selective time
    std::vector<AnimatorClipEvent> events;
};

struct DecalComponent
{
    bool enabled = true;
    std::string texture;
    glm::vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
    float opacity = 1.0f;
    float normalAngleFade = 0.25f; // Fades decal on steep grazing faces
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
    std::optional<ColliderComponent> collider;
    std::optional<PlayerComponent> player;
    std::optional<RigidBodyComponent> rigidBody;
    std::optional<JointComponent> joint;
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
};

struct SceneFog {
    bool enabled = false;
    glm::vec3 color{ 0.60f, 0.70f, 0.84f };
    glm::vec3 sunScatterColor{ 1.0f, 0.88f, 0.68f };
    float density = 0.014f;
    float startDistance = 12.0f;
    float heightFalloff = 0.08f;
    float baseHeight = 0.0f;
    float maxOpacity = 0.92f;
    float sunScatterIntensity = 0.45f;
    float skyFogBlend = 0.65f;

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
    float ambientIntensity=.18f;
    SceneFog fog;
};

struct DayNightCycle {
    bool enabled=false;
    float angle=0.f,duration=60.f,radius=40.f;
    uint32_t sun=0,moon=0,sunVisual=0,moonVisual=0;
};

struct SceneView {
    bool hasCamera=false,showGrid=true,highlightSelection=true,showHelpers=true;
    glm::vec3 position{10.f,8.f,14.f};
    float yaw=-125.f,pitch=-22.f,fov=55.f,nearPlane=.05f,farPlane=1000.f;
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
