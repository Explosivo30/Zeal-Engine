#include "Debug.h"

#include <iostream>

namespace {

LogHandler g_logHandler = nullptr;
void* g_logUserData = nullptr;

void DispatchLog(LogSeverity severity, const char* message) {
    const char* safeMessage = message ? message : "";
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

} // namespace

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
