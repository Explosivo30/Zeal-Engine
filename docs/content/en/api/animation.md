# Animator & AnimatorInstance

**Header:** `#include "Animation.h"` · **Module:** `EngineRuntimeZeal`

Runtime skeletal animation playback, cross-fading, bone socket transforms, and event dispatching for glTF/GLB rigged meshes (`kMaxSkinJoints = 128`).

## `Animator::` Namespace (Gameplay Script Facade)

| Signature | Description |
| --- | --- |
| `bool Animator::Play(uint32_t objectId, const char* clipName, bool loop = true, float speed = 1.0f)` | Immediately switches `objectId` to `clipName`. |
| `bool Animator::CrossFade(uint32_t objectId, const char* clipName, float fadeDuration = ZealConstants::Animation::CrossFadeSeconds, bool loop = true)` | Smoothly blends from the current pose into `clipName` over `fadeDuration` seconds using LERP + SLERP. |
| `void Animator::Stop(uint32_t objectId)` | Stops playback on `objectId`. |
| `void Animator::SetSpeed(uint32_t objectId, float speed)` | Adjusts playback speed multiplier (supports negative or paused `0.0f`). |
| `bool Animator::IsPlaying(uint32_t objectId)` | Returns `true` if the animator is currently playing. |
| `std::string Animator::CurrentClip(uint32_t objectId)` | Returns the active clip name. |
| `float Animator::CurrentTime(uint32_t objectId)` | Returns current playback timestamp in seconds. |
| `bool Animator::GetBoneWorldMatrix(uint32_t objectId, const char* boneName, glm::mat4& outMatrix)` | Computes the world-space transform matrix of `boneName` (for weapon/hat sockets). |

## Event Payload (`Component::OnEvent`)

```cpp
struct AnimationEventPayload {
    std::uint32_t objectId = 0;
    const char* clipName = "";
    const char* eventName = "";
    float time = 0.0f;
};
```

When playback crosses an `AnimatorClipEvent` timestamp, `Animator::StepScene()` invokes `Component::OnEvent(eventName, &payload)` on all scripts attached to `objectId`.

## Low-Level Evaluation & `AnimatorInstance`

| Function / Method | Description |
| --- | --- |
| `SkinnedModelAsset LoadGltfSkinnedAsset(const std::filesystem::path& path)` | Loads mesh vertices, skeleton hierarchy, and clips from `.gltf`/`.glb`. |
| `void SampleClipPose(const SkeletonAsset&, const AnimationClipAsset&, float timeSeconds, bool loop, std::vector<BonePose>& outLocalPoses)` | Random-access pose sampling at an exact timestamp. |
| `void BlendPoses(const std::vector<BonePose>& poseA, const std::vector<BonePose>& poseB, float alpha, std::vector<BonePose>& outBlended)` | Blends two local bone pose arrays (`alpha` in `[0, 1]`). |
| `void ComputeSkinMatrices(const SkeletonAsset&, const std::vector<BonePose>& localPoses, std::vector<glm::mat4>& outGlobalTransforms, std::vector<glm::mat4>& outSkinMatrices)` | Computes final GPU skinning matrix palette. |
| `bool AnimatorInstance::EvaluateAtTime(const SkinnedModelAsset&, const char* clipName, float timeSeconds, bool loop = false)` | Evaluates an exact pose for timeline scrubbing. |
