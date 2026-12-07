#pragma once

#include "EngineExport.h"
#include <cstdint>

enum class LogSeverity : std::uint8_t {
    Info    = 0,
    Warning = 1,
    Error   = 2
};

using LogHandler = void (*)(LogSeverity severity, const char* message, void* userData);

class Debug {
public:
    Debug() = delete;

    ENGINE_API static void Log(const char* message);
    ENGINE_API static void LogWarning(const char* message);
    ENGINE_API static void LogError(const char* message);

    // Optional callback so ZealEditor (or a headless runner) can capture runtime logs.
    ENGINE_API static void SetLogHandler(LogHandler handler, void* userData = nullptr);
};
