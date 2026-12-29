#include "ZealConstants.h"
#include "Audio.h"
#include "Assets.h"
#include "PhysicsWorld.h"
#include "Platform.h"
#include "Scene.h"

#include <json.hpp>
#include <miniaudio.h>
#include "AnimationStudio.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <random>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using Json = nlohmann::json;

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

const char* BusToString(AudioBus bus) noexcept {
    switch (bus) {
    case AudioBus::Master: return "Master";
    case AudioBus::SFX:    return "SFX";
    case AudioBus::Music:  return "Music";
    case AudioBus::Voice:  return "Voice";
    }
    return "SFX";
}

AudioBus StringToBus(const std::string& s) noexcept {
    if (s == "Master") return AudioBus::Master;
    if (s == "Music")  return AudioBus::Music;
    if (s == "Voice")  return AudioBus::Voice;
    return AudioBus::SFX;
}

} // namespace

void SoundCueAsset::Save(const std::filesystem::path& path) const {
    Json j;
    j["format"] = "zeal-soundcue";
    j["version"] = 1;
    j["bus"] = BusToString(bus);
    j["mixerGroup"] = mixerGroup;
    j["priority"] = std::clamp(priority, 0, ZealConstants::Audio::LowestPriority);
    j["volumeMin"] = volumeMin;
    j["volumeMax"] = volumeMax;
    j["pitchMin"] = pitchMin;
    j["pitchMax"] = pitchMax;
    j["cooldownSeconds"] = cooldownSeconds;
    j["maxConcurrent"] = maxConcurrent;
    j["noRepeatLast"] = noRepeatLast;
    Json arr = Json::array();
    for (const SoundCueEntry& e : entries) {
        arr.push_back({ { "clip", e.clip }, { "weight", e.weight } });
    }
    j["entries"] = std::move(arr);
    Zeal::Platform::WriteFileAtomic(path, j.dump(2) + "\n");
}

SoundCueAsset SoundCueAsset::Load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Could not open SoundCue file: " + path.u8string());
    }
    const Json j = Json::parse(in);
    SoundCueAsset cue;
    cue.bus = StringToBus(j.value("bus", std::string("SFX")));
    cue.mixerGroup = j.value("mixerGroup", std::string());
    cue.priority = std::clamp(j.value("priority", ZealConstants::SoundCueAsset::DefaultPriority), 0, ZealConstants::Audio::LowestPriority);
    cue.volumeMin = std::clamp(j.value("volumeMin", ZealConstants::SoundCueAsset::DefaultVolumeMin), 0.0f, ZealConstants::AudioSource::MaxVolume);
    cue.volumeMax = std::clamp(j.value("volumeMax", 1.0f), cue.volumeMin, ZealConstants::AudioSource::MaxVolume);
    cue.pitchMin = std::clamp(j.value("pitchMin", ZealConstants::SoundCueAsset::DefaultPitchMin), ZealConstants::AudioSource::MinPitch, ZealConstants::AudioSource::MaxPitch);
    cue.pitchMax = std::clamp(j.value("pitchMax", ZealConstants::SoundCueAsset::DefaultPitchMax), cue.pitchMin, ZealConstants::AudioSource::MaxPitch);
    cue.cooldownSeconds = std::max(0.0f, j.value("cooldownSeconds", 0.0f));
    cue.maxConcurrent = std::max<std::uint32_t>(1u, j.value("maxConcurrent", 4u));
    cue.noRepeatLast = j.value("noRepeatLast", true);
    if (j.contains("entries") && j.at("entries").is_array()) {
        for (const Json& item : j.at("entries")) {
            SoundCueEntry e;
            e.clip = item.value("clip", std::string());
            e.weight = std::max(ZealConstants::Audio::MinCueWeight, item.value("weight", 1.0f));
            if (!e.clip.empty()) {
                cue.entries.push_back(std::move(e));
            }
        }
    }
    return cue;
}

struct AudioEngine::Impl {
    // Heap-allocated wrapper so ma_sound keeps a stable memory address for miniaudio's node graph
    struct ActiveVoice {
        ma_sound sound{};
        bool initialized = false;
        std::string resolvedKey;
        AudioBus bus = AudioBus::SFX;
        std::string mixerGroup;
        std::string cueId;
        AudioLoadMode loadMode = AudioLoadMode::Memory;
        int priority = ZealConstants::AudioSource::DefaultPriority;
        bool looping = false;
        bool is3D = false;
        glm::vec3 worldPos{ 0.0f };
        float occlusionFactor = 1.0f;
        bool wasPlayingBeforePause = false;

        ~ActiveVoice() {
            if (initialized) {
                ma_sound_uninit(&sound);
                initialized = false;
            }
        }
    };

    std::unique_ptr<ActiveVoice> dialoguePreview;
    std::unordered_map<uint32_t, std::unique_ptr<ActiveVoice>> dialogue;

    struct MixerGroupNode {
        ma_sound_group group{};
        bool initialized = false;
        std::string name;
        AudioBus parentBus = AudioBus::SFX;
        std::string parentGroup;
        float volume = 1.0f;
        bool muted = false;

        ~MixerGroupNode() {
            if (initialized) {
                ma_sound_group_uninit(&group);
                initialized = false;
            }
        }
    };

    struct DuckingRule {
        AudioBus triggerBus = AudioBus::Voice;
        AudioBus targetBus = AudioBus::Music;
        float duckScale = ZealConstants::Audio::DefaultDuckScale;
    };

    struct CueRuntimeState {
        int lastEntryIndex = -1;
        std::uint64_t lastPlayMs = 0;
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
    float busDuckFactors[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float listenerGain = 1.0f;
    glm::vec3 listenerPos{ 0.0f };

    std::uint32_t maxVoices = ZealConstants::Audio::DefaultVoiceCount;
    const PhysicsWorld* occlusionPhysics = nullptr;
    std::uint32_t occlusionLayerMask = 0xFFFFFFFFu;

    std::unordered_map<std::string, std::unique_ptr<MixerGroupNode>> mixerGroups;
    std::vector<DuckingRule> duckingRules;
    std::unordered_map<std::string, CueRuntimeState> cueStates;
    std::mt19937 rng{ 0x5EED1234u };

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

    ma_sound_group* ResolveTargetGroup(AudioBus bus, const std::string& mixerGroupName) {
        if (!mixerGroupName.empty()) {
            const auto it = mixerGroups.find(mixerGroupName);
            if (it != mixerGroups.end() && it->second && it->second->initialized) {
                return &it->second->group;
            }
        }
        return GroupForBus(bus);
    }

    void ApplyBusGain(AudioBus bus) {
        if (!initialized) return;
        const int idx = std::clamp(static_cast<int>(bus), 0, 3);
        const float effective = std::clamp(busVolumes[idx] * busDuckFactors[idx], 0.0f, ZealConstants::AudioSource::MaxVolume);
        if (bus == AudioBus::Master) {
            const float combined = std::clamp(effective * listenerGain, 0.0f, ZealConstants::AudioSource::MaxVolume);
            ma_engine_set_volume(&engine, combined);
        } else if (ma_sound_group* grp = GroupForBus(bus)) {
            ma_sound_group_set_volume(grp, effective);
        }
    }

    void ApplyMasterGain() {
        ApplyBusGain(AudioBus::Master);
    }

    void ApplyMixerGroupGain(MixerGroupNode& node) {
        if (!initialized || !node.initialized) return;
        ma_sound_group_set_volume(&node.group, node.muted ? 0.0f : std::clamp(node.volume, 0.0f, ZealConstants::AudioSource::MaxVolume));
    }

    float ComputeEffectiveGroupGain(const std::string& name, int depth = 0) const {
        if (depth > ZealConstants::Audio::MaxBusDepth) return 1.0f;
        const auto it = mixerGroups.find(name);
        if (it == mixerGroups.end() || !it->second) return 1.0f;
        const MixerGroupNode& node = *it->second;
        if (node.muted) return 0.0f;
        float parentGain = 1.0f;
        if (!node.parentGroup.empty()) {
            parentGain = ComputeEffectiveGroupGain(node.parentGroup, depth + 1);
        } else {
            const int busIdx = std::clamp(static_cast<int>(node.parentBus), 0, 3);
            parentGain = busVolumes[busIdx] * busDuckFactors[busIdx];
            if (node.parentBus != AudioBus::Master) {
                parentGain *= busVolumes[0] * busDuckFactors[0];
            }
        }
        return node.volume * parentGain;
    }

    std::size_t CountActiveVoices() const {
        std::size_t count = oneShots.size();
        for (const auto& pair : sourceVoices) {
            if (pair.second && pair.second->initialized &&
                (ma_sound_is_playing(&pair.second->sound) == MA_TRUE || pair.second->wasPlayingBeforePause)) {
                ++count;
            }
        }
        return count;
    }

    // Priority stealing: 0 = highest importance, 255 = lowest.
    // Returns true if there is room (or a lower/equal-priority voice was evicted), false if incoming should be rejected.
    bool EnforceVoiceBudget(int incomingPriority, const glm::vec3& incomingPos, bool incoming3D) {
        CleanupFinishedOneShots();
        if (maxVoices == 0) return false;
        if (CountActiveVoices() < maxVoices) return true;

        const float incomingDistSq = incoming3D
            ? glm::dot(incomingPos - listenerPos, incomingPos - listenerPos)
            : 0.0f;

        // Candidate scoring: higher score = worse (better candidate to steal).
        auto scoreVoice = [&](const ActiveVoice& v, bool isOneShot) -> double {
            const double prioScore = static_cast<double>(std::clamp(v.priority, 0, ZealConstants::Audio::LowestPriority)) * ZealConstants::Audio::PriorityWeight;
            const double oneShotBias = isOneShot ? ZealConstants::Audio::OneShotBias : 0.0;
            const double distScore = v.is3D
                ? static_cast<double>(glm::dot(v.worldPos - listenerPos, v.worldPos - listenerPos))
                : 0.0;
            return prioScore + oneShotBias + std::min(distScore, ZealConstants::Audio::MaxDistanceScore);
        };

        const double incomingScore =
            static_cast<double>(std::clamp(incomingPriority, 0, ZealConstants::Audio::LowestPriority)) * ZealConstants::Audio::PriorityWeight +
            std::min(static_cast<double>(incomingDistSq), ZealConstants::Audio::MaxDistanceScore);

        bool stealOneShot = false;
        std::size_t worstOneShotIdx = 0;
        uint32_t worstSourceId = 0;
        double worstScore = -1.0;

        for (std::size_t i = 0; i < oneShots.size(); ++i) {
            if (!oneShots[i] || !oneShots[i]->initialized) continue;
            const double s = scoreVoice(*oneShots[i], true);
            if (s > worstScore) {
                worstScore = s;
                stealOneShot = true;
                worstOneShotIdx = i;
            }
        }
        for (const auto& pair : sourceVoices) {
            if (!pair.second || !pair.second->initialized) continue;
            if (ma_sound_is_playing(&pair.second->sound) != MA_TRUE && !pair.second->wasPlayingBeforePause) continue;
            const double s = scoreVoice(*pair.second, false);
            if (s > worstScore) {
                worstScore = s;
                stealOneShot = false;
                worstSourceId = pair.first;
            }
        }

        // Only steal if the worst existing voice is less important (higher priority number) or same priority & farther
        if (worstScore < incomingScore) {
            return false;
        }

        if (stealOneShot) {
            oneShots.erase(oneShots.begin() + static_cast<std::ptrdiff_t>(worstOneShotIdx));
        } else if (worstSourceId != 0) {
            const auto it = sourceVoices.find(worstSourceId);
            if (it != sourceVoices.end() && it->second && it->second->initialized) {
                ma_sound_stop(&it->second->sound);
                it->second->wasPlayingBeforePause = false;
            }
        }
        return true;
    }

    void ApplySourceSettings(ActiveVoice& voice, const AudioSourceComponent& src, const glm::vec3& worldPos) {
        voice.priority = std::clamp(src.priority, 0, ZealConstants::Audio::LowestPriority);
        voice.looping = src.loop;
        voice.worldPos = worldPos;

        const float effectiveVolume = std::clamp(src.volume * voice.occlusionFactor, 0.0f, ZealConstants::AudioSource::MaxVolume);
        ma_sound_set_volume(&voice.sound, effectiveVolume);
        ma_sound_set_pitch(&voice.sound, std::clamp(src.pitch, ZealConstants::AudioSource::MinPitch, ZealConstants::AudioSource::MaxPitch));
        ma_sound_set_looping(&voice.sound, src.loop ? MA_TRUE : MA_FALSE);

        const float blend = std::clamp(src.spatialBlend, 0.0f, 1.0f);
        const bool is3D = (blend > 0.001f);
        voice.is3D = is3D;
        ma_sound_set_spatialization_enabled(&voice.sound, is3D ? MA_TRUE : MA_FALSE);
        if (is3D) {
            ma_sound_set_position(&voice.sound, worldPos.x, worldPos.y, worldPos.z);
            const float minD = std::max(0.01f, src.minDistance);
            const float maxD = std::max(minD + 0.01f, src.maxDistance);
            ma_sound_set_min_distance(&voice.sound, minD);
            ma_sound_set_max_distance(&voice.sound, maxD);
            ma_sound_set_attenuation_model(&voice.sound, ToMaAttenuation(src.rolloff));
            ma_sound_set_rolloff(&voice.sound, blend);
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

        const auto it = sourceVoices.find(objectId);
        if (it != sourceVoices.end() && it->second != nullptr) {
            ActiveVoice* existing = it->second.get();
            if (existing->resolvedKey == resolvedKey &&
                existing->bus == src.bus &&
                existing->mixerGroup == src.mixerGroup &&
                existing->loadMode == src.loadMode) {
                ApplySourceSettings(*existing, src, worldPos);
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
        const ma_result res = InitSoundFromPath(&engine, fullPath, flags,
                                                ResolveTargetGroup(src.bus, src.mixerGroup), &voice->sound);
        if (res != MA_SUCCESS) {
            return nullptr;
        }

        voice->initialized = true;
        voice->resolvedKey = resolvedKey;
        voice->bus = src.bus;
        voice->mixerGroup = src.mixerGroup;
        voice->loadMode = src.loadMode;
        ApplySourceSettings(*voice, src, worldPos);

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
    }

    void UpdateDucking() {
        bool busHasActiveVoice[4] = { false, false, false, false };
        for (const auto& pair : sourceVoices) {
            if (pair.second && pair.second->initialized && ma_sound_is_playing(&pair.second->sound) == MA_TRUE) {
                busHasActiveVoice[std::clamp(static_cast<int>(pair.second->bus), 0, 3)] = true;
            }
        }
        for (const auto& v : oneShots) {
            if (v && v->initialized && ma_sound_is_playing(&v->sound) == MA_TRUE) {
                busHasActiveVoice[std::clamp(static_cast<int>(v->bus), 0, 3)] = true;
            }
        }

        float desiredDuck[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        for (const DuckingRule& rule : duckingRules) {
            const int trigIdx = std::clamp(static_cast<int>(rule.triggerBus), 0, 3);
            const int targIdx = std::clamp(static_cast<int>(rule.targetBus), 0, 3);
            if (busHasActiveVoice[trigIdx]) {
                desiredDuck[targIdx] = std::min(desiredDuck[targIdx], std::clamp(rule.duckScale, 0.0f, 1.0f));
            }
        }

        for (int b = 0; b < 4; ++b) {
            if (std::fabs(busDuckFactors[b] - desiredDuck[b]) > 0.0001f) {
                busDuckFactors[b] = desiredDuck[b];
                ApplyBusGain(static_cast<AudioBus>(b));
            }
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
        config.sampleRate = ZealConstants::Audio::SampleRateHz;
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
    impl->mixerGroups.clear();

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
    impl->busVolumes[idx] = std::clamp(volume, 0.0f, ZealConstants::AudioSource::MaxVolume);
    impl->ApplyBusGain(bus);
}

float AudioEngine::GetBusVolume(AudioBus bus) const {
    const int idx = std::clamp(static_cast<int>(bus), 0, 3);
    return impl->busVolumes[idx];
}

float AudioEngine::GetBusEffectiveGain(AudioBus bus) const {
    const int idx = std::clamp(static_cast<int>(bus), 0, 3);
    return impl->busVolumes[idx] * impl->busDuckFactors[idx];
}

bool AudioEngine::CreateMixerGroup(const std::string& name, AudioBus parentBus, const std::string& parentGroup) {
    if (!impl->initialized || name.empty()) return false;
    if (impl->mixerGroups.find(name) != impl->mixerGroups.end()) return true;

    ma_sound_group* parentMaGroup = nullptr;
    if (!parentGroup.empty()) {
        const auto pIt = impl->mixerGroups.find(parentGroup);
        if (pIt == impl->mixerGroups.end() || !pIt->second || !pIt->second->initialized) {
            return false;
        }
        parentMaGroup = &pIt->second->group;
    } else {
        parentMaGroup = impl->GroupForBus(parentBus);
    }

    auto node = std::make_unique<Impl::MixerGroupNode>();
    if (ma_sound_group_init(&impl->engine, 0, parentMaGroup, &node->group) != MA_SUCCESS) {
        return false;
    }
    node->initialized = true;
    node->name = name;
    node->parentBus = parentBus;
    node->parentGroup = parentGroup;
    impl->ApplyMixerGroupGain(*node);
    impl->mixerGroups[name] = std::move(node);
    return true;
}

void AudioEngine::SetMixerGroupVolume(const std::string& name, float volume) {
    const auto it = impl->mixerGroups.find(name);
    if (it == impl->mixerGroups.end() || !it->second) return;
    it->second->volume = std::clamp(volume, 0.0f, ZealConstants::AudioSource::MaxVolume);
    impl->ApplyMixerGroupGain(*it->second);
}

float AudioEngine::GetMixerGroupVolume(const std::string& name) const {
    const auto it = impl->mixerGroups.find(name);
    if (it == impl->mixerGroups.end() || !it->second) return 1.0f;
    return it->second->volume;
}

void AudioEngine::SetMixerGroupMuted(const std::string& name, bool muted) {
    const auto it = impl->mixerGroups.find(name);
    if (it == impl->mixerGroups.end() || !it->second) return;
    it->second->muted = muted;
    impl->ApplyMixerGroupGain(*it->second);
}

bool AudioEngine::IsMixerGroupMuted(const std::string& name) const {
    const auto it = impl->mixerGroups.find(name);
    if (it == impl->mixerGroups.end() || !it->second) return false;
    return it->second->muted;
}

float AudioEngine::GetEffectiveMixerGroupGain(const std::string& name) const {
    return impl->ComputeEffectiveGroupGain(name);
}

void AudioEngine::SetDuckingRule(AudioBus triggerBus, AudioBus targetBus, float duckScale) {
    if (triggerBus == targetBus) return;
    for (Impl::DuckingRule& r : impl->duckingRules) {
        if (r.triggerBus == triggerBus && r.targetBus == targetBus) {
            r.duckScale = std::clamp(duckScale, 0.0f, 1.0f);
            return;
        }
    }
    impl->duckingRules.push_back({ triggerBus, targetBus, std::clamp(duckScale, 0.0f, 1.0f) });
}

void AudioEngine::SetMaxVoices(std::uint32_t maxVoices) {
    impl->maxVoices = std::max<std::uint32_t>(1u, maxVoices);
}

std::uint32_t AudioEngine::GetMaxVoices() const {
    return impl->maxVoices;
}

std::size_t AudioEngine::ActiveVoiceCount() const {
    if (!impl || !impl->initialized) return 0;
    impl->CleanupFinishedOneShots();
    return impl->CountActiveVoices();
}

void AudioEngine::SetOcclusionPhysics(const PhysicsWorld* world, std::uint32_t layerMask) {
    impl->occlusionPhysics = world;
    impl->occlusionLayerMask = layerMask;
}

float AudioEngine::GetSourceOcclusionFactor(uint32_t objectId) const {
    const auto it = impl->sourceVoices.find(objectId);
    if (it == impl->sourceVoices.end() || !it->second) return 1.0f;
    return it->second->occlusionFactor;
}

void AudioEngine::SyncScene(const Scene& scene, const AssetManager& assets, bool paused) {
    for (auto it = impl->dialogue.begin(); it != impl->dialogue.end();) {
        const GameObject* actor = scene.Find(it->first);
        if (!actor || !actor->animator || !actor->animator->enabled || actor->animator->animationAsset.empty())
            it = impl->dialogue.erase(it);
        else ++it;
    }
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

    uint32_t listenerId = 0;
    if (listenerObj != nullptr) {
        listenerId = listenerObj->id;
        const glm::mat4 world = scene.WorldMatrix(listenerObj->id);
        const glm::vec3 pos(world[3]);
        impl->listenerPos = pos;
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

    const PhysicsWorld* occWorld = impl->occlusionPhysics ? impl->occlusionPhysics : Physics::ActiveWorld();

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
            const auto it = impl->sourceVoices.find(obj.id);
            if (it != impl->sourceVoices.end() && it->second != nullptr && it->second->initialized) {
                it->second->wasPlayingBeforePause = false;
                ma_sound_stop(&it->second->sound);
            }
            continue;
        }

        const glm::vec3 worldPos(scene.WorldMatrix(obj.id)[3]);

        // Compute raycast occlusion factor if enabled on this 3D source
        float targetOcclusion = 1.0f;
        if (src.occlusionEnabled && src.spatialBlend > 0.001f && occWorld != nullptr) {
            const glm::vec3 delta = worldPos - impl->listenerPos;
            const float dist = glm::length(delta);
            if (dist > 0.15f) {
                const glm::vec3 dir = delta / dist;
                RaycastHit hit{};
                if (occWorld->Raycast(Vector3(impl->listenerPos.x, impl->listenerPos.y, impl->listenerPos.z),
                                      Vector3(dir.x, dir.y, dir.z),
                                      dist - ZealConstants::Audio::OcclusionRayInset, hit, impl->occlusionLayerMask, true)) {
                    if (hit.objectId != obj.id && hit.objectId != listenerId) {
                        targetOcclusion = std::clamp(src.occlusionVolumeScale, 0.05f, 1.0f);
                    }
                }
            }
        }

        // Trigger playOnAwake once per Play session
        if (!paused && src.playOnAwake && !src.clip.empty() &&
            impl->awakeTriggered.find(obj.id) == impl->awakeTriggered.end()) {
            if (impl->EnforceVoiceBudget(src.priority, worldPos, src.spatialBlend > 0.001f)) {
                if (Impl::ActiveVoice* voice = impl->EnsureVoice(obj.id, src, worldPos, assets)) {
                    voice->occlusionFactor = targetOcclusion;
                    impl->ApplySourceSettings(*voice, src, worldPos);
                    impl->awakeTriggered.insert(obj.id);
                    ma_sound_seek_to_pcm_frame(&voice->sound, 0);
                    ma_sound_start(&voice->sound);
                }
            }
        } else {
            const auto it = impl->sourceVoices.find(obj.id);
            if (it != impl->sourceVoices.end() && it->second != nullptr) {
                const std::string resolvedKey = src.clip.empty() ? std::string() : assets.ResolveKey(src.clip);
                const bool needsRebuild = (it->second->resolvedKey != resolvedKey) ||
                                          (it->second->bus != src.bus) ||
                                          (it->second->mixerGroup != src.mixerGroup) ||
                                          (it->second->loadMode != src.loadMode);
                if (needsRebuild) {
                    const bool wasPlaying = it->second->initialized &&
                                            (ma_sound_is_playing(&it->second->sound) == MA_TRUE);
                    if (resolvedKey.empty()) {
                        impl->sourceVoices.erase(it);
                    } else if (Impl::ActiveVoice* rebuilt = impl->EnsureVoice(obj.id, src, worldPos, assets)) {
                        rebuilt->occlusionFactor = targetOcclusion;
                        impl->ApplySourceSettings(*rebuilt, src, worldPos);
                        if (wasPlaying && !paused) {
                            ma_sound_start(&rebuilt->sound);
                        }
                    }
                } else {
                    it->second->occlusionFactor = targetOcclusion;
                    impl->ApplySourceSettings(*it->second, src, worldPos);
                }
            }
        }
    }

    // Remove voices for deleted objects or removed AudioSourceComponents
    for (auto it = impl->sourceVoices.begin(); it != impl->sourceVoices.end();) {
        if (aliveSources.find(it->first) == aliveSources.end()) {
            impl->awakeTriggered.erase(it->first);
            it = impl->sourceVoices.erase(it);
        } else {
            ++it;
        }
    }

    impl->CleanupFinishedOneShots();
    impl->UpdateDucking();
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
    const bool alreadyPlaying = IsPlaying(objectId);
    if (!alreadyPlaying && !impl->EnforceVoiceBudget(obj->audioSource->priority, worldPos, obj->audioSource->spatialBlend > 0.001f)) {
        return false;
    }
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
    const bool ok = (ma_sound_start(&voice->sound) == MA_SUCCESS);
    if (ok) impl->UpdateDucking();
    return ok;
}

void AudioEngine::Pause(uint32_t objectId) {
    if (!impl->initialized) {
        return;
    }
    const auto it = impl->sourceVoices.find(objectId);
    if (it != impl->sourceVoices.end() && it->second != nullptr && it->second->initialized) {
        ma_sound_stop(&it->second->sound);
        it->second->wasPlayingBeforePause = false;
        impl->UpdateDucking();
    }
}

void AudioEngine::Stop(uint32_t objectId) {
    if (!impl->initialized) {
        return;
    }
    const auto it = impl->sourceVoices.find(objectId);
    if (it != impl->sourceVoices.end() && it->second != nullptr && it->second->initialized) {
        ma_sound_stop(&it->second->sound);
        ma_sound_seek_to_pcm_frame(&it->second->sound, 0);
        it->second->wasPlayingBeforePause = false;
        impl->UpdateDucking();
    }
}

bool AudioEngine::IsPlaying(uint32_t objectId) const {
    if (!impl->initialized) {
        return false;
    }
    const auto it = impl->sourceVoices.find(objectId);
    if (it == impl->sourceVoices.end() || it->second == nullptr || !it->second->initialized) {
        return false;
    }
    return ma_sound_is_playing(&it->second->sound) == MA_TRUE;
}

float AudioEngine::GetPlaybackSeconds(uint32_t objectId) const {
    if (!impl->initialized) {
        return 0.0f;
    }
    const auto it = impl->sourceVoices.find(objectId);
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
    float spatialBlend,
    int priority,
    const std::string& mixerGroup) {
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

    const float blend = std::clamp(spatialBlend, 0.0f, 1.0f);
    const bool is3D = (blend > 0.001f);
    if (!impl->EnforceVoiceBudget(priority, worldPos, is3D)) {
        return false;
    }

    std::unique_ptr<Impl::ActiveVoice> voice = std::make_unique<Impl::ActiveVoice>();
    const ma_result res = InitSoundFromPath(&impl->engine, fullPath, MA_SOUND_FLAG_DECODE,
        impl->ResolveTargetGroup(bus, mixerGroup), &voice->sound);
    if (res != MA_SUCCESS) {
        return false;
    }

    voice->initialized = true;
    voice->resolvedKey = resolvedKey;
    voice->bus = bus;
    voice->mixerGroup = mixerGroup;
    voice->loadMode = AudioLoadMode::Memory;
    voice->priority = std::clamp(priority, 0, ZealConstants::Audio::LowestPriority);
    voice->is3D = is3D;
    voice->worldPos = worldPos;

    ma_sound_set_volume(&voice->sound, std::clamp(volume, 0.0f, ZealConstants::AudioSource::MaxVolume));
    ma_sound_set_pitch(&voice->sound, std::clamp(pitch, ZealConstants::AudioSource::MinPitch, ZealConstants::AudioSource::MaxPitch));
    ma_sound_set_looping(&voice->sound, MA_FALSE);
    ma_sound_set_spatialization_enabled(&voice->sound, is3D ? MA_TRUE : MA_FALSE);
    if (is3D) {
        ma_sound_set_position(&voice->sound, worldPos.x, worldPos.y, worldPos.z);
        ma_sound_set_rolloff(&voice->sound, blend);
    }

    if (impl->pausedAll) {
        voice->wasPlayingBeforePause = true;
    } else if (ma_sound_start(&voice->sound) != MA_SUCCESS) {
        return false;
    }

    impl->oneShots.push_back(std::move(voice));
    impl->UpdateDucking();
    return true;
}

bool AudioEngine::PlayCue(const SoundCueAsset& cue,
    const std::string& cueId,
    const AssetManager& assets,
    const glm::vec3& worldPos,
    float spatialBlend) {
    if (!impl->initialized || cue.entries.empty()) return false;

    impl->CleanupFinishedOneShots();
    const std::string key = cueId.empty() ? cue.entries.front().clip : cueId;
    Impl::CueRuntimeState& st = impl->cueStates[key];

    const std::uint64_t nowMs = Zeal::Platform::MonotonicMilliseconds();
    if (cue.cooldownSeconds > 0.0f && st.lastPlayMs > 0) {
        const double elapsedSec = static_cast<double>(nowMs - st.lastPlayMs) * 0.001;
        if (elapsedSec < static_cast<double>(cue.cooldownSeconds)) {
            return false;
        }
    }

    std::uint32_t activeForCue = 0;
    for (const auto& v : impl->oneShots) {
        if (v && v->initialized && v->cueId == key) {
            ++activeForCue;
        }
    }
    if (activeForCue >= std::max<std::uint32_t>(1u, cue.maxConcurrent)) {
        return false;
    }

    // Weighted random selection avoiding immediate repeat when noRepeatLast is enabled
    float totalWeight = 0.0f;
    for (std::size_t i = 0; i < cue.entries.size(); ++i) {
        if (cue.noRepeatLast && cue.entries.size() > 1 && static_cast<int>(i) == st.lastEntryIndex) {
            continue;
        }
        totalWeight += std::max(0.001f, cue.entries[i].weight);
    }

    int chosen = 0;
    if (totalWeight > 0.0f) {
        std::uniform_real_distribution<float> dist(0.0f, totalWeight);
        float r = dist(impl->rng);
        for (std::size_t i = 0; i < cue.entries.size(); ++i) {
            if (cue.noRepeatLast && cue.entries.size() > 1 && static_cast<int>(i) == st.lastEntryIndex) {
                continue;
            }
            r -= std::max(0.001f, cue.entries[i].weight);
            if (r <= 0.0f) {
                chosen = static_cast<int>(i);
                break;
            }
        }
    }

    std::uniform_real_distribution<float> volDist(std::min(cue.volumeMin, cue.volumeMax),
                                                  std::max(cue.volumeMin, cue.volumeMax));
    std::uniform_real_distribution<float> pitchDist(std::min(cue.pitchMin, cue.pitchMax),
                                                    std::max(cue.pitchMin, cue.pitchMax));
    const float vol = volDist(impl->rng);
    const float pitch = pitchDist(impl->rng);

    const std::size_t prevCount = impl->oneShots.size();
    if (!PlayOneShot(cue.entries[static_cast<std::size_t>(chosen)].clip,
                     assets, vol, pitch, cue.bus, worldPos, spatialBlend, cue.priority, cue.mixerGroup)) {
        return false;
    }
    if (impl->oneShots.size() > prevCount && impl->oneShots.back()) {
        impl->oneShots.back()->cueId = key;
    }
    st.lastEntryIndex = chosen;
    st.lastPlayMs = nowMs;
    return true;
}

bool AudioEngine::PlayCueAsset(const std::string& cueAssetKey,
    const AssetManager& assets,
    const glm::vec3& worldPos,
    float spatialBlend) {
    if (cueAssetKey.empty()) return false;
    try {
        const std::string resolved = assets.ResolveKey(cueAssetKey);
        const std::filesystem::path fullPath = assets.Path(resolved);
        const SoundCueAsset cue = SoundCueAsset::Load(fullPath);
        return PlayCue(cue, resolved, assets, worldPos, spatialBlend);
    } catch (...) {
        return false;
    }
}

void AudioEngine::SetPausedAll(bool paused) {
    if (!impl->initialized || impl->pausedAll == paused) {
        return;
    }
    impl->pausedAll = paused;
    for (const auto& entry : impl->dialogue) {
        Impl::ActiveVoice& voice = *entry.second;
        if (!voice.initialized) continue;
        if (paused) {
            voice.wasPlayingBeforePause = ma_sound_is_playing(&voice.sound) == MA_TRUE;
            ma_sound_stop(&voice.sound);
        } else if (voice.wasPlayingBeforePause) {
            ma_sound_start(&voice.sound);
        }
    }

    for (auto it = impl->sourceVoices.begin(); it != impl->sourceVoices.end(); ++it) {
        Impl::ActiveVoice* voice = it->second.get();
        if (voice == nullptr || !voice->initialized) {
            continue;
        }
        if (paused) {
            voice->wasPlayingBeforePause = (ma_sound_is_playing(&voice->sound) == MA_TRUE);
            if (voice->wasPlayingBeforePause) {
                ma_sound_stop(&voice->sound);
            }
        } else if (voice->wasPlayingBeforePause) {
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
        } else if (voice->wasPlayingBeforePause) {
            voice->wasPlayingBeforePause = false;
            ma_sound_start(&voice->sound);
        }
    }
}

void AudioEngine::StopAll() {
    if (!impl) {
        return;
    }
    StopDialoguePreview();
    impl->dialogue.clear();
    impl->sourceVoices.clear();
    impl->oneShots.clear();
    impl->awakeTriggered.clear();
    impl->cueStates.clear();
    impl->pausedAll = false;
    impl->listenerGain = 1.0f;
    for (int i = 0; i < 4; ++i) {
        impl->busDuckFactors[i] = 1.0f;
    }
    if (impl->initialized) {
        for (int i = 0; i < 4; ++i) {
            impl->ApplyBusGain(static_cast<AudioBus>(i));
        }
    }
}

float AudioEngine::SyncAnimationVoice(uint32_t actor, const AssetManager& assets, const std::string& clip,
                                      float sampleTime, bool restart, bool running)
{
    if (!IsInitialized() || IsHeadless()) return sampleTime;
    if (clip.empty()) {
        impl->dialogue.erase(actor);
        return sampleTime;
    }
    std::unique_ptr<Impl::ActiveVoice>& slot = impl->dialogue[actor];
    if (!slot || slot->resolvedKey != clip) {
        slot = std::make_unique<Impl::ActiveVoice>();
        slot->resolvedKey = clip;
        slot->initialized = InitSoundFromPath(&impl->engine, assets.Path(clip), MA_SOUND_FLAG_NO_SPATIALIZATION,
                                              &impl->voiceGroup, &slot->sound) == MA_SUCCESS;
        restart = true;
    }
    if (!slot->initialized) return sampleTime;
    ma_sound* sound = &slot->sound;
    if (restart) ma_sound_seek_to_second(sound, sampleTime);
    if (!running || impl->pausedAll) ma_sound_stop(sound);
    else if (!ma_sound_is_playing(sound) && !ma_sound_at_end(sound)) ma_sound_start(sound);
    float cursor = 0;
    return !ma_sound_at_end(sound) && ma_sound_get_cursor_in_seconds(sound, &cursor) == MA_SUCCESS ? cursor : sampleTime;
}

bool AudioEngine::PreviewDialogue(const std::filesystem::path& path, float time)
{
    StopDialoguePreview();
    if (!IsInitialized() || IsHeadless()) return false;
    std::unique_ptr<Impl::ActiveVoice> voice = std::make_unique<Impl::ActiveVoice>();
    if (InitSoundFromPath(&impl->engine, path, MA_SOUND_FLAG_NO_SPATIALIZATION,
                          &impl->voiceGroup, &voice->sound) != MA_SUCCESS) return false;
    voice->initialized = true;
    if (ma_sound_seek_to_second(&voice->sound, time) != MA_SUCCESS ||
        ma_sound_start(&voice->sound) != MA_SUCCESS) return false;
    impl->dialoguePreview = std::move(voice);
    return true;
}

float AudioEngine::DialoguePosition() const
{
    float time = 0;
    if (!impl->dialoguePreview || !ma_sound_is_playing(&impl->dialoguePreview->sound)) return -1;
    return ma_sound_get_cursor_in_seconds(&impl->dialoguePreview->sound, &time) == MA_SUCCESS ? time : -1;
}

void AudioEngine::StopDialoguePreview()
{
    impl->dialoguePreview.reset();
}

AnimationCurve AnalyzeDialogue(const std::filesystem::path& path)
{
    using namespace ZealConstants::Animation;
    ma_decoder decoder{};
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, VoiceRate);
#ifdef _WIN32
    const ma_result result = ma_decoder_init_file_w(path.c_str(), &config, &decoder);
#else
    const ma_result result = ma_decoder_init_file(path.c_str(), &config, &decoder);
#endif
    if (result != MA_SUCCESS) throw std::runtime_error("Cannot decode voice: " + path.u8string());
    AnimationCurve curve;
    float samples[VoiceWindow];
    float envelope = 0;
    ma_uint64 total = 0, count = 0;
    do {
        count = 0;
        ma_decoder_read_pcm_frames(&decoder, samples, VoiceWindow, &count);
        if (!count) break;
        float energy = 0;
        for (ma_uint64 i = 0; i < count; ++i) energy += samples[i] * samples[i];
        const float rms = std::sqrt(energy / static_cast<float>(count));
        const float level = std::clamp((rms - VoiceGate) * VoiceGain, 0.f, 1.f);
        envelope = glm::mix(envelope, level, level > envelope ? 0.75f : 0.35f);
        curve.keys.push_back({float(total) / VoiceRate, envelope});
        total += count;
    } while (count == VoiceWindow);
    ma_decoder_uninit(&decoder);
    if (!total) throw std::runtime_error("Empty voice recording");
    curve.keys.push_back({float(total) / VoiceRate, 0});
    return curve;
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

float SyncAnimationVoice(uint32_t actor, const std::string& clip, float sampleTime, bool restart, bool running) {
    if (!gAudioEngine || !gAudioAssets) return sampleTime;
    return gAudioEngine->SyncAnimationVoice(actor, *gAudioAssets, clip, sampleTime, restart, running);
}

bool Play(uint32_t objectId) {
    if (gAudioEngine == nullptr || gAudioScene == nullptr || gAudioAssets == nullptr) return false;
    return gAudioEngine->Play(objectId, *gAudioScene, *gAudioAssets);
}

bool PlayFrom(uint32_t objectId, float startSeconds) {
    if (gAudioEngine == nullptr || gAudioScene == nullptr || gAudioAssets == nullptr) return false;
    return gAudioEngine->PlayFrom(objectId, startSeconds, *gAudioScene, *gAudioAssets);
}

void Pause(uint32_t objectId) {
    if (gAudioEngine != nullptr) gAudioEngine->Pause(objectId);
}

void Stop(uint32_t objectId) {
    if (gAudioEngine != nullptr) gAudioEngine->Stop(objectId);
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
                 float spatialBlend,
                 int priority,
                 const std::string& mixerGroup) {
    if (gAudioEngine == nullptr || gAudioAssets == nullptr) return false;
    return gAudioEngine->PlayOneShot(clipKey, *gAudioAssets, volume, pitch, bus, worldPos, spatialBlend, priority, mixerGroup);
}

bool PlayCue(const SoundCueAsset& cue,
             const std::string& cueId,
             const glm::vec3& worldPos,
             float spatialBlend) {
    if (gAudioEngine == nullptr || gAudioAssets == nullptr) return false;
    return gAudioEngine->PlayCue(cue, cueId, *gAudioAssets, worldPos, spatialBlend);
}

bool PlayCueAsset(const std::string& cueAssetKey,
                  const glm::vec3& worldPos,
                  float spatialBlend) {
    if (gAudioEngine == nullptr || gAudioAssets == nullptr) return false;
    return gAudioEngine->PlayCueAsset(cueAssetKey, *gAudioAssets, worldPos, spatialBlend);
}

void SetBusVolume(AudioBus bus, float volume) {
    if (gAudioEngine != nullptr) gAudioEngine->SetBusVolume(bus, volume);
}

float GetBusVolume(AudioBus bus) {
    return (gAudioEngine != nullptr) ? gAudioEngine->GetBusVolume(bus) : 1.0f;
}

bool CreateMixerGroup(const std::string& name, AudioBus parentBus, const std::string& parentGroup) {
    return (gAudioEngine != nullptr) && gAudioEngine->CreateMixerGroup(name, parentBus, parentGroup);
}

void SetMixerGroupVolume(const std::string& name, float volume) {
    if (gAudioEngine != nullptr) gAudioEngine->SetMixerGroupVolume(name, volume);
}

float GetMixerGroupVolume(const std::string& name) {
    return (gAudioEngine != nullptr) ? gAudioEngine->GetMixerGroupVolume(name) : 1.0f;
}

void SetMixerGroupMuted(const std::string& name, bool muted) {
    if (gAudioEngine != nullptr) gAudioEngine->SetMixerGroupMuted(name, muted);
}

void SetDuckingRule(AudioBus triggerBus, AudioBus targetBus, float duckScale) {
    if (gAudioEngine != nullptr) gAudioEngine->SetDuckingRule(triggerBus, targetBus, duckScale);
}

void SetMaxVoices(std::uint32_t maxVoices) {
    if (gAudioEngine != nullptr) gAudioEngine->SetMaxVoices(maxVoices);
}

std::size_t ActiveVoiceCount() {
    return (gAudioEngine != nullptr) ? gAudioEngine->ActiveVoiceCount() : 0u;
}

} // namespace Audio
