# CameraRig y CameraRigWorld

**Headers:** `#include "VirtualCamera.h"`, `#include "CameraRigComponents.h"`, `#include "CameraView.h"` · **Módulo:** `EngineRuntimeZeal`

Fachada estática de gameplay (`CameraRig::`) y solver compartido de runtime (`CameraRigWorld`) para cámaras virtuales, mezcla por prioridad, controles orbitales/parkour, lock-on, grupos de objetivos, raíles dolly, impulsos de sacudida y planos de Zeal Director.

## Descriptor de Impulso (`CameraImpulseDesc`)

```cpp
struct CameraImpulseDesc {
    Vector3 velocity{ 0.0f, -0.35f, 0.0f };     // Sacudida traslacional (metros)
    Vector3 angularKick{ 2.0f, 0.0f, 0.75f };   // Golpe Pitch / Yaw / Roll (grados)
    float duration = 0.25f;
    float frequency = 18.0f;
    float decay = 2.0f;
    float dissipationDistance = 0.0f;           // 0 = global; > 0 = radio de atenuación 3D
};
```

## Namespace `CameraRig::` (Fachada de Scripts)

### Prioridad, Transiciones y Director

| Firma | Descripción |
| --- | --- |
| `void CameraRig::SetPriority(uint32_t vcamObjectId, int priority)` / `GetPriority(vcamObjectId)` | Establece o lee la prioridad de un `VirtualCameraComponent`. Gana la cámara activa con mayor prioridad. |
| `uint32_t CameraRig::GetActiveVirtualCamera()` | Devuelve el ID de la cámara virtual activa actual. |
| `bool CameraRig::IsBlending()` / `float CameraRig::GetBlendProgress()` | Indica si hay una transición en curso y su progreso normalizado (`0..1`). |
| `void CameraRig::CutTo(uint32_t vcamObjectId)` | Corte instantáneo a `vcamObjectId`, sin mezcla. |
| `void CameraRig::SetDirectorShot(uint32_t vcamObjectId, float blendSeconds = 0.0f)` | Sobrescribe temporalmente la cámara activa para cinemáticas o línea temporal. |
| `void CameraRig::ClearDirectorShot()` | Libera el control de Director y vuelve a la selección por prioridad. |

### Controles Orbitales, POV y Parkour

| Firma | Descripción |
| --- | --- |
| `void CameraRig::SetOrbitalAngles(uint32_t vcamObjectId, float yawDeg, float pitchDeg)` / `Vector2 GetOrbitalAngles(vcamObjectId)` | Ajusta o consulta los ángulos orbitales yaw/pitch en grados. |
| `void CameraRig::SetDutchOverride(uint32_t vcamObjectId, float dutchDegrees)` / `ClearDutchOverride(vcamObjectId)` | Inclina temporalmente el roll de cámara (ej. correr por paredes). |
| `void CameraRig::SetDynamicFovOverride(uint32_t vcamObjectId, float extraFovDegrees)` | Suma un aumento temporal de FOV por velocidad o dash. |
| `void CameraRig::NotifyTargetTeleport(uint32_t targetObjectId, const Vector3& positionDelta)` | Ajusta el historial de amortiguación al teletransportar un objetivo para evitar barridos bruscos. |

### Lock-On, Grupos de Objetivos y Dolly Tracks

| Firma | Descripción |
| --- | --- |
| `void CameraRig::SetLockOnTarget(uint32_t vcamObjectId, uint32_t enemyObjectId)` / `ClearLockOn(vcamObjectId)` / `GetLockOnTarget(vcamObjectId)` | Asigna, limpia o consulta el objetivo fijado. |
| `uint32_t CameraRig::FindBestLockOnTarget(uint32_t vcamObjectId, const std::string& tag, float maxDistance = 25.0f, float maxAngleDeg = 60.0f)` | Busca el objeto con `tag` más cercano/centrado dentro del cono de cámara. |
| `void CameraRig::AddTargetGroupMember(uint32_t groupObjectId, uint32_t memberId, float weight = 1.0f, float radius = 0.5f)` | Añade un miembro a un `CameraTargetGroupComponent`. |
| `void CameraRig::RemoveTargetGroupMember(uint32_t groupObjectId, uint32_t memberId)` | Quita un miembro de un grupo de objetivos. |
| `void CameraRig::SetDollyPosition(uint32_t vcamObjectId, float normalized01)` | Mueve una cámara `TrackedDolly` sobre su spline (`0.0..1.0`). |

### Impulsos de Sacudida y Retroceso

| Firma | Descripción |
| --- | --- |
| `void CameraRig::GenerateImpulse(const CameraImpulseDesc& desc)` | Emite un impulso global hacia todas las cámaras con `receiveImpulses == true`. |
| `void CameraRig::GenerateImpulseAt(const Vector3& worldOrigin, const CameraImpulseDesc& desc)` | Emite un impulso 3D atenuado por distancia desde `worldOrigin`. |
| `void CameraRig::AddRecoilKick(float pitchUpDeg, float yawJitterDeg, float rollDeg, float duration = 0.14f)` | Helper rápido para retroceso de armas. |

## `CameraRigWorld` y `CameraView::FromPose`

- **`CameraRigWorld`** (lado motor): `PrepareScene(scene)`, `Clear()`, `HasActiveCamera(scene)`, `Step(scene, physics, rawDt, input, aspectRatio)`, `OutputPose()`, `ActiveVirtualCameraId()`, `IsBlending()`, `BlendProgress()`.
- **Helpers de solo lectura**: `static PreviewPose(scene, vcamId, aspect)`, `static EvaluateTargetGroup(scene, groupId)`, `static EvaluateDollyTrack(scene, trackId, normalizedT, outTangent)`, `static FindClosestDollyPosition(scene, trackId, worldPoint)`, `static EvaluateBlendCurve(style, t01)`.
- **`CameraView::FromPose(...)`** (`CameraView.h`): Construye un `CameraView` completo a partir de `position`, `glm::quat orientation`, `fovDeg`, `aspect`, `nearP`, `farP`, `focusDist` y `apertureF`.

## Ver También

- [Cámaras Virtuales y Camera Rig](#/es/manual/camera-rig)
