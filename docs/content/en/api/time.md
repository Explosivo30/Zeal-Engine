# Time & TimeChannels

**Header:** `#include "ZealTime.h"` · **Module:** `EngineRuntimeZeal`

Provides global frame timing, fixed physics timestep configuration, and **Selective Time** channels (`TimeChannels`) so gameplay can slow down or freeze enemies, world physics, or effects independently from the player or UI.

## Built-in `TimeChannels`

```cpp
using TimeChannelId = std::uint32_t;

namespace TimeChannels {
    constexpr TimeChannelId World   = 0;
    constexpr TimeChannelId Player  = 1;
    constexpr TimeChannelId Enemies = 2;
    constexpr TimeChannelId Effects = 3;
    constexpr TimeChannelId UI      = 4;
    constexpr TimeChannelId Invalid = 0xFFFFFFFFu;
}
```

## Global Time Methods

| Signature | Description |
| --- | --- |
| `static float DeltaTime()` | Scaled delta time for the current frame (seconds). |
| `static float UnscaledDeltaTime()` | Raw unscaled frame delta time (seconds). |
| `static float FixedDeltaTime()` | Fixed physics/simulation step interval (seconds). |
| `static void SetFixedDeltaTime(float seconds)` | Sets the fixed step interval. |
| `static float ElapsedTime()` | Total scaled time elapsed since play start. |
| `static float UnscaledElapsedTime()` | Total unscaled real time elapsed. |
| `static std::uint64_t FrameCount()` | Number of frames processed since play start. |
| `static float GetTimeScale()` / `SetTimeScale(float scale)` | Gets or sets the global time scale (`0.0f` pauses scaled channels). |

## Dynamic Channels & Selective Queries

| Signature | Description |
| --- | --- |
| `static TimeChannelId CreateChannel(const char* name, float initialScale = 1.0f, bool ignoreGlobal = false)` | Creates a custom named time channel. |
| `static TimeChannelId FindChannel(const char* name)` | Looks up a channel ID by name (`TimeChannels::Invalid` if missing). |
| `static const char* GetChannelName(TimeChannelId channel)` | Returns the channel's name. |
| `static std::uint32_t GetChannelCount()` | Total number of registered time channels. |
| `static float GetChannelScale(TimeChannelId channel)` | Returns the channel's multiplier. |
| `static void SetChannelScale(TimeChannelId channel, float scale)` | Sets the channel's multiplier (e.g. `0.2f` for slow motion). |
| `static bool GetChannelIgnoresGlobal(TimeChannelId channel)` | Returns whether the channel ignores `GetTimeScale()`. |
| `static void SetChannelIgnoresGlobal(TimeChannelId channel, bool ignore)` | Configures whether global pause/scale affects this channel. |
| `static float EffectiveScale(TimeChannelId channel, float objectScale = 1.0f)` | Computes final scale combining global scale (unless ignored), channel scale, and `objectScale`. |
| `static float DeltaTimeFor(TimeChannelId channel, float objectScale = 1.0f)` | Returns `UnscaledDeltaTime() * EffectiveScale(channel, objectScale)`. |

## Example: Bullet-Time Ability

```cpp
#include "Component.h"
#include "ZealTime.h"
#include "Input.h"

void Update(float) override {
    if (Input::GetKeyDown(Key::Q)) {
        const bool slow = Time::GetChannelScale(TimeChannels::Enemies) > 0.5f;
        Time::SetChannelScale(TimeChannels::Enemies, slow ? 0.15f : 1.0f);
        Time::SetChannelScale(TimeChannels::World,   slow ? 0.25f : 1.0f);
        // Player and UI remain at 1.0x speed
    }
}
```
