# Debug

**Header:** `#include "Debug.h"` · **Module:** `EngineRuntimeZeal`

Static console logging and 3D viewport debug primitive drawing API. Logs route to the `ZealEditor` Console panel (or any custom `LogHandler`), and 3D primitives render cleanly over the scene during Play Mode.

## Logging

```cpp
enum class LogSeverity : std::uint8_t {
    Info = 0, Warning = 1, Error = 2
};

using LogHandler = void (*)(LogSeverity severity, const char* message, void* userData);
```

| Signature | Description |
| --- | --- |
| `static void Log(const char* message)` | Emits an informational log entry. |
| `static void LogWarning(const char* message)` | Emits a warning log entry. |
| `static void LogError(const char* message)` | Emits an error log entry. |
| `static void SetLogHandler(LogHandler handler, void* userData = nullptr)` | Installs a custom callback to capture runtime logs (used by `ZealEditor` and tests). |

## 3D Debug Drawing

When `duration == 0.0f`, the primitive renders for a single frame. Set `depthTest = false` to draw X-ray helpers visible through walls.

| Signature | Description |
| --- | --- |
| `static void DrawLine(const Vector3& start, const Vector3& end, const Color& color = {0.25f, 0.90f, 0.98f, 1.0f}, float duration = 0.0f, bool depthTest = true)` | Draws a 3D line segment between `start` and `end`. |
| `static void DrawRay(const Vector3& origin, const Vector3& direction, const Color& color = ..., float duration = 0.0f, bool depthTest = true)` | Draws a ray from `origin` to `origin + direction`. |
| `static void DrawBox(const Vector3& center, const Vector3& size, const Color& color = ..., float duration = 0.0f, bool depthTest = true)` | Draws an axis-aligned wireframe box. |
| `static void DrawSphere(const Vector3& center, float radius, const Color& color = ..., float duration = 0.0f, bool depthTest = true, int segments = 16)` | Draws a wireframe sphere with configurable ring segments. |
| `static const std::vector<DebugLine>& GetDrawLines()` | Returns active queued line segments (consumed by the renderer). |
| `static void TickDraw(float deltaSeconds)` | Advances lifetimes and expires completed debug lines. |
| `static void ClearDraw()` | Clears all queued debug lines immediately. |

## Example

```cpp
#include "Debug.h"

void Update(float) override {
    Vector3 pos = transform.GetPosition();
    Debug::DrawRay(pos, transform.Forward() * 3.0f, {0.9f, 0.2f, 0.2f, 1.0f});
    Debug::DrawSphere(pos, 1.5f, {0.2f, 0.9f, 0.4f, 1.0f}, 0.0f, true, 24);
}
```
