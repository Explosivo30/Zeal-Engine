# Animación Esquelética y Eventos

Zeal-Engine soporta skinning esquelético en GPU importado desde archivos **glTF / GLB** mediante `cgltf` (`EngineRuntimeZeal/Animation.h`), con soporte hasta **128 huesos por esqueleto** (`kMaxSkinJoints = 128`).

## Componentes

Dos componentes trabajan juntos en un `GameObject` animado:

1. **`SkinnedMeshRendererComponent`**:
   - `modelAsset` — Ruta al asset `.glb` / `.gltf` que contiene los vértices (`SkinnedVertex` con `uvec4 joints` y `vec4 weights`), `SkeletonAsset` y los clips `AnimationClipAsset`.
   - `texture` y `color` — Textura opcional y tinte RGBA.
2. **`AnimatorComponent`**:
   - `clipName` — Nombre del clip inicial (ej. `"Idle"`, `"Walk"`, `"Run"`).
   - `playing`, `loop`, `speed`, `currentTime` — Estado de reproducción.
   - `defaultCrossFade` — Duración por defecto de transiciones suaves en segundos.
   - `timeChannel` — Canal de Tiempo Selectivo (`TimeChannels::World` por defecto).
   - `events` — Lista de `AnimatorClipEvent` (`clipName`, `time`, `name`) que disparan `Component::OnEvent` al cruzar cada marca de tiempo.

## Evaluación de Poses y CrossFade

En tiempo de ejecución cada personaje animado tiene una instancia `AnimatorInstance`:

- `SampleClipPose()` muestrea los keyframes TRS de cada hueso (`Vec3Key`, `QuatKey`) en cualquier instante—soportando reproducción normal y scrubbing aleatorio.
- `BlendPoses()` mezcla la pose origen y destino durante `CrossFade()` usando LERP para posición/escala y SLERP para rotaciones.
- `ComputeSkinMatrices()` propaga las transformaciones locales por la jerarquía de huesos y aplica cada `inverseBindMatrix` para generar la paleta de matrices enviada al vertex shader.

## Control de Animación y Sockets desde C++

Usa la fachada `Animator::` en tus scripts:

```cpp
#include "Component.h"
#include "Animation.h"
#include "Input.h"
#include <cstring>

namespace {
class CharacterAnimator : public Component {
public:
    using Component::Component;

    void Update(float) override {
        const bool moving = Input::GetKey(Key::W) || Input::GetKey(Key::S);
        const std::string active = Animator::CurrentClip(gameObject.Id());

        if (moving && active != "Run") {
            Animator::CrossFade(gameObject.Id(), "Run", 0.2f, true);
        } else if (!moving && active != "Idle") {
            Animator::CrossFade(gameObject.Id(), "Idle", 0.25f, true);
        }
    }

    void LateUpdate(float) override {
        // Acoplar un arma al socket de un hueso
        glm::mat4 handWorld{1.0f};
        if (Animator::GetBoneWorldMatrix(gameObject.Id(), "RightHand", handWorld)) {
            if (auto weapon = transform.FindTransform(weaponRef)) {
                weapon->SetPosition(Vector3(handWorld[3].x, handWorld[3].y, handWorld[3].z));
            }
        }
    }

    void OnEvent(const char* eventName, const void* payload) override {
        if (std::strcmp(eventName, "Footstep") == 0 && payload) {
            const auto* ev = static_cast<const AnimationEventPayload*>(payload);
            (void)ev;
            // Reproducir sonido de paso aquí
        }
    }

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("weapon", "Objeto en Mano", weaponRef);
    }

private:
    GameObjectReference weaponRef;
};

const bool registered = RegisterScript<CharacterAnimator>("CharacterAnimator");
}
```

## Referencia API Relacionada

- [Animator y AnimatorInstance](#/es/api/animation)
- [Ciclo de Vida y Orden de Ejecución](#/es/manual/execution-order)
