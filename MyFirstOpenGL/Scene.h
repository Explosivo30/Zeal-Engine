#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <glm.hpp>
#include "../EngineRuntimeZeal/Transform.h"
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
};
enum class ColliderType { Box, Mesh };
struct ColliderComponent {
    ColliderType type=ColliderType::Box;
    bool enabled=true,useMeshBounds=true;
    glm::vec3 center{0.f},size{1.f};
};

struct PlayerComponent {
    bool enabled=true;
    float radius=.34f,height=1.8f,crouchHeight=1.1f,eyeHeight=1.62f,crouchEyeHeight=1.f;
    float speed=6.35f,walkSpeed=2.8f,crouchSpeed=1.9f,groundAcceleration=10.f;
    float airAcceleration=12.f,airSpeedCap=.76f,friction=5.2f,stopSpeed=2.f;
    float gravity=20.32f,jumpSpeed=6.8f,stepHeight=.3f,maxSlope=46.f,sensitivity=.16f;
};

struct CharacterComponent {
    std::string asset="Assets/Characters/CT.gltf";
    std::string clip="idle",previousClip="idle";
    float time=0.f,previousTime=0.f,blend=1.f;
};

using FloatFields = std::map<std::string, float>;
using ObjectFields = std::map<std::string, std::uint32_t>;

struct GameObject {
    uint32_t id=0,parent=0;
    std::string name,tag;
    std::string mesh="builtin:cube",texture;
    Transform transform;
    std::vector<std::string> scripts;
    std::map<std::string, FloatFields> scriptFloats;
    std::map<std::string, ObjectFields> scriptObjects;
    glm::vec4 color{1.f};
    float emission=0.f;
    bool visible=true;
    bool meshVisible=true; // Rendering can be disabled while a collider remains active.
    bool doubleSided=true;
    float alphaCutoff=0.f; // Zero disables alpha testing; otherwise discard below this value.
    std::optional<LightComponent> light;
    std::optional<CameraComponent> camera;
    std::optional<ColliderComponent> collider;
    std::optional<PlayerComponent> player;
    std::optional<CharacterComponent> character;
};

enum class LightingMode { Editor, Session09, AA4 };
struct SceneLighting {
    LightingMode mode=LightingMode::Editor;
    glm::vec3 position{0.f,0.f,1.f};
    glm::vec3 background{.055f,.075f,.105f};
    glm::vec3 ambientColor{.93f,.97f,1.f};
    float ambientIntensity=.18f;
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

class Scene {
public:
    std::vector<GameObject> objects;
    SceneLighting lighting;
    SceneView view;
    DayNightCycle dayNight;

    uint32_t Add(GameObject object);
    bool Upsert(GameObject object);
    bool Remove(uint32_t id);
    GameObject* Find(uint32_t id);
    const GameObject* Find(uint32_t id) const;
    glm::mat4 WorldMatrix(uint32_t id) const;
    bool IsVisible(uint32_t id) const;
    bool SetParent(uint32_t id,uint32_t parent);
    std::optional<Transform> LocalTransformFromWorld(const GameObject& object, const glm::mat4& world) const;
    bool SetWorldMatrix(uint32_t id,const glm::mat4& matrix);
    void UpdateDayNight(float deltaTime);
    void ValidateHierarchy() const;
    void Save(const std::filesystem::path& path) const;
    static Scene Load(const std::filesystem::path& path);
    std::string ToJsonString() const;
    static Scene FromJsonString(const std::string& text);
    static std::string EncodeObjectJson(const GameObject& object);
    static GameObject DecodeObjectJson(const std::string& text);
    static void SavePrefab(const GameObject& object,const std::filesystem::path& path);
    static GameObject LoadPrefab(const std::filesystem::path& path);

private:
    uint32_t nextId=1;
};
glm::vec3 DirectionToRotation(const glm::vec3& direction);
