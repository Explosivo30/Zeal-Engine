#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"

#include <glm.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class AssetManager;
class PhysicsWorld;
class Scene;

enum class AudioBus {
    Master = 0,
    SFX = 1,
    Music = 2,
    Voice = 3
};

enum class AudioRolloff {
    Inverse = 0,
    Linear = 1,
    Exponential = 2
};

enum class AudioLoadMode {
    Memory = 0,
    Stream = 1
};

// audio assets that can be used are (.wav, .ogg, .mp3, .flac)
struct AudioClip {
    std::string key;
    std::filesystem::path fullPath;
    AudioLoadMode loadMode = AudioLoadMode::Memory;
    float durationSeconds = 0.0f;
};

// the object (typically the main camera or player) as the 3D ear in the scene
struct AudioListenerComponent {
    bool enabled = true;
    float masterGain = 1.0f;
};

// Emits 2D or 3D positional audio attached to a GameObject
struct AudioSourceComponent {
    bool enabled = true;
    std::string clip;
    AudioBus bus = AudioBus::SFX;
    std::string mixerGroup; // Optional hierarchical sub-group under bus (e.g. "SFX/Weapons")
    AudioLoadMode loadMode = AudioLoadMode::Memory;
    int priority = ZealConstants::AudioSource::DefaultPriority; // 0 = highest priority, 255 = lowest
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playOnAwake = false;
    float spatialBlend = 1.0f; // 0 = pure 2D, 1 = full 3D spatialized
    float minDistance = 1.0f;
    float maxDistance = ZealConstants::AudioSource::DefaultMaxDistance;
    AudioRolloff rolloff = AudioRolloff::Inverse;
    bool occlusionEnabled = false;
    float occlusionLowPassHz = ZealConstants::AudioSource::DefaultOcclusionLowPassHz;
    float occlusionVolumeScale = ZealConstants::AudioSource::DefaultOcclusionVolumeScale;
};

// Weighted randomized sound cue asset (.zealcue JSON)
struct SoundCueEntry {
    std::string clip;
    float weight = 1.0f;
};

struct SoundCueAsset {
    std::vector<SoundCueEntry> entries;
    AudioBus bus = AudioBus::SFX;
    std::string mixerGroup;
    int priority = ZealConstants::SoundCueAsset::DefaultPriority;
    float volumeMin = ZealConstants::SoundCueAsset::DefaultVolumeMin;
    float volumeMax = 1.0f;
    float pitchMin = ZealConstants::SoundCueAsset::DefaultPitchMin;
    float pitchMax = ZealConstants::SoundCueAsset::DefaultPitchMax;
    float cooldownSeconds = 0.0f;
    std::uint32_t maxConcurrent = 4;
    bool noRepeatLast = true;

    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static SoundCueAsset Load(const std::filesystem::path& path);
};

// Cross-platform miniaudio engine (WASAPI on Windows, ALSA/PulseAudio on Linux)
class AudioEngine {
public:
    ENGINE_API AudioEngine();
    ENGINE_API ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    ENGINE_API bool Initialize(bool headless = false);
    ENGINE_API void Shutdown();
    ENGINE_API bool IsInitialized() const;
    ENGINE_API bool IsHeadless() const;

    // Bus volume controls (0..2 gain)
    ENGINE_API void SetBusVolume(AudioBus bus, float volume);
    ENGINE_API float GetBusVolume(AudioBus bus) const;
    ENGINE_API float GetBusEffectiveGain(AudioBus bus) const;

    // Hierarchical AudioMixer sub-groups & bus ducking (Phase 2)
    ENGINE_API bool CreateMixerGroup(const std::string& name, AudioBus parentBus = AudioBus::SFX,
                                     const std::string& parentGroup = {});
    ENGINE_API void SetMixerGroupVolume(const std::string& name, float volume);
    ENGINE_API float GetMixerGroupVolume(const std::string& name) const;
    ENGINE_API void SetMixerGroupMuted(const std::string& name, bool muted);
    ENGINE_API bool IsMixerGroupMuted(const std::string& name) const;
    ENGINE_API float GetEffectiveMixerGroupGain(const std::string& name) const;
    ENGINE_API void SetDuckingRule(AudioBus triggerBus, AudioBus targetBus, float duckScale = 0.35f);

    // Voice pool management with priority stealing (0 = highest, 255 = lowest)
    ENGINE_API void SetMaxVoices(std::uint32_t maxVoices);
    ENGINE_API std::uint32_t GetMaxVoices() const;
    ENGINE_API std::size_t ActiveVoiceCount() const;

    // Raycast occlusion against active PhysicsWorld
    ENGINE_API void SetOcclusionPhysics(const PhysicsWorld* world, std::uint32_t layerMask = 0xFFFFFFFFu);
    ENGINE_API float GetSourceOcclusionFactor(uint32_t objectId) const;

    // Syncs listener pose, active 3D sources, occlusion, ducking, playOnAwake triggers, and cleans finished one-shots
    ENGINE_API void SyncScene(const Scene& scene, const AssetManager& assets, bool paused);

    // Per-object playback controls (PlayFrom enables Zeal Director timeline voice sync)
    ENGINE_API bool Play(uint32_t objectId, const Scene& scene, const AssetManager& assets);
    ENGINE_API bool PlayFrom(uint32_t objectId, float startSeconds, const Scene& scene, const AssetManager& assets);
    ENGINE_API void Pause(uint32_t objectId);
    ENGINE_API void Stop(uint32_t objectId);
    ENGINE_API bool IsPlaying(uint32_t objectId) const;
    ENGINE_API float GetPlaybackSeconds(uint32_t objectId) const;

    // Fire-and-forget sound effect at an optional world position (spatialBlend = 0 for 2D UI sounds)
    ENGINE_API bool PlayOneShot(const std::string& clipKey,
        const AssetManager& assets,
        float volume = 1.0f,
        float pitch = 1.0f,
        AudioBus bus = AudioBus::SFX,
        const glm::vec3& worldPos = glm::vec3(0.0f),
        float spatialBlend = 0.0f,
        int priority = 128,
        const std::string& mixerGroup = {});

    // Randomized SoundCue playback (weighted selection, no-repeat, pitch/volume jitter, cooldown & concurrency cap)
    ENGINE_API bool PlayCue(const SoundCueAsset& cue,
        const std::string& cueId,
        const AssetManager& assets,
        const glm::vec3& worldPos = glm::vec3(0.0f),
        float spatialBlend = 0.0f);
    ENGINE_API bool PlayCueAsset(const std::string& cueAssetKey,
        const AssetManager& assets,
        const glm::vec3& worldPos = glm::vec3(0.0f),
        float spatialBlend = 0.0f);

    // Editor Play/Pause/Stop cleanup (Q-D10): silences and releases all active voices
    ENGINE_API void SetPausedAll(bool paused);
    ENGINE_API void StopAll();
    ENGINE_API bool PreviewDialogue(const std::filesystem::path& path, float time);
    ENGINE_API float DialoguePosition() const;
    ENGINE_API void StopDialoguePreview();
    ENGINE_API float SyncAnimationVoice(uint32_t actor, const AssetManager& assets, const std::string& clip,
                                        float sampleTime, bool restart, bool running);

    // Probes clip duration in seconds without keeping the file open
    ENGINE_API static float ProbeDurationSeconds(const std::filesystem::path& filePath);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Runtime script facade bound to the active Play scene (mirrors SceneManager and Physics)
namespace Audio {
    ENGINE_API void Bind(AudioEngine* engine, Scene* scene, const AssetManager* assets);
    ENGINE_API void Unbind();

    float SyncAnimationVoice(uint32_t actor, const std::string& clip, float sampleTime, bool restart, bool running);
    ENGINE_API bool Play(uint32_t objectId);
    ENGINE_API bool PlayFrom(uint32_t objectId, float startSeconds);
    ENGINE_API void Pause(uint32_t objectId);
    ENGINE_API void Stop(uint32_t objectId);
    ENGINE_API bool IsPlaying(uint32_t objectId);
    ENGINE_API float GetPlaybackSeconds(uint32_t objectId);

    ENGINE_API bool PlayOneShot(const std::string& clipKey,
                                float volume = 1.0f,
                                float pitch = 1.0f,
                                AudioBus bus = AudioBus::SFX,
                                const glm::vec3& worldPos = glm::vec3(0.0f),
                                float spatialBlend = 0.0f,
                                int priority = 128,
                                const std::string& mixerGroup = {});

    ENGINE_API bool PlayCue(const SoundCueAsset& cue,
                            const std::string& cueId,
                            const glm::vec3& worldPos = glm::vec3(0.0f),
                            float spatialBlend = 0.0f);
    ENGINE_API bool PlayCueAsset(const std::string& cueAssetKey,
                                 const glm::vec3& worldPos = glm::vec3(0.0f),
                                 float spatialBlend = 0.0f);

    ENGINE_API void SetBusVolume(AudioBus bus, float volume);
    ENGINE_API float GetBusVolume(AudioBus bus);
    ENGINE_API bool CreateMixerGroup(const std::string& name, AudioBus parentBus = AudioBus::SFX,
                                     const std::string& parentGroup = {});
    ENGINE_API void SetMixerGroupVolume(const std::string& name, float volume);
    ENGINE_API float GetMixerGroupVolume(const std::string& name);
    ENGINE_API void SetMixerGroupMuted(const std::string& name, bool muted);
    ENGINE_API void SetDuckingRule(AudioBus triggerBus, AudioBus targetBus, float duckScale = 0.35f);
    ENGINE_API void SetMaxVoices(std::uint32_t maxVoices);
    ENGINE_API std::size_t ActiveVoiceCount();
}
