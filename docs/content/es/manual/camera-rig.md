# Cámaras Virtuales y Camera Rig

Zeal-Engine incluye un **sistema de Cámaras Virtuales inspirado en Cinemachine** (`EngineRuntimeZeal/CameraRigComponents.h` y `VirtualCamera.h`) compartido de forma idéntica entre el modo Play de `ZealEditor` y las builds standalone de `ZealPlayer`. Gestiona transiciones suaves, cámaras orbitales/parkour, lock-on de objetivos, encuadre de grupos, raíles dolly, evasión de obstáculos, FOV dinámico e impulsos procedurales de sacudida.

## Componentes

| Componente | Adjunto a | Función |
| --- | --- | --- |
| `CameraBrainComponent` | Cámara Principal | Selecciona la Cámara Virtual activa de mayor prioridad y mezcla las transiciones (`defaultBlend`, `customBlends`, `ignoreTimeScale`). Se sintetiza automáticamente si se omite y existen cámaras virtuales en la escena. |
| `VirtualCameraComponent` | Objeto de Plano / Rig | Define lente, `priority`, objetivos follow/look-at, modo Body, modo Aim, colisión contra obstáculos, FOV dinámico, ruido procedural y recepción de impulsos. |
| `CameraTargetGroupComponent` | Ancla de Grupo | Esfera envolvente ponderada de varios objetivos (`CameraTargetGroupMember{ targetId, weight, radius }`) para combates, jefes o multijugador. |
| `CameraDollyTrackComponent` | Objeto de Raíl | Curva spline Catmull-Rom (`waypoints`, `looped`) para cámaras `TrackedDolly` y secuencias cinemáticas. |

## Modos de Cuerpo (`CameraBodyMode`)

| Modo | Comportamiento |
| --- | --- |
| `None` | Mantiene sin cambios la posición propia del transform de la cámara. |
| `HardLock` | Se fija directamente a `followTargetId` sin amortiguación. |
| `Transposer` | Mantiene `followOffset` respecto al objetivo usando `bindingMode` (`WorldSpace`, `LockToTarget`, `LockToTargetNoRoll`, `LockToTargetWithWorldUp`) y amortiguación por eje (`followDamping`). |
| `FramingTransposer` | Se sitúa sobre el eje de la cámara a `cameraDistance` con encuadre por zonas muerta/suave. |
| `Orbital` | Orbita alrededor del objetivo a `orbitalRadius` controlada por ratón o stick derecho (`useInputAxis`, `minPitch`/`maxPitch`, `yawSpeed`, `pitchSpeed`, `invertY`, `recenterToTargetHeading` opcional). |
| `TrackedDolly` | Recorre una spline `CameraDollyTrackComponent` mediante `pathPosition` normalizado (`0..1`), con opción `autoDolly` para seguir el punto más cercano al objetivo. |

## Modos de Apuntado (`CameraAimMode`)

| Modo | Comportamiento |
| --- | --- |
| `None` | Conserva la rotación propia de la cámara. |
| `HardLookAt` | Apunta directamente a `lookAtTargetId` + `trackedObjectOffset`. |
| `Composer` | Sigue suavemente al objetivo dentro de `deadZoneWidth/Height` y `softZoneWidth/Height` en pantalla, con anticipación por velocidad (`lookaheadTime`, `lookaheadSmoothing`, `lookaheadIgnoreY`). |
| `POV` | Control directo yaw-pitch de primera persona o torreta según el delta de entrada. |
| `LockOn` | Mezcla la vista del jugador hacia `lockOnTargetId` (`lockOnBlendWeight`, `lockOnShoulderOffset`, `lockOnMaxDistance`, `lockOnDamping`). |

## Transiciones, Lente, Obstáculos y Sacudidas

- **Curvas de Mezcla (`CameraBlendStyle`)**: `Cut`, `EaseInOut`, `EaseIn`, `EaseOut`, `Linear`, `HardIn` y `HardOut`. Configura transiciones específicas por par de planos con `CameraBlendOverride{ fromName, toName, blend }`.
- **Parámetros de Lente**: `fov` vertical estándar o lente física (`usePhysicalLens`, `focalLengthMm`, `sensorHeightMm`), además de `dutchRoll`, `focusDistance` y `aperture`.
- **Evasión de Obstáculos**: Con `avoidObstacles = true`, un `SphereCast` (`collisionRadius`, `collisionBuffer`, `minCollisionDistance`, `collisionLayerMask`) acerca la cámara ante muros con amortiguación asimétrica (`collisionDampingIn` / `collisionDampingOut`).
- **FOV Dinámico y Ruido Procedural**: FOV reactivo a la velocidad (`dynamicFovEnabled`, `dynamicFovMaxAdd`, `dynamicFovReferenceSpeed`, `dynamicFovDamping`) y presets de ruido (`HandheldMild`, `Handheld`, `SprintBob`, `Earthquake`).
- **Hook para Zeal Director**: `CameraRig::SetDirectorShot(vcamId, blendSeconds)` sobrescribe temporalmente la prioridad para planos de línea temporal o cinemáticas.

## Ejemplo en C++

```cpp
#include "Component.h"
#include "Input.h"
#include "VirtualCamera.h"

namespace {
class PlayerCameraController : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Header("Cámaras Virtuales");
        fields.Object("exploreCam", "VCam Exploración", exploreCam);
        fields.Object("aimCam", "VCam Apuntado", aimCam);
    }

    void Update(float) override {
        const bool aiming = Input::GetButton(MouseButton::Right);
        CameraRig::SetPriority(aimCam.id, aiming ? 20 : 5);

        if (Input::GetKeyDown(Key::Tab)) {
            if (CameraRig::GetLockOnTarget(exploreCam.id) != 0) {
                CameraRig::ClearLockOn(exploreCam.id);
            } else {
                const uint32_t enemy = CameraRig::FindBestLockOnTarget(exploreCam.id, "Enemy", 25.0f, 60.0f);
                if (enemy != 0) CameraRig::SetLockOnTarget(exploreCam.id, enemy);
            }
        }

        if (Input::GetButtonDown(MouseButton::Left)) {
            CameraRig::AddRecoilKick(1.6f, 0.35f, 0.4f, 0.14f);
        }

        if (Input::GetKeyDown(Key::G)) {
            CameraImpulseDesc shake{};
            shake.velocity = {0.0f, -0.4f, 0.0f};
            shake.angularKick = {3.0f, 1.5f, 1.0f};
            shake.duration = 0.35f;
            shake.dissipationDistance = 20.0f;
            CameraRig::GenerateImpulseAt(transform.GetPosition(), shake);
        }
    }

private:
    GameObjectReference exploreCam;
    GameObjectReference aimCam;
};

const bool registered = RegisterScript<PlayerCameraController>("PlayerCameraController");
}
```

## Referencia API Relacionada

- [CameraRig y CameraRigWorld](#/es/api/camera-rig)
- [Controlador de Personaje (Jolt Virtual)](#/es/manual/character-controller)
