# Skeletal Animation & Events

Zeal-Engine supports GPU skeletal skinning imported from **glTF / GLB** assets via `cgltf` (`EngineRuntimeZeal/Animation.h`), supporting up to **128 joints per skeleton** (`kMaxSkinJoints = 128`).

## Components

Two components work together on an animated `GameObject`:

1. **`SkinnedMeshRendererComponent`**:
   - `modelAsset` — Path to the `.glb` / `.gltf` asset containing vertices (`SkinnedVertex` with `uvec4 joints` and `vec4 weights`), `SkeletonAsset`, and `AnimationClipAsset` clips.
   - `texture` and `color` — Optional texture override and RGBA tint.
2. **`AnimatorComponent`**:
   - `clipName` — Initial clip name to play (e.g. `"Idle"`, `"Walk"`, `"Run"`).
   - `playing`, `loop`, `speed`, `currentTime` — Playback state.
   - `defaultCrossFade` — Default transition blend duration in seconds.
   - `timeChannel` — Selective Time channel (`TimeChannels::World` by default).
   - `events` — List of `AnimatorClipEvent` entries (`clipName`, `time`, `name`) that trigger `Component::OnEvent` when playback crosses each timestamp.

## Pose Evaluation & CrossFade

At runtime, each animated object is backed by an `AnimatorInstance`:

- `SampleClipPose()` samples bone TRS keyframes (`Vec3Key`, `QuatKey`) at any timestamp—supporting both forward playback and random-access scrubbing.
- `BlendPoses()` interpolates between source and target poses during `CrossFade()` using linear interpolation (position/scale) and spherical linear interpolation / SLERP (rotations).
- `ComputeSkinMatrices()` multiplies local bone poses up the parent hierarchy and multiplies by each bone's `inverseBindMatrix` to produce the GPU skinning matrix palette uploaded to the vertex shader.

## Controlling Animation & Sockets from C++

Use the `Animator::` runtime facade in gameplay scripts:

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
        // Attach a weapon object to a bone socket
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
            // Play footstep sound cue here
        }
    }

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("weapon", "Weapon Socket Object", weaponRef);
    }

private:
    GameObjectReference weaponRef;
};

const bool registered = RegisterScript<CharacterAnimator>("CharacterAnimator");
}
```

## Related API Reference

- [Animator & AnimatorInstance](#/en/api/animation)
- [Lifecycle & Execution Order](#/en/manual/execution-order)
