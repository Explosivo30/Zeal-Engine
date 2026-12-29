# ScriptGameObject

**Header:** `#include "Component.h"` · **Module:** `EngineRuntimeZeal`

Lightweight, ID-safe handle to a `GameObject` inside the active `Scene`. Because adding or removing objects can reallocate `Scene::objects`, `ScriptGameObject` resolves the underlying object by `uint32_t` ID on demand.

## Identity, Tags & Active State

| Signature | Description |
| --- | --- |
| `uint32_t Id() const` | Returns the unique scene `uint32_t` ID of this object. |
| `bool IsValid() const` | Returns `true` if the object still exists in the scene. |
| `std::string GetName() const` | Returns the object's display name. |
| `void SetName(const std::string& value)` | Renames the object. |
| `std::string GetTag() const` | Returns the object's tag string. |
| `void SetTag(const std::string& value)` | Sets the object's tag string. |
| `bool CompareTag(const std::string& value) const` | Returns `true` if the object's tag equals `value`. |
| `bool IsActiveSelf() const` | Returns the object's own active/visible flag. |
| `bool IsActiveInHierarchy() const` | Returns `true` only if this object and every ancestor are active. |
| `void SetActive(bool value)` | Activates or deactivates the object (triggers `OnEnable`/`OnDisable` on attached scripts). |
| `ScriptTransform GetTransform() const` | Returns a `ScriptTransform` bound to this object. |

## Lookup, Spawning & Destruction

| Signature | Description |
| --- | --- |
| `std::optional<ScriptGameObject> Find(const std::string& name) const` | Finds the first object in the scene matching `name`. |
| `std::optional<ScriptGameObject> FindWithTag(const std::string& tag) const` | Finds the first object in the scene matching `tag`. |
| `ScriptGameObject Instantiate(const std::string& name, const Vector3& position = {}) const` | Creates a new `GameObject` at `position` and returns its handle. |
| `std::optional<ScriptGameObject> InstantiateClone(const Vector3& position) const` | Clones this object (including components and scripts) at `position`. |
| `bool Destroy()` | Removes this object from the scene and destroys its attached scripts. |
| `void DontDestroyOnLoad()` | Marks this object and its descendants to persist across `SceneManager` transitions. |
| `bool IsDontDestroyOnLoad() const` | Returns `true` if marked persistent across scene loads. |

## Selective Time

| Signature | Description |
| --- | --- |
| `std::uint32_t GetTimeChannel() const` | Returns the object's `TimeChannelId` (default `TimeChannels::World`). |
| `void SetTimeChannel(std::uint32_t channel)` | Assigns the object to a `TimeChannels` channel. |
| `float GetTimeScale() const` | Returns the per-object time multiplier (default `1.0f`). |
| `void SetTimeScale(float scale)` | Sets the per-object time multiplier (`0.0f` freezes the object). |
| `float DeltaTime() const` | Returns `Time::DeltaTimeFor(GetTimeChannel(), GetTimeScale())`. |

## Component Access

| Signature | Description |
| --- | --- |
| `std::vector<Component*> GetRawComponents() const` | Returns all active C++ `Component` instances attached to this object. |
| `template <class TComponent> TComponent* GetComponent() const` | Dynamically casts and returns the first attached component of type `TComponent`, or `nullptr`. |

## Example

```cpp
void SpawnProjectile() {
    if (auto templateObj = gameObject.Find("BulletTemplate")) {
        Vector3 muzzle = transform.GetPosition() + transform.Forward() * 1.2f;
        if (auto clone = templateObj->InstantiateClone(muzzle)) {
            clone->SetTag("Projectile");
            clone->SetActive(true);
        }
    }
}
```
