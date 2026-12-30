#pragma once

#include "EngineExport.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Zeal::Platform {

class ENGINE_API DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary();

    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    DynamicLibrary(DynamicLibrary&& other) noexcept;
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept;

    bool Load(const std::filesystem::path& path, std::string* outError = nullptr);
    void Unload();
    bool IsLoaded() const noexcept { return handle != nullptr; }
    void* GetSymbol(const char* symbolName) const;

    template <typename Fn>
    Fn GetFunction(const char* symbolName) const {
        return reinterpret_cast<Fn>(GetSymbol(symbolName));
    }

    static const char* SharedLibraryExtension() noexcept;

private:
    void* handle = nullptr;
};

struct FileDialogFilter {
    const char* description = "All Files";
    const char* pattern = "*"; // e.g. "*.zeal" or "*.exe"
};

// Atomic file replacement: writes to "<path>.tmp", flushes, and atomically replaces <path>.
ENGINE_API void WriteFileAtomic(const std::filesystem::path& path, const std::string& content);

// Creates a new file exclusively; throws if the file already exists or cannot be written.
ENGINE_API void CreateFileExclusive(const std::filesystem::path& path, const std::string& content);

// Returns OS-standard per-user config directory (e.g. %APPDATA%/ZealEngine or ~/.config/ZealEngine).
ENGINE_API std::filesystem::path UserConfigDirectory();

// Returns OS-standard per-user data directory for game saves and runtime settings
ENGINE_API std::filesystem::path UserDataDirectory(const std::string& appName = "ZealEngine");

// Returns the JSON preferences file path inside UserConfigDirectory().
ENGINE_API std::filesystem::path PreferencesFilePath();

// Executable location and process/timing utilities.
ENGINE_API std::filesystem::path ExecutablePath();
ENGINE_API std::filesystem::path ExecutableDirectory();
ENGINE_API std::uint64_t ProcessId();
ENGINE_API std::uint64_t MonotonicMilliseconds();

// Live OS process and physical RAM usage snapshot in bytes
struct MemorySnapshot {
    std::uint64_t processWorkingSetBytes = 0;
    std::uint64_t processPrivateBytes = 0;
    std::uint64_t systemTotalBytes = 0;
    std::uint64_t systemAvailableBytes = 0;
};
ENGINE_API MemorySnapshot QueryMemorySnapshot();

// Live per-process and dedicated GPU VRAM snapshot in bytes (DXGI on Windows)
struct GpuMemorySnapshot {
    bool supported = false;
    std::uint64_t processUsedBytes = 0;
    std::uint64_t budgetBytes = 0;
    std::uint64_t dedicatedTotalBytes = 0;
};
ENGINE_API GpuMemorySnapshot QueryGpuMemorySnapshot();

// Desktop / OS integration helpers.
ENGINE_API void HideConsoleWindow();
ENGINE_API bool AttachParentConsoleIfAvailable();
ENGINE_API void ShowErrorDialog(const std::string& title, const std::string& message);
ENGINE_API bool OpenUrl(const std::string& url);
ENGINE_API bool OpenFileWithApplication(const std::filesystem::path& filePath,
                                        const std::filesystem::path& applicationPath = {},
                                        int line = 0);
ENGINE_API bool RevealInFileManager(const std::filesystem::path& path);
ENGINE_API bool OpenFolderInFileManager(const std::filesystem::path& folder);
ENGINE_API bool LaunchDetachedProcess(const std::filesystem::path& executable,
                                      const std::filesystem::path& workingDirectory = {});

// Native file picker dialogs (returns std::nullopt if cancelled; sets outError on failure).
ENGINE_API std::optional<std::filesystem::path> ShowOpenFileDialog(
    const std::string& title,
    const FileDialogFilter& filter,
    std::string* outError = nullptr);

ENGINE_API std::optional<std::filesystem::path> ShowSaveFileDialog(
    const std::string& title,
    const FileDialogFilter& filter,
    const std::string& defaultExtension = {},
    std::string* outError = nullptr);

// Decoded top-to-bottom RGBA8 image buffer (width * height * 4 bytes).
struct RgbaImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
};

// Decodes a PNG/JPG/BMP/TGA or Windows .ico file into top-to-bottom RGBA8 pixels.
// For multi-frame .ico files, extracts the highest-resolution available image.
ENGINE_API bool LoadIconImageRGBA(const std::filesystem::path& path,
                                  RgbaImage& outImage,
                                  std::string* outError = nullptr);

// Embeds a Windows application icon (RT_GROUP_ICON + RT_ICON) into a PE .exe file.
// Supports .ico files natively (preserving all frames) and raster images (.png/.jpg/.bmp/.tga)
// by generating multi-size (16/32/48/64/256) 32-bit DIB icon frames.
ENGINE_API bool EmbedWindowsExecutableIcon(const std::filesystem::path& exePath,
                                           const std::filesystem::path& iconPath,
                                           std::string* outError = nullptr);

// Portable bounded string copy (replaces MSVC-only strcpy_s / strncpy_s).
template <std::size_t N>
inline void CopyString(char (&destination)[N], const char* source) {
    static_assert(N > 0, "Destination buffer must be non-empty.");
    if (!source) {
        destination[0] = '\0';
        return;
    }
    const std::size_t length = std::strlen(source);
    const std::size_t count = length < (N - 1) ? length : (N - 1);
    if (count > 0) {
        std::memcpy(destination, source, count);
    }
    destination[count] = '\0';
}

template <std::size_t N>
inline void CopyString(char (&destination)[N], const std::string& source) {
    CopyString(destination, source.c_str());
}

} // namespace Zeal::Platform
