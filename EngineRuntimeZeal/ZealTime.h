#pragma once

#include "EngineExport.h"
#include <cstdint>

using TimeChannelId = std::uint32_t;

namespace TimeChannels {
    constexpr TimeChannelId World   = 0;
    constexpr TimeChannelId Player  = 1;
    constexpr TimeChannelId Enemies = 2;
    constexpr TimeChannelId Effects = 3;
    constexpr TimeChannelId UI      = 4;
    constexpr TimeChannelId Invalid = 0xFFFFFFFFu;
}

class Time {
public:
    Time() = delete;

    // Called once per frame by the Editor / Runtime main loop.
    ENGINE_API static void BeginFrame(float rawDeltaSeconds);
    ENGINE_API static void Reset();

    // Global time
    ENGINE_API static float DeltaTime();
    ENGINE_API static float UnscaledDeltaTime();
    ENGINE_API static float FixedDeltaTime();
    ENGINE_API static void  SetFixedDeltaTime(float seconds);

    ENGINE_API static float         ElapsedTime();
    ENGINE_API static float         UnscaledElapsedTime();
    ENGINE_API static std::uint64_t FrameCount();

    ENGINE_API static float GetTimeScale();
    ENGINE_API static void  SetTimeScale(float scale);

    // Dynamic time channels (World, Player, Enemies, Effects, UI + custom channels)
    ENGINE_API static TimeChannelId CreateChannel(const char* name, float initialScale = 1.0f, bool ignoreGlobal = false);
    ENGINE_API static TimeChannelId FindChannel(const char* name);
    ENGINE_API static const char*   GetChannelName(TimeChannelId channel);
    ENGINE_API static std::uint32_t GetChannelCount();

    // Per-channel time scale
    ENGINE_API static float GetChannelScale(TimeChannelId channel);
    ENGINE_API static void  SetChannelScale(TimeChannelId channel, float scale);

    ENGINE_API static bool GetChannelIgnoresGlobal(TimeChannelId channel);
    ENGINE_API static void SetChannelIgnoresGlobal(TimeChannelId channel, bool ignore);

    // Combined queries for GameObjects, Scripts, and Physics
    ENGINE_API static float EffectiveScale(TimeChannelId channel, float objectScale = 1.0f);
    ENGINE_API static float DeltaTimeFor(TimeChannelId channel, float objectScale = 1.0f);
};
