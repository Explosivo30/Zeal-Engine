# Partículas y Audio Espacial

## Sistema de Partículas Instanciadas en GPU (`Particles.h`)

`ParticleSystemComponent` configura emisores de partículas billboard dibujados mediante instanciado en GPU (`Particle.vert` / `Particle.frag` con `ParticleInstanceGpu`).

### Configuración del Emisor

| Categoría | Campos |
| --- | --- |
| **Emisión** | `playing`, `loop`, `duration`, `maxParticles`, `emissionRate`, `bursts` (`ParticleBurst{time, count}`) |
| **Forma del Emisor** | `shape` (`Point`, `Sphere`, `Cone`, `Box`), `shapeRadius`, `shapeAngleDegrees`, `shapeBoxExtents` |
| **Movimiento** | `startLifetimeMin/Max`, `startSpeedMin/Max`, `gravity` |
| **Apariencia** | `startSize`, `endSize`, `startColor`, `endColor`, `emissiveBoost` (`> 1.0` activa HDR Bloom), `additiveBlend` |
| **Flipbook de Sprites** | `texture`, `flipbookCols`, `flipbookRows` |
| **Tiempo Selectivo** | `timeChannel` (por defecto `TimeChannels::Effects`) |

---

## Motor de Audio Espacial (`Audio.h`)

Zeal-Engine utiliza **miniaudio** (`AudioEngine`) en Windows (WASAPI) y Linux (ALSA/PulseAudio), con soporte para clips `.wav`, `.ogg`, `.mp3` y `.flac` en modo `AudioLoadMode::Memory` (efectos precargados) o `AudioLoadMode::Stream` (pistas largas de música).

### Componentes de Escena

- **`AudioListenerComponent`**: Se coloca en la cámara principal o el jugador; define la posición/orientación del oído 3D y `masterGain`.
- **`AudioSourceComponent`**: Emite audio 2D (`spatialBlend = 0.0`) o 3D (`spatialBlend = 1.0`) con `bus` configurable (`Master`, `SFX`, `Music`, `Voice`), `mixerGroup` jerárquico opcional (ej. `"SFX/Weapons"`), `priority` (`0` = máxima, `255` = mínima), `volume`, `pitch`, `loop`, `playOnAwake`, `minDistance`, `maxDistance` y atenuación `rolloff` (`Inverse`, `Linear`, `Exponential`).

### Oclusión por Raycast, Grupos de Mezcla y Ducking

- **Oclusión Física**: Activa `occlusionEnabled = true` en `AudioSourceComponent` para lanzar rayos contra `PhysicsWorld` entre emisor y listener, atenuando volumen (`occlusionVolumeScale`) y aplicando un filtro pasa-bajos (`occlusionLowPassHz`) tras paredes.
- **Grupos Jerárquicos**: Crea subgrupos con `Audio::CreateMixerGroup("SFX/Weapons", AudioBus::SFX)` para ajustar volumen o silenciar categorías completas.
- **Bus Ducking Automático**: Configura `Audio::SetDuckingRule(AudioBus::Voice, AudioBus::Music, 0.35f)` para atenuar automáticamente la música cuando suenan diálogos.
- **Robo de Voces por Prioridad**: `Audio::SetMaxVoices(maxVoices)` limita las voces simultáneas y libera la de menor prioridad al alcanzar el tope.

### Sound Cues Aleatorios (`.zealcue`)

`SoundCueAsset` agrupa variaciones ponderadas (`SoundCueEntry{clip, weight}`), `volumeMin/Max`, `pitchMin/Max`, `cooldownSeconds`, `maxConcurrent` y `noRepeatLast` para evitar repetición mecánica en pasos, impactos o disparos.

```cpp
#include "Audio.h"

// Efecto 2D de interfaz fire-and-forget
Audio::PlayOneShot("Audio/ui_click.wav", 0.8f, 1.0f, AudioBus::SFX);

// SoundCue aleatorio 3D en el punto de impacto
Audio::PlayCueAsset("Audio/Impacts.zealcue", glm::vec3(hit.point), 1.0f);
```

## Referencia API Relacionada

- [Audio y AudioEngine](#/es/api/audio)
