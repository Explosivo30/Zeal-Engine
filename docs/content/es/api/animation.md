# Animator y AnimatorInstance

**Header:** `#include "Animation.h"` · **Módulo:** `EngineRuntimeZeal`

Reproducción de animaciones esqueléticas en tiempo real, transiciones `CrossFade`, matrices de sockets de huesos y despacho de eventos para mallas riggeadas glTF/GLB (`kMaxSkinJoints = 128`).

## Namespace `Animator::` (Fachada de Scripts)

| Firma | Descripción |
| --- | --- |
| `bool Animator::Play(uint32_t objectId, const char* clipName, bool loop = true, float speed = 1.0f)` | Cambia inmediatamente `objectId` al clip `clipName`. |
| `bool Animator::CrossFade(uint32_t objectId, const char* clipName, float fadeDuration = ZealConstants::Animation::CrossFadeSeconds, bool loop = true)` | Mezcla suavemente la pose actual hacia `clipName` durante `fadeDuration` segundos usando LERP + SLERP. |
| `void Animator::Stop(uint32_t objectId)` | Detiene la reproducción en `objectId`. |
| `void Animator::SetSpeed(uint32_t objectId, float speed)` | Ajusta el multiplicador de velocidad (acepta `0.0f` para pausa o valores negativos). |
| `bool Animator::IsPlaying(uint32_t objectId)` | Devuelve `true` si el animador está reproduciendo. |
| `std::string Animator::CurrentClip(uint32_t objectId)` | Devuelve el nombre del clip activo. |
| `float Animator::CurrentTime(uint32_t objectId)` | Devuelve el instante actual de reproducción en segundos. |
| `bool Animator::GetBoneWorldMatrix(uint32_t objectId, const char* boneName, glm::mat4& outMatrix)` | Calcula la matriz de mundo del hueso `boneName` (para sockets de armas o accesorios). |

## Payload de Evento (`Component::OnEvent`)

```cpp
struct AnimationEventPayload {
    std::uint32_t objectId = 0;
    const char* clipName = "";
    const char* eventName = "";
    float time = 0.0f;
};
```

Cuando la reproducción cruza la marca temporal de un `AnimatorClipEvent`, `Animator::StepScene()` llama a `Component::OnEvent(eventName, &payload)` en los scripts de `objectId`.

## Evaluación de Bajo Nivel y `AnimatorInstance`

| Función / Método | Descripción |
| --- | --- |
| `SkinnedModelAsset LoadGltfSkinnedAsset(const std::filesystem::path& path)` | Carga vértices, esqueleto y clips desde `.gltf`/`.glb`. |
| `void SampleClipPose(const SkeletonAsset&, const AnimationClipAsset&, float timeSeconds, bool loop, std::vector<BonePose>& outLocalPoses)` | Muestreo de pose con acceso aleatorio a cualquier instante exacto. |
| `void BlendPoses(const std::vector<BonePose>& poseA, const std::vector<BonePose>& poseB, float alpha, std::vector<BonePose>& outBlended)` | Interpola dos arrays de poses locales (`alpha` en `[0, 1]`). |
| `void ComputeSkinMatrices(const SkeletonAsset&, const std::vector<BonePose>& localPoses, std::vector<glm::mat4>& outGlobalTransforms, std::vector<glm::mat4>& outSkinMatrices)` | Genera la paleta final de matrices de skinning para GPU. |
| `bool AnimatorInstance::EvaluateAtTime(const SkinnedModelAsset&, const char* clipName, float timeSeconds, bool loop = false)` | Evalúa una pose exacta para scrubbing de línea temporal. |
