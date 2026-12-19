#pragma once

#include "EngineExport.h"

#include <glm.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

class AssetManager;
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
    AudioLoadMode loadMode = AudioLoadMode::Memory;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playOnAwake = false;
    float spatialBlend = 1.0f; // 0 = pure 2D, 1 = full 3D spatialized
    float minDistance = 1.0f;
    float maxDistance = 35.0f;
    AudioRolloff rolloff = AudioRolloff::Inverse;
};

// Apparently it uses (WASAPI on Windows, ALSA/PulseAudio on Linux) apparently its the api windows or linux uses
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

    // Syncs listener pose, active 3D sources, playOnAwake triggers, and cleans finished one-shots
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
        float spatialBlend = 0.0f);

    // Editor Play/Pause/Stop cleanup (Q-D10): silences and releases all active voices
    ENGINE_API void SetPausedAll(bool paused);
    ENGINE_API void StopAll();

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
                                float spatialBlend = 0.0f);

    ENGINE_API void SetBusVolume(AudioBus bus, float volume);
    ENGINE_API float GetBusVolume(AudioBus bus);
}