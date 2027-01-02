#pragma once
#include "EngineExport.h"
#include "Input.h"
#include "Polar.h"
#include "Quaternion.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <optional>
#include <vector>
#include "ScriptFields.h"

class Scene;
class ScriptGameObject;
class Component;

// Resolve by ID: adding another GameObject can relocate the scene's object array.
class ScriptTransform {
public:
    ENGINE_API std::optional<ScriptTransform> FindTransform(GameObjectReference target) const;
    ScriptTransform(Scene& scene, uint32_t owner) : scene(scene), owner(owner) {}
    ENGINE_API ScriptGameObject GetGameObject() const;

    ENGINE_API Vector3 GetPosition() const;
    ENGINE_API void SetPosition(const Vector3& value);
    ENGINE_API Vector3 GetLocalPosition() const;
    ENGINE_API void SetLocalPosition(const Vector3& value);

    ENGINE_API Vector3 GetLocalRotation() const;
    ENGINE_API void SetLocalRotation(const Vector3& value);

    ENGINE_API Vector3 GetLocalScale() const;
    ENGINE_API void SetLocalScale(const Vector3& value);

    ENGINE_API void Rotate(float xDegrees, float yDegrees, float zDegrees);

    ENGINE_API Quaternion GetRotation() const;
    ENGINE_API void SetRotation(const Quaternion& value);
    ENGINE_API Vector3 Forward() const;
    ENGINE_API Vector3 Right() const;
    ENGINE_API Vector3 Up() const;
    ENGINE_API void LookAt(const Vector3& worldTarget);
    ENGINE_API bool SetParent(GameObjectReference parent);
    ENGINE_API std::optional<ScriptTransform> GetParent() const;
    void RemapOwnerId(uint32_t newOwner) { owner = newOwner; }
private:
    Scene& scene;
    uint32_t owner;
};

class ScriptGameObject {
public:
    ScriptGameObject(Scene& scene, uint32_t owner) : scene(scene), owner(owner) {}

    uint32_t Id() const { return owner; }
    void RemapOwnerId(uint32_t newOwner) { owner = newOwner; }

    ENGINE_API bool IsValid() const;

    ENGINE_API std::string GetName() const;
    ENGINE_API void SetName(const std::string& value);

    ENGINE_API std::string GetTag() const;
    ENGINE_API void SetTag(const std::string& value);

    ENGINE_API bool CompareTag(const std::string& value) const;

    ENGINE_API bool IsActiveSelf() const;
    ENGINE_API bool IsActiveInHierarchy() const;

    ENGINE_API void SetActive(bool value);

    ENGINE_API ScriptTransform GetTransform() const;

    ENGINE_API std::optional<ScriptGameObject> Find(const std::string& name) const;

    ENGINE_API std::optional<ScriptGameObject> FindWithTag(const std::string& tag) const;

    ENGINE_API ScriptGameObject Instantiate(const std::string& name, const Vector3& position = {}) const;

    ENGINE_API std::optional<ScriptGameObject> InstantiateClone(const Vector3& position) const;

    ENGINE_API bool Destroy();

    ENGINE_API void DontDestroyOnLoad();
    ENGINE_API bool IsDontDestroyOnLoad() const;

    // Selective time channel & per-object scale (prepares v1.2 Selective Time and Zeal Director)
    ENGINE_API std::uint32_t GetTimeChannel() const;
    ENGINE_API void SetTimeChannel(std::uint32_t channel);
    ENGINE_API float GetTimeScale() const;
    ENGINE_API void SetTimeScale(float scale);
    ENGINE_API float DeltaTime() const;

    ENGINE_API std::vector<Component*> GetRawComponents() const;



    template <class TComponent>
    TComponent* GetComponent() const
    {
        const std::vector<Component*> list = GetRawComponents();
        for (std::size_t i = 0; i < list.size(); i++)
        {
            TComponent* typed = dynamic_cast<TComponent*>(list[i]);
            if (typed != nullptr)
            {
                return typed;
            }
        }
        return nullptr;
    }

private:
    Scene& scene;
    uint32_t owner;
};



#if defined(__GNUC__) || defined(__clang__)
class __attribute__((visibility("default"))) Component {
#else
class Component {
#endif
public:
    explicit Component(ScriptGameObject owner) : gameObject(owner), transform(owner.GetTransform()) {}
    ENGINE_API virtual ~Component();
    const ScriptGameObject& GetGameObject() const { return gameObject; }
    virtual void SerializeFields(FieldVisual&) {}
    virtual void Awake () {}
    virtual void OnEnable() {}
    virtual void Start() {}
    virtual void FixedUpdate(float) {}
    virtual void Update(float) {}
    virtual void LateUpdate(float) {}
    virtual void OnDisable() {}
    virtual void OnDestroy() {}

    virtual void OnCollisionEnter(ScriptGameObject) {}
    virtual void OnCollisionStay(ScriptGameObject) {}
    virtual void OnCollisionExit(ScriptGameObject) {}
    virtual void OnTriggerEnter(ScriptGameObject) {}
    virtual void OnTriggerStay(ScriptGameObject) {}
    virtual void OnTriggerExit(ScriptGameObject) {}

    // Extensible event hook for future systems (Destruction, Zeal Director, Animation cues) without vtable breaks
    virtual void OnEvent(const char* eventName, const void* payload) {
        (void)eventName;
        (void)payload;
    }

    bool IsEnabled() const { return enabled; }
    void SetEnabled(bool value) { enabled = value; }
    void RemapOwnerId(uint32_t newOwner) {
        gameObject.RemapOwnerId(newOwner);
        transform.RemapOwnerId(newOwner);
    }

    //True Rotation


protected:
    ScriptGameObject gameObject;
    ScriptTransform transform;

private:
    bool enabled = true;
};



using ScriptFactory = std::unique_ptr<Component>(*)(ScriptGameObject);
#ifdef ZEAL_SCRIPT_MODULE
std::map<std::string, ScriptFactory>& ScriptTypes();
#else
ENGINE_API std::map<std::string, ScriptFactory>& ScriptTypes();
#endif
ENGINE_API void CreateScriptSource(const std::filesystem::path& project,const std::string& name);

template<class Script>
bool RegisterScript(const char* name) {
    return ScriptTypes().emplace(name, +[](ScriptGameObject owner) -> std::unique_ptr<Component> {
        return std::make_unique<Script>(owner);
    }).second;
}


