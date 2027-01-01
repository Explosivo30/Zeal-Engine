# Animation Studio, AnimGraph y Lip-Sync

**Animation Studio** (`EngineRuntimeZeal/AnimationStudio.h`, `ZealEditor/Panels/Animation*.cpp`) amplía el pipeline esquelético glTF/GLB de Zeal-Engine con clips de curvas editables, grafos de estados por capas, Blend Spaces 1D/2D, IK de dos huesos con snap FK↔IK, morph targets (blend shapes), bibliotecas de expresiones faciales, montages y lip-sync automático por voz.

> [!NOTE]
> A partir de esta versión, **`kRuntimeApiVersion` es `9`** (`EngineAPI.h`). Los módulos de scripts compilados contra versiones anteriores deben recompilarse.

## Formatos de Archivo

| Extensión | Contenido | Propósito |
| --- | --- | --- |
| `.zealanim` | JSON (`AnimationDocument`) | Clip editable de estudio: pistas de curvas (`CurveKey`, tangentes), eventos de animación, rotaciones IK horneadas, referencia opcional de audio de voz, curva de análisis y curva de corrección manual. |
| `.zealgraph` | JSON (`AnimationDocument`) | Máquina de estados con parámetros tipados (`float`, `bool`, `trigger`), múltiples capas `GraphLayer` (máscaras de huesos y mezcla aditiva), estados (Clip / BlendSpace1D / BlendSpace2D) y transiciones condicionales. |
| `.zealrig` | JSON (`AnimationRig`) | Definición reutilizable del control rig: controles nombrados vinculados a ejes de hueso, formas faciales, efectores IK y aspecto de los manejadores. |
| `.zealface` | JSON (expresiones de `AnimationRig`) | Biblioteca reutilizable de expresiones faciales compartida entre clips que usen los mismos nombres de control. |

## Paneles y Flujo de Trabajo

Abre **Animation Studio** desde el Inspector de cualquier `AnimatorComponent` (**Abrir estudio de animación**) o haciendo doble clic en un `.zealanim` / `.zealgraph` en el panel Proyecto. Puedes mantenerlo acoplado o extraerlo como **ventana independiente**.

- **Timeline (`AnimationTimeline.cpp`)**: Curvas de keyframes con modos de tangente (`Step`, `Linear`, `Auto`, `Flat`, `Free`), scrubbing de fotogramas, eventos de animación y pistas de voz y corrección.
- **Editor de AnimGraph (`AnimationGraphEditor.cpp`)**: Editor visual de capas, estados, transiciones desde *Any State* (`"*"`), tiempo de salida (`hasExitTime`, `exitTime`), condiciones múltiples (`GraphCondition`) y Blend Spaces 1D/2D.
- **Visor de Vista Previa (`AnimationPreview.cpp`)**: Vista aislada o **Referencia de escena**, órbita/pan/zoom, manejadores 3D del rig y arcos de trayectoria (`SampleTrajectory`).
- **Rig y Biblioteca de Poses (`AnimationControls.cpp`)**: Autodetección de rigs (`DetectAnimationRig`), vínculos multi-hueso, snap IK↔FK (`SnapIkToFk`, `SnapFkToIk`), captura/aplicación/espejo de poses (`RigPose`, `MirrorPose`) y expresiones faciales.

### Atajos (con Animation Studio enfocado)

| Atajo | Acción |
| --- | --- |
| `Espacio` | Reproducir / Pausar vista previa |
| `Ctrl+Z` / `Ctrl+Y` | Deshacer / Rehacer (`MaxUndoSteps = 64`) |
| `Ctrl+S` | Guardar el archivo `.zealanim` / `.zealgraph` actual |
| `Ctrl+Mayús+S` | Guardar copia |

## Morph Targets y Skinning en GPU (`ZealSkinning.glsl`)

`SkinnedModelAsset` incorpora ahora **tangentes** glTF/GLB, **materiales multi-submalla** (`ExtractGltfMaterials()`) y **morph targets / blend shapes** (`MorphDelta`, `SkinPrimitive`, `MorphChannel`). En renderizado, `ZealSkinning.glsl` suma los morph shapes activos desde los SSBO binding `2` (`ZealMorphDeltas`) y `3` (`ZealShapeWeights`) antes de aplicar la paleta de 4 huesos en el binding `0` (`ZealSkinMatrices`).

## Sustituciones Locales por Personaje

Varios personajes pueden compartir el mismo `.zealgraph` y sustituir estados concretos localmente mediante `AnimatorComponent::clipOverrides` (en el Inspector: **Animador → Clips de este personaje**). En `Projects/Orbit`, **Orbit 01** reemplaza `Greeting/Wave` por una copia sin afectar al personaje de referencia.

## Expresiones Faciales y Auto Lip-Sync

- Asigna un hueso de mandíbula (`AnimationRig::jaw`) o blend shape facial, selecciona un audio en `StudioClip::voice` y pulsa **Auto Lip-Sync** (`AnalyzeDialogue()`).
- El análisis aproxima la apertura por intensidad de la señal (`VoiceRate = 16000`, `VoiceWindow = 320`, `VoiceGate`, `VoiceGain` en `ZealConstants::Animation`). No distingue fonemas.
- Los ajustes manuales de `StudioClip::corrections` se conservan al volver a analizar el audio.
- Una pista individual con claves tiene prioridad sobre el preset de expresión en ese canal.

## Controlar Parámetros del AnimGraph desde C++

Ejemplo tomado de `Projects/Orbit/Scripts/Script_Greeting.cpp`:

```cpp
#include "Component.h"
#include "Animation.h"

namespace {
class Script_Greeting final : public Component {
public:
    using Component::Component;

    void Update(float deltaTime) override {
        remaining -= deltaTime;
        if (remaining > 0.0f) return;

        Animator::SetTrigger(gameObject.Id(), "Wave");
        Animator::SetTrigger(gameObject.Id(), "Happy");
        remaining = repeatSeconds;
    }

private:
    static constexpr float repeatSeconds = 4.0f;
    float remaining = 0.25f;
};

const bool registered = RegisterScript<Script_Greeting>("Greeting");
}
```

Usa `Animator::SetFloat()`, `SetBool()`, `SetLayerWeight()` y `PlayMontage()` para parámetros continuos, blend spaces, pesos de capas con máscara y montages puntuales.

## Horneado desde CLI

Para regenerar los datos derivados de IK y análisis de voz de un clip:

```powershell
.\ZealEditor.exe --project Projects/Orbit/Orbit.zeal --bake-animation Assets/Press.zealanim
```

## Referencia API Relacionada

- [API de AnimationStudio y AnimGraph](#/es/api/animation-studio)
- [Animator y AnimatorInstance](#/es/api/animation)
- [Animación Esquelética y Eventos](#/es/manual/animation)
