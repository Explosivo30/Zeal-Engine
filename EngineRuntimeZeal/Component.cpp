#include "ZealConstants.h"
#include "Component.h"
#include "Scene.h"
#include <cstdio>
#include <stdexcept>
#include "EngineAPI.h"
#include "Platform.h"
#include "ScriptRunner.h"
#include "ZealTime.h"

Component::~Component() = default;

std::map<std::string, ScriptFactory>& ScriptTypes() {
    static std::map<std::string, ScriptFactory> types;
    return types;
}


Vector3 ScriptTransform::GetPosition() const {
    return glm::vec3(scene.WorldMatrix(owner)[3]);
}

void ScriptTransform::SetPosition(const Vector3& value) {
    const GameObject* object = scene.Find(owner);
    if (!object) return;
    if (!object->parent) {
        SetLocalPosition(value);
        return;
    }
    const glm::mat4 parentWorld = scene.WorldMatrix(object->parent);
    SetLocalPosition(glm::vec3(glm::inverse(parentWorld) * glm::vec4(glm::vec3(value), 1.f)));
}

Vector3 ScriptTransform::GetLocalPosition() const {
    if (const GameObject* object = scene.Find(owner)) return object->transform.position;
    return {};
}

void ScriptTransform::SetLocalPosition(const Vector3& value) {
    if (GameObject* object = scene.Find(owner)) ::SetLocalPosition(object->transform, value);
}

Vector3 ScriptTransform::GetLocalRotation() const {
    if (const GameObject* object = scene.Find(owner)) return object->transform.rotation;
    return {};
}

void ScriptTransform::SetLocalRotation(const Vector3& value) {
    if (GameObject* object = scene.Find(owner)) ::SetLocalRotation(object->transform, value);
}

Vector3 ScriptTransform::GetLocalScale() const {
    if (const GameObject* object = scene.Find(owner)) return object->transform.scale;
    return {};
}

void ScriptTransform::SetLocalScale(const Vector3& value) {
    if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z)) return;
    if (GameObject* object = scene.Find(owner)) {
        const glm::vec3 scale = glm::clamp(glm::vec3(value), glm::vec3(MinimumScale), glm::vec3(ZealConstants::Scene::MaxScale));
        ::SetLocalScale(object->transform, scale);
    }
}

void ScriptTransform::Rotate(float xDegrees, float yDegrees, float zDegrees) {
    if (GameObject* object = scene.Find(owner)) object->transform.Rotate(xDegrees, yDegrees, zDegrees);
}

Quaternion ScriptTransform::GetRotation() const
{
    const glm::mat4 world = scene.WorldMatrix(owner);
    const std::optional<Transform> worldTransform = Transform::FromMatrix(world);

    if (!worldTransform.has_value())
    {
        return Quaternion{};
    }
    else
    {
        return Quaternion::Euler(worldTransform->rotation);
    }

}

void ScriptTransform::SetRotation(const Quaternion& value)
{
    const GameObject* object = scene.Find(owner);
    if (object == nullptr) return;

    if (object->parent == 0)
    {
        SetLocalRotation(value.Normalized().ToEuler());
    }
    else
    {
        const Quaternion parentWorld = ScriptTransform(scene, object->parent).GetRotation();
        const Quaternion local = parentWorld.Inverse() * value.Normalized();
        SetLocalRotation(local.ToEuler());
    }
}

Vector3 ScriptTransform::Forward() const
{
    return GetRotation().Rotate(Vector3(0.0f, 0.0f, -1.0f)).Normalized();
}

Vector3 ScriptTransform::Right() const
{
    return GetRotation().Rotate(Vector3(1.0f, 0.0f, 0.0f)).Normalized();
}

Vector3 ScriptTransform::Up() const
{
    return GetRotation().Rotate(Vector3(0.0f, 1.0f, 0.0f)).Normalized();
}

void ScriptTransform::LookAt(const Vector3& worldTarget)
{
    const Vector3 direction = worldTarget - GetPosition();
    if (direction.Magnitude() < 0.00001f)
    {
        return; //Do not look to my own pos
    }

    const glm::vec3 euler = DirectionToRotation(glm::vec3(direction));
    SetRotation(Quaternion::Euler(euler));
}

bool ScriptTransform::SetParent(GameObjectReference parent)
{
    return scene.SetParent(owner, parent.id);
}

std::optional<ScriptTransform> ScriptTransform::GetParent() const
{
    const GameObject* object = scene.Find(owner);

    if (object == nullptr || object->parent == 0 || scene.Find(object->parent) == nullptr)
    {
        return std::nullopt;
    }
    else
    {
        return ScriptTransform(scene, object->parent);
    }
}

std::optional<ScriptTransform> ScriptTransform::FindTransform(GameObjectReference target) const
{
    if (target.id == 0 || scene.Find(target.id) == nullptr)
        return std::nullopt;

    return ScriptTransform(scene, target.id);
}

ScriptGameObject ScriptTransform::GetGameObject() const {
    return ScriptGameObject(scene, owner);
}

bool ScriptGameObject::IsValid() const {
    return scene.Find(owner) != nullptr;
}

std::string ScriptGameObject::GetName() const {
    if (const GameObject* object = scene.Find(owner)) return object->name;
    return {};
}

void ScriptGameObject::SetName(const std::string& value) {
    if (GameObject* object = scene.Find(owner)) object->name = value.substr(0, 127);
}

std::string ScriptGameObject::GetTag() const {
    if (const GameObject* object = scene.Find(owner)) return object->tag;
    return {};
}

void ScriptGameObject::SetTag(const std::string& value) {
    if (GameObject* object = scene.Find(owner)) object->tag = value.substr(0, 127);
}

bool ScriptGameObject::CompareTag(const std::string& value) const {
    const GameObject* object = scene.Find(owner);
    return object != nullptr && object->tag == value;
}

bool ScriptGameObject::IsActiveSelf() const {
    const GameObject* object = scene.Find(owner);
    return object != nullptr && object->visible;
}

bool ScriptGameObject::IsActiveInHierarchy() const {
    return scene.Find(owner) != nullptr && scene.IsVisible(owner);
}

void ScriptGameObject::SetActive(bool value) {
    if (GameObject* object = scene.Find(owner)) object->visible = value;
}

ScriptTransform ScriptGameObject::GetTransform() const {
    return ScriptTransform(scene, owner);
}

std::optional<ScriptGameObject> ScriptGameObject::Find(const std::string& name) const
{
    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        if (scene.objects[i].name == name)
        {
            return ScriptGameObject(scene, scene.objects[i].id);
        }
    }
    return std::nullopt;
}

std::optional<ScriptGameObject> ScriptGameObject::FindWithTag(const std::string& tag) const
{
    for (std::size_t i = 0; i < scene.objects.size(); i++)
    {
        if (scene.objects[i].tag == tag)
        {
            return ScriptGameObject(scene, scene.objects[i].id);
        }
       
    }
    return std::nullopt;
}

ScriptGameObject ScriptGameObject::Instantiate(const std::string& name, const Vector3& position) const
{
    GameObject object;
    object.name = name;
    object.transform.position = glm::vec3(position);
    const uint32_t newId = scene.Add(std::move(object));
    return ScriptGameObject(scene, newId);
}

std::optional<ScriptGameObject> ScriptGameObject::InstantiateClone(const Vector3& position) const
{
    const GameObject* source = scene.Find(owner);
    if (source == nullptr)
    {
        return std::nullopt;
    }
    GameObject copy = *source;
    copy.id = 0;
    copy.parent = 0;
    copy.transform.position = glm::vec3(position);
    const uint32_t newId = scene.Add(std::move(copy));
    if (ScriptRunner* runner = ScriptRunner::Active())
    {
        runner->InstantiateObjectScripts(scene, newId);
    }
    return ScriptGameObject(scene, newId);
}

bool ScriptGameObject::Destroy()
{
    return scene.Remove(owner);
}

void ScriptGameObject::DontDestroyOnLoad()
{
    if (GameObject* object = scene.Find(owner))
    {
        object->dontDestroyOnLoad = true;
    }
}

bool ScriptGameObject::IsDontDestroyOnLoad() const
{
    const GameObject* object = scene.Find(owner);
    return object != nullptr && object->dontDestroyOnLoad;
}

std::uint32_t ScriptGameObject::GetTimeChannel() const
{
    const GameObject* object = scene.Find(owner);
    return (object != nullptr) ? object->timeChannel : TimeChannels::World;
}

void ScriptGameObject::SetTimeChannel(std::uint32_t channel)
{
    if (GameObject* object = scene.Find(owner))
    {
        object->timeChannel = channel;
    }
}

float ScriptGameObject::GetTimeScale() const
{
    const GameObject* object = scene.Find(owner);
    return (object != nullptr) ? object->timeScale : 1.0f;
}

void ScriptGameObject::SetTimeScale(float scale)
{
    if (GameObject* object = scene.Find(owner))
    {
        object->timeScale = (scale < 0.0f) ? 0.0f : scale;
    }
}

float ScriptGameObject::DeltaTime() const
{
    const GameObject* object = scene.Find(owner);
    if (object == nullptr)
    {
        return Time::DeltaTime();
    }
    return Time::DeltaTimeFor(object->timeChannel, object->timeScale);
}

std::vector<Component*> ScriptGameObject::GetRawComponents() const
{
    ScriptRunner* runner = ScriptRunner::Active();
    if (runner == nullptr)
    {
        return {};
    }
    return runner->GetComponents(owner);
}

void CreateScriptSource(const std::filesystem::path& project,const std::string& name) {
    if(name.empty()||name.size()>63||name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos)
        throw std::runtime_error("Use letters, numbers or underscores in the script name.");
    if(ScriptTypes().count(name))throw std::runtime_error("A component with that name already exists.");
    const auto folder=project/"Scripts";
    std::filesystem::create_directories(folder);
    const auto file=folder/("Script_"+name+".cpp");
    const std::string source="#include \"Component.h\"\n\nnamespace {\nclass Script_"+name+" : public Component {\n"
        "public:\n    using Component::Component;\n\n    void Start() override {\n    }\n\n"
        "    void Update(float deltaTime) override {\n    }\n};\n\n"
        "const bool registered = RegisterScript<Script_"+name+">(\""+name+"\");\n}\n";
    Zeal::Platform::CreateFileExclusive(file, source);
}

