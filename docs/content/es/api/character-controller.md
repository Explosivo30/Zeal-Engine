# CharacterController

**Headers:** `#include "PhysicsWorld.h"`, `#include "Scene.h"` · **Módulo:** `EngineRuntimeZeal`

API estática de gameplay que controla entidades con `CharacterControllerComponent` respaldadas por `JPH::CharacterVirtual` de JoltPhysics. Incluye también el nuevo parámetro opcional `ignoreObjectId` añadido a `PhysicsWorld::Raycast()` y `SphereCast()`.

## Estructuras y Enumeraciones

```cpp
enum class CharacterGroundState : std::uint8_t {
    OnGround = 0,
    OnSteepGround = 1,
    NotSupported = 2,
    InAir = 3
};

struct CharacterContactInfo {
    uint32_t otherObjectId = 0;
    Vector3 point;
    Vector3 normal;
    Vector3 surfaceNormal;
    Vector3 velocity;
    float distance = 0.0f;
    bool isSensor = false;
};

struct CharacterLedgeInfo {
    bool detected = false;
    Vector3 ledgePoint;
    Vector3 wallNormal;
    Vector3 topNormal;
    float ledgeHeight = 0.0f;
    uint32_t wallObjectId = 0;
};

struct CharacterState {
    bool valid = false;
    CharacterGroundState groundState = CharacterGroundState::InAir;
    bool isGrounded = false;
    bool isOnSteepSlope = false;
    bool isOnWall = false;
    bool isOnCeiling = false;
    Vector3 position;
    Vector3 velocity;
    Vector3 groundNormal{ 0.0f, 1.0f, 0.0f };
    Vector3 groundVelocity;
    Vector3 groundPoint;
    uint32_t groundObjectId = 0;
    Vector3 wallNormal;
    uint32_t wallObjectId = 0;
    Vector3 ceilingNormal;
    uint32_t ceilingObjectId = 0;
    float currentHeight = 1.80f;
    float currentRadius = 0.35f;
};
```

## Métodos Estáticos de `CharacterController`

| Firma | Descripción |
| --- | --- |
| `static bool Has(uint32_t objectId)` | Devuelve `true` si `objectId` tiene un controlador virtual activo. |
| `static bool Move(uint32_t objectId, const Vector3& displacement, float deltaTime)` | Aplica un desplazamiento directo resolviendo colisiones. |
| `static bool MoveAndSlide(uint32_t objectId, const Vector3& velocity, float deltaTime)` | Mueve por `velocity` deslizándose a lo largo de muros y pendientes. |
| `static void SetVelocity(uint32_t objectId, const Vector3& velocity)` / `GetVelocity(objectId)` | Establece o lee la velocidad lineal del personaje. |
| `static void AddImpulse(uint32_t objectId, const Vector3& impulse)` | Aplica un impulso instantáneo de velocidad. |
| `static void Teleport(uint32_t objectId, const Vector3& worldFeetPosition)` | Teletransporta inmediatamente la base de los pies a `worldFeetPosition`. |
| `static bool SetHeight(uint32_t objectId, float newHeight, bool checkClearance = true)` / `GetHeight(objectId)` | Cambia la altura de la cápsula (agachado/de pie); cancela si hay techo cuando `checkClearance == true`. |
| `static bool CanStandUp(uint32_t objectId, float targetHeight)` | Comprueba si hay espacio libre superior para `targetHeight`. |
| `static bool IsGrounded(objectId)` / `IsOnWall(objectId)` / `IsOnCeiling(objectId)` | Consultas rápidas booleanas de contacto. |
| `static Vector3 GetGroundNormal(objectId)` / `GetWallNormal(objectId)` / `GetCeilingNormal(objectId)` | Normales de los contactos activos. |
| `static Vector3 GetGroundVelocity(objectId)` | Velocidad lineal de la superficie de apoyo (plataformas móviles). |
| `static CharacterState GetState(uint32_t objectId)` | Devuelve una instantánea completa `CharacterState`. |
| `static std::size_t GetContactsNonAlloc(uint32_t objectId, CharacterContactInfo* outContacts, std::size_t maxContacts)` | Escribe los contactos activos en un buffer del llamador sin alojar memoria dinámica. |
| `static bool DetectLedge(uint32_t objectId, const Vector3& forwardDir, float reachDistance, float minLedgeHeight, float maxLedgeHeight, CharacterLedgeInfo& outLedge)` | Sondea delante y abajo para detectar cornisas escalables. |

## Actualizaciones Relacionadas en `PhysicsWorld`

- `BindScene(Scene* scene)` — Permite que los movimientos inmediatos de `CharacterController` actualicen `Scene` al instante.
- `CharacterCount() const` — Cantidad de controladores virtuales activos.
- `Raycast(..., uint32_t ignoreObjectId = 0u)` y `SphereCast(..., uint32_t ignoreObjectId = 0u)` — Nuevo parámetro opcional para ignorar al propio objeto.

## Ver También

- [Controlador de Personaje (Jolt Virtual)](#/es/manual/character-controller)
- [Physics y PhysicsWorld](#/es/api/physics)
