#include "Component.h"
#include "Scene.h"
#include <cstdio>
#include <stdexcept>
#include "../EngineRuntimeZeal/EngineAPI.h"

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
        const glm::vec3 scale = glm::clamp(glm::vec3(value), glm::vec3(MinimumScale), glm::vec3(10000.f));
        ::SetLocalScale(object->transform, scale);
    }
}

void ScriptTransform::Rotate(float xDegrees, float yDegrees, float zDegrees) {
    if (GameObject* object = scene.Find(owner)) object->transform.Rotate(xDegrees, yDegrees, zDegrees);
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
    FILE* output=nullptr;
    if(_wfopen_s(&output,file.c_str(),L"wbx")!=0)
        throw std::runtime_error("The file already exists or could not be created: "+file.string());
    const bool written=std::fwrite(source.data(),1,source.size(),output)==source.size();
    if(std::fclose(output)!=0||!written) {
        std::filesystem::remove(file);
        throw std::runtime_error("Could not save the script.");
    }
}

