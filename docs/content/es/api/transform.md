# ScriptTransform

**Header:** `#include "Component.h"` · **Módulo:** `EngineRuntimeZeal`

Interfaz de transformación segura por ID disponible en cualquier `Component` como `transform` (o mediante `ScriptGameObject::GetTransform()`).

> [!NOTE]
> Las rotaciones Euler locales siguen el orden intrínseco `Z * Y * X` en **grados** (`Quaternion::Euler` coincide con `Transform::Matrix`).

## Posición, Rotación y Escala

| Firma | Descripción |
| --- | --- |
| `ScriptGameObject GetGameObject() const` | Devuelve el `ScriptGameObject` propietario. |
| `Vector3 GetPosition() const` | Devuelve la posición en espacio de mundo. |
| `void SetPosition(const Vector3& value)` | Mueve el objeto a una posición de mundo (respetando la jerarquía padre). |
| `Vector3 GetLocalPosition() const` | Devuelve la posición relativa al padre. |
| `void SetLocalPosition(const Vector3& value)` | Establece la posición local respecto al padre. |
| `Vector3 GetLocalRotation() const` | Devuelve los ángulos Euler locales en grados `(x, y, z)`. |
| `void SetLocalRotation(const Vector3& value)` | Establece los ángulos Euler locales en grados. |
| `Quaternion GetRotation() const` | Devuelve la orientación global como `Quaternion`. |
| `void SetRotation(const Quaternion& value)` | Establece la orientación global a partir de un `Quaternion`. |
| `Vector3 GetLocalScale() const` | Devuelve el vector de escala local. |
| `void SetLocalScale(const Vector3& value)` | Establece el vector de escala local. |
| `void Rotate(float xDegrees, float yDegrees, float zDegrees)` | Aplica una rotación incremental en grados. |

## Orientación y Jerarquía

| Firma | Descripción |
| --- | --- |
| `Vector3 Forward() const` | Vector unitario frontal en espacio de mundo. |
| `Vector3 Right() const` | Vector unitario derecho en espacio de mundo. |
| `Vector3 Up() const` | Vector unitario superior en espacio de mundo. |
| `void LookAt(const Vector3& worldTarget)` | Rota el objeto para que su eje frontal apunte a `worldTarget`. |
| `bool SetParent(GameObjectReference parent)` | Reemparenta el objeto bajo `parent` (pasa `{0}` para moverlo a la raíz de escena). |
| `std::optional<ScriptTransform> GetParent() const` | Devuelve el `ScriptTransform` del padre, o `std::nullopt` si es raíz. |
| `std::optional<ScriptTransform> FindTransform(GameObjectReference target) const` | Resuelve un `GameObjectReference` serializado a su `ScriptTransform` activo. |

## Ejemplo

```cpp
#include "Component.h"

namespace {
class TurretAim : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("target", "Objetivo", targetRef);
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
