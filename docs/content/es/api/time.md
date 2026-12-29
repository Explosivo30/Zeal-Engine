# Time y TimeChannels

**Header:** `#include "ZealTime.h"` · **Módulo:** `EngineRuntimeZeal`

Proporciona los tiempos de frame globales, el paso fijo de física y los canales de **Tiempo Selectivo** (`TimeChannels`), permitiendo ralentizar o congelar enemigos, física del mundo o efectos independientemente del jugador o la UI.

## Canales Integrados (`TimeChannels`)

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

## Métodos Globales de Tiempo

| Firma | Descripción |
| --- | --- |
| `static float DeltaTime()` | Delta time escalado del frame actual (segundos). |
| `static float UnscaledDeltaTime()` | Delta time real sin escalar (segundos). |
| `static float FixedDeltaTime()` | Intervalo fijo de simulación física (segundos). |
| `static void SetFixedDeltaTime(float seconds)` | Cambia el intervalo del paso fijo. |
| `static float ElapsedTime()` | Tiempo escalado acumulado desde el inicio de Play. |
| `static float UnscaledElapsedTime()` | Tiempo real sin escalar acumulado. |
| `static std::uint64_t FrameCount()` | Número de frames procesados desde el inicio. |
| `static float GetTimeScale()` / `SetTimeScale(float scale)` | Lee o ajusta la escala global de tiempo (`0.0f` pausa los canales escalados). |

## Canales Dinámicos y Consultas Selectivas

| Firma | Descripción |
| --- | --- |
| `static TimeChannelId CreateChannel(const char* name, float initialScale = 1.0f, bool ignoreGlobal = false)` | Crea un canal de tiempo personalizado. |
| `static TimeChannelId FindChannel(const char* name)` | Busca el ID de un canal por nombre (`TimeChannels::Invalid` si no existe). |
| `static const char* GetChannelName(TimeChannelId channel)` | Devuelve el nombre del canal. |
| `static std::uint32_t GetChannelCount()` | Total de canales registrados. |
| `static float GetChannelScale(TimeChannelId channel)` | Devuelve el multiplicador del canal. |
| `static void SetChannelScale(TimeChannelId channel, float scale)` | Cambia el multiplicador del canal (ej. `0.2f` para cámara lenta). |
| `static bool GetChannelIgnoresGlobal(TimeChannelId channel)` | Indica si el canal ignora `GetTimeScale()`. |
| `static void SetChannelIgnoresGlobal(TimeChannelId channel, bool ignore)` | Configura si la pausa/escala global afecta al canal. |
| `static float EffectiveScale(TimeChannelId channel, float objectScale = 1.0f)` | Calcula la escala efectiva combinando escala global (si aplica), canal y `objectScale`. |
| `static float DeltaTimeFor(TimeChannelId channel, float objectScale = 1.0f)` | Devuelve `UnscaledDeltaTime() * EffectiveScale(channel, objectScale)`. |

## Ejemplo: Habilidad Bullet-Time

```cpp
#include "Component.h"
#include "ZealTime.h"
#include "Input.h"

void Update(float) override {
    if (Input::GetKeyDown(Key::Q)) {
        const bool slow = Time::GetChannelScale(TimeChannels::Enemies) > 0.5f;
        Time::SetChannelScale(TimeChannels::Enemies, slow ? 0.15f : 1.0f);
        Time::SetChannelScale(TimeChannels::World,   slow ? 0.25f : 1.0f);
        // Player y UI siguen a velocidad 1.0x
    }
}
```
