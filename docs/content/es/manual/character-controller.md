# Controlador de Personaje (Jolt Virtual)

Además del controlador FPS integrado `PlayerComponent`, Zeal-Engine incluye **`CharacterControllerComponent`**, basado en **`JPH::CharacterVirtual`** de JoltPhysics (`EngineRuntimeZeal/Scene.h` y `PhysicsWorld.h`). Ofrece control total desde scripts C++ sobre movimiento, agachado, plataformas móviles, empuje de cuerpos rígidos y detección de cornisas (ledge grab).

## Campos de `CharacterControllerComponent`

| Campo | Defecto | Descripción |
| --- | --- | --- |
| `radius` | `0.35` | Radio de la cápsula (metros). |
| `height` / `minHeight` | `1.80` / `0.90` | Altura de pie y altura mínima agachado (metros). |
| `slopeLimit` | `50.0` | Ángulo máximo de pendiente transitable (grados). |
| `stepOffset` | `0.40` | Altura máxima de escalón que sube automáticamente (metros). |
| `stickToFloorDistance` | `0.35` | Distancia máxima de anclaje al suelo al bajar pendientes o escaleras (metros). |
| `skinWidth` | `0.02` | Margen de colisión alrededor de la cápsula virtual (metros). |
| `mass` | `70.0` | Masa usada al empujar cuerpos dinámicos (kg). |
| `maxPushStrength` | `100.0` | Fuerza máxima aplicada al empujar cuerpos rígidos (N). |
| `useGravity` / `gravityScale` | `true` / `1.0` | Aplica `Physics::GetGravity() * gravityScale` automáticamente en `PhysicsWorld::Step()`. |
| `enableInnerBody` | `true` | Añade un cuerpo rígido interno en Jolt para que los raycasts y proyectiles detecten al personaje. |
| `enhancedInternalEdgeRemoval` | `true` | Evita enganches en uniones internas de mallas de triángulos. |
| `center` | `(0, 0, 0)` | Desplazamiento local del origen en los pies. |
| `layer` / `layerMask` | `0` / `0xFFFFFFFF` | Capa de colisión y máscara de interacción. |

## Capacidades Principales

- **Movimiento con Deslizamiento**: `CharacterController::Move()` aplica un desplazamiento directo y `MoveAndSlide()` avanza por velocidad deslizándose suavemente por paredes y pendientes.
- **Consultas de Suelo, Pared y Techo**: Obtén todo el estado en una llamada con `CharacterController::GetState(id)` (`CharacterGroundState`: `OnGround`, `OnSteepGround`, `NotSupported`, `InAir`), además de `GetGroundNormal()`, `GetWallNormal()`, `GetCeilingNormal()` y `GetGroundVelocity()` para heredar velocidad de plataformas móviles.
- **Agachado Seguro**: `CharacterController::CanStandUp(id, targetHeight)` y `SetHeight(id, newHeight, checkClearance = true)` evitan atravesar techos bajos al incorporarse.
- **Detección de Cornisas**: `CharacterController::DetectLedge(id, forwardDir, reachDistance, minLedgeHeight, maxLedgeHeight, outLedge)` busca bordes escalables devolviendo `ledgePoint`, `wallNormal`, `topNormal`, `ledgeHeight` y `wallObjectId`.
- **Contactos sin Asignación en Heap**: `CharacterController::GetContactsNonAlloc()` inspecciona contactos activos sin alojar memoria dinámica.

## Ejemplo en C++

```cpp
#include "Component.h"
#include "Input.h"
#include "PhysicsWorld.h"

namespace {
class ThirdPersonMover : public Component {
public:
    using Component::Component;

    void Update(float dt) override {
        const uint32_t id = gameObject.Id();
        if (!CharacterController::Has(id)) return;

        // Agachado con comprobación de espacio libre
        const bool crouch = Input::GetKey(Key::LeftControl);
        if (crouch) {
            CharacterController::SetHeight(id, 1.0f, false);
        } else if (CharacterController::CanStandUp(id, 1.8f)) {
            CharacterController::SetHeight(id, 1.8f, true);
        }

        Vector3 wishDir = Vector3::Zero();
        if (Input::GetKey(Key::W)) wishDir += transform.Forward();
        if (Input::GetKey(Key::S)) wishDir -= transform.Forward();
        if (Input::GetKey(Key::D)) wishDir += transform.Right();
        if (Input::GetKey(Key::A)) wishDir -= transform.Right();
        if (wishDir.Magnitude() > 0.01f) wishDir = wishDir.Normalized();

        const float speed = crouch ? 2.8f : 6.0f;
        Vector3 vel = CharacterController::GetVelocity(id);
        vel.x = wishDir.x * speed;
        vel.z = wishDir.z * speed;

        if (CharacterController::IsGrounded(id) && Input::GetKeyDown(Key::Space)) {
            vel.y = 7.2f;
        }

        // Comprobación de cornisa en el aire
        if (!CharacterController::IsGrounded(id)) {
            CharacterLedgeInfo ledge{};
            if (CharacterController::DetectLedge(id, transform.Forward(), 0.7f, 0.5f, 2.2f, ledge)) {
                // Iniciar escalada usando ledge.ledgePoint
            }
        }

        CharacterController::MoveAndSlide(id, vel, dt);
    }
};

const bool registered = RegisterScript<ThirdPersonMover>("ThirdPersonMover");
}
```

## Referencia API Relacionada

- [API de CharacterController](#/es/api/character-controller)
- [Física (Jolt) y Articulaciones](#/es/manual/physics-jolt)
- [Cámaras Virtuales y Camera Rig](#/es/manual/camera-rig)
