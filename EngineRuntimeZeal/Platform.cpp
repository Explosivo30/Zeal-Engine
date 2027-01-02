#include "ZealConstants.h"
#include "Platform.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

#include <stb_image.h>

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
bool HasLinuxDisplay() {
    const char* disp = std::getenv("DISPLAY");
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    return (disp && *disp) || (wayland && *wayland);
}

bool SpawnDetached(const std::vector<std::string>& args, const std::filesystem::path& workingDirectory = {}) {
    if (args.empty()) return false;
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const std::string& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);

    // Double-fork so the grandchild is reparented to init/systemd and never leaves a zombie process.
    const pid_t firstPid = ::fork();
    if (firstPid < 0) return false;
    if (firstPid == 0) {
        (void)::setsid();
        const pid_t secondPid = ::fork();
        if (secondPid < 0) {
            ::_exit(127);
        }
        if (secondPid > 0) {
            ::_exit(0);
        }
        if (!workingDirectory.empty()) {
            (void)::chdir(workingDirectory.c_str());
        }
        const int devNull = ::open("/dev/null", O_RDWR);
        if (devNull >= 0) {
            (void)::dup2(devNull, STDIN_FILENO);
            (void)::dup2(devNull, STDOUT_FILENO);
            (void)::dup2(devNull, STDERR_FILENO);
            if (devNull > STDERR_FILENO) ::close(devNull);
        }
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    int status = 0;
    while (::waitpid(firstPid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

bool CommandExistsInPath(const char* name) {
    if (!name || !*name) return false;
    const char* pathEnv = std::getenv("PATH");
    if (!pathEnv) return false;
    const std::string pathStr(pathEnv);
    std::size_t start = 0;
    while (start <= pathStr.size()) {
        const std::size_t sep = pathStr.find(':', start);
        const std::string dir = (sep == std::string::npos) ? pathStr.substr(start) : pathStr.substr(start, sep - start);
        const std::filesystem::path candidate = (dir.empty() ? std::filesystem::path(".") : std::filesystem::path(dir)) / name;
        if (::access(candidate.c_str(), X_OK) == 0) {
            return true;
        }
        if (sep == std::string::npos) break;
        start = sep + 1;
    }
    return false;
}

// Runs a helper CLI tool without invoking a shell and captures stdout.
// Returns exit code (0 = ok, 1 = user cancel/dismiss) or -1 if spawn failed.
int RunCaptureStdout(const std::vector<std::string>& args, std::string& outStdout) {
    outStdout.clear();
    if (args.empty()) return -1;

    int pipefd[2] = {-1, -1};
    if (::pipe(pipefd) != 0) return -1;
    (void)::fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
    (void)::fcntl(pipefd[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addclose(&actions, pipefd[0]);
    if (pipefd[1] != STDOUT_FILENO) {
        posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&actions, pipefd[1]);
    }
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const std::string& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);

    pid_t pid = -1;
    const int spawnRc = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(pipefd[1]);

    if (spawnRc != 0 || pid <= 0) {
        ::close(pipefd[0]);
        return -1;
    }

    char buf[512];
    for (;;) {
        const ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
        if (n > 0) {
            outStdout.append(buf, static_cast<std::size_t>(n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    ::close(pipefd[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

std::string NormalizeLinuxPattern(const std::string& winPattern) {
    if (winPattern.empty()) return "*";
    std::string out;
    out.reserve(winPattern.size() + 4);
    std::size_t start = 0;
    while (start <= winPattern.size()) {
        const std::size_t sep = winPattern.find(';', start);
        const std::string part = (sep == std::string::npos)
            ? winPattern.substr(start)
            : winPattern.substr(start, sep - start);
        if (!part.empty()) {
            if (!out.empty()) out.push_back(' ');
            out.append(part);
        }
        if (sep == std::string::npos) break;
        start = sep + 1;
    }
    return out.empty() ? std::string("*") : out;
}

std::string TrimTrailingNewlines(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) {
        s.pop_back();
    }
    return s;
}

std::optional<std::filesystem::path> RunLinuxFileDialog(
    bool saveDialog,
    const std::string& title,
    const FileDialogFilter& filter,
    const std::string& defaultExtension,
    std::string* outError) {
    if (!HasLinuxDisplay()) {
        if (outError) {
            *outError = "No graphical display (DISPLAY/WAYLAND_DISPLAY) available for file dialog.";
        }
        return std::nullopt;
    }

    const std::string desc = (filter.description && *filter.description) ? filter.description : "All Files";
    const std::string pat = NormalizeLinuxPattern((filter.pattern && *filter.pattern) ? filter.pattern : "*");
    std::string normalizedExt = defaultExtension;
    if (!normalizedExt.empty() && normalizedExt[0] != '.') {
        normalizedExt.insert(normalizedExt.begin(), '.');
    }

    std::string output;
    int rc = -1;

    if (CommandExistsInPath("zenity")) {
        std::vector<std::string> args = {"zenity", "--file-selection", "--title=" + title};
        if (saveDialog) {
            args.push_back("--save");
            if (!normalizedExt.empty()) {
                args.push_back("--filename=project" + normalizedExt);
            }
        }
        if (pat != "*") {
            args.push_back("--file-filter=" + desc + " | " + pat);
            args.push_back("--file-filter=All Files | *");
        }
        rc = RunCaptureStdout(args, output);
    } else if (CommandExistsInPath("kdialog")) {
        const std::string startPath = (saveDialog && !normalizedExt.empty())
            ? ("./project" + normalizedExt)
            : std::string(".");
        std::vector<std::string> args = {
            "kdialog", "--title", title,
            saveDialog ? "--getsavefilename" : "--getopenfilename",
            startPath
        };
        if (pat != "*") {
            args.push_back(desc + " (" + pat + ");;All Files (*)");
        }
        rc = RunCaptureStdout(args, output);
    } else {
        if (outError) {
            *outError = "No native file dialog tool found on Linux. Install 'zenity' or 'kdialog'.";
        }
        return std::nullopt;
    }

    if (rc == 0) {
        const std::string clean = TrimTrailingNewlines(output);
        if (!clean.empty()) {
            std::filesystem::path chosen = std::filesystem::u8path(clean);
            if (saveDialog && !normalizedExt.empty() && !chosen.has_extension()) {
                chosen += normalizedExt;
            }
            return chosen;
        }
    } else if (rc != 1 && outError) {
        *outError = "Linux file dialog helper failed (exit code " + std::to_string(rc) + ").";
    }
    return std::nullopt;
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
    if (std::rename(temp.c_str(), path.c_str()) != 0) {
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
    wchar_t path[ZealConstants::Buffers::Platform::PathCapacity];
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
    if (!HasLinuxDisplay()) return;
    std::string ignored;
    if (CommandExistsInPath("zenity")) {
        (void)RunCaptureStdout({"zenity", "--error", "--no-markup", "--title=" + title, "--text=" + message}, ignored);
    } else if (CommandExistsInPath("kdialog")) {
        (void)RunCaptureStdout({"kdialog", "--title", title, "--error", message}, ignored);
    } else if (CommandExistsInPath("xmessage")) {
        (void)RunCaptureStdout({"xmessage", "-center", title + "\n\n" + message}, ignored);
    }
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

bool OpenFileWithApplication(const std::filesystem::path& filePath,
                             const std::filesystem::path& applicationPath,
                             int line) {
    auto lowerExeName = [](const std::filesystem::path& app) -> std::string {
        std::string name = app.filename().string();
        for (char& ch : name) {
            if (ch >= 'A' && ch <= 'Z') {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
        }
        return name;
    };

#if defined(_WIN32)
    if (!applicationPath.empty()) {
        std::wstring argument = L"\"" + filePath.wstring() + L"\"";
        if (line > 0) {
            const std::string exe = lowerExeName(applicationPath);
            const std::wstring lineW = std::to_wstring(line);
            if (exe.find("code") != std::string::npos ||
                exe.find("cursor") != std::string::npos ||
                exe.find("vscodium") != std::string::npos ||
                exe.find("windsurf") != std::string::npos) {
                argument = L"-g \"" + filePath.wstring() + L":" + lineW + L"\"";
            } else if (exe.find("subl") != std::string::npos) {
                argument = L"\"" + filePath.wstring() + L":" + lineW + L"\"";
            } else if (exe.find("notepad++") != std::string::npos) {
                argument = L"-n" + lineW + L" \"" + filePath.wstring() + L"\"";
            } else if (exe.find("rider") != std::string::npos || exe.find("clion") != std::string::npos) {
                argument = L"--line " + lineW + L" \"" + filePath.wstring() + L"\"";
            } else if (exe.find("vim") != std::string::npos) {
                argument = L"+" + lineW + L" \"" + filePath.wstring() + L"\"";
            }
        }
        return reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", applicationPath.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
    }
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", filePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result == SE_ERR_NOASSOC) {
        OPENASINFO options{filePath.c_str(), nullptr, OAIF_EXEC};
        if (SUCCEEDED(SHOpenWithDialog(nullptr, &options))) return true;
    }
    return result > 32;
#else
    if (!applicationPath.empty()) {
        if (line > 0) {
            const std::string exe = lowerExeName(applicationPath);
            const std::string lineStr = std::to_string(line);
            if (exe.find("code") != std::string::npos ||
                exe.find("cursor") != std::string::npos ||
                exe.find("vscodium") != std::string::npos ||
                exe.find("windsurf") != std::string::npos) {
                return SpawnDetached({applicationPath.string(), "-g", filePath.string() + ":" + lineStr});
            }
            if (exe.find("subl") != std::string::npos) {
                return SpawnDetached({applicationPath.string(), filePath.string() + ":" + lineStr});
            }
            if (exe.find("notepad++") != std::string::npos) {
                return SpawnDetached({applicationPath.string(), "-n" + lineStr, filePath.string()});
            }
            if (exe.find("rider") != std::string::npos || exe.find("clion") != std::string::npos) {
                return SpawnDetached({applicationPath.string(), "--line", lineStr, filePath.string()});
            }
            if (exe.find("vim") != std::string::npos) {
                return SpawnDetached({applicationPath.string(), "+" + lineStr, filePath.string()});
            }
        }
        return SpawnDetached({applicationPath.string(), filePath.string()});
    }
    return SpawnDetached({"xdg-open", filePath.string()});
#endif
}

bool RevealInFileManager(const std::filesystem::path& path) {
#if defined(_WIN32)
    const std::wstring arg = L"/select,\"" + path.wstring() + L"\"";
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
#else
    std::error_code ec;
    std::filesystem::path target = std::filesystem::is_directory(path, ec) ? path : path.parent_path();
    if (target.empty()) {
        target = ".";
    }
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
    return SpawnDetached({executable.string()}, cwd);
#endif
}

std::optional<std::filesystem::path> ShowOpenFileDialog(
    const std::string& title,
    const FileDialogFilter& filter,
    std::string* outError) {
#if defined(_WIN32)
    wchar_t selectedPath[ZealConstants::Buffers::Platform::SelectedPathCapacity] = {};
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
    return RunLinuxFileDialog(false, title, filter, "", outError);
#endif
}

std::optional<std::filesystem::path> ShowSaveFileDialog(
    const std::string& title,
    const FileDialogFilter& filter,
    const std::string& defaultExtension,
    std::string* outError) {
#if defined(_WIN32)
    wchar_t selectedPath[ZealConstants::Buffers::Platform::SelectedPathCapacity] = {};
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
    return RunLinuxFileDialog(true, title, filter, defaultExtension, outError);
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

namespace {

std::uint16_t ReadLE16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
           (static_cast<std::uint16_t>(p[1]) << 8);
}

std::uint32_t ReadLE32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

#if defined(_WIN32)
void AppendLE16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
}

void AppendLE32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
}
#endif

bool ReadBinaryFileBytes(const std::filesystem::path& path,
                         std::vector<std::uint8_t>& outBytes,
                         std::string* outError) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        if (outError) *outError = "Could not open file: " + path.u8string();
        return false;
    }
    const std::streamsize size = in.tellg();
    if (size <= 0) {
        if (outError) *outError = "File is empty: " + path.u8string();
        return false;
    }
    outBytes.resize(static_cast<std::size_t>(size));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(outBytes.data()), size)) {
        if (outError) *outError = "Could not read file: " + path.u8string();
        return false;
    }
    return true;
}

bool IsPngSignature(const std::uint8_t* data, std::size_t size) noexcept {
    static constexpr std::uint8_t kPngSig[8] = { 0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au };
    return size >= 8 && std::memcmp(data, kPngSig, 8) == 0;
}

struct ParsedIconFrame {
    std::uint8_t widthByte = 0;  // 0 represents 256
    std::uint8_t heightByte = 0; // 0 represents 256
    std::uint8_t colorCount = 0;
    std::uint16_t planes = 1;
    std::uint16_t bitCount = 32;
    std::vector<std::uint8_t> data;

    int PixelWidth() const noexcept { return widthByte == 0 ? 256 : static_cast<int>(widthByte); }
    int PixelHeight() const noexcept { return heightByte == 0 ? 256 : static_cast<int>(heightByte); }
};

bool ParseIcoFileFrames(const std::vector<std::uint8_t>& bytes, std::vector<ParsedIconFrame>& outFrames) {
    outFrames.clear();
    if (bytes.size() < 6) return false;
    const std::uint16_t reserved = ReadLE16(bytes.data());
    const std::uint16_t type = ReadLE16(bytes.data() + 2);
    const std::uint16_t count = ReadLE16(bytes.data() + 4);
    if (reserved != 0 || type != 1 || count == 0) return false;

    const std::size_t tableEnd = 6u + static_cast<std::size_t>(count) * 16u;
    if (tableEnd > bytes.size()) return false;

    outFrames.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        const std::uint8_t* e = bytes.data() + 6u + static_cast<std::size_t>(i) * 16u;
        const std::uint32_t imgSize = ReadLE32(e + 8);
        const std::uint32_t imgOffset = ReadLE32(e + 12);
        if (imgSize == 0 || static_cast<std::size_t>(imgOffset) + static_cast<std::size_t>(imgSize) > bytes.size()) {
            continue;
        }
        ParsedIconFrame frame;
        frame.widthByte = e[0];
        frame.heightByte = e[1];
        frame.colorCount = e[2];
        frame.planes = ReadLE16(e + 4);
        frame.bitCount = ReadLE16(e + 6);
        if (frame.planes == 0) frame.planes = 1;
        if (frame.bitCount == 0) frame.bitCount = 32;
        frame.data.assign(bytes.begin() + imgOffset, bytes.begin() + imgOffset + imgSize);
        outFrames.push_back(std::move(frame));
    }
    return !outFrames.empty();
}

bool DecodeIconFrameToRgba(const ParsedIconFrame& frame, RgbaImage& outImage) {
    if (frame.data.empty()) return false;
    if (IsPngSignature(frame.data.data(), frame.data.size())) {
        int w = 0, h = 0, comp = 0;
        stbi_uc* decoded = stbi_load_from_memory(
            frame.data.data(), static_cast<int>(frame.data.size()), &w, &h, &comp, 4);
        if (!decoded || w <= 0 || h <= 0) {
            if (decoded) stbi_image_free(decoded);
            return false;
        }
        outImage.width = w;
        outImage.height = h;
        outImage.pixels.assign(decoded, decoded + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
        stbi_image_free(decoded);
        return true;
    }

    // Standard Windows DIB inside .ico (BITMAPINFOHEADER + XOR bitmap + optional 1bpp AND mask)
    if (frame.data.size() < 40) return false;
    const std::uint32_t headerSize = ReadLE32(frame.data.data());
    if (headerSize < 40 || headerSize > frame.data.size()) return false;
    const std::int32_t rawW = static_cast<std::int32_t>(ReadLE32(frame.data.data() + 4));
    const std::int32_t rawH = static_cast<std::int32_t>(ReadLE32(frame.data.data() + 8));
    const std::uint16_t bitCount = ReadLE16(frame.data.data() + 14);
    const std::uint32_t compression = ReadLE32(frame.data.data() + 16);
    if (compression != 0 || rawW <= 0 || rawH == 0) return false;
    if (bitCount != 32 && bitCount != 24) return false;

    const bool topDown = (rawH < 0);
    const int absH = std::abs(rawH);
    const int w = rawW;
    // ICO DIBs store biHeight = 2 * height (XOR + AND masks). Guard against single-height DIBs too.
    const int h = (absH == frame.PixelHeight() * 2 || absH == w * 2) ? (absH / 2) : absH;
    if (w <= 0 || h <= 0) return false;

    const std::size_t bytesPerPixel = bitCount / 8u;
    const std::size_t rowStride = ((static_cast<std::size_t>(w) * bytesPerPixel + 3u) & ~std::size_t(3u));
    const std::size_t xorSize = rowStride * static_cast<std::size_t>(h);
    if (headerSize + xorSize > frame.data.size()) return false;

    const std::uint8_t* xorBase = frame.data.data() + headerSize;
    const std::size_t andStride = ((static_cast<std::size_t>(w) + 31u) / 32u) * 4u;
    const bool hasAndMask = (headerSize + xorSize + andStride * static_cast<std::size_t>(h) <= frame.data.size());
    const std::uint8_t* andBase = hasAndMask ? (xorBase + xorSize) : nullptr;

    outImage.width = w;
    outImage.height = h;
    outImage.pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);

    for (int y = 0; y < h; ++y) {
        const int srcRow = topDown ? y : (h - 1 - y);
        const std::uint8_t* src = xorBase + static_cast<std::size_t>(srcRow) * rowStride;
        const std::uint8_t* maskRow = andBase ? (andBase + static_cast<std::size_t>(srcRow) * andStride) : nullptr;
        std::uint8_t* dst = outImage.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4u;
        for (int x = 0; x < w; ++x) {
            const std::uint8_t b = src[static_cast<std::size_t>(x) * bytesPerPixel + 0];
            const std::uint8_t g = src[static_cast<std::size_t>(x) * bytesPerPixel + 1];
            const std::uint8_t r = src[static_cast<std::size_t>(x) * bytesPerPixel + 2];
            std::uint8_t a = 255u;
            if (bitCount == 32) {
                a = src[static_cast<std::size_t>(x) * 4u + 3u];
            } else if (maskRow) {
                const bool transparent = ((maskRow[x >> 3] >> (7 - (x & 7))) & 1u) != 0;
                a = transparent ? 0u : 255u;
            }
            dst[static_cast<std::size_t>(x) * 4u + 0u] = r;
            dst[static_cast<std::size_t>(x) * 4u + 1u] = g;
            dst[static_cast<std::size_t>(x) * 4u + 2u] = b;
            dst[static_cast<std::size_t>(x) * 4u + 3u] = a;
        }
    }
    return true;
}

#if defined(_WIN32)
RgbaImage ResizeRgbaForIcon(const RgbaImage& src, int dstW, int dstH) {
    RgbaImage dst;
    dst.width = dstW;
    dst.height = dstH;
    dst.pixels.resize(static_cast<std::size_t>(dstW) * static_cast<std::size_t>(dstH) * 4u, 0u);
    if (src.width <= 0 || src.height <= 0 || src.pixels.empty()) return dst;

    const float scaleX = static_cast<float>(src.width) / static_cast<float>(dstW);
    const float scaleY = static_cast<float>(src.height) / static_cast<float>(dstH);
    const bool boxDownsample = (scaleX > 1.5f || scaleY > 1.5f);

    for (int y = 0; y < dstH; ++y) {
        for (int x = 0; x < dstW; ++x) {
            float pr = 0.0f, pg = 0.0f, pb = 0.0f, pa = 0.0f;
            if (boxDownsample) {
                const float x0 = static_cast<float>(x) * scaleX;
                const float y0 = static_cast<float>(y) * scaleY;
                const float x1 = std::min(static_cast<float>(src.width), x0 + scaleX);
                const float y1 = std::min(static_cast<float>(src.height), y0 + scaleY);
                const int ix0 = std::clamp(static_cast<int>(std::floor(x0)), 0, src.width - 1);
                const int iy0 = std::clamp(static_cast<int>(std::floor(y0)), 0, src.height - 1);
                const int ix1 = std::clamp(static_cast<int>(std::ceil(x1)) - 1, ix0, src.width - 1);
                const int iy1 = std::clamp(static_cast<int>(std::ceil(y1)) - 1, iy0, src.height - 1);
                float totalW = 0.0f;
                for (int sy = iy0; sy <= iy1; ++sy) {
                    for (int sx = ix0; sx <= ix1; ++sx) {
                        const std::size_t idx = (static_cast<std::size_t>(sy) * static_cast<std::size_t>(src.width) +
                                                 static_cast<std::size_t>(sx)) * 4u;
                        const float a = static_cast<float>(src.pixels[idx + 3u]) / 255.0f;
                        pr += (static_cast<float>(src.pixels[idx + 0u]) / 255.0f) * a;
                        pg += (static_cast<float>(src.pixels[idx + 1u]) / 255.0f) * a;
                        pb += (static_cast<float>(src.pixels[idx + 2u]) / 255.0f) * a;
                        pa += a;
                        totalW += 1.0f;
                    }
                }
                if (totalW > 0.0f) {
                    pr /= totalW; pg /= totalW; pb /= totalW; pa /= totalW;
                }
            } else {
                const float fx = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
                const float fy = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
                const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, src.width - 1);
                const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, src.height - 1);
                const int x1 = std::min(x0 + 1, src.width - 1);
                const int y1 = std::min(y0 + 1, src.height - 1);
                const float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
                const float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);

                const auto samplePremul = [&](int sx, int sy, float wgt) {
                    const std::size_t idx = (static_cast<std::size_t>(sy) * static_cast<std::size_t>(src.width) +
                                             static_cast<std::size_t>(sx)) * 4u;
                    const float a = static_cast<float>(src.pixels[idx + 3u]) / 255.0f;
                    pr += (static_cast<float>(src.pixels[idx + 0u]) / 255.0f) * a * wgt;
                    pg += (static_cast<float>(src.pixels[idx + 1u]) / 255.0f) * a * wgt;
                    pb += (static_cast<float>(src.pixels[idx + 2u]) / 255.0f) * a * wgt;
                    pa += a * wgt;
                };
                samplePremul(x0, y0, (1.0f - tx) * (1.0f - ty));
                samplePremul(x1, y0, tx * (1.0f - ty));
                samplePremul(x0, y1, (1.0f - tx) * ty);
                samplePremul(x1, y1, tx * ty);
            }

            float r = 0.0f, g = 0.0f, b = 0.0f;
            if (pa > 1e-4f) {
                r = std::clamp(pr / pa, 0.0f, 1.0f);
                g = std::clamp(pg / pa, 0.0f, 1.0f);
                b = std::clamp(pb / pa, 0.0f, 1.0f);
            }
            const std::size_t outIdx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(dstW) +
                                        static_cast<std::size_t>(x)) * 4u;
            dst.pixels[outIdx + 0u] = static_cast<std::uint8_t>(std::round(r * 255.0f));
            dst.pixels[outIdx + 1u] = static_cast<std::uint8_t>(std::round(g * 255.0f));
            dst.pixels[outIdx + 2u] = static_cast<std::uint8_t>(std::round(b * 255.0f));
            dst.pixels[outIdx + 3u] = static_cast<std::uint8_t>(std::round(std::clamp(pa, 0.0f, 1.0f) * 255.0f));
        }
    }
    return dst;
}

std::vector<std::uint8_t> EncodeIconDib32(const RgbaImage& img) {
    const std::size_t w = static_cast<std::size_t>(img.width);
    const std::size_t h = static_cast<std::size_t>(img.height);
    const std::size_t xorSize = w * h * 4u;
    const std::size_t andStride = ((w + 31u) / 32u) * 4u;
    const std::size_t andSize = andStride * h;

    std::vector<std::uint8_t> dib;
    dib.reserve(40u + xorSize + andSize);

    // BITMAPINFOHEADER (40 bytes)
    AppendLE32(dib, 40u);                                        // biSize
    AppendLE32(dib, static_cast<std::uint32_t>(img.width));      // biWidth
    AppendLE32(dib, static_cast<std::uint32_t>(img.height * 2)); // biHeight (XOR + AND)
    AppendLE16(dib, 1u);                                         // biPlanes
    AppendLE16(dib, 32u);                                        // biBitCount
    AppendLE32(dib, 0u);                                         // biCompression (BI_RGB)
    AppendLE32(dib, static_cast<std::uint32_t>(xorSize + andSize)); // biSizeImage
    AppendLE32(dib, 0u);                                         // biXPelsPerMeter
    AppendLE32(dib, 0u);                                         // biYPelsPerMeter
    AppendLE32(dib, 0u);                                         // biClrUsed
    AppendLE32(dib, 0u);                                         // biClrImportant

    // Bottom-to-top BGRA XOR pixels
    for (int y = img.height - 1; y >= 0; --y) {
        const std::uint8_t* row = img.pixels.data() + static_cast<std::size_t>(y) * w * 4u;
        for (std::size_t x = 0; x < w; ++x) {
            dib.push_back(row[x * 4u + 2u]); // B
            dib.push_back(row[x * 4u + 1u]); // G
            dib.push_back(row[x * 4u + 0u]); // R
            dib.push_back(row[x * 4u + 3u]); // A
        }
    }

    // Bottom-to-top 1-bpp AND mask (1 = transparent, 0 = opaque)
    const std::size_t andBaseOffset = dib.size();
    dib.resize(andBaseOffset + andSize, 0u);
    for (int y = 0; y < img.height; ++y) {
        const std::uint8_t* row = img.pixels.data() + static_cast<std::size_t>(img.height - 1 - y) * w * 4u;
        std::uint8_t* maskRow = dib.data() + andBaseOffset + static_cast<std::size_t>(y) * andStride;
        for (std::size_t x = 0; x < w; ++x) {
            if (row[x * 4u + 3u] == 0u) {
                maskRow[x >> 3] |= static_cast<std::uint8_t>(1u << (7u - (x & 7u)));
            }
        }
    }

    return dib;
}
#endif

} // namespace

bool LoadIconImageRGBA(const std::filesystem::path& path,
                       RgbaImage& outImage,
                       std::string* outError) {
    outImage = RgbaImage{};
    std::vector<std::uint8_t> bytes;
    if (!ReadBinaryFileBytes(path, bytes, outError)) {
        return false;
    }

    std::vector<ParsedIconFrame> icoFrames;
    if (ParseIcoFileFrames(bytes, icoFrames)) {
        // Pick the largest decodable frame in the .ico container.
        std::vector<std::size_t> order(icoFrames.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const int areaA = icoFrames[a].PixelWidth() * icoFrames[a].PixelHeight();
            const int areaB = icoFrames[b].PixelWidth() * icoFrames[b].PixelHeight();
            if (areaA != areaB) return areaA > areaB;
            return icoFrames[a].bitCount > icoFrames[b].bitCount;
        });
        for (std::size_t idx : order) {
            if (DecodeIconFrameToRgba(icoFrames[idx], outImage)) {
                return true;
            }
        }
        if (outError) *outError = "Unsupported or corrupted .ico image format: " + path.u8string();
        return false;
    }

    int w = 0, h = 0, comp = 0;
    stbi_uc* decoded = stbi_load_from_memory(
        bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp, 4);
    if (!decoded || w <= 0 || h <= 0) {
        if (decoded) stbi_image_free(decoded);
        if (outError) {
            const char* reason = stbi_failure_reason();
            *outError = std::string("Could not decode image '") + path.u8string() + "'" +
                        (reason ? (std::string(": ") + reason) : std::string{});
        }
        return false;
    }

    outImage.width = w;
    outImage.height = h;
    outImage.pixels.assign(decoded, decoded + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
    stbi_image_free(decoded);
    return true;
}

bool EmbedWindowsExecutableIcon(const std::filesystem::path& exePath,
                                const std::filesystem::path& iconPath,
                                std::string* outError) {
#if !defined(_WIN32)
    (void)exePath;
    (void)iconPath;
    if (outError) *outError = "Windows executable icon embedding is only supported on Windows hosts.";
    return false;
#else
    if (!std::filesystem::is_regular_file(exePath)) {
        if (outError) *outError = "Target executable does not exist: " + exePath.u8string();
        return false;
    }

    std::vector<std::uint8_t> rawBytes;
    if (!ReadBinaryFileBytes(iconPath, rawBytes, outError)) {
        return false;
    }

    std::vector<ParsedIconFrame> frames;
    if (!ParseIcoFileFrames(rawBytes, frames)) {
        RgbaImage src;
        if (!LoadIconImageRGBA(iconPath, src, outError)) {
            return false;
        }
        static constexpr int kStandardSizes[] = { 16, 32, 48, 64, 256 };
        frames.reserve(std::size(kStandardSizes));
        for (int size : kStandardSizes) {
            RgbaImage resized = (src.width == size && src.height == size)
                ? src
                : ResizeRgbaForIcon(src, size, size);
            ParsedIconFrame frame;
            frame.widthByte = (size >= 256) ? 0u : static_cast<std::uint8_t>(size);
            frame.heightByte = (size >= 256) ? 0u : static_cast<std::uint8_t>(size);
            frame.colorCount = 0u;
            frame.planes = 1u;
            frame.bitCount = 32u;
            frame.data = EncodeIconDib32(resized);
            frames.push_back(std::move(frame));
        }
    }

    if (frames.empty()) {
        if (outError) *outError = "No icon frames could be generated from: " + iconPath.u8string();
        return false;
    }

    HANDLE hUpdate = BeginUpdateResourceW(exePath.c_str(), FALSE);
    if (!hUpdate) {
        if (outError) {
            *outError = "BeginUpdateResourceW failed (Win32 error " + std::to_string(GetLastError()) + ").";
        }
        return false;
    }

    // Build GRPICONDIR + GRPICONDIRENTRY[] (packed 6 + 14*N bytes)
    std::vector<std::uint8_t> groupDir;
    groupDir.reserve(6u + frames.size() * 14u);
    AppendLE16(groupDir, 0u); // idReserved
    AppendLE16(groupDir, 1u); // idType (1 = icon)
    AppendLE16(groupDir, static_cast<std::uint16_t>(frames.size()));

    const WORD langId = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
    const LPCWSTR kRtIconW = MAKEINTRESOURCEW(3);
    const LPCWSTR kRtGroupIconW = MAKEINTRESOURCEW(14);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const WORD iconId = static_cast<WORD>(i + 1u);
        ParsedIconFrame& f = frames[i];
        if (!UpdateResourceW(hUpdate, kRtIconW, MAKEINTRESOURCEW(iconId), langId,
                             f.data.data(), static_cast<DWORD>(f.data.size()))) {
            const DWORD err = GetLastError();
            EndUpdateResourceW(hUpdate, TRUE);
            if (outError) {
                *outError = "UpdateResourceW(RT_ICON) failed (Win32 error " + std::to_string(err) + ").";
            }
            return false;
        }
        groupDir.push_back(f.widthByte);
        groupDir.push_back(f.heightByte);
        groupDir.push_back(f.colorCount);
        groupDir.push_back(0u); // bReserved
        AppendLE16(groupDir, f.planes);
        AppendLE16(groupDir, f.bitCount);
        AppendLE32(groupDir, static_cast<std::uint32_t>(f.data.size()));
        AppendLE16(groupDir, iconId);
    }

    if (!UpdateResourceW(hUpdate, kRtGroupIconW, MAKEINTRESOURCEW(1), langId,
                         groupDir.data(), static_cast<DWORD>(groupDir.size()))) {
        const DWORD err = GetLastError();
        EndUpdateResourceW(hUpdate, TRUE);
        if (outError) {
            *outError = "UpdateResourceW(RT_GROUP_ICON) failed (Win32 error " + std::to_string(err) + ").";
        }
        return false;
    }

    if (!EndUpdateResourceW(hUpdate, FALSE)) {
        const DWORD err = GetLastError();
        if (outError) {
            *outError = "EndUpdateResourceW failed (Win32 error " + std::to_string(err) + ").";
        }
        return false;
    }

    return true;
#endif
}

} // namespace Zeal::Platform
