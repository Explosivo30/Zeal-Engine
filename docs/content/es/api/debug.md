# Debug

**Header:** `#include "Debug.h"` · **Módulo:** `EngineRuntimeZeal`

API estática para enviar mensajes a la consola y dibujar primitivas 3D de depuración en el viewport. Los logs llegan al panel Console de `ZealEditor` (o a cualquier `LogHandler` personalizado).

## Registro en Consola

```cpp
enum class LogSeverity : std::uint8_t {
    Info = 0, Warning = 1, Error = 2
};

using LogHandler = void (*)(LogSeverity severity, const char* message, void* userData);
```

| Firma | Descripción |
| --- | --- |
| `static void Log(const char* message)` | Envía un mensaje informativo. |
| `static void LogWarning(const char* message)` | Envía una advertencia. |
| `static void LogError(const char* message)` | Envía un error. |
| `static void SetLogHandler(LogHandler handler, void* userData = nullptr)` | Instala un callback personalizado para capturar logs (usado por `ZealEditor` y `ZealTests`). |

## Dibujado 3D de Depuración

Cuando `duration == 0.0f`, la primitiva se dibuja durante un único frame. Usa `depthTest = false` para ver las guías a través de paredes.

| Firma | Descripción |
| --- | --- |
| `static void DrawLine(const Vector3& start, const Vector3& end, const Color& color = {0.25f, 0.90f, 0.98f, 1.0f}, float duration = 0.0f, bool depthTest = true)` | Dibuja un segmento 3D entre `start` y `end`. |
| `static void DrawRay(const Vector3& origin, const Vector3& direction, const Color& color = ..., float duration = 0.0f, bool depthTest = true)` | Dibuja un rayo desde `origin` hasta `origin + direction`. |
| `static void DrawBox(const Vector3& center, const Vector3& size, const Color& color = ..., float duration = 0.0f, bool depthTest = true)` | Dibuja una caja alámbrica alineada a ejes. |
| `static void DrawSphere(const Vector3& center, float radius, const Color& color = ..., float duration = 0.0f, bool depthTest = true, int segments = 16)` | Dibuja una esfera alámbrica con número configurable de segmentos. |
| `static const std::vector<DebugLine>& GetDrawLines()` | Devuelve los segmentos activos en cola (consumidos por el renderer). |
| `static void TickDraw(float deltaSeconds)` | Avanza los temporizadores y elimina líneas expiradas. |
| `static void ClearDraw()` | Borra inmediatamente todas las líneas activas. |

## Ejemplo

```cpp
#include "Debug.h"

void Update(float) override {
    Vector3 pos = transform.GetPosition();
    Debug::DrawRay(pos, transform.Forward() * 3.0f, {0.9f, 0.2f, 0.2f, 1.0f});
    Debug::DrawSphere(pos, 1.5f, {0.2f, 0.9f, 0.4f, 1.0f}, 0.0f, true, 24);
}
```
