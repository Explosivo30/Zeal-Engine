# ScriptGameObject

**Header:** `#include "Component.h"` · **Módulo:** `EngineRuntimeZeal`

Identificador ligero y seguro por ID hacia un `GameObject` de la `Scene` activa. Como añadir o eliminar objetos puede realocar `Scene::objects`, `ScriptGameObject` resuelve el objeto subyacente por su `uint32_t` ID bajo demanda.

## Identidad, Tags y Estado Activo

| Firma | Descripción |
| --- | --- |
| `uint32_t Id() const` | Devuelve el ID único `uint32_t` del objeto en la escena. |
| `bool IsValid() const` | Devuelve `true` si el objeto sigue existiendo en la escena. |
| `std::string GetName() const` | Devuelve el nombre del objeto. |
| `void SetName(const std::string& value)` | Cambia el nombre del objeto. |
| `std::string GetTag() const` | Devuelve la etiqueta (`tag`) del objeto. |
| `void SetTag(const std::string& value)` | Asigna la etiqueta del objeto. |
| `bool CompareTag(const std::string& value) const` | Devuelve `true` si el tag coincide exactamente con `value`. |
| `bool IsActiveSelf() const` | Devuelve el estado activo/visible propio del objeto. |
| `bool IsActiveInHierarchy() const` | Devuelve `true` solo si este objeto y todos sus padres están activos. |
| `void SetActive(bool value)` | Activa o desactiva el objeto (dispara `OnEnable`/`OnDisable` en sus scripts). |
| `ScriptTransform GetTransform() const` | Devuelve el `ScriptTransform` asociado a este objeto. |

## Búsqueda, Instanciación y Destrucción

| Firma | Descripción |
| --- | --- |
| `std::optional<ScriptGameObject> Find(const std::string& name) const` | Busca el primer objeto en la escena con el nombre `name`. |
| `std::optional<ScriptGameObject> FindWithTag(const std::string& tag) const` | Busca el primer objeto en la escena con la etiqueta `tag`. |
| `ScriptGameObject Instantiate(const std::string& name, const Vector3& position = {}) const` | Crea un nuevo `GameObject` en `position` y devuelve su handle. |
| `std::optional<ScriptGameObject> InstantiateClone(const Vector3& position) const` | Clona este objeto (componentes y scripts incluidos) en `position`. |
| `bool Destroy()` | Elimina el objeto de la escena y destruye sus scripts adjuntos. |
| `void DontDestroyOnLoad()` | Marca este objeto y sus descendientes para persistir al cambiar de escena con `SceneManager`. |
| `bool IsDontDestroyOnLoad() const` | Devuelve `true` si está marcado como persistente entre escenas. |

## Tiempo Selectivo

| Firma | Descripción |
| --- | --- |
| `std::uint32_t GetTimeChannel() const` | Devuelve el `TimeChannelId` del objeto (por defecto `TimeChannels::World`). |
| `void SetTimeChannel(std::uint32_t channel)` | Asigna el objeto a un canal de `TimeChannels`. |
| `float GetTimeScale() const` | Devuelve el multiplicador de tiempo individual (por defecto `1.0f`). |
| `void SetTimeScale(float scale)` | Establece el multiplicador individual (`0.0f` congela el objeto). |
| `float DeltaTime() const` | Devuelve `Time::DeltaTimeFor(GetTimeChannel(), GetTimeScale())`. |

## Acceso a Componentes

| Firma | Descripción |
| --- | --- |
| `std::vector<Component*> GetRawComponents() const` | Devuelve todos los `Component` C++ activos adjuntos al objeto. |
| `template <class TComponent> TComponent* GetComponent() const` | Busca y hace `dynamic_cast` al primer componente del tipo `TComponent`, o devuelve `nullptr`. |

## Ejemplo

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
