#pragma once

#include "EngineExport.h"
#include "ScriptFields.h"
#include "Vector3.h"

#include <vector>
#include <cstdint>

enum class LogSeverity : std::uint8_t {
    Info    = 0,
    Warning = 1,
    Error   = 2
};

using LogHandler = void (*)(LogSeverity severity, const char* message, void* userData);

//  debug line segment that renders in the viewport.
struct DebugLine {
    Vector3 start;
    Vector3 end;
    Color color{ 1.0f, 1.0f, 1.0f, 1.0f };
    float remainingSeconds = 0.0f;
    bool depthTest = true;
};

class Debug {
public:
    Debug() = delete;

    ENGINE_API static void Log(const char* message);
    ENGINE_API static void LogWarning(const char* message);
    ENGINE_API static void LogError(const char* message);

    // Optional callback so ZealEditor (or a headless runner) can capture runtime logs.
    ENGINE_API static void SetLogHandler(LogHandler handler, void* userData = nullptr);

    // 3D debug geometry helpers (duration == 0 draws for a single frame).
    ENGINE_API static void DrawLine(const Vector3& start, const Vector3& end,
        const Color& color = { 0.25f, 0.90f, 0.98f, 1.0f },
        float duration = 0.0f, bool depthTest = true);
    ENGINE_API static void DrawRay(const Vector3& origin, const Vector3& direction,
        const Color& color = { 0.25f, 0.90f, 0.98f, 1.0f },
        float duration = 0.0f, bool depthTest = true);
    ENGINE_API static void DrawBox(const Vector3& center, const Vector3& size,
        const Color& color = { 0.25f, 0.90f, 0.98f, 1.0f },
        float duration = 0.0f, bool depthTest = true);
    ENGINE_API static void DrawSphere(const Vector3& center, float radius,
        const Color& color = { 0.25f, 0.90f, 0.98f, 1.0f },
        float duration = 0.0f, bool depthTest = true,
        int segments = 16);

    // Runtime/Renderer lifecycle for queued debug lines.
    ENGINE_API static const std::vector<DebugLine>& GetDrawLines();
    ENGINE_API static void TickDraw(float deltaSeconds);
    ENGINE_API static void ClearDraw();
};