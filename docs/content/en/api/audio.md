# Audio & AudioEngine

**Header:** `#include "Audio.h"` · **Module:** `EngineRuntimeZeal`

Cross-platform **miniaudio** playback facade (`Audio::`) supporting 2D/3D voices, `.zealcue` randomized sound cues, hierarchical mixer groups, bus ducking, priority voice stealing, and physics raycast occlusion.

## Enums

```cpp
enum class AudioBus { Master = 0, SFX = 1, Music = 2, Voice = 3 };
enum class AudioRolloff { Inverse = 0, Linear = 1, Exponential = 2 };
enum class AudioLoadMode { Memory = 0, Stream = 1 };
```

## `Audio::` Namespace (Gameplay Script Facade)

### Per-Object `AudioSourceComponent` Control

| Signature | Description |
| --- | --- |
| `bool Audio::Play(uint32_t objectId)` | Plays the `AudioSourceComponent` attached to `objectId`. |
| `bool Audio::PlayFrom(uint32_t objectId, float startSeconds)` | Starts playback at a specific timestamp offset in seconds. |
| `void Audio::Pause(uint32_t objectId)` | Pauses the active voice for `objectId`. |
| `void Audio::Stop(uint32_t objectId)` | Stops and releases the voice for `objectId`. |
| `bool Audio::IsPlaying(uint32_t objectId)` | Returns `true` if `objectId` is currently playing. |
| `float Audio::GetPlaybackSeconds(uint32_t objectId)` | Returns current playback cursor in seconds. |

### One-Shots & Randomized Sound Cues

| Signature | Description |
| --- | --- |
| `bool Audio::PlayOneShot(const std::string& clipKey, float volume = 1.0f, float pitch = 1.0f, AudioBus bus = AudioBus::SFX, const glm::vec3& worldPos = glm::vec3(0.0f), float spatialBlend = 0.0f, int priority = 128, const std::string& mixerGroup = {})` | Plays a fire-and-forget 2D (`spatialBlend = 0`) or 3D (`spatialBlend = 1`) clip. |
| `bool Audio::PlayCue(const SoundCueAsset& cue, const std::string& cueId, const glm::vec3& worldPos = glm::vec3(0.0f), float spatialBlend = 0.0f)` | Plays a weighted randomized cue with pitch/volume jitter, cooldown, no-repeat, and concurrency cap. |
| `bool Audio::PlayCueAsset(const std::string& cueAssetKey, const glm::vec3& worldPos = glm::vec3(0.0f), float spatialBlend = 0.0f)` | Loads/caches and plays a `.zealcue` JSON asset by project key. |

### Buses, Mixer Groups, Ducking & Voice Pool

| Signature | Description |
| --- | --- |
| `void Audio::SetBusVolume(AudioBus bus, float volume)` / `GetBusVolume(AudioBus bus)` | Sets/gets bus gain (`0.0` to `2.0`). |
| `bool Audio::CreateMixerGroup(const std::string& name, AudioBus parentBus = AudioBus::SFX, const std::string& parentGroup = {})` | Creates a hierarchical sub-group (e.g. `"SFX/Weapons"`). |
| `void Audio::SetMixerGroupVolume(const std::string& name, float volume)` / `GetMixerGroupVolume(name)` | Sets/gets sub-group gain. |
| `void Audio::SetMixerGroupMuted(const std::string& name, bool muted)` | Mutes or unmutes a sub-group. |
| `void Audio::SetDuckingRule(AudioBus triggerBus, AudioBus targetBus, float duckScale = 0.35f)` | Ducks `targetBus` automatically while voices play on `triggerBus`. |
| `void Audio::SetMaxVoices(std::uint32_t maxVoices)` / `ActiveVoiceCount()` | Configures voice pool cap (with priority stealing) and queries active voice count. |

## Example

```cpp
void Start() override {
    Audio::CreateMixerGroup("SFX/Weapons", AudioBus::SFX);
    Audio::SetDuckingRule(AudioBus::Voice, AudioBus::Music, 0.30f);
}

void FireShot() {
    Audio::PlayOneShot("Audio/rifle_shot.wav", 0.95f, 1.0f,
                       AudioBus::SFX, glm::vec3(transform.GetPosition()),
                       1.0f, 32, "SFX/Weapons");
}
```
