# ScriptTransform

**Header:** `#include "Component.h"` · **Module:** `EngineRuntimeZeal`

ID-safe transform interface available on every `Component` as `transform` (or via `ScriptGameObject::GetTransform()`).

> [!NOTE]
> Local Euler rotations follow intrinsic `Z * Y * X` order in **degrees** (`Quaternion::Euler` matches `Transform::Matrix`).

## Position, Rotation & Scale

| Signature | Description |
| --- | --- |
| `ScriptGameObject GetGameObject() const` | Returns the owning `ScriptGameObject`. |
| `Vector3 GetPosition() const` | Returns the world-space position. |
| `void SetPosition(const Vector3& value)` | Moves the object to a world-space position (respecting parent hierarchy). |
| `Vector3 GetLocalPosition() const` | Returns the position relative to the parent transform. |
| `void SetLocalPosition(const Vector3& value)` | Sets the local position relative to the parent. |
| `Vector3 GetLocalRotation() const` | Returns local Euler angles in degrees `(x, y, z)`. |
| `void SetLocalRotation(const Vector3& value)` | Sets local Euler angles in degrees. |
| `Quaternion GetRotation() const` | Returns the world-space orientation as a `Quaternion`. |
| `void SetRotation(const Quaternion& value)` | Sets the world-space orientation from a `Quaternion`. |
| `Vector3 GetLocalScale() const` | Returns the local scale vector. |
| `void SetLocalScale(const Vector3& value)` | Sets the local scale vector. |
| `void Rotate(float xDegrees, float yDegrees, float zDegrees)` | Applies an incremental Euler rotation in degrees. |

## Orientation & Hierarchy

| Signature | Description |
| --- | --- |
| `Vector3 Forward() const` | Returns the normalized world-space forward direction vector. |
| `Vector3 Right() const` | Returns the normalized world-space right direction vector. |
| `Vector3 Up() const` | Returns the normalized world-space up direction vector. |
| `void LookAt(const Vector3& worldTarget)` | Rotates the object so its forward axis faces `worldTarget`. |
| `bool SetParent(GameObjectReference parent)` | Reparents this object under `parent` (pass `{0}` to detach to scene root). |
| `std::optional<ScriptTransform> GetParent() const` | Returns the parent's `ScriptTransform`, or `std::nullopt` if at root. |
| `std::optional<ScriptTransform> FindTransform(GameObjectReference target) const` | Resolves a serialized `GameObjectReference` to its live `ScriptTransform`. |

## Example

```cpp
#include "Component.h"

namespace {
class TurretAim : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("target", "Target Object", targetRef);
    }

    void Update(float) override {
        if (auto target = transform.FindTransform(targetRef)) {
            transform.LookAt(target->GetPosition());
        }
    }

private:
    GameObjectReference targetRef;
};

const bool registered = RegisterScript<TurretAim>("TurretAim");
}
```
