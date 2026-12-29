# Zeal::Platform, CrashHandler & ZealBoot

**Headers:** `#include "Platform.h"`, `#include "CrashHandler.h"`, `#include "ZealBoot.h"`, `#include "EngineAPI.h"` · **Module:** `EngineRuntimeZeal`

Cross-platform OS abstraction layer (Windows & Linux), crash/logging diagnostics, standalone boot descriptors, and runtime ABI version queries.

## `EngineAPI.h` (Version & Transform Helpers)

```cpp
namespace Zeal {
    inline constexpr int kEngineVersionMajor = 1;
    inline constexpr int kEngineVersionMinor = 3;
    inline constexpr int kEngineVersionPatch = 0;
    inline constexpr int kRuntimeApiVersion  = 8;
}

const char* GetEngineVersionString();
int GetRuntimeApiVersion();
```

## `Zeal::Platform` (OS Abstraction Layer)

| Symbol / Signature | Description |
| --- | --- |
| `class DynamicLibrary` | Portable shared library loader (`Load(path, outError)`, `Unload()`, `IsLoaded()`, `GetSymbol(name)`, `GetFunction<Fn>(name)`, `SharedLibraryExtension()`). |
| `void WriteFileAtomic(path, content)` | Writes to `<path>.tmp`, flushes, and atomically replaces `<path>`. |
| `void CreateFileExclusive(path, content)` | Atomically creates a new file only if it does not exist. |
| `std::filesystem::path UserConfigDirectory()` / `UserDataDirectory(appName)` / `PreferencesFilePath()` | OS-standard per-user config and save directories (`%APPDATA%` on Windows, `~/.config` / `~/.local/share` on Linux). |
| `ExecutablePath()` / `ExecutableDirectory()` / `ProcessId()` / `MonotonicMilliseconds()` | Process location, PID, and monotonic timer. |
| `MemorySnapshot QueryMemorySnapshot()` | Returns process working set/private bytes and system total/available RAM. |
| `GpuMemorySnapshot QueryGpuMemorySnapshot()` | Queries process VRAM usage, budget, and dedicated VRAM total (DXGI on Windows). |
| `ShowOpenFileDialog(...)` / `ShowSaveFileDialog(...)` | Native OS open/save dialogs with `FileDialogFilter`. |
| `OpenUrl(url)` / `RevealInFileManager(path)` / `OpenFolderInFileManager(folder)` / `LaunchDetachedProcess(exe, cwd)` | Desktop shell integration helpers. |
| `LoadIconImageRGBA(path, outImage, outError)` / `EmbedWindowsExecutableIcon(exePath, iconPath, outError)` | Decodes `.ico`/PNG/TGA icons and embeds multi-size `RT_GROUP_ICON` resources into Windows `.exe` builds. |

## `CrashHandler` (`CrashHandler.h`)

Cross-platform crash handler (Windows SEH/MiniDump + Linux signals/backtrace) and `zeal.log` writer:

| Signature | Description |
| --- | --- |
| `static bool Initialize(const CrashHandlerConfig& config)` / `Shutdown()` / `IsInitialized()` | Installs signal/exception handlers and opens `zeal.log`. |
| `static std::filesystem::path LogFilePath()` / `CrashDumpPath()` | Returns paths to active log file and minidump output. |
| `static void WriteLog(LogSeverity severity, const char* message)` / `Flush()` | Appends timestamped log lines (also hooked by `Debug::Log*`). |
| `static std::string CaptureStackTrace(int skipFrames = 1, int maxFrames = 32)` | Captures a human-readable stacktrace string for diagnostics. |

## `ZealBoot.h` (Standalone Export & Boot Manifests)

- **`Zeal::ZealApp`** (`game.zapp`): `appName`, `executableName`, `version`, `company`, `iconAsset`, `steamAppId`, `Save()`, `Load()`.
- **`Zeal::ZealBoot`** (`game.zboot`): `runtimeApiVersion`, `startupScene`, `gameModule`, window settings, `IsCompatibleWithCurrentRuntime()`, `Save()`, `Load()`.
- **`Zeal::BuildSpec`** (`game.zbuild`): Complete editor export recipe targeting `BuildPlatform::WindowsX64` or `BuildPlatform::LinuxX64` with `ToBootManifest()`.
