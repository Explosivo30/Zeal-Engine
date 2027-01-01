# Animation Studio, AnimGraph & Lip-Sync

**Animation Studio** (`EngineRuntimeZeal/AnimationStudio.h`, `ZealEditor/Panels/Animation*.cpp`) expands Zeal-Engine's glTF/GLB skeletal pipeline with editable curve clips, layered state-machine graphs, 1D/2D Blend Spaces, two-bone IK with FK/IK snapping, morph targets (blend shapes), facial expression libraries, montages, and audio-driven lip-sync.

> [!NOTE]
> As of this release, **`kRuntimeApiVersion` is `9`** (`EngineAPI.h`). Script modules compiled against older Runtime API versions must be recompiled.

## Asset Formats

| Extension | Content | Purpose |
| --- | --- | --- |
| `.zealanim` | JSON (`AnimationDocument`) | Editable studio clip: curve tracks (`CurveKey`, tangents), animation events, baked IK rotations, optional voice audio reference, lip-sync analysis curve, and manual correction curve. |
| `.zealgraph` | JSON (`AnimationDocument`) | Animator state machine with typed parameters (`float`, `bool`, `trigger`), multiple `GraphLayer`s (bone masks & additive blending), states (Clip / BlendSpace1D / BlendSpace2D), and conditional transitions. |
| `.zealrig` | JSON (`AnimationRig`) | Reusable control rig definition mapping named controls to bone axes, facial shapes, IK effectors, and handle styling. |
| `.zealface` | JSON (`AnimationRig` expressions) | Reusable facial expression library shared across clips using matching control names. |

## Editor Panels & Workflow

Open **Animation Studio** from any object's `AnimatorComponent` Inspector (**Open Animation Studio**) or by double-clicking a `.zealanim` / `.zealgraph` asset in the Project panel. It can be docked inside `ZealEditor` or popped out into a standalone window.

- **Timeline (`AnimationTimeline.cpp`)**: Keyframe curves with tangent modes (`Step`, `Linear`, `Auto`, `Flat`, `Free`), frame scrubbing, animation events, and voice/correction tracks.
- **AnimGraph Editor (`AnimationGraphEditor.cpp`)**: Node graph for layers, states, Any State (`"*"`) transitions, exit times (`hasExitTime`, `exitTime`), multi-condition transitions (`GraphCondition`), and 1D/2D Blend Spaces.
- **Preview Viewport (`AnimationPreview.cpp`)**: Isolated character preview or **Scene Reference** copy, orbit/pan/zoom camera, 3D rig handles, and trajectory arcs (`SampleTrajectory`).
- **Rig & Pose Library (`AnimationControls.cpp`)**: Auto-detect rigs (`DetectAnimationRig`), edit multi-bone bindings, snap IK↔FK (`SnapIkToFk`, `SnapFkToIk`), capture/apply/mirror poses (`RigPose`, `MirrorPose`), and author facial expressions.

### Shortcuts (with Animation Studio Focused)

| Shortcut | Action |
| --- | --- |
| `Space` | Play / Pause preview |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo (`MaxUndoSteps = 64`) |
| `Ctrl+S` | Save current `.zealanim` / `.zealgraph` |
| `Ctrl+Shift+S` | Save as copy |

## Morph Targets & GPU Skinning (`ZealSkinning.glsl`)

`SkinnedModelAsset` now supports glTF/GLB **tangent vectors**, **multi-submesh materials** (`ExtractGltfMaterials()`), and **morph targets / blend shapes** (`MorphDelta`, `SkinPrimitive`, `MorphChannel`). At render time, `ZealSkinning.glsl` blends active morph shapes from SSBO bindings `2` (`ZealMorphDeltas`) and `3` (`ZealShapeWeights`) before applying the 4-bone skin palette at binding `0` (`ZealSkinMatrices`).

## Per-Actor Clip Overrides

Multiple characters can share the same `.zealgraph` while overriding individual states locally via `AnimatorComponent::clipOverrides` (configured in the Inspector under **Actor clip overrides**). For example, in `Projects/Orbit`, **Orbit 01** overrides `Greeting/Wave` with a custom copy without affecting the reference character.

## Facial Expressions & Auto Lip-Sync

- Assign a jaw bone (`AnimationRig::jaw`) or facial blend shape control, attach an audio clip to `StudioClip::voice`, and click **Auto Lip-Sync** (powered by `AnalyzeDialogue()`).
- Analysis estimates mouth opening from audio intensity (using `VoiceRate = 16000`, `VoiceWindow = 320`, `VoiceGate`, `VoiceGain` in `ZealConstants::Animation`). It does not perform phoneme detection.
- Manual adjustments stored in `StudioClip::corrections` are preserved whenever audio is re-analyzed.
- Individual track keys always take priority over expression presets on the same channel.

## Driving AnimGraph Parameters from C++

From `Projects/Orbit/Scripts/Script_Greeting.cpp`:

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

Use `Animator::SetFloat()`, `SetBool()`, `SetLayerWeight()`, and `PlayMontage()` for continuous parameters, blend spaces, masked layers, and one-shot animation montages.

## CLI Re-Baking

Regenerate derived IK bake data and lip-sync voice analysis from the command line:

```powershell
.\ZealEditor.exe --project Projects/Orbit/Orbit.zeal --bake-animation Assets/Press.zealanim
```

## Related API Reference

- [AnimationStudio & AnimGraph API](#/en/api/animation-studio)
- [Animator & AnimatorInstance](#/en/api/animation)
- [Skeletal Animation & Events](#/en/manual/animation)
