# Física (Jolt) y Articulaciones

Zeal-Engine integra **JoltPhysics** tras una interfaz PIMPL limpia (`PhysicsWorld` en `EngineRuntimeZeal/PhysicsWorld.h`) para que los scripts de usuario nunca dependan de los headers de Jolt y ejecuten automáticamente los trabajos de física en el pool de hilos compartido `Zeal::JobSystem`.

## Colliders y RigidBodies

### `ColliderComponent`

| Campo | Valores / Defecto | Descripción |
| --- | --- | --- |
| `type` | `Box`, `Sphere`, `Capsule`, `ConvexHull`, `Mesh` | Primitiva o geometría convexa/malla de colisión. |
| `useMeshBounds` | `true` | Ajusta automáticamente las dimensiones al volumen de la malla del `GameObject`. |
| `isTrigger` | `false` | Convierte el colisionador en un sensor no sólido que dispara `OnTriggerEnter/Stay/Exit`. |
| `center`, `size`, `radius`, `height` | — | Desplazamiento y dimensiones manuales cuando `useMeshBounds` es `false`. |
| `layer` | `0..31` | Índice de capa de colisión. |
| `layerMask` | `0xFFFFFFFF` | Máscara de bits de 32 bits con las capas con las que interactúa. |

### `RigidBodyComponent`

- **`bodyType`**:
  - `Static` — Geometría fija del escenario (suelos, muros, terreno).
  - `Kinematic` — Objetos móviles controlados por script (ascensores, puertas) mediante `Physics::MovePosition()`.
  - `Dynamic` — Simulación completa de cuerpo rígido por gravedad, fuerzas, impulsos y colisiones.
- **Parámetros físicos**: `mass`, `linearDamping`, `angularDamping`, `gravityScale`, `friction`, `restitution`, `useGravity`, `continuousCollision` (CCD para proyectiles rápidos).
- **Bloqueo de ejes**: `freezePosX/Y/Z` y `freezeRotX/Y/Z`.

## Articulaciones (`JointComponent`)

Conecta dos cuerpos rígidos—o ancla un cuerpo al mundo estático (`connectedBodyId == 0`)—con cinco tipos de restricción (`JointType`):

| `JointType` | Uso Habitual |
| --- | --- |
| `Fixed` | Suelda rígidamente dos cuerpos hasta superar `breakForce`. |
| `Hinge` | Rotación en un eje (puertas, ruedas, palancas) con `useLimits`, `useSpring` y `useMotor` opcionales. |
| `Slider` | Traslación en un eje (pistones, puertas correderas) con límites lineales y motor. |
| `Distance` | Mantiene un rango de distancia (`limitMin`–`limitMax`) con amortiguación elástica opcional. |
| `Cone` | Límite angular cónico tipo rótula (ragdolls, cadenas colgantes). |

En ejecución puedes accionar motores o romper articulaciones con `Physics::SetJointMotor(id, enabled, targetVelocity, maxForce)` y `Physics::BreakJoint(id)`.

## Controlador de Personaje Integrado (`PlayerComponent`)

`PlayerComponent` ofrece un controlador de cápsula en primera persona con aceleración en suelo y aire estilo Source/Quake (`groundAcceleration`, `airAcceleration`, `airSpeedCap`, `friction`, `stopSpeed`), agachado (`height` / `crouchHeight`, `eyeHeight` / `crouchEyeHeight`), subida de escalones y pendientes (`stepHeight`, `maxSlope`), salto y sensibilidad de ratón.

## Integración con Tiempo Selectivo

La física respeta el `timeChannel` y `timeScale` de cada `GameObject`. Cuando un canal o entidad se congela (`EffectiveScale == 0`), `Physics::IsTimeFrozen(id)` devuelve `true` y `Physics::GetLogicalVelocity(id)` conserva la velocidad previa para reanudar sin pérdida de momento.

## Ejemplo en C++

```cpp
#include "Component.h"
#include "Input.h"
#include "PhysicsWorld.h"
#include "Debug.h"

namespace {
class JumpAndRaycaster : public Component {
public:
    using Component::Component;

    void FixedUpdate(float) override {
        if (Input::GetKeyDown(Key::Space)) {
            Physics::AddImpulse(gameObject.Id(), {0.0f, 8.5f, 0.0f});
        }
    }

    void Update(float) override {
        if (Input::GetButtonDown(MouseButton::Left)) {
            RaycastHit hit{};
            if (Physics::Raycast(transform.GetPosition(), transform.Forward(), 50.0f, hit)) {
                Debug::DrawLine(transform.GetPosition(), hit.point, {1.0f, 0.2f, 0.2f, 1.0f}, 0.5f);
                Physics::AddImpulse(hit.objectId, transform.Forward() * 12.0f);
            }
        }
    }

    void OnCollisionEnter(ScriptGameObject other) override {
        CollisionContact contact{};
        if (Physics::GetCurrentCollision(contact) && contact.impulse > 5.0f) {
            Debug::Log("Impacto fuerte detectado");
        }
    }
};

const bool registered = RegisterScript<JumpAndRaycaster>("JumpAndRaycaster");
}
```

## Referencia API Relacionada

- [Physics y PhysicsWorld](#/es/api/physics)
- [Destrucción (Blast) y Telas PBD](#/es/manual/destruction-and-cloth)
