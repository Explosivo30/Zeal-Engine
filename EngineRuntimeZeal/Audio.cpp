#include "Audio.h"
#include "Assets.h"
#include "Scene.h"

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

    ma_attenuation_model ToMaAttenuation(AudioRolloff rolloff) {
        switch (rolloff) {
        case AudioRolloff::Linear:      return ma_attenuation_model_linear;
        case AudioRolloff::Exponential: return ma_attenuation_model_exponential;
        case AudioRolloff::Inverse:     return ma_attenuation_model_inverse;
        }
        return ma_attenuation_model_inverse;
    }

    ma_uint32 FlagsForLoadMode(AudioLoadMode mode) {
        return (mode == AudioLoadMode::Stream) ? static_cast<ma_uint32>(MA_SOUND_FLAG_STREAM)
            : static_cast<ma_uint32>(MA_SOUND_FLAG_DECODE);
    }

    ma_result InitSoundFromPath(ma_engine* engine,
        const std::filesystem::path& filePath,
        ma_uint32 flags,
        ma_sound_group* group,
        ma_sound* outSound) {
#if defined(_WIN32)
        return ma_sound_init_from_file_w(engine, filePath.wstring().c_str(), flags, group, nullptr, outSound);
#else
        return ma_sound_init_from_file(engine, filePath.u8string().c_str(), flags, group, nullptr, outSound);
#endif
    }

} // namespace

struct AudioEngine::Impl {
    // Heap-allocated wrapper so ma_sound keeps a stable memory address for miniaudio's node graph
    struct ActiveVoice {
        ma_sound sound{};
        bool initialized = false;
        std::string resolvedKey;
        AudioBus bus = AudioBus::SFX;
        AudioLoadMode loadMode = AudioLoadMode::Memory;
        bool wasPlayingBeforePause = false;

        ~ActiveVoice() {
            if (initialized) {
                ma_sound_uninit(&sound);
                initialized = false;
            }
        }
    };

    ma_engine engine{};
    ma_sound_group sfxGroup{};
    ma_sound_group musicGroup{};
    ma_sound_group voiceGroup{};

    bool initialized = false;
    bool headless = false;
    bool groupsInitialized = false;
    bool pausedAll = false;

    float busVolumes[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float listenerGain = 1.0f;

    std::unordered_map<uint32_t, std::unique_ptr<ActiveVoice>> sourceVoices;
    std::unordered_set<uint32_t> awakeTriggered;
    std::vector<std::unique_ptr<ActiveVoice>> oneShots;

    ma_sound_group* GroupForBus(AudioBus bus) {
        if (!groupsInitialized) {
            return nullptr;
        }
        switch (bus) {
        case AudioBus::SFX:    return &sfxGroup;
        case AudioBus::Music:  return &musicGroup;
        case AudioBus::Voice:  return &voiceGroup;
        case AudioBus::Master: return nullptr;
        }
        return &sfxGroup;
    }

    void ApplyMasterGain() {
        if (!initialized) {
            return;
        }
        const float combined = std::clamp(busVolumes[0] * listenerGain, 0.0f, 2.0f);
        ma_engine_set_volume(&engine, combined);
    }

    void ApplySourceSettings(ma_sound& sound, const AudioSourceComponent& src, const glm::vec3& worldPos) {
        ma_sound_set_volume(&sound, std::clamp(src.volume, 0.0f, 2.0f));
        ma_sound_set_pitch(&sound, std::clamp(src.pitch, 0.1f, 4.0f));
        ma_sound_set_looping(&sound, src.loop ? MA_TRUE : MA_FALSE);

        const float blend = std::clamp(src.spatialBlend, 0.0f, 1.0f);
        const bool is3D = (blend > 0.001f);
        ma_sound_set_spatialization_enabled(&sound, is3D ? MA_TRUE : MA_FALSE);
        if (is3D) {
            ma_sound_set_position(&sound, worldPos.x, worldPos.y, worldPos.z);
            const float minD = std::max(0.01f, src.minDistance);
            const float maxD = std::max(minD + 0.01f, src.maxDistance);
            ma_sound_set_min_distance(&sound, minD);
            ma_sound_set_max_distance(&sound, maxD);
            ma_sound_set_attenuation_model(&sound, ToMaAttenuation(src.rolloff));
            ma_sound_set_rolloff(&sound, blend);
        }
    }

    ActiveVoice* EnsureVoice(uint32_t objectId,
        const AudioSourceComponent& src,
        const glm::vec3& worldPos,
        const AssetManager& assets) {
        if (src.clip.empty()) {
            return nullptr;
        }
        const std::string resolvedKey = assets.ResolveKey(src.clip);
        if (resolvedKey.empty()) {
            return nullptr;
        }

        const std::unordered_map<uint32_t, std::unique_ptr<ActiveVoice>>::iterator it = sourceVoices.find(objectId);
        if (it != sourceVoices.end() && it->second != nullptr) {
            ActiveVoice* existing = it->second.get();
            if (existing->resolvedKey == resolvedKey && existing->bus == src.bus && existing->loadMode == src.loadMode) {
                ApplySourceSettings(existing->sound, src, worldPos);
                return existing;
            }
            sourceVoices.erase(it);
        }

        std::filesystem::path fullPath;
        try {
            fullPath = assets.Path(resolvedKey);
        }
        catch (...) {
            return nullptr;
        }
        if (!std::filesystem::is_regular_file(fullPath)) {
            return nullptr;
        }

        std::unique_ptr<ActiveVoice> voice = std::make_unique<ActiveVoice>();
        const ma_uint32 flags = FlagsForLoadMode(src.loadMode);
        const ma_result res = InitSoundFromPath(&engine, fullPath, flags, GroupForBus(src.bus), &voice->sound);
        if (res != MA_SUCCESS) {
            return nullptr;
        }

        voice->initialized = true;
        voice->resolvedKey = resolvedKey;
        voice->bus = src.bus;
        voice->loadMode = src.loadMode;
        ApplySourceSettings(voice->sound, src, worldPos);

        ActiveVoice* ptr = voice.get();
        sourceVoices[objectId] = std::move(voice);
        return ptr;
    }

    void CleanupFinishedOneShots() {
        for (std::size_t i = oneShots.size(); i > 0; --i) {
            const std::size_t idx = i - 1;
            ActiveVoice* voice = oneShots[idx].get();
            if (voice == nullptr || !voice->initialized) {
                oneShots.erase(oneShots.begin() + static_cast<std::ptrdiff_t>(idx));
                continue;
            }
            if (!pausedAll && ma_sound_at_end(&voice->sound) == MA_TRUE &&
                ma_sound_is_playing(&voice->sound) == MA_FALSE) {
                oneShots.erase(oneShots.begin() + static_cast<std::ptrdiff_t>(idx));
            }
        }
        // In noDevice/headless mode miniaudio does not pull audio frames, so bound the pool to prevent unbounded growth.
        constexpr std::size_t kMaxHeadlessOneShots = 64;
        if (headless && oneShots.size() > kMaxHeadlessOneShots) {
            const std::size_t excess = oneShots.size() - kMaxHeadlessOneShots;
            oneShots.erase(oneShots.begin(), oneShots.begin() + static_cast<std::ptrdiff_t>(excess));
        }
    }
};

AudioEngine::AudioEngine() : impl(std::make_unique<Impl>()) {}

AudioEngine::~AudioEngine() {
    Shutdown();
}

bool AudioEngine::Initialize(bool headless) {
    if (impl->initialized) {
        return true;
    }

    ma_engine_config config = ma_engine_config_init();
    config.listenerCount = 1;
    if (headless) {
        config.noDevice = MA_TRUE;
        config.channels = 2;
        config.sampleRate = 48000;
    }

    if (ma_engine_init(&config, &impl->engine) != MA_SUCCESS) {
        return false;
    }

    const ma_result rSfx = ma_sound_group_init(&impl->engine, 0, nullptr, &impl->sfxGroup);
    const ma_result rMusic = ma_sound_group_init(&impl->engine, 0, nullptr, &impl->musicGroup);
    const ma_result rVoice = ma_sound_group_init(&impl->engine, 0, nullptr, &impl->voiceGroup);
    if (rSfx != MA_SUCCESS || rMusic != MA_SUCCESS || rVoice != MA_SUCCESS) {
        if (rSfx == MA_SUCCESS) ma_sound_group_uninit(&impl->sfxGroup);
        if (rMusic == MA_SUCCESS) ma_sound_group_uninit(&impl->musicGroup);
        if (rVoice == MA_SUCCESS) ma_sound_group_uninit(&impl->voiceGroup);
        ma_engine_uninit(&impl->engine);
        return false;
    }

    impl->initialized = true;
    impl->headless = headless;
    impl->groupsInitialized = true;
    impl->pausedAll = false;

    for (int i = 0; i < 4; ++i) {
        SetBusVolume(static_cast<AudioBus>(i), impl->busVolumes[i]);
    }
    return true;
}

void AudioEngine::Shutdown() {
    if (!impl || !impl->initialized) {
        return;
    }

    StopAll();

    if (impl->groupsInitialized) {
        ma_sound_group_uninit(&impl->voiceGroup);
        ma_sound_group_uninit(&impl->musicGroup);
        ma_sound_group_uninit(&impl->sfxGroup);
        impl->groupsInitialized = false;
    }

    ma_engine_uninit(&impl->engine);
    impl->initialized = false;
    impl->headless = false;
}

bool AudioEngine::IsInitialized() const {
    return impl && impl->initialized;
}

bool AudioEngine::IsHeadless() const {
    return impl && impl->headless;
}

void AudioEngine::SetBusVolume(AudioBus bus, float volume) {
    const int idx = std::clamp(static_cast<int>(bus), 0, 3);
    const float clamped = std::clamp(volume, 0.0f, 2.0f);
    impl->busVolumes[idx] = clamped;
    if (!impl->initialized) {
        return;
    }
    if (bus == AudioBus::Master) {
        impl->ApplyMasterGain();
    }
    else if (ma_sound_group* group = impl->GroupForBus(bus)) {
        ma_sound_group_set_volume(group, clamped);
    }
}

float AudioEngine::GetBusVolume(AudioBus bus) const {
    const int idx = std::clamp(static_cast<int>(bus), 0, 3);
    return impl->busVolumes[idx];
}

void AudioEngine::SyncScene(const Scene& scene, const AssetManager& assets, bool paused) {
    if (!impl->initialized) {
        return;
    }

    if (paused != impl->pausedAll) {
        SetPausedAll(paused);
    }

    // Resolve active AudioListener (fallback to main camera if no explicit AudioListenerComponent exists)
    const GameObject* listenerObj = nullptr;
    float listenerGain = 1.0f;
    for (const GameObject& obj : scene.objects) {
        if (obj.audioListener && obj.audioListener->enabled && scene.IsVisible(obj.id)) {
            listenerObj = &obj;
            listenerGain = obj.audioListener->masterGain;
            break;
        }
    }
    if (listenerObj == nullptr) {
        for (const GameObject& obj : scene.objects) {
            if (obj.camera && obj.camera->enabled && obj.camera->main) {
                listenerObj = &obj;
                break;
            }
        }
    }

    if (listenerObj != nullptr) {
        const glm::mat4 world = scene.WorldMatrix(listenerObj->id);
        const glm::vec3 pos(world[3]);
        const glm::mat3 rot(world);
        glm::vec3 fwd = rot * glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 up = rot * glm::vec3(0.0f, 1.0f, 0.0f);
        const float fwdLen = glm::length(fwd);
        const float upLen = glm::length(up);
        fwd = (fwdLen > 0.0001f) ? (fwd / fwdLen) : glm::vec3(0.0f, 0.0f, -1.0f);
        up = (upLen > 0.0001f) ? (up / upLen) : glm::vec3(0.0f, 1.0f, 0.0f);

        ma_engine_listener_set_position(&impl->engine, 0, pos.x, pos.y, pos.z);
        ma_engine_listener_set_direction(&impl->engine, 0, fwd.x, fwd.y, fwd.z);
        ma_engine_listener_set_world_up(&impl->engine, 0, up.x, up.y, up.z);
    }

    if (std::fabs(impl->listenerGain - listenerGain) > 0.0001f) {
        impl->listenerGain = listenerGain;
        impl->ApplyMasterGain();
    }

    // Track living source object IDs to prune removed objects
    std::unordered_set<uint32_t> aliveSources;

    for (const GameObject& obj : scene.objects) {
        if (!obj.audioSource.has_value()) {
            continue;
        }
        aliveSources.insert(obj.id);
        const AudioSourceComponent& src = *obj.audioSource;
        const bool active = src.enabled && scene.IsVisible(obj.id);

        if (!active) {
            const std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::iterator it =
                impl->sourceVoices.find(obj.id);
            if (it != impl->sourceVoices.end() && it->second != nullptr && it->second->initialized) {
                it->second->wasPlayingBeforePause = false;
                ma_sound_stop(&it->second->sound);
            }
            continue;
        }

        const glm::vec3 worldPos(scene.WorldMatrix(obj.id)[3]);

        // Trigger playOnAwake once per Play session
        if (!paused && src.playOnAwake && !src.clip.empty() &&
            impl->awakeTriggered.find(obj.id) == impl->awakeTriggered.end()) {
            if (Impl::ActiveVoice* voice = impl->EnsureVoice(obj.id, src, worldPos, assets)) {
                impl->awakeTriggered.insert(obj.id);
                ma_sound_seek_to_pcm_frame(&voice->sound, 0);
                ma_sound_start(&voice->sound);
            }
        }
        else {
            const std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::iterator it =
                impl->sourceVoices.find(obj.id);
            if (it != impl->sourceVoices.end() && it->second != nullptr) {
                const std::string resolvedKey = src.clip.empty() ? std::string() : assets.ResolveKey(src.clip);
                const bool needsRebuild = (it->second->resolvedKey != resolvedKey) ||
                                          (it->second->bus != src.bus) ||
                                          (it->second->loadMode != src.loadMode);
                if (needsRebuild) {
                    const bool wasPlaying = it->second->initialized &&
                                            (ma_sound_is_playing(&it->second->sound) == MA_TRUE);
                    if (resolvedKey.empty()) {
                        impl->sourceVoices.erase(it);
                    } else if (Impl::ActiveVoice* rebuilt = impl->EnsureVoice(obj.id, src, worldPos, assets)) {
                        if (wasPlaying && !paused) {
                            ma_sound_start(&rebuilt->sound);
                        }
                    }
                } else {
                    impl->ApplySourceSettings(it->second->sound, src, worldPos);
                }
            }
        }
    }

    // Remove voices for deleted objects or removed AudioSourceComponents
    for (std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::iterator it = impl->sourceVoices.begin();
        it != impl->sourceVoices.end();) {
        if (aliveSources.find(it->first) == aliveSources.end()) {
            impl->awakeTriggered.erase(it->first);
            it = impl->sourceVoices.erase(it);
        }
        else {
            ++it;
        }
    }

    impl->CleanupFinishedOneShots();
}

bool AudioEngine::Play(uint32_t objectId, const Scene& scene, const AssetManager& assets) {
    return PlayFrom(objectId, 0.0f, scene, assets);
}

bool AudioEngine::PlayFrom(uint32_t objectId, float startSeconds, const Scene& scene, const AssetManager& assets) {
    if (!impl->initialized) {
        return false;
    }
    const GameObject* obj = scene.Find(objectId);
    if (obj == nullptr || !obj->audioSource.has_value() || !obj->audioSource->enabled) {
        return false;
    }
    const glm::vec3 worldPos(scene.WorldMatrix(objectId)[3]);
    Impl::ActiveVoice* voice = impl->EnsureVoice(objectId, *obj->audioSource, worldPos, assets);
    if (voice == nullptr) {
        return false;
    }

    const float clampedStart = std::max(0.0f, startSeconds);
    ma_sound_stop(&voice->sound);
    ma_sound_seek_to_second(&voice->sound, clampedStart);
    impl->awakeTriggered.insert(objectId);
    if (impl->pausedAll) {
        voice->wasPlayingBeforePause = true;
        return true;
    }
    return ma_sound_start(&voice->sound) == MA_SUCCESS;
}

void AudioEngine::Pause(uint32_t objectId) {
    if (!impl->initialized) {
        return;
    }
    const std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::iterator it =
        impl->sourceVoices.find(objectId);
    if (it != impl->sourceVoices.end() && it->second != nullptr && it->second->initialized) {
        ma_sound_stop(&it->second->sound);
        it->second->wasPlayingBeforePause = false;
    }
}

void AudioEngine::Stop(uint32_t objectId) {
    if (!impl->initialized) {
        return;
    }
    const std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::iterator it =
        impl->sourceVoices.find(objectId);
    if (it != impl->sourceVoices.end() && it->second != nullptr && it->second->initialized) {
        ma_sound_stop(&it->second->sound);
        ma_sound_seek_to_pcm_frame(&it->second->sound, 0);
        it->second->wasPlayingBeforePause = false;
    }
}

bool AudioEngine::IsPlaying(uint32_t objectId) const {
    if (!impl->initialized) {
        return false;
    }
    const std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::const_iterator it =
        impl->sourceVoices.find(objectId);
    if (it == impl->sourceVoices.end() || it->second == nullptr || !it->second->initialized) {
        return false;
    }
    return ma_sound_is_playing(&it->second->sound) == MA_TRUE;
}

float AudioEngine::GetPlaybackSeconds(uint32_t objectId) const {
    if (!impl->initialized) {
        return 0.0f;
    }
    const std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::const_iterator it =
        impl->sourceVoices.find(objectId);
    if (it == impl->sourceVoices.end() || it->second == nullptr || !it->second->initialized) {
        return 0.0f;
    }
    float cursorSeconds = 0.0f;
    if (ma_sound_get_cursor_in_seconds(&it->second->sound, &cursorSeconds) != MA_SUCCESS) {
        return 0.0f;
    }
    return cursorSeconds;
}

bool AudioEngine::PlayOneShot(const std::string& clipKey,
    const AssetManager& assets,
    float volume,
    float pitch,
    AudioBus bus,
    const glm::vec3& worldPos,
    float spatialBlend) {
    if (!impl->initialized || clipKey.empty()) {
        return false;
    }

    const std::string resolvedKey = assets.ResolveKey(clipKey);
    std::filesystem::path fullPath;
    try {
        fullPath = assets.Path(resolvedKey);
    }
    catch (...) {
        return false;
    }
    if (!std::filesystem::is_regular_file(fullPath)) {
        return false;
    }

    impl->CleanupFinishedOneShots();

    std::unique_ptr<Impl::ActiveVoice> voice = std::make_unique<Impl::ActiveVoice>();
    const ma_result res = InitSoundFromPath(&impl->engine, fullPath, MA_SOUND_FLAG_DECODE,
        impl->GroupForBus(bus), &voice->sound);
    if (res != MA_SUCCESS) {
        return false;
    }

    voice->initialized = true;
    voice->resolvedKey = resolvedKey;
    voice->bus = bus;
    voice->loadMode = AudioLoadMode::Memory;

    ma_sound_set_volume(&voice->sound, std::clamp(volume, 0.0f, 2.0f));
    ma_sound_set_pitch(&voice->sound, std::clamp(pitch, 0.1f, 4.0f));
    ma_sound_set_looping(&voice->sound, MA_FALSE);

    const float blend = std::clamp(spatialBlend, 0.0f, 1.0f);
    const bool is3D = (blend > 0.001f);
    ma_sound_set_spatialization_enabled(&voice->sound, is3D ? MA_TRUE : MA_FALSE);
    if (is3D) {
        ma_sound_set_position(&voice->sound, worldPos.x, worldPos.y, worldPos.z);
        ma_sound_set_rolloff(&voice->sound, blend);
    }

    if (impl->pausedAll) {
        voice->wasPlayingBeforePause = true;
    }
    else if (ma_sound_start(&voice->sound) != MA_SUCCESS) {
        return false;
    }

    impl->oneShots.push_back(std::move(voice));
    return true;
}

void AudioEngine::SetPausedAll(bool paused) {
    if (!impl->initialized || impl->pausedAll == paused) {
        return;
    }
    impl->pausedAll = paused;

    for (std::unordered_map<uint32_t, std::unique_ptr<Impl::ActiveVoice>>::iterator it = impl->sourceVoices.begin();
        it != impl->sourceVoices.end(); ++it) {
        Impl::ActiveVoice* voice = it->second.get();
        if (voice == nullptr || !voice->initialized) {
            continue;
        }
        if (paused) {
            voice->wasPlayingBeforePause = (ma_sound_is_playing(&voice->sound) == MA_TRUE);
            if (voice->wasPlayingBeforePause) {
                ma_sound_stop(&voice->sound);
            }
        }
        else if (voice->wasPlayingBeforePause) {
            voice->wasPlayingBeforePause = false;
            ma_sound_start(&voice->sound);
        }
    }

    for (std::size_t i = 0; i < impl->oneShots.size(); ++i) {
        Impl::ActiveVoice* voice = impl->oneShots[i].get();
        if (voice == nullptr || !voice->initialized) {
            continue;
        }
        if (paused) {
            voice->wasPlayingBeforePause = (ma_sound_is_playing(&voice->sound) == MA_TRUE);
            if (voice->wasPlayingBeforePause) {
                ma_sound_stop(&voice->sound);
            }
        }
        else if (voice->wasPlayingBeforePause) {
            voice->wasPlayingBeforePause = false;
            ma_sound_start(&voice->sound);
        }
    }
}

void AudioEngine::StopAll() {
    if (!impl) {
        return;
    }
    impl->sourceVoices.clear();
    impl->oneShots.clear();
    impl->awakeTriggered.clear();
    impl->pausedAll = false;
    impl->listenerGain = 1.0f;
    if (impl->initialized) {
        impl->ApplyMasterGain();
    }
}

float AudioEngine::ProbeDurationSeconds(const std::filesystem::path& filePath) {
    if (!std::filesystem::is_regular_file(filePath)) {
        return 0.0f;
    }
    ma_decoder decoder{};
#if defined(_WIN32)
    const ma_result res = ma_decoder_init_file_w(filePath.wstring().c_str(), nullptr, &decoder);
#else
    const ma_result res = ma_decoder_init_file(filePath.u8string().c_str(), nullptr, &decoder);
#endif
    if (res != MA_SUCCESS) {
        return 0.0f;
    }
    ma_uint64 totalFrames = 0;
    float duration = 0.0f;
    if (ma_decoder_get_length_in_pcm_frames(&decoder, &totalFrames) == MA_SUCCESS && decoder.outputSampleRate > 0) {
        duration = static_cast<float>(totalFrames) / static_cast<float>(decoder.outputSampleRate);
    }
    ma_decoder_uninit(&decoder);
    return duration;
}

namespace Audio {
namespace {
    AudioEngine* gAudioEngine = nullptr;
    Scene* gAudioScene = nullptr;
    const AssetManager* gAudioAssets = nullptr;
} // namespace

void Bind(AudioEngine* engine, Scene* scene, const AssetManager* assets) {
    gAudioEngine = engine;
    gAudioScene = scene;
    gAudioAssets = assets;
}

void Unbind() {
    gAudioEngine = nullptr;
    gAudioScene = nullptr;
    gAudioAssets = nullptr;
}

bool Play(uint32_t objectId) {
    if (gAudioEngine == nullptr || gAudioScene == nullptr || gAudioAssets == nullptr) {
        return false;
    }
    return gAudioEngine->Play(objectId, *gAudioScene, *gAudioAssets);
}

bool PlayFrom(uint32_t objectId, float startSeconds) {
    if (gAudioEngine == nullptr || gAudioScene == nullptr || gAudioAssets == nullptr) {
        return false;
    }
    return gAudioEngine->PlayFrom(objectId, startSeconds, *gAudioScene, *gAudioAssets);
}

void Pause(uint32_t objectId) {
    if (gAudioEngine != nullptr) {
        gAudioEngine->Pause(objectId);
    }
}

void Stop(uint32_t objectId) {
    if (gAudioEngine != nullptr) {
        gAudioEngine->Stop(objectId);
    }
}

bool IsPlaying(uint32_t objectId) {
    return (gAudioEngine != nullptr) && gAudioEngine->IsPlaying(objectId);
}

float GetPlaybackSeconds(uint32_t objectId) {
    return (gAudioEngine != nullptr) ? gAudioEngine->GetPlaybackSeconds(objectId) : 0.0f;
}

bool PlayOneShot(const std::string& clipKey,
                 float volume,
                 float pitch,
                 AudioBus bus,
                 const glm::vec3& worldPos,
                 float spatialBlend) {
    if (gAudioEngine == nullptr || gAudioAssets == nullptr) {
        return false;
    }
    return gAudioEngine->PlayOneShot(clipKey, *gAudioAssets, volume, pitch, bus, worldPos, spatialBlend);
}

void SetBusVolume(AudioBus bus, float volume) {
    if (gAudioEngine != nullptr) {
        gAudioEngine->SetBusVolume(bus, volume);
    }
}

float GetBusVolume(AudioBus bus) {
    return (gAudioEngine != nullptr) ? gAudioEngine->GetBusVolume(bus) : 1.0f;
}

} // namespace Audio