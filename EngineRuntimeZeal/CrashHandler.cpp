#include "ZealConstants.h"
#include "CrashHandler.h"
#include "Platform.h"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>

#if defined(_WIN32)
#include <Windows.h>
#include <DbgHelp.h>
#else
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {

std::mutex g_logMutex;
std::ofstream g_logStream;
std::filesystem::path g_logPath;
std::filesystem::path g_dumpPath;
CrashHandlerConfig g_config;
bool g_initialized = false;
std::terminate_handler g_prevTerminate = nullptr;

#if defined(_WIN32)
LPTOP_LEVEL_EXCEPTION_FILTER g_prevExceptionFilter = nullptr;
#else
int g_crashFd = -1;
#endif

std::string CurrentTimestampUtc() {
    const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &tt);
#else
    gmtime_r(&tt, &utc);
#endif
    char buf[ZealConstants::Buffers::CrashHandler::BufCapacity]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return std::string(buf);
}

const char* SeverityTag(LogSeverity severity) {
    switch (severity) {
    case LogSeverity::Warning: return "WARN";
    case LogSeverity::Error:   return "ERROR";
    case LogSeverity::Info:    return "INFO";
    }
    return "INFO";
}

void WriteRawLineLocked(const std::string& line) {
    if (!g_logStream.is_open()) {
        return;
    }
    g_logStream << line << '\n';
    g_logStream.flush();
}

#if defined(_WIN32)
using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                          PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION,
                                          PMINIDUMP_CALLBACK_INFORMATION);
using SymInitializeFn = BOOL(WINAPI*)(HANDLE, PCSTR, BOOL);
using SymFromAddrFn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
using SymGetLineFromAddr64Fn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);

std::string CaptureWindowsStackTrace(int skipFrames, int maxFrames) {
    const int clampedMax = (maxFrames > 62) ? 62 : ((maxFrames < 1) ? 1 : maxFrames);
    void* frames[62]{};
    const USHORT captured = CaptureStackBackTrace(static_cast<DWORD>(skipFrames),
                                                  static_cast<DWORD>(clampedMax), frames, nullptr);
    if (captured == 0) {
        return "(no stack frames captured)\n";
    }

    HMODULE dbgHelp = LoadLibraryA("dbghelp.dll");
    SymInitializeFn symInit = dbgHelp ? reinterpret_cast<SymInitializeFn>(GetProcAddress(dbgHelp, "SymInitialize")) : nullptr;
    SymFromAddrFn symFromAddr = dbgHelp ? reinterpret_cast<SymFromAddrFn>(GetProcAddress(dbgHelp, "SymFromAddr")) : nullptr;
    SymGetLineFromAddr64Fn symGetLine =
        dbgHelp ? reinterpret_cast<SymGetLineFromAddr64Fn>(GetProcAddress(dbgHelp, "SymGetLineFromAddr64")) : nullptr;

    HANDLE process = GetCurrentProcess();
    static bool sSymbolsReady = false;
    if (!sSymbolsReady && symInit != nullptr) {
        sSymbolsReady = (symInit(process, nullptr, TRUE) == TRUE);
    }

    std::ostringstream out;
    char symbolBuf[sizeof(SYMBOL_INFO) + 256]{};
    SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolBuf);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;

    for (USHORT i = 0; i < captured; ++i) {
        const DWORD64 addr = reinterpret_cast<DWORD64>(frames[i]);
        out << "  #" << std::setw(2) << i << " 0x" << std::hex << addr << std::dec;
        if (sSymbolsReady && symFromAddr != nullptr) {
            DWORD64 displacement = 0;
            if (symFromAddr(process, addr, &displacement, symbol) == TRUE) {
                out << " " << symbol->Name << "+0x" << std::hex << displacement << std::dec;
            }
            if (symGetLine != nullptr) {
                DWORD lineDisp = 0;
                IMAGEHLP_LINE64 lineInfo{};
                lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
                if (symGetLine(process, addr, &lineDisp, &lineInfo) == TRUE && lineInfo.FileName != nullptr) {
                    out << " (" << lineInfo.FileName << ":" << lineInfo.LineNumber << ")";
                }
            }
        }
        out << '\n';
    }
    return out.str();
}

void WriteWindowsMiniDump(EXCEPTION_POINTERS* exceptionPointers) {
    if (!g_config.writeMiniDump || g_dumpPath.empty()) {
        return;
    }
    HMODULE dbgHelp = LoadLibraryA("dbghelp.dll");
    if (dbgHelp == nullptr) {
        return;
    }
    MiniDumpWriteDumpFn writeDump =
        reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbgHelp, "MiniDumpWriteDump"));
    if (writeDump == nullptr) {
        return;
    }

    HANDLE file = CreateFileW(g_dumpPath.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    MINIDUMP_EXCEPTION_INFORMATION excInfo{};
    excInfo.ThreadId = GetCurrentThreadId();
    excInfo.ExceptionPointers = exceptionPointers;
    excInfo.ClientPointers = FALSE;

    writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal,
              exceptionPointers != nullptr ? &excInfo : nullptr, nullptr, nullptr);
    CloseHandle(file);
}

LONG WINAPI ZealUnhandledExceptionFilter(EXCEPTION_POINTERS* exceptionPointers) {
    const DWORD code = (exceptionPointers && exceptionPointers->ExceptionRecord)
                           ? exceptionPointers->ExceptionRecord->ExceptionCode
                           : 0u;
    std::ostringstream header;
    header << "\n[FATAL CRASH] Unhandled Windows SEH Exception 0x" << std::hex << code << std::dec
           << " at " << CurrentTimestampUtc();
    const std::string trace = CaptureWindowsStackTrace(1, 32);

    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        WriteRawLineLocked(header.str());
        WriteRawLineLocked(trace);
    }
    WriteWindowsMiniDump(exceptionPointers);

    if (g_prevExceptionFilter != nullptr) {
        return g_prevExceptionFilter(exceptionPointers);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
#else
void ZealPosixSignalHandler(int sig) {
    if (g_crashFd >= 0) {
        const char msg[] = "\n[FATAL CRASH] Caught POSIX signal, writing stacktrace:\n";
        (void)write(g_crashFd, msg, sizeof(msg) - 1);
        void* frames[32]{};
        const int count = backtrace(frames, 32);
        if (count > 0) {
            backtrace_symbols_fd(frames, count, g_crashFd);
        }
        (void)fsync(g_crashFd);
    }
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
#endif

void ZealTerminateHandler() {
    std::string whatMsg = "std::terminate called";
    const std::exception_ptr eptr = std::current_exception();
    if (eptr) {
        try {
            std::rethrow_exception(eptr);
        } catch (const std::exception& ex) {
            whatMsg = std::string("Uncaught exception: ") + ex.what();
        } catch (...) {
            whatMsg = "Uncaught non-std::exception";
        }
    }

    const std::string trace = CrashHandler::CaptureStackTrace(1, 32);
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        WriteRawLineLocked("\n[FATAL TERMINATE] " + whatMsg + " at " + CurrentTimestampUtc());
        WriteRawLineLocked(trace);
    }
#if defined(_WIN32)
    WriteWindowsMiniDump(nullptr);
#endif
    if (g_prevTerminate != nullptr) {
        g_prevTerminate();
    }
    std::abort();
}

} // namespace

bool CrashHandler::Initialize(const CrashHandlerConfig& config) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_initialized) {
        return true;
    }

    g_config = config;
    std::filesystem::path dir = config.logDirectory;
    if (dir.empty()) {
        dir = Zeal::Platform::UserDataDirectory(config.appName.empty() ? "ZealEngine" : config.appName);
    }

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    g_logPath = dir / "zeal.log";
    g_dumpPath = dir / "zeal_crash.dmp";

    // Rotate previous zeal.log -> zeal.prev.log so the last session survives restarts
    if (std::filesystem::is_regular_file(g_logPath, ec)) {
        const std::filesystem::path prevPath = dir / "zeal.prev.log";
        std::filesystem::remove(prevPath, ec);
        std::filesystem::rename(g_logPath, prevPath, ec);
    }

    g_logStream.open(g_logPath, std::ios::out | std::ios::trunc);
    if (!g_logStream.is_open()) {
        return false;
    }

#if !defined(_WIN32)
    g_crashFd = open(g_logPath.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
#endif

    std::ostringstream banner;
    banner << "=== " << (config.appName.empty() ? "ZealEngine" : config.appName) << " ("
           << (config.appVersion.empty() ? "0.0.0" : config.appVersion) << ") | PID "
           << Zeal::Platform::ProcessId() << " | " << CurrentTimestampUtc() << " ===";
    WriteRawLineLocked(banner.str());

    if (config.installSignalHandlers) {
        g_prevTerminate = std::set_terminate(ZealTerminateHandler);
#if defined(_WIN32)
        g_prevExceptionFilter = SetUnhandledExceptionFilter(ZealUnhandledExceptionFilter);
#else
        struct sigaction sa{};
        sa.sa_handler = ZealPosixSignalHandler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND;
        sigaction(SIGSEGV, &sa, nullptr);
        sigaction(SIGABRT, &sa, nullptr);
        sigaction(SIGFPE, &sa, nullptr);
        sigaction(SIGILL, &sa, nullptr);
        sigaction(SIGBUS, &sa, nullptr);
#endif
    }

    g_initialized = true;
    return true;
}

void CrashHandler::Shutdown() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_initialized) {
        return;
    }

    WriteRawLineLocked("=== Clean shutdown at " + CurrentTimestampUtc() + " ===");
    g_logStream.close();

    if (g_config.installSignalHandlers) {
        std::set_terminate(g_prevTerminate);
        g_prevTerminate = nullptr;
#if defined(_WIN32)
        SetUnhandledExceptionFilter(g_prevExceptionFilter);
        g_prevExceptionFilter = nullptr;
#else
        std::signal(SIGSEGV, SIG_DFL);
        std::signal(SIGABRT, SIG_DFL);
        std::signal(SIGFPE, SIG_DFL);
        std::signal(SIGILL, SIG_DFL);
        std::signal(SIGBUS, SIG_DFL);
#endif
    }

#if !defined(_WIN32)
    if (g_crashFd >= 0) {
        close(g_crashFd);
        g_crashFd = -1;
    }
#endif

    g_initialized = false;
}

bool CrashHandler::IsInitialized() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    return g_initialized;
}

std::filesystem::path CrashHandler::LogFilePath() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    return g_logPath;
}

std::filesystem::path CrashHandler::CrashDumpPath() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    return g_dumpPath;
}

void CrashHandler::WriteLog(LogSeverity severity, const char* message) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_initialized || !g_logStream.is_open()) {
        return;
    }
    const char* safe = (message != nullptr) ? message : "";
    g_logStream << "[" << CurrentTimestampUtc() << "][" << SeverityTag(severity) << "] " << safe << '\n';
    if (g_config.flushEveryLine || severity != LogSeverity::Info) {
        g_logStream.flush();
    }
}

void CrashHandler::Flush() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logStream.is_open()) {
        g_logStream.flush();
    }
}

std::string CrashHandler::CaptureStackTrace(int skipFrames, int maxFrames) {
#if defined(_WIN32)
    return CaptureWindowsStackTrace(skipFrames + 1, maxFrames);
#else
    const int clampedMax = (maxFrames > 64) ? 64 : ((maxFrames < 1) ? 1 : maxFrames);
    void* frames[64]{};
    const int count = backtrace(frames, clampedMax);
    if (count <= skipFrames) {
        return "(no stack frames captured)\n";
    }
    char** symbols = backtrace_symbols(frames, count);
    std::ostringstream out;
    for (int i = skipFrames; i < count; ++i) {
        out << "  #" << (i - skipFrames) << " " << (symbols != nullptr ? symbols[i] : "?") << '\n';
    }
    std::free(symbols);
    return out.str();
#endif
}
