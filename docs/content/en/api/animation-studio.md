# AnimationStudio & AnimGraph

**Headers:** `#include "AnimationStudio.h"`, `#include "Animation.h"` · **Module:** `EngineRuntimeZeal`

Extends the core skeletal animation API with layered state-machine parameters, montages, editable curve documents (`.zealanim` / `.zealgraph` / `.zealrig` / `.zealface`), morph targets, IK/FK snapping, pose libraries, and dialogue intensity analysis.

## New `Animator::` Runtime Functions (`Animation.h`)

| Signature | Description |
| --- | --- |
| `bool Animator::SetFloat(uint32_t objectId, const char* name, float value)` / `GetFloat(objectId, name, fallback = 0.0f)` | Sets or reads a float AnimGraph parameter (e.g. `"Speed"` for 1D/2D Blend Spaces). |
| `bool Animator::SetBool(uint32_t objectId, const char* name, bool value)` / `GetBool(objectId, name, fallback = false)` | Sets or reads a boolean AnimGraph parameter. |
| `bool Animator::SetTrigger(uint32_t objectId, const char* name)` | Fires a one-shot trigger parameter consumed by the next matching transition. |
| `bool Animator::SetLayerWeight(uint32_t objectId, const char* name, float value)` / `GetLayerWeight(objectId, name, fallback = 0.0f)` | Adjusts or queries a masked/additive layer's blend weight (`0..1`). |
| `std::string Animator::CurrentState(uint32_t objectId, const char* layerName = "")` | Returns the active state name on the given layer. |
| `float Animator::NormalizedTime(uint32_t objectId, const char* layerName = "")` | Returns normalized playback progress (`0..1`) of the active state. |
| `bool Animator::PlayMontage(uint32_t objectId, const char* clipPath, const char* slotOrLayer = "", float fadeIn = 0.1f, float fadeOut = 0.15f)` | Plays a one-shot montage clip over a layer/slot with automatic blend-in and blend-out. |
| `bool Animator::GetBoneWorldPosition(uint32_t objectId, const char* boneName, Vector3& outPosition)` | Convenience wrapper returning only the bone's world position. |
| `bool Animator::GetBoneWorldRotation(uint32_t objectId, const char* boneName, Quaternion& outRotation)` | Convenience wrapper returning only the bone's world rotation. |
| `std::vector<std::string> ExtractGltfMaterials(gltfPath, outputMaterialDir, assetRoot, bool overwrite = false)` | Extracts embedded/referenced glTF/GLB PBR materials and textures into `.zealmat` files ordered by slot. |

## Core `AnimationStudio.h` Types

- **Enums**:
  - `KeyTangent`: `Step`, `Linear`, `Auto`, `Flat`, `Free`
  - `StateSourceMode`: `Clip`, `BlendSpace1D`, `BlendSpace2D`
- **Curves & Keys**: `CurveKey` (`time`, `value`, `tangentMode`, `inTangent`, `outTangent`, `hasCustomTangent`), `AnimationCurve` (`Sample(time, fallback)`, `Set(time, value)`, `SetKey(key)`).
- **Rig & Poses**: `RigBinding`, `RigControl` (`name`, `bindings`, `shape`, `effector`, `facial`, `minimum`, `maximum`, handle styling), `RigPose` (`Save`, `Load`), `AnimationRig` (`controls`, `expressions`, `jaw`, `poses`).
- **Studio Clip & Graph**: `StudioClip` (`source`, `duration`, `fps`, `tracks`, `events`, `voice`, `analysis`, `corrections`, `baked`), `BlendSpace1D`, `BlendSpace2D`, `BlendSpaceSample`, `GraphState`, `GraphCondition`, `GraphTransition` (`hasExitTime`, `exitTime`, `fromState`), `GraphLayer` (`weight`, `additive`, `mask`, `faceOnly`), `GraphParameter`, `AnimationDocument` (`Save`, `Load`, `Validate`).
- **Playback & Evaluation**: `AnimationPose`, `LayerPlayback`, `MontagePlayback`, `GraphEvent`, `AnimationPlayback` (`Initialize`, `Advance`, `PlayMontage`, `StopMontage`, `CurrentStateName`, `StateNormalizedTime`).

## Studio Utility Functions

| Signature | Description |
| --- | --- |
| `void EvaluateAnimation(const AnimationDocument&, const SkinnedModelAsset&, float time, AnimationPose& pose, bool editing = false, float voiceTime = -1.0f)` | Evaluates a full clip pose including rig curves, expressions, IK, and voice lip-sync. |
| `AnimationRig DetectAnimationRig(const SkinnedModelAsset& asset)` | Auto-generates default rig controls from skeleton naming and hierarchy. |
| `void BakeAnimation(AnimationDocument&, const SkinnedModelAsset&)` | Bakes IK rotations into `StudioClip::baked` for fast runtime evaluation. |
| `AnimationCurve AnalyzeDialogue(const std::filesystem::path& path)` | Extracts mouth-opening amplitude envelope from a voice audio file. |
| `RigPose CaptureRigPose(doc, time, name)` / `ApplyRigPose(doc, pose, time, blend = 1.0f)` / `MirrorPose(rig, pose)` | Pose library capture, blended application, and left/right mirroring. |
| `bool SnapIkToFk(doc, asset, controlName, time)` / `SnapFkToIk(doc, asset, controlName, time)` | Seamless IK↔FK snapping at the specified timestamp. |
| `std::vector<glm::vec3> SampleTrajectory(doc, asset, targetName, int samples = 30, bool editing = true)` | Computes world-space arc points for trajectory preview. |
| `void EvaluateClipPoseAtTime(doc, asset, time, outSkinMatrices, bool editing = true)` | Outputs GPU skinning matrices for exact random-access preview. |

## Related `Audio::` Addition

- `Audio::SyncAnimationVoice(uint32_t actor, const std::string& clip, float sampleTime, bool restart, bool running)` and `AudioEngine::PreviewDialogue()` / `DialoguePosition()` / `StopDialoguePreview()` synchronize voice tracks during Animation Studio scrubbing and AnimGraph playback.

## See Also

- [Animation Studio, AnimGraph & Lip-Sync](#/en/manual/animation-studio)
- [Animator & AnimatorInstance](#/en/api/animation)
