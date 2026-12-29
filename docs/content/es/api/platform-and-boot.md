# Zeal::Platform, CrashHandler y ZealBoot

**Headers:** `#include "Platform.h"`, `#include "CrashHandler.h"`, `#include "ZealBoot.h"`, `#include "EngineAPI.h"` · **Módulo:** `EngineRuntimeZeal`

Capa de abstracción de sistema operativo multiplataforma (Windows y Linux), diagnósticos de fallos/logs, manifiestos de arranque standalone y consultas de versión ABI.

## `EngineAPI.h` (Versión y Helpers)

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

## `Zeal::Platform` (Capa de Abstracción de SO)

| Símbolo / Firma | Descripción |
| --- | --- |
| `class DynamicLibrary` | Cargador portable de librerías compartidas (`Load(path, outError)`, `Unload()`, `IsLoaded()`, `GetSymbol(name)`, `GetFunction<Fn>(name)`, `SharedLibraryExtension()`). |
| `void WriteFileAtomic(path, content)` | Escribe en `<path>.tmp`, vacía buffers y sustituye `<path>` atómicamente. |
| `void CreateFileExclusive(path, content)` | Crea un archivo de forma exclusiva solo si no existe previamente. |
| `std::filesystem::path UserConfigDirectory()` / `UserDataDirectory(appName)` / `PreferencesFilePath()` | Directorios estándar por usuario del SO (`%APPDATA%` en Windows, `~/.config` / `~/.local/share` en Linux). |
| `ExecutablePath()` / `ExecutableDirectory()` / `ProcessId()` / `MonotonicMilliseconds()` | Ubicación del ejecutable, PID y reloj monótono. |
| `MemorySnapshot QueryMemorySnapshot()` | Devuelve memoria RAM en uso del proceso y memoria total/disponible del sistema. |
| `GpuMemorySnapshot QueryGpuMemorySnapshot()` | Consulta VRAM usada, presupuesto y VRAM dedicada total (DXGI en Windows). |
| `ShowOpenFileDialog(...)` / `ShowSaveFileDialog(...)` | Diálogos nativos de abrir/guardar con `FileDialogFilter`. |
| `OpenUrl(url)` / `RevealInFileManager(path)` / `OpenFolderInFileManager(folder)` / `LaunchDetachedProcess(exe, cwd)` | Utilidades de integración con el escritorio. |
| `LoadIconImageRGBA(path, outImage, outError)` / `EmbedWindowsExecutableIcon(exePath, iconPath, outError)` | Decodifica iconos `.ico`/PNG/TGA e incrusta recursos `RT_GROUP_ICON` multi-resolución en ejecutables Windows `.exe`. |

## `CrashHandler` (`CrashHandler.h`)

Manejador de fallos multiplataforma (SEH/MiniDump en Windows + señales/backtrace en Linux) y escritor de `zeal.log`:

| Firma | Descripción |
| --- | --- |
| `static bool Initialize(const CrashHandlerConfig& config)` / `Shutdown()` / `IsInitialized()` | Instala manejadores de excepciones/señales y abre `zeal.log`. |
| `static std::filesystem::path LogFilePath()` / `CrashDumpPath()` | Rutas del archivo de log y del volcado minidump. |
| `static void WriteLog(LogSeverity severity, const char* message)` / `Flush()` | Añade líneas con marca temporal (también llamadas automáticamente por `Debug::Log*`). |
| `static std::string CaptureStackTrace(int skipFrames = 1, int maxFrames = 32)` | Captura una traza de pila legible para diagnósticos. |

## `ZealBoot.h` (Exportación Standalone y Manifiestos)

- **`Zeal::ZealApp`** (`game.zapp`): `appName`, `executableName`, `version`, `company`, `iconAsset`, `steamAppId`, `Save()`, `Load()`.
- **`Zeal::ZealBoot`** (`game.zboot`): `runtimeApiVersion`, `startupScene`, `gameModule`, configuración de ventana, `IsCompatibleWithCurrentRuntime()`, `Save()`, `Load()`.
- **`Zeal::BuildSpec`** (`game.zbuild`): Receta completa de exportación para `BuildPlatform::WindowsX64` o `BuildPlatform::LinuxX64` con `ToBootManifest()`.
