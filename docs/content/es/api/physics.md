# Physics y PhysicsWorld

**Header:** `#include "PhysicsWorld.h"` · **Módulo:** `EngineRuntimeZeal`

`Physics` es la fachada estática de gameplay vinculada al `PhysicsWorld` activo (JoltPhysics). Todas las mutaciones (`AddForce`, `AddImpulse`, `SetVelocity`, `MovePosition`) se encolan de forma segura y se aplican justo antes de cada paso de física.

## Estructuras

```cpp
struct RaycastHit {
    Vector3 point;
    Vector3 normal;
    float distance = 0.0f;
    uint32_t objectId = 0;
};

struct CollisionContact {
    uint32_t otherObjectId = 0;
    Vector3 point;
    Vector3 normal;
    float penetrationDepth = 0.0f;
    float impulse = 0.0f;
    Vector3 relativeVelocity;
    bool isTrigger = false;
};
```

## Control de Cuerpos Rígidos y Articulaciones (`Physics::`)

| Firma | Descripción |
| --- | --- |
| `static void AddForce(uint32_t objectId, const Vector3& force)` | Aplica una fuerza continua (Newtons) en el siguiente paso de física. |
| `static void AddImpulse(uint32_t objectId, const Vector3& impulse)` | Aplica un cambio instantáneo de momento (`kg·m/s`). |
| `static void SetVelocity(uint32_t objectId, const Vector3& velocity)` | Establece directamente la velocidad lineal. |
| `static Vector3 GetVelocity(uint32_t objectId)` | Devuelve la velocidad lineal actual en Jolt. |
| `static Vector3 GetLogicalVelocity(uint32_t objectId)` | Devuelve la velocidad lógica conservada incluso con tiempo congelado. |
| `static bool IsTimeFrozen(uint32_t objectId)` | Devuelve `true` si el cuerpo está congelado mediante Tiempo Selectivo. |
| `static void MovePosition(uint32_t objectId, const Vector3& position)` | Desplaza un cuerpo `Kinematic` o dinámico a `position`. |
| `static void SetGravity(const Vector3& gravity)` / `GetGravity()` | Cambia o consulta el vector de gravedad global. |
| `static void BreakJoint(uint32_t objectId)` | Rompe el `JointComponent` activo de `objectId`. |
| `static void SetJointMotor(uint32_t objectId, bool enabled, float targetVelocity, float maxForce = 50.0f)` | Activa o ajusta el motor de un joint `Hinge` o `Slider` en ejecución. |
| `static bool GetCurrentCollision(CollisionContact& outContact)` | Rellena los datos del contacto actual; válida dentro de `OnCollisionEnter/Stay/Exit` y `OnTriggerEnter/Stay/Exit`. |

## Consultas Espaciales (`Physics::`)

Todas las consultas aceptan `layerMask` (por defecto `0xFFFFFFFFu`) e `ignoreTriggers` (por defecto `true`). Las variantes `NonAlloc` escriben en buffers del llamador sin asignaciones en heap y manteniendo seguridad ABI.

| Firma | Descripción |
| --- | --- |
| `static bool Raycast(const Vector3& origin, const Vector3& direction, float maxDistance, RaycastHit& outHit, uint32_t layerMask = 0xFFFFFFFFu, bool ignoreTriggers = true)` | Impacto más cercano a lo largo del rayo. |
| `static size_t RaycastAllNonAlloc(origin, direction, maxDistance, RaycastHit* outHits, size_t maxHits, layerMask = 0xFFFFFFFFu, ignoreTriggers = true)` | Escribe hasta `maxHits` impactos y devuelve el total encontrado. |
| `static bool SphereCast(origin, float radius, direction, maxDistance, RaycastHit& outHit, ...)` | Barrido de una esfera a lo largo de `direction`. |
| `static bool CapsuleCast(point1, point2, float radius, direction, maxDistance, RaycastHit& outHit, ...)` | Barrido de una cápsula definida por `point1` y `point2`. |
| `static bool BoxCast(center, halfExtents, const Quaternion& orientation, direction, maxDistance, RaycastHit& outHit, ...)` | Barrido de una caja orientada. |
| `static size_t OverlapSphereNonAlloc(center, float radius, uint32_t* outObjectIds, size_t maxResults, ...)` | Devuelve los colisionadores que solapan una esfera. |
| `static size_t OverlapBoxNonAlloc(center, halfExtents, orientation, uint32_t* outObjectIds, size_t maxResults, ...)` | Devuelve los colisionadores que solapan una caja orientada. |

## Ejemplo: Onda Expansiva

```cpp
uint32_t hitIds[32];
const std::size_t count = Physics::OverlapSphereNonAlloc(center, 5.0f, hitIds, 32);
for (std::size_t i = 0; i < count; ++i) {
    Physics::AddImpulse(hitIds[i], {0.0f, 10.0f, 0.0f});
}
```
