#pragma once
#include "Input.h"
#include "../EngineRuntimeZeal/Polar.h"
#include "../EngineRuntimeZeal/Quaternion.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <optional>

class Scene;
class ScriptGameObject;

struct GameObjectReference
{
    std::uint32_t id = 0;
};

// Resolve by ID: adding another GameObject can relocate the scene's object array.
#ifdef ZEAL_SCRIPT_MODULE
#define ZEAL_SCRIPT_HOST __declspec(dllimport)
#else
#define ZEAL_SCRIPT_HOST __declspec(dllexport)
#endif
class ScriptTransform {
public:
    ZEAL_SCRIPT_HOST std::optional<ScriptTransform> FindTransform(GameObjectReference target) const;
    ScriptTransform(Scene& scene, uint32_t owner) : scene(scene), owner(owner) {}
    ZEAL_SCRIPT_HOST ScriptGameObject GetGameObject() const;
    __declspec(property(get = GetGameObject)) ScriptGameObject gameObject;


    ZEAL_SCRIPT_HOST Vector3 GetPosition() const;
    ZEAL_SCRIPT_HOST void SetPosition(const Vector3& value);
        ZEAL_SCRIPT_HOST Vector3 GetLocalPosition() const;
    ZEAL_SCRIPT_HOST void SetLocalPosition(const Vector3& value);
    __declspec(property(get=GetPosition, put=SetPosition)) Vector3 position;
    __declspec(property(get=GetLocalPosition, put=SetLocalPosition)) Vector3 localPosition;


    ZEAL_SCRIPT_HOST Vector3 GetLocalRotation() const;
    ZEAL_SCRIPT_HOST void SetLocalRotation(const Vector3& value);
    __declspec(property(get=GetLocalRotation, put=SetLocalRotation)) Vector3 localRotation;


    ZEAL_SCRIPT_HOST Vector3 GetLocalScale() const;
    ZEAL_SCRIPT_HOST void SetLocalScale(const Vector3& value);
    __declspec(property(get=GetLocalScale, put=SetLocalScale)) Vector3 localScale;


    ZEAL_SCRIPT_HOST void Rotate(float xDegrees, float yDegrees, float zDegrees);
private:
    Scene& scene;
    uint32_t owner;
};

class ScriptGameObject {
public:
    ScriptGameObject(Scene& scene, uint32_t owner) : scene(scene), owner(owner) {}

    uint32_t Id() const { return owner; }

    ZEAL_SCRIPT_HOST bool IsValid() const;

    ZEAL_SCRIPT_HOST std::string GetName() const;
    ZEAL_SCRIPT_HOST void SetName(const std::string& value); 
    __declspec(property(get = GetName, put = SetName)) std::string name;

    ZEAL_SCRIPT_HOST std::string GetTag() const;
    ZEAL_SCRIPT_HOST void SetTag(const std::string& value);
    __declspec(property(get = GetTag, put = SetTag)) std::string tag;


    ZEAL_SCRIPT_HOST bool CompareTag(const std::string& value) const;

    ZEAL_SCRIPT_HOST bool IsActiveSelf() const;
    ZEAL_SCRIPT_HOST bool IsActiveInHierarchy() const;


    ZEAL_SCRIPT_HOST void SetActive(bool value);


    ZEAL_SCRIPT_HOST ScriptTransform GetTransform() const;
    __declspec(property(get = GetTransform)) ScriptTransform transform;

private:
    Scene& scene;
    uint32_t owner;
};

class FieldVisual
{
public:
    
    ~FieldVisual() = default;
    virtual void Float(const char* key, const char* label, float& value) = 0;
    virtual void Object(const char*, const char*, GameObjectReference&) {}

    void Vector(const std::string& key, const std::string& label, Vector3& value)
    {
        Float((key + ".x").c_str(), (label + " X").c_str(), value.x);
        Float((key + ".y").c_str(), (label + " Y").c_str(), value.y);
        Float((key + ".z").c_str(), (label + " Z").c_str(), value.z);
    }

private:

};


class Component {
public:
    explicit Component(ScriptGameObject owner) : gameObject(owner), transform(owner.GetTransform()) {}
    virtual ~Component() = default;
    virtual void SerializeFields(FieldVisual&) {}
    virtual void Start() {}
    virtual void Update(float) {}
protected:
    ScriptGameObject gameObject;
    ScriptTransform transform;
};



using ScriptFactory = std::unique_ptr<Component>(*)(ScriptGameObject);
std::map<std::string, ScriptFactory>& ScriptTypes();
void CreateScriptSource(const std::filesystem::path& project,const std::string& name);

template<class Script>
bool RegisterScript(const char* name) {
    return ScriptTypes().emplace(name, +[](ScriptGameObject owner) -> std::unique_ptr<Component> {
        return std::make_unique<Script>(owner);
    }).second;
}


