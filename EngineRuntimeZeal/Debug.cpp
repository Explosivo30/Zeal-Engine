#include "Debug.h"
#include "CrashHandler.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {

    LogHandler g_logHandler = nullptr;
    void* g_logUserData = nullptr;
    std::vector<DebugLine> g_debugLines;
    constexpr float kTwoPi = 6.28318530718f;

    void DispatchLog(LogSeverity severity, const char* message) {
        const char* safeMessage = message ? message : "";
        CrashHandler::WriteLog(severity, safeMessage);
        if (g_logHandler) {
            g_logHandler(severity, safeMessage, g_logUserData);
            return;
        }

        switch (severity) {
        case LogSeverity::Info:
            std::cout << "[Zeal] " << safeMessage << '\n';
            break;
        case LogSeverity::Warning:
            std::cerr << "[Zeal Warning] " << safeMessage << '\n';
            break;
        case LogSeverity::Error:
            std::cerr << "[Zeal Error] " << safeMessage << '\n';
            break;
        }
    }

} 

void Debug::Log(const char* message) {
    DispatchLog(LogSeverity::Info, message);
}

void Debug::LogWarning(const char* message) {
    DispatchLog(LogSeverity::Warning, message);
}

void Debug::LogError(const char* message) {
    DispatchLog(LogSeverity::Error, message);
}

void Debug::SetLogHandler(LogHandler handler, void* userData) {
    g_logHandler = handler;
    g_logUserData = userData;
}

void Debug::DrawLine(const Vector3& start, const Vector3& end,
    const Color& color, float duration, bool depthTest)
{
    DebugLine line;
    line.start = start;
    line.end = end;
    line.color = color;
    line.remainingSeconds = std::max(0.0f, duration);
    line.depthTest = depthTest;
    g_debugLines.push_back(line);
}

void Debug::DrawRay(const Vector3& origin, const Vector3& direction,
    const Color& color, float duration, bool depthTest)
{
    DrawLine(origin, origin + direction, color, duration, depthTest);
}

void Debug::DrawBox(const Vector3& center, const Vector3& size,
    const Color& color, float duration, bool depthTest)
{
    const Vector3 half = size * 0.5f;
    const Vector3 c[8] = {
        { center.x - half.x, center.y - half.y, center.z - half.z },
        { center.x + half.x, center.y - half.y, center.z - half.z },
        { center.x + half.x, center.y - half.y, center.z + half.z },
        { center.x - half.x, center.y - half.y, center.z + half.z },
        { center.x - half.x, center.y + half.y, center.z - half.z },
        { center.x + half.x, center.y + half.y, center.z - half.z },
        { center.x + half.x, center.y + half.y, center.z + half.z },
        { center.x - half.x, center.y + half.y, center.z + half.z }
    };

    // 4 bottom edges, 4 top edges, 4 vertical pillars = 12 edges
    constexpr int edges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0},
        {4, 5}, {5, 6}, {6, 7}, {7, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7}
    };

    for (std::size_t i = 0; i < 12; i++)
    {
        DrawLine(c[edges[i][0]], c[edges[i][1]], color, duration, depthTest);
    }
}

void Debug::DrawSphere(const Vector3& center, float radius,
    const Color& color, float duration, bool depthTest,
    int segments)
{
    if (radius <= 0.0f)
    {
        return;
    }

    const int count = std::max(6, segments);
    const float step = kTwoPi / static_cast<float>(count);

    // Draw 3 orthogonal rings
    for (int i = 0; i < count; i++)
    {
        const float a0 = step * static_cast<float>(i);
        const float a1 = step * static_cast<float>(i + 1);
        const float c0 = std::cos(a0) * radius;
        const float s0 = std::sin(a0) * radius;
        const float c1 = std::cos(a1) * radius;
        const float s1 = std::sin(a1) * radius;

        // XY ring
        DrawLine({ center.x + c0, center.y + s0, center.z },
            { center.x + c1, center.y + s1, center.z }, color, duration, depthTest);
        // XZ ring
        DrawLine({ center.x + c0, center.y, center.z + s0 },
            { center.x + c1, center.y, center.z + s1 }, color, duration, depthTest);
        // YZ ring
        DrawLine({ center.x, center.y + c0, center.z + s0 },
            { center.x, center.y + c1, center.z + s1 }, color, duration, depthTest);
    }
}

const std::vector<DebugLine>& Debug::GetDrawLines()
{
    return g_debugLines;
}

void Debug::TickDraw(float deltaSeconds)
{
    const float dt = std::max(0.0f, deltaSeconds);
    std::size_t writeIndex = 0;

    for (std::size_t i = 0; i < g_debugLines.size(); i++)
    {
        // Lines with remainingSeconds <= 0 expire after being drawn once
        if (g_debugLines[i].remainingSeconds <= 0.0f)
        {
            continue;
        }
        g_debugLines[i].remainingSeconds -= dt;
        if (g_debugLines[i].remainingSeconds > 0.0f)
        {
            g_debugLines[writeIndex] = g_debugLines[i];
            writeIndex++;
        }
    }

    g_debugLines.resize(writeIndex);
}

void Debug::ClearDraw()
{
    g_debugLines.clear();
}