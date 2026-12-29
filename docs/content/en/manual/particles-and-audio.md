# Particles & Spatial Audio

## GPU-Instanced Particle System (`Particles.h`)

`ParticleSystemComponent` configures real-time billboard particle emitters rendered via GPU instancing (`Particle.vert` / `Particle.frag` with `ParticleInstanceGpu`).

### Emitter Configuration

| Category | Fields |
| --- | --- |
| **Emission** | `playing`, `loop`, `duration`, `maxParticles`, `emissionRate`, `bursts` (`ParticleBurst{time, count}`) |
| **Emitter Shape** | `shape` (`Point`, `Sphere`, `Cone`, `Box`), `shapeRadius`, `shapeAngleDegrees`, `shapeBoxExtents` |
| **Motion** | `startLifetimeMin/Max`, `startSpeedMin/Max`, `gravity` |
| **Appearance** | `startSize`, `endSize`, `startColor`, `endColor`, `emissiveBoost` (`> 1.0` triggers HDR Bloom), `additiveBlend` |
| **Spritesheet Flipbook** | `texture`, `flipbookCols`, `flipbookRows` |
| **Selective Time** | `timeChannel` (defaults to `TimeChannels::Effects`) |

---

## Spatial Audio Engine (`Audio.h`)

Zeal-Engine uses **miniaudio** (`AudioEngine`) across Windows (WASAPI) and Linux (ALSA/PulseAudio), supporting `.wav`, `.ogg`, `.mp3`, and `.flac` clips in either `AudioLoadMode::Memory` (preloaded SFX) or `AudioLoadMode::Stream` (long music tracks).

### Scene Components

- **`AudioListenerComponent`**: Placed on the main camera or player object; defines the 3D ear pose and `masterGain`.
- **`AudioSourceComponent`**: Emits 2D (`spatialBlend = 0.0`) or 3D (`spatialBlend = 1.0`) audio with configurable `bus` (`Master`, `SFX`, `Music`, `Voice`), optional hierarchical `mixerGroup` (e.g. `"SFX/Weapons"`), `priority` (`0` = highest, `255` = lowest), `volume`, `pitch`, `loop`, `playOnAwake`, `minDistance`, `maxDistance`, and `rolloff` (`Inverse`, `Linear`, `Exponential`).

### Raycast Occlusion, Mixer Groups & Ducking

- **Physics Occlusion**: Enable `occlusionEnabled = true` on an `AudioSourceComponent` to cast rays against `PhysicsWorld` between source and listener, attenuating volume (`occlusionVolumeScale`) and applying a low-pass filter (`occlusionLowPassHz`) behind walls.
- **Hierarchical Mixer Groups**: Create nested groups with `Audio::CreateMixerGroup("SFX/Weapons", AudioBus::SFX)` and adjust gain or mute them dynamically.
- **Automatic Bus Ducking**: Configure `Audio::SetDuckingRule(AudioBus::Voice, AudioBus::Music, 0.35f)` so music ducks automatically while dialogue plays.
- **Voice Pool Priority Stealing**: `Audio::SetMaxVoices(maxVoices)` caps simultaneous hardware voices and steals the lowest-priority voice when saturated.

### Randomized Sound Cues (`.zealcue`)

`SoundCueAsset` stores weighted clip variations (`SoundCueEntry{clip, weight}`), `volumeMin/Max`, `pitchMin/Max`, `cooldownSeconds`, `maxConcurrent`, and `noRepeatLast` to prevent repetitive sound effects (footsteps, impacts, weapon shots).

```cpp
#include "Audio.h"

// Fire-and-forget 2D UI click
Audio::PlayOneShot("Audio/ui_click.wav", 0.8f, 1.0f, AudioBus::SFX);

// 3D randomized sound cue at impact point
Audio::PlayCueAsset("Audio/Impacts.zealcue", glm::vec3(hit.point), 1.0f);
```

## Related API Reference

- [Audio & AudioEngine](#/en/api/audio)
