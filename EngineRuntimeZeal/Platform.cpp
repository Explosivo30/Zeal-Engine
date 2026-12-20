#include "Platform.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
    #include <commdlg.h>
    #include <dxgi1_4.h>
    #include <psapi.h>
    #include <shellapi.h>
    #include <shlobj.h>
#else
    #include <cerrno>
    #include <dlfcn.h>
    #include <fcntl.h>
    #include <limits.h>
    #include <spawn.h>
    #include <sys/stat.h>
    #include <sys/wait.h>
    #include <unistd.h>
    extern char** environ;
#endif

namespace Zeal::Platform {

namespace {

#if defined(_WIN32)
std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), needed);
    return result;
}

std::wstring BuildWin32Filter(const FileDialogFilter& filter) {
    const std::wstring desc = Utf8ToWide(filter.description ? filter.description : "All Files");
    const std::wstring pat = Utf8ToWide(filter.pattern ? filter.pattern : "*");
    std::wstring result;
    result.reserve(desc.size() + pat.size() + 3);
    result.append(desc);
    result.push_back(L'\0');
    result.append(pat);
    result.push_back(L'\0');
    result.push_back(L'\0');
    return result;
}
#else
bool SpawnDetached(const std::vector<std::string>& args) {
    if (args.empty()) return false;
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const std::string& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);
    pid_t pid = 0;
    return posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ) == 0;
}
#endif

} // namespace

// -----------------------------------------------------------------------------
// DynamicLibrary
// -----------------------------------------------------------------------------

DynamicLibrary::~DynamicLibrary() {
    Unload();
}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : handle(other.handle) {
    other.handle = nullptr;
}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    if (this != &other) {
        Unload();
        handle = other.handle;
        other.handle = nullptr;
    }
    return *this;
}

bool DynamicLibrary::Load(const std::filesystem::path& path, std::string* outError) {
    Unload();
#if defined(_WIN32)
    HMODULE loaded = LoadLibraryW(path.c_str());
    if (!loaded) {
        if (outError) {
            *outError = "LoadLibraryW failed (" + std::to_string(GetLastError()) + "): " + path.u8string();
        }
        return false;
    }
    handle = static_cast<void*>(loaded);
    return true;
#else
    dlerror();
    void* loaded = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!loaded) {
        if (outError) {
            const char* err = dlerror();
            *outError = err ? std::string(err) : ("dlopen failed: " + path.u8string());
        }
        return false;
    }
    handle = loaded;
    return true;
#endif
}

void DynamicLibrary::Unload() {
    if (!handle) return;
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle));
#else
    dlclose(handle);
#endif
    handle = nullptr;
}

void* DynamicLibrary::GetSymbol(const char* symbolName) const {
    if (!handle || !symbolName) return nullptr;
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), symbolName));
#else
    return dlsym(handle, symbolName);
#endif
}

const char* DynamicLibrary::SharedLibraryExtension() noexcept {
#if defined(_WIN32)
    return ".dll";
#elif defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

// -----------------------------------------------------------------------------
// Atomic & Exclusive File Operations
// -----------------------------------------------------------------------------

void WriteFileAtomic(const std::filesystem::path& path, const std::string& content) {
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
    std::filesystem::path temp = path;
    temp += ".tmp";

#if defined(_WIN32)
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out || !out.write(content.data(), static_cast<std::streamsize>(content.size())) || !out.flush()) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            throw std::runtime_error("Could not write: " + path.u8string());
        }
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw std::runtime_error("Could not finish saving: " + path.u8string());
    }
#else
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        throw std::runtime_error("Could not write: " + path.u8string());
    }
    std::size_t totalWritten = 0;
    while (totalWritten < content.size()) {
        const ssize_t n = ::write(fd, content.data() + totalWritten, content.size() - totalWritten);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            throw std::runtime_error("Could not write: " + path.u8string());
        }
        totalWritten += static_cast<std::size_t>(n);
    }
    const bool synced = (::fsync(fd) == 0);
    const bool closed = (::close(fd) == 0);
    if (!synced || !closed) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw std::runtime_error("Could not flush: " + path.u8string());
    }
    if (::rename(temp.c_str(), path.c_str()) != 0) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw std::runtime_error("Could not finish saving: " + path.u8string());
    }
#endif
}

void CreateFileExclusive(const std::filesystem::path& path, const std::string& content) {
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
#if defined(_WIN32)
    FILE* output = nullptr;
    if (_wfopen_s(&output, path.c_str(), L"wbx") != 0 || !output) {
        throw std::runtime_error("The file already exists or could not be created: " + path.u8string());
    }
    const bool written = content.empty() ||
        (std::fwrite(content.data(), 1, content.size(), output) == content.size());
    if (std::fclose(output) != 0 || !written) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        throw std::runtime_error("Could not write file: " + path.u8string());
    }
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        throw std::runtime_error("The file already exists or could not be created: " + path.u8string());
    }
    std::size_t totalWritten = 0;
    while (totalWritten < content.size()) {
        const ssize_t n = ::write(fd, content.data() + totalWritten, content.size() - totalWritten);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            throw std::runtime_error("Could not write file: " + path.u8string());
        }
        totalWritten += static_cast<std::size_t>(n);
    }
    if (::close(fd) != 0) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        throw std::runtime_error("Could not close file: " + path.u8string());
    }
#endif
}

// -----------------------------------------------------------------------------
// User Config Directory & Preferences File
// -----------------------------------------------------------------------------

std::filesystem::path UserConfigDirectory() {
#if defined(_WIN32)
    PWSTR knownPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &knownPath)) && knownPath) {
        std::filesystem::path dir(knownPath);
        CoTaskMemFree(knownPath);
        return dir / "ZealEngine";
    }
    if (knownPath) {
        CoTaskMemFree(knownPath);
    }
    wchar_t* envAppData = nullptr;
    std::size_t envLen = 0;
    if (_wdupenv_s(&envAppData, &envLen, L"APPDATA") == 0 && envAppData && envLen > 1) {
        std::filesystem::path dir(envAppData);
        std::free(envAppData);
        return dir / "ZealEngine";
    }
    if (envAppData) std::free(envAppData);
    return std::filesystem::current_path() / ".zeal";
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / "Library/Application Support/ZealEngine";
    }
    return std::filesystem::current_path() / ".zeal";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "ZealEngine";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".config/ZealEngine";
    }
    return std::filesystem::current_path() / ".zeal";
#endif
}

std::filesystem::path PreferencesFilePath() {
    return UserConfigDirectory() / "preferences.json";
}

std::filesystem::path UserDataDirectory(const std::string& appName) {
    std::string safeName;
    safeName.reserve(appName.size());
    for (unsigned char ch : appName) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == ' ') {
            safeName.push_back(static_cast<char>(ch));
        }
    }
    if (safeName.empty()) {
        safeName = "ZealEngine";
    }

#if defined(_WIN32)
    PWSTR knownPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &knownPath)) && knownPath) {
        std::filesystem::path dir(knownPath);
        CoTaskMemFree(knownPath);
        return dir / safeName;
    }
    if (knownPath) {
        CoTaskMemFree(knownPath);
    }
    wchar_t* envAppData = nullptr;
    std::size_t envLen = 0;
    if (_wdupenv_s(&envAppData, &envLen, L"APPDATA") == 0 && envAppData && envLen > 1) {
        std::filesystem::path dir(envAppData);
        std::free(envAppData);
        return dir / safeName;
    }
    if (envAppData) std::free(envAppData);
    return std::filesystem::current_path() / ".zeal-data" / safeName;
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / "Library/Application Support" / safeName;
    }
    return std::filesystem::current_path() / ".zeal-data" / safeName;
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / safeName;
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".local/share" / safeName;
    }
    return std::filesystem::current_path() / ".zeal-data" / safeName;
#endif
}

// -----------------------------------------------------------------------------
// Executable Path, Process ID & Monotonic Clock
// -----------------------------------------------------------------------------

std::filesystem::path ExecutablePath() {
#if defined(_WIN32)
    wchar_t path[32768];
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (n == 0 || n == std::size(path)) {
        throw std::runtime_error("Could not locate the executable.");
    }
    return std::filesystem::path(std::wstring(path, n));
#else
    char buffer[PATH_MAX];
    const ssize_t n = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (n <= 0) {
        throw std::runtime_error("Could not locate the executable.");
    }
    buffer[n] = '\0';
    return std::filesystem::path(buffer);
#endif
}

std::filesystem::path ExecutableDirectory() {
    return ExecutablePath().parent_path();
}

std::uint64_t ProcessId() {
#if defined(_WIN32)
    return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(::getpid());
#endif
}

std::uint64_t MonotonicMilliseconds() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

// -----------------------------------------------------------------------------
// Desktop / OS Helpers
// -----------------------------------------------------------------------------

void HideConsoleWindow() {
#if defined(_WIN32)
    FreeConsole();
#endif
}

bool AttachParentConsoleIfAvailable() {
#if defined(_WIN32)
    const HANDLE stdOut = GetStdHandle(STD_OUTPUT_HANDLE);
    const HANDLE stdErr = GetStdHandle(STD_ERROR_HANDLE);
    const bool outRedirected =
        stdOut != nullptr && stdOut != INVALID_HANDLE_VALUE && GetFileType(stdOut) != FILE_TYPE_UNKNOWN;
    const bool errRedirected =
        stdErr != nullptr && stdErr != INVALID_HANDLE_VALUE && GetFileType(stdErr) != FILE_TYPE_UNKNOWN;
    if (outRedirected && errRedirected) {
        return true;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return false;
    }
    FILE* stream = nullptr;
    if (!outRedirected) {
        freopen_s(&stream, "CONOUT$", "w", stdout);
    }
    if (!errRedirected) {
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }
    std::ios::sync_with_stdio();
    return true;
#else
    return true;
#endif
}

void ShowErrorDialog(const std::string& title, const std::string& message) {
#if defined(_WIN32)
    const std::wstring wTitle = Utf8ToWide(title);
    const std::wstring wMsg = Utf8ToWide(message);
    MessageBoxW(nullptr, wMsg.c_str(), wTitle.c_str(), MB_OK | MB_ICONERROR);
#else
    std::cerr << "[" << title << "] " << message << '\n';
#endif
}

bool OpenUrl(const std::string& url) {
    if (url.empty()) return false;
#if defined(_WIN32)
    const std::wstring wide = Utf8ToWide(url);
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    return SpawnDetached({"xdg-open", url});
#endif
}

bool OpenFileWithApplication(const std::filesystem::path& file,
                             const std::filesystem::path& application) {
#if defined(_WIN32)
    if (!application.empty()) {
        const std::wstring argument = L"\"" + file.wstring() + L"\"";
        return reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", application.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
    }
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result == SE_ERR_NOASSOC) {
        OPENASINFO options{file.c_str(), nullptr, OAIF_EXEC};
        if (SUCCEEDED(SHOpenWithDialog(nullptr, &options))) return true;
    }
    return result > 32;
#else
    if (!application.empty()) {
        return SpawnDetached({application.string(), file.string()});
    }
    return SpawnDetached({"xdg-open", file.string()});
#endif
}

bool RevealInFileManager(const std::filesystem::path& path) {
#if defined(_WIN32)
    const std::wstring arg = L"/select,\"" + path.wstring() + L"\"";
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
#else
    const std::filesystem::path target = std::filesystem::is_directory(path) ? path : path.parent_path();
    return SpawnDetached({"xdg-open", target.string()});
#endif
}

bool OpenFolderInFileManager(const std::filesystem::path& folder) {
    if (folder.empty()) return false;
#if defined(_WIN32)
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    return SpawnDetached({"xdg-open", folder.string()});
#endif
}

bool LaunchDetachedProcess(const std::filesystem::path& executable,
                           const std::filesystem::path& workingDirectory) {
    if (executable.empty() || !std::filesystem::is_regular_file(executable)) return false;
    const std::filesystem::path cwd = workingDirectory.empty() ? executable.parent_path() : workingDirectory;
#if defined(_WIN32)
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", executable.c_str(), nullptr, cwd.c_str(), SW_SHOWNORMAL)) > 32;
#else
    const pid_t pid = ::fork();
    if (pid < 0) return false;
    if (pid == 0) {
        if (!cwd.empty()) {
            (void)::chdir(cwd.c_str());
        }
        ::execl(executable.c_str(), executable.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    return true;
#endif
}

std::optional<std::filesystem::path> ShowOpenFileDialog(
    const std::string& title,
    const FileDialogFilter& filter,
    std::string* outError) {
#if defined(_WIN32)
    wchar_t selectedPath[32768] = {};
    const std::wstring wTitle = Utf8ToWide(title);
    const std::wstring wFilter = BuildWin32Filter(filter);
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrTitle = wTitle.c_str();
    dialog.lpstrFilter = wFilter.c_str();
    dialog.lpstrFile = selectedPath;
    dialog.nMaxFile = static_cast<DWORD>(std::size(selectedPath));
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) {
        return std::filesystem::path(selectedPath);
    }
    if (const DWORD error = CommDlgExtendedError(); error != 0 && outError) {
        *outError = "File dialog error: " + std::to_string(error);
    }
    return std::nullopt;
#else
    (void)title;
    (void)filter;
    if (outError) *outError = "Native file dialog is not yet implemented on this platform.";
    return std::nullopt;
#endif
}

std::optional<std::filesystem::path> ShowSaveFileDialog(
    const std::string& title,
    const FileDialogFilter& filter,
    const std::string& defaultExtension,
    std::string* outError) {
#if defined(_WIN32)
    wchar_t selectedPath[32768] = {};
    const std::wstring wTitle = Utf8ToWide(title);
    const std::wstring wFilter = BuildWin32Filter(filter);
    const std::wstring wDefExt = Utf8ToWide(defaultExtension);
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrTitle = wTitle.c_str();
    dialog.lpstrFilter = wFilter.c_str();
    dialog.lpstrDefExt = wDefExt.empty() ? nullptr : wDefExt.c_str();
    dialog.lpstrFile = selectedPath;
    dialog.nMaxFile = static_cast<DWORD>(std::size(selectedPath));
    dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&dialog)) {
        return std::filesystem::path(selectedPath);
    }
    if (const DWORD error = CommDlgExtendedError(); error != 0 && outError) {
        *outError = "File dialog error: " + std::to_string(error);
    }
    return std::nullopt;
#else
    (void)title;
    (void)filter;
    (void)defaultExtension;
    if (outError) *outError = "Native file dialog is not yet implemented on this platform.";
    return std::nullopt;
#endif
}

MemorySnapshot QueryMemorySnapshot() {
    MemorySnapshot snap;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        snap.processWorkingSetBytes = static_cast<std::uint64_t>(pmc.WorkingSetSize);
        snap.processPrivateBytes = static_cast<std::uint64_t>(pmc.PrivateUsage);
    }
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        snap.systemTotalBytes = static_cast<std::uint64_t>(mem.ullTotalPhys);
        snap.systemAvailableBytes = static_cast<std::uint64_t>(mem.ullAvailPhys);
    }
#else
    std::ifstream statusFile("/proc/self/status");
    std::string line;
    while (std::getline(statusFile, line)) {
        unsigned long long kb = 0;
        if (line.rfind("VmRSS:", 0) == 0 && std::sscanf(line.c_str() + 6, "%llu", &kb) == 1) {
            snap.processWorkingSetBytes = static_cast<std::uint64_t>(kb) * 1024ull;
        } else if (line.rfind("VmData:", 0) == 0 && std::sscanf(line.c_str() + 7, "%llu", &kb) == 1) {
            snap.processPrivateBytes = static_cast<std::uint64_t>(kb) * 1024ull;
        }
    }
    std::ifstream memFile("/proc/meminfo");
    while (std::getline(memFile, line)) {
        unsigned long long kb = 0;
        if (line.rfind("MemTotal:", 0) == 0 && std::sscanf(line.c_str() + 9, "%llu", &kb) == 1) {
            snap.systemTotalBytes = static_cast<std::uint64_t>(kb) * 1024ull;
        } else if (line.rfind("MemAvailable:", 0) == 0 && std::sscanf(line.c_str() + 13, "%llu", &kb) == 1) {
            snap.systemAvailableBytes = static_cast<std::uint64_t>(kb) * 1024ull;
        }
    }
#endif
    return snap;
}

GpuMemorySnapshot QueryGpuMemorySnapshot() {
    GpuMemorySnapshot result;
#if defined(_WIN32)
    using CreateDXGIFactory1Fn = HRESULT(WINAPI*)(REFIID, void**);
    static HMODULE dxgiModule = LoadLibraryW(L"dxgi.dll");
    static CreateDXGIFactory1Fn createFactoryFn =
        dxgiModule ? reinterpret_cast<CreateDXGIFactory1Fn>(GetProcAddress(dxgiModule, "CreateDXGIFactory1")) : nullptr;
    if (!createFactoryFn) {
        return result;
    }
    IDXGIFactory1* factory = nullptr;
    if (FAILED(createFactoryFn(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) {
        return result;
    }

    IDXGIAdapter1* bestAdapter = nullptr;
    std::uint64_t bestDedicated = 0;
    for (UINT idx = 0;; ++idx) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(idx, &adapter) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (!adapter) {
            continue;
        }
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
            const std::uint64_t dedicated = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
            if (!bestAdapter || dedicated > bestDedicated) {
                if (bestAdapter) {
                    bestAdapter->Release();
                }
                bestAdapter = adapter;
                bestDedicated = dedicated;
                continue;
            }
        }
        adapter->Release();
    }

    if (bestAdapter) {
        IDXGIAdapter3* adapter3 = nullptr;
        if (SUCCEEDED(bestAdapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&adapter3))) && adapter3) {
            DXGI_QUERY_VIDEO_MEMORY_INFO memInfo{};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memInfo))) {
                result.supported = true;
                result.processUsedBytes = static_cast<std::uint64_t>(memInfo.CurrentUsage);
                result.budgetBytes = static_cast<std::uint64_t>(memInfo.Budget);
                result.dedicatedTotalBytes = bestDedicated > 0 ? bestDedicated : result.budgetBytes;
            }
            adapter3->Release();
        }
        bestAdapter->Release();
    }
    factory->Release();
#endif
    return result;
}

} // namespace Zeal::Platform
