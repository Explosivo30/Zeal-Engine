#pragma once

#include "Debug.h"
#include "EngineExport.h"

#include <filesystem>
#include <string>

struct CrashHandlerConfig {
    std::string appName = "ZealEngine";
    std::string appVersion = "1.0.0";
    std::filesystem::path logDirectory;
    bool installSignalHandlers = true;
    bool writeMiniDump = true;
    bool flushEveryLine = false;
};

// Cross-platform crash handler (Windows SEH/MiniDump + Linux signals/backtrace) and zeal.log writer
class CrashHandler {
public:
    CrashHandler() = delete;

    ENGINE_API static bool Initialize(const CrashHandlerConfig& config);
    ENGINE_API static void Shutdown();
    ENGINE_API static bool IsInitialized();

    ENGINE_API static std::filesystem::path LogFilePath();
    ENGINE_API static std::filesystem::path CrashDumpPath();

    // Appends a timestamped line to zeal.log (also called automatically by Debug::Log*)
    ENGINE_API static void WriteLog(LogSeverity severity, const char* message);
    ENGINE_API static void Flush();

    // Captures a human-readable stacktrace string for diagnostics and crash reports
    ENGINE_API static std::string CaptureStackTrace(int skipFrames = 1, int maxFrames = 32);
};
