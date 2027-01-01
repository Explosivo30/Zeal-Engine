# AnimationStudio y AnimGraph

**Headers:** `#include "AnimationStudio.h"`, `#include "Animation.h"` · **Módulo:** `EngineRuntimeZeal`

Amplía la API de animación esquelética con parámetros de máquina de estados por capas, montages, documentos editables de curvas (`.zealanim` / `.zealgraph` / `.zealrig` / `.zealface`), morph targets, snap IK/FK, biblioteca de poses y análisis de intensidad para diálogo.

## Nuevas Funciones de Runtime en `Animator::` (`Animation.h`)

| Firma | Descripción |
| --- | --- |
| `bool Animator::SetFloat(uint32_t objectId, const char* name, float value)` / `GetFloat(objectId, name, fallback = 0.0f)` | Ajusta o lee un parámetro float del AnimGraph (ej. `"Speed"` para Blend Spaces 1D/2D). |
| `bool Animator::SetBool(uint32_t objectId, const char* name, bool value)` / `GetBool(objectId, name, fallback = false)` | Ajusta o lee un parámetro booleano. |
| `bool Animator::SetTrigger(uint32_t objectId, const char* name)` | Dispara un trigger puntual consumido por la siguiente transición coincidente. |
| `bool Animator::SetLayerWeight(uint32_t objectId, const char* name, float value)` / `GetLayerWeight(objectId, name, fallback = 0.0f)` | Ajusta o consulta el peso (`0..1`) de una capa con máscara o aditiva. |
| `std::string Animator::CurrentState(uint32_t objectId, const char* layerName = "")` | Devuelve el nombre del estado activo en la capa indicada. |
| `float Animator::NormalizedTime(uint32_t objectId, const char* layerName = "")` | Devuelve el progreso normalizado (`0..1`) del estado activo. |
| `bool Animator::PlayMontage(uint32_t objectId, const char* clipPath, const char* slotOrLayer = "", float fadeIn = 0.1f, float fadeOut = 0.15f)` | Reproduce un clip puntual tipo montage sobre una capa con entrada y salida suavizadas. |
| `bool Animator::GetBoneWorldPosition(uint32_t objectId, const char* boneName, Vector3& outPosition)` | Helper que devuelve únicamente la posición global del hueso. |
| `bool Animator::GetBoneWorldRotation(uint32_t objectId, const char* boneName, Quaternion& outRotation)` | Helper que devuelve únicamente la rotación global del hueso. |
| `std::vector<std::string> ExtractGltfMaterials(gltfPath, outputMaterialDir, assetRoot, bool overwrite = false)` | Extrae materiales PBR y texturas embebidas/referenciadas de glTF/GLB a archivos `.zealmat` ordenados por ranura. |

## Tipos Principales de `AnimationStudio.h`

- **Enumeraciones**:
  - `KeyTangent`: `Step`, `Linear`, `Auto`, `Flat`, `Free`
  - `StateSourceMode`: `Clip`, `BlendSpace1D`, `BlendSpace2D`
- **Curvas y Claves**: `CurveKey` (`time`, `value`, `tangentMode`, `inTangent`, `outTangent`, `hasCustomTangent`), `AnimationCurve` (`Sample(time, fallback)`, `Set(time, value)`, `SetKey(key)`).
- **Rig y Poses**: `RigBinding`, `RigControl` (`name`, `bindings`, `shape`, `effector`, `facial`, `minimum`, `maximum`, estilo de manejador), `RigPose` (`Save`, `Load`), `AnimationRig` (`controls`, `expressions`, `jaw`, `poses`).
- **Clip de Estudio y Grafo**: `StudioClip` (`source`, `duration`, `fps`, `tracks`, `events`, `voice`, `analysis`, `corrections`, `baked`), `BlendSpace1D`, `BlendSpace2D`, `BlendSpaceSample`, `GraphState`, `GraphCondition`, `GraphTransition` (`hasExitTime`, `exitTime`, `fromState`), `GraphLayer` (`weight`, `additive`, `mask`, `faceOnly`), `GraphParameter`, `AnimationDocument` (`Save`, `Load`, `Validate`).
- **Reproducción y Evaluación**: `AnimationPose`, `LayerPlayback`, `MontagePlayback`, `GraphEvent`, `AnimationPlayback` (`Initialize`, `Advance`, `PlayMontage`, `StopMontage`, `CurrentStateName`, `StateNormalizedTime`).

## Funciones Auxiliares del Estudio

| Firma | Descripción |
| --- | --- |
| `void EvaluateAnimation(const AnimationDocument&, const SkinnedModelAsset&, float time, AnimationPose& pose, bool editing = false, float voiceTime = -1.0f)` | Evalúa una pose completa combinando curvas de rig, expresiones, IK y lip-sync. |
| `AnimationRig DetectAnimationRig(const SkinnedModelAsset& asset)` | Genera controles de rig por defecto a partir de los nombres y jerarquía del esqueleto. |
| `void BakeAnimation(AnimationDocument&, const SkinnedModelAsset&)` | Hornea rotaciones IK en `StudioClip::baked` para reproducción rápida en runtime. |
| `AnimationCurve AnalyzeDialogue(const std::filesystem::path& path)` | Extrae la envolvente de intensidad del audio para apertura de boca. |
| `RigPose CaptureRigPose(doc, time, name)` / `ApplyRigPose(doc, pose, time, blend = 1.0f)` / `MirrorPose(rig, pose)` | Captura, aplicación mezclada y espejo izquierdo/derecho en biblioteca de poses. |
| `bool SnapIkToFk(doc, asset, controlName, time)` / `SnapFkToIk(doc, asset, controlName, time)` | Snap IK↔FK en el instante indicado. |
| `std::vector<glm::vec3> SampleTrajectory(doc, asset, targetName, int samples = 30, bool editing = true)` | Calcula puntos de trayectoria en espacio de mundo. |
| `void EvaluateClipPoseAtTime(doc, asset, time, outSkinMatrices, bool editing = true)` | Devuelve matrices de skinning GPU para previsualización exacta. |

## Añadido Relacionado en `Audio::`

- `Audio::SyncAnimationVoice(uint32_t actor, const std::string& clip, float sampleTime, bool restart, bool running)` y `AudioEngine::PreviewDialogue()` / `DialoguePosition()` / `StopDialoguePreview()` sincronizan las pistas de voz al hacer scrubbing en Animation Studio o reproducir un AnimGraph.

## Ver También

- [Animation Studio, AnimGraph y Lip-Sync](#/es/manual/animation-studio)
- [Animator y AnimatorInstance](#/es/api/animation)
