#include "ZealConstants.h"
#include "ZealTime.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

struct ChannelState {
    std::string name;
    float scale = 1.0f;
    bool ignoreGlobal = false;
};

constexpr float kMinFixedDeltaSeconds = 0.0001f;

float g_rawDeltaTime = 0.0f;
float g_globalScale = 1.0f;
float g_fixedDeltaTime = 1.0f / ZealConstants::Time::FixedRateHz;
double g_elapsedTime = 0.0;
double g_unscaledElapsedTime = 0.0;
std::uint64_t g_frameCount = 0;

std::vector<ChannelState> g_channels;

float SanitizeNonNegative(float value, float fallback = 0.0f) {
    if (!std::isfinite(value)) {
        return fallback;
    }
    return std::max(0.0f, value);
}

void EnsureInitialized() {
    if (!g_channels.empty()) {
        return;
    }
    g_channels.reserve(8);
    g_channels.push_back({"World",   1.0f, false}); // TimeChannels::World   (0)
    g_channels.push_back({"Player",  1.0f, false}); // TimeChannels::Player  (1)
    g_channels.push_back({"Enemies", 1.0f, false}); // TimeChannels::Enemies (2)
    g_channels.push_back({"Effects", 1.0f, false}); // TimeChannels::Effects (3)
    g_channels.push_back({"UI",      1.0f, true});  // TimeChannels::UI      (4)
}

} // namespace

void Time::BeginFrame(float rawDeltaSeconds) {
    EnsureInitialized();
    const float safeRaw = std::isfinite(rawDeltaSeconds) ? rawDeltaSeconds : 0.0f;
    g_rawDeltaTime = std::clamp(safeRaw, 0.0f, ZealConstants::Time::MaxDeltaSeconds);
    g_unscaledElapsedTime += static_cast<double>(g_rawDeltaTime);
    g_elapsedTime += static_cast<double>(g_rawDeltaTime) * static_cast<double>(g_globalScale);
    ++g_frameCount;
}

void Time::Reset() {
    g_rawDeltaTime = 0.0f;
    g_globalScale = 1.0f;
    g_fixedDeltaTime = 1.0f / ZealConstants::Time::FixedRateHz;
    g_elapsedTime = 0.0;
    g_unscaledElapsedTime = 0.0;
    g_frameCount = 0;
    g_channels.clear();
    EnsureInitialized();
}

float Time::DeltaTime() {
    return g_rawDeltaTime * g_globalScale;
}

float Time::UnscaledDeltaTime() {
    return g_rawDeltaTime;
}

float Time::FixedDeltaTime() {
    return g_fixedDeltaTime;
}

void Time::SetFixedDeltaTime(float seconds) {
    if (!std::isfinite(seconds)) {
        return;
    }
    g_fixedDeltaTime = std::max(seconds, kMinFixedDeltaSeconds);
}

float Time::ElapsedTime() {
    return static_cast<float>(g_elapsedTime);
}

float Time::UnscaledElapsedTime() {
    return static_cast<float>(g_unscaledElapsedTime);
}

std::uint64_t Time::FrameCount() {
    return g_frameCount;
}

float Time::GetTimeScale() {
    return g_globalScale;
}

void Time::SetTimeScale(float scale) {
    if (!std::isfinite(scale)) {
        return;
    }
    g_globalScale = std::max(0.0f, scale);
}

TimeChannelId Time::CreateChannel(const char* name, float initialScale, bool ignoreGlobal) {
    EnsureInitialized();
    if (!name || name[0] == '\0') {
        return TimeChannels::Invalid;
    }

    const TimeChannelId existing = FindChannel(name);
    if (existing != TimeChannels::Invalid) {
        return existing;
    }

    g_channels.push_back({name, SanitizeNonNegative(initialScale, 1.0f), ignoreGlobal});
    return static_cast<TimeChannelId>(g_channels.size() - 1);
}

TimeChannelId Time::FindChannel(const char* name) {
    EnsureInitialized();
    if (!name || name[0] == '\0') {
        return TimeChannels::Invalid;
    }

    for (std::size_t i = 0; i < g_channels.size(); ++i) {
        if (g_channels[i].name == name) {
            return static_cast<TimeChannelId>(i);
        }
    }
    return TimeChannels::Invalid;
}

const char* Time::GetChannelName(TimeChannelId channel) {
    EnsureInitialized();
    if (channel >= g_channels.size()) {
        return "";
    }
    return g_channels[channel].name.c_str();
}

std::uint32_t Time::GetChannelCount() {
    EnsureInitialized();
    return static_cast<std::uint32_t>(g_channels.size());
}

float Time::GetChannelScale(TimeChannelId channel) {
    EnsureInitialized();
    if (channel >= g_channels.size()) {
        return 1.0f;
    }
    return g_channels[channel].scale;
}

void Time::SetChannelScale(TimeChannelId channel, float scale) {
    EnsureInitialized();
    if (channel >= g_channels.size() || !std::isfinite(scale)) {
        return;
    }
    g_channels[channel].scale = std::max(0.0f, scale);
}

bool Time::GetChannelIgnoresGlobal(TimeChannelId channel) {
    EnsureInitialized();
    if (channel >= g_channels.size()) {
        return false;
    }
    return g_channels[channel].ignoreGlobal;
}

void Time::SetChannelIgnoresGlobal(TimeChannelId channel, bool ignore) {
    EnsureInitialized();
    if (channel >= g_channels.size()) {
        return;
    }
    g_channels[channel].ignoreGlobal = ignore;
}

float Time::EffectiveScale(TimeChannelId channel, float objectScale) {
    EnsureInitialized();
    const float safeObjectScale = SanitizeNonNegative(objectScale, 1.0f);
    if (channel >= g_channels.size()) {
        return g_globalScale * safeObjectScale;
    }

    const ChannelState& state = g_channels[channel];
    if (state.ignoreGlobal) {
        return state.scale * safeObjectScale;
    }
    return g_globalScale * state.scale * safeObjectScale;
}

float Time::DeltaTimeFor(TimeChannelId channel, float objectScale) {
    return g_rawDeltaTime * EffectiveScale(channel, objectScale);
}
