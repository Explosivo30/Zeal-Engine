# Audio y AudioEngine

**Header:** `#include "Audio.h"` · **Módulo:** `EngineRuntimeZeal`

Fachada de reproducción multiplataforma con **miniaudio** (`Audio::`) que soporta voces 2D/3D, sound cues aleatorios `.zealcue`, grupos jerárquicos de mezcla, ducking entre buses, robo de voces por prioridad y oclusión física por raycast.

## Enumeraciones

```cpp
enum class AudioBus { Master = 0, SFX = 1, Music = 2, Voice = 3 };
enum class AudioRolloff { Inverse = 0, Linear = 1, Exponential = 2 };
enum class AudioLoadMode { Memory = 0, Stream = 1 };
```

## Namespace `Audio::` (Fachada de Scripts)

### Control por Objeto (`AudioSourceComponent`)

| Firma | Descripción |
| --- | --- |
| `bool Audio::Play(uint32_t objectId)` | Reproduce el `AudioSourceComponent` adjunto a `objectId`. |
| `bool Audio::PlayFrom(uint32_t objectId, float startSeconds)` | Inicia la reproducción desde un desplazamiento exacto en segundos. |
| `void Audio::Pause(uint32_t objectId)` | Pausa la voz activa de `objectId`. |
| `void Audio::Stop(uint32_t objectId)` | Detiene y libera la voz de `objectId`. |
| `bool Audio::IsPlaying(uint32_t objectId)` | Devuelve `true` si `objectId` está sonando. |
| `float Audio::GetPlaybackSeconds(uint32_t objectId)` | Devuelve la posición actual de reproducción en segundos. |

### One-Shots y Sound Cues Aleatorios

| Firma | Descripción |
| --- | --- |
| `bool Audio::PlayOneShot(const std::string& clipKey, float volume = 1.0f, float pitch = 1.0f, AudioBus bus = AudioBus::SFX, const glm::vec3& worldPos = glm::vec3(0.0f), float spatialBlend = 0.0f, int priority = 128, const std::string& mixerGroup = {})` | Reproduce un clip 2D (`spatialBlend = 0`) o 3D (`spatialBlend = 1`) sin necesidad de componente persistente. |
| `bool Audio::PlayCue(const SoundCueAsset& cue, const std::string& cueId, const glm::vec3& worldPos = glm::vec3(0.0f), float spatialBlend = 0.0f)` | Reproduce un cue aleatorio ponderado con variación de tono/volumen, cooldown, anti-repetición y tope de concurrencia. |
| `bool Audio::PlayCueAsset(const std::string& cueAssetKey, const glm::vec3& worldPos = glm::vec3(0.0f), float spatialBlend = 0.0f)` | Carga/cachea y reproduce un asset JSON `.zealcue` por su clave de proyecto. |

### Buses, Grupos de Mezcla, Ducking y Pool de Voces

| Firma | Descripción |
| --- | --- |
| `void Audio::SetBusVolume(AudioBus bus, float volume)` / `GetBusVolume(AudioBus bus)` | Ajusta o consulta la ganancia del bus (`0.0` a `2.0`). |
| `bool Audio::CreateMixerGroup(const std::string& name, AudioBus parentBus = AudioBus::SFX, const std::string& parentGroup = {})` | Crea un subgrupo jerárquico (ej. `"SFX/Weapons"`). |
| `void Audio::SetMixerGroupVolume(const std::string& name, float volume)` / `GetMixerGroupVolume(name)` | Ajusta o consulta la ganancia del subgrupo. |
| `void Audio::SetMixerGroupMuted(const std::string& name, bool muted)` | Silencia o reactiva un subgrupo. |
| `void Audio::SetDuckingRule(AudioBus triggerBus, AudioBus targetBus, float duckScale = 0.35f)` | Atenúa automáticamente `targetBus` mientras hay voces activas en `triggerBus`. |
| `void Audio::SetMaxVoices(std::uint32_t maxVoices)` / `ActiveVoiceCount()` | Configura el límite del pool de voces (con robo por prioridad) y consulta las voces activas. |

## Ejemplo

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
