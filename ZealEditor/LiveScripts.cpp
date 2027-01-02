#include "../EngineRuntimeZeal/ZealConstants.h"
#include "LiveScripts.h"
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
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
    #include <shlobj.h>
#else
    #include <sys/wait.h>
#endif

namespace fs = std::filesystem;

LiveScripts::Stamp LiveScripts::Sources(const fs::path& scripts) {
    Stamp stamp;
    if (fs::is_directory(scripts)) {
        for (const auto& file : fs::recursive_directory_iterator(scripts)) {
            if (file.is_regular_file()) stamp.emplace(file.path(), file.last_write_time());
        }
    }
    return stamp;
}

namespace {

#if defined(_WIN32)
fs::path FindScriptBuilder() {
    wchar_t overridePath[ZealConstants::Buffers::LiveScripts::OverridePathCapacity];
    const DWORD count = GetEnvironmentVariableW(L"ZEAL_MSBUILD_PATH", overridePath, 32768);
    if (count > 0 && count < 32768 && fs::is_regular_file(overridePath)) return overridePath;

    wchar_t programFiles[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILESX86, nullptr, 0, programFiles))) {
        const fs::path finder = fs::path(programFiles) / L"Microsoft Visual Studio/Installer/vswhere.exe";
        if (fs::is_regular_file(finder)) {
            // vswhere returns the newest installation that includes the native x64 compiler.
            const std::wstring command = L"\"\"" + finder.wstring() +
                L"\" -latest -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find MSBuild\\Current\\Bin\\MSBuild.exe -utf8\"";
            FILE* pipe = _wpopen(command.c_str(), L"rb");
            if (pipe) {
                std::string result;
                char buffer[ZealConstants::Buffers::LiveScripts::BufferCapacity];
                while (fgets(buffer, sizeof(buffer), pipe)) result += buffer;
                const int status = _pclose(pipe);
                const auto last = result.find_last_not_of("\r\n");
                if (last != std::string::npos) result.resize(last + 1);
                else result.clear();
                if (status == 0 && !result.empty()) {
                    const fs::path candidate = fs::u8path(result);
                    if (fs::is_regular_file(candidate)) return candidate;
                }
            }
        }
    }
    throw std::runtime_error("No C++ compiler detected. Install Visual Studio or Build Tools with Desktop development with C++ (x64 MSVC and Windows SDK), then press Play again.");
}
#else
std::string ShellQuote(const std::string& text) {
    std::string out = "'";
    for (char c : text) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}
#endif

} // namespace

fs::path LiveScripts::Build(const fs::path& project, const fs::path& scripts) {
    static std::mutex buildMutex;
    std::lock_guard<std::mutex> buildLock(buildMutex);

    static std::atomic<unsigned> revision{ 0 };
    const fs::path cleanScripts = scripts.lexically_normal();
    const std::size_t projectHash = std::hash<std::string>{}(cleanScripts.u8string());
#if !defined(NDEBUG)
    const std::string configTag = "Debug";
#else
    const std::string configTag = "Release";
#endif
    const fs::path cacheFolder = fs::temp_directory_path() /
        ("ZealScriptsCache-" + configTag + "-" + std::to_string(Zeal::Platform::ProcessId()) + "-" +
            std::to_string(projectHash));
    const fs::path loadFolder = fs::temp_directory_path() /
        ("ZealScripts-" + std::to_string(Zeal::Platform::ProcessId()) + "-" +
            std::to_string(Zeal::Platform::MonotonicMilliseconds()) + "-" +
            std::to_string(++revision));

    fs::create_directories(cacheFolder);
    const fs::path log = cacheFolder / "build.log";

    try {
        const fs::path repoRoot = project.parent_path();
        const fs::path runtimeIncludeDir = repoRoot / "EngineRuntimeZeal";
        if (!fs::is_directory(runtimeIncludeDir)) {
            throw std::runtime_error("Missing EngineRuntimeZeal headers directory: " + runtimeIncludeDir.u8string());
        }
#if defined(_WIN32)
        auto stripTrailingSlash = [](std::wstring s) {
            while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) {
                s.pop_back();
            }
            return s;
        };
        const fs::path runtimeLib = Zeal::Platform::ExecutableDirectory() / L"EngineRuntimeZeal.lib";
        const fs::path builder = FindScriptBuilder();
        if (!fs::is_regular_file(runtimeLib)) {
            throw std::runtime_error("Missing EngineRuntimeZeal import library: " + runtimeLib.u8string());
        }
        std::wstring command = L"\"" + builder.wstring() + L"\" \"" + (project / "GameModule.vcxproj").wstring() +
            L"\" /nologo /noconsolelogger /nr:false /p:Platform=x64"
#ifdef _DEBUG
            L" /p:Configuration=Debug"
#else
            L" /p:Configuration=Release"
#endif
            L" \"/p:RuntimeLibrary=" + stripTrailingSlash(runtimeLib.wstring()) +
            L"\" \"/p:RuntimeIncludeDir=" + stripTrailingSlash(runtimeIncludeDir.wstring()) +
            L"\" \"/p:ScriptsFolder=" + stripTrailingSlash(cleanScripts.wstring()) +
            L"\" \"/p:BuildFolder=" + stripTrailingSlash(cacheFolder.wstring()) +
            L"\" \"/flp:logfile=" + log.wstring() + L";verbosity=minimal;encoding=UTF-8\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(builder.c_str(), command.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, project.c_str(), &startup, &process)) {
            throw std::runtime_error("Could not start MSBuild to compile GameModule.");
        }
        CloseHandle(process.hThread);
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hProcess);
        if (code != 0) {
            std::ifstream input(log);
            std::ostringstream details;
            details << input.rdbuf();
            throw std::runtime_error("GameModule compilation failed:\n" + details.str());
        }
        const std::string dllName = std::string("GameModule") + Zeal::Platform::DynamicLibrary::SharedLibraryExtension();
        const fs::path builtDll = cacheFolder / dllName;
        fs::create_directories(loadFolder);
        const fs::path loadedDll = loadFolder / dllName;
        fs::copy_file(builtDll, loadedDll, fs::copy_options::overwrite_existing);
        return loadedDll;
#else
        const char* compilerEnv = std::getenv("CXX");
        const std::string compiler = (compilerEnv && *compilerEnv) ? std::string(compilerEnv) : std::string("c++");
        const fs::path exeDir = Zeal::Platform::ExecutableDirectory();
        const fs::path runtimeSo = exeDir / (std::string("libEngineRuntimeZeal") + Zeal::Platform::DynamicLibrary::SharedLibraryExtension());
        if (!fs::is_regular_file(runtimeSo)) {
            throw std::runtime_error("Missing EngineRuntimeZeal shared library: " + runtimeSo.string());
        }
        fs::create_directories(loadFolder);
        const fs::path output = loadFolder / (std::string("libGameModule") + Zeal::Platform::DynamicLibrary::SharedLibraryExtension());
        std::ostringstream cmd;
#ifdef NDEBUG
        const char* optFlags = "-O2 -DNDEBUG";
#else
        const char* optFlags = "-g -O0";
#endif
        if (compiler.find(' ') == std::string::npos) {
            cmd << ShellQuote(compiler);
        } else {
            cmd << compiler;
        }
        cmd << " -shared -fPIC -fvisibility=hidden -std=c++17 -pthread " << optFlags << " -DZEAL_SCRIPT_MODULE"
            << " -I" << ShellQuote(runtimeIncludeDir.string())
            << " -I" << ShellQuote((repoRoot / "Dependencies/GLM/include").string())
            << " " << ShellQuote((project / "GameModule.cpp").string());
        if (fs::is_directory(scripts)) {
            for (const auto& entry : fs::recursive_directory_iterator(scripts)) {
                if (entry.is_regular_file() && entry.path().extension() == ".cpp") {
                    cmd << " " << ShellQuote(entry.path().string());
                }
            }
        }
        cmd << " -L" << ShellQuote(exeDir.string())
            << " -lEngineRuntimeZeal"
            << " -Wl,-rpath,'$ORIGIN'"
            << " -Wl,--no-undefined"
            << " -o " << ShellQuote(output.string())
            << " > " << ShellQuote(log.string()) << " 2>&1";
        const int rc = std::system(cmd.str().c_str());
        if (rc == -1 || !WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
            std::ifstream input(log);
            std::ostringstream details;
            details << input.rdbuf();
            throw std::runtime_error("GameModule compilation failed:\n" + details.str());
        }
        return output;
#endif
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(loadFolder, ignored);
        throw;
    }
}

void LiveScripts::Load(const fs::path& libraryPath, bool deleteParentOnUnload) {
    struct LoadedModule {
        Zeal::Platform::DynamicLibrary library;
        fs::path tempFolder;
        bool ownTempFolder = true;
        ~LoadedModule() {
            library.Unload();
            if (ownTempFolder && !tempFolder.empty()) {
                std::error_code ignored;
                fs::remove_all(tempFolder, ignored);
            }
        }
    };

    std::shared_ptr<LoadedModule> loaded = std::make_shared<LoadedModule>();
    loaded->tempFolder = deleteParentOnUnload ? libraryPath.parent_path() : fs::path{};
    loaded->ownTempFolder = deleteParentOnUnload;

    std::string error;
    if (!loaded->library.Load(libraryPath, &error)) {
        throw std::runtime_error("Could not load GameModule: " + error);
    }

    using GetApiVersion = int (*)();
    const auto getApiVersion = loaded->library.GetFunction<GetApiVersion>("ZealGameModuleApiVersion");
    if (!getApiVersion) {
        throw std::runtime_error("Incompatible GameModule (missing ZealGameModuleApiVersion export).");
    }

    const int moduleVersion = getApiVersion();
    const int runtimeVersion = GetRuntimeApiVersion();
    if (moduleVersion != runtimeVersion) {
        throw std::runtime_error(
            "Incompatible GameModule API contract version: module expects v" +
            std::to_string(moduleVersion) + ", EngineRuntimeZeal provides v" +
            std::to_string(runtimeVersion) + ".");
    }

    using GetTypes = const std::map<std::string, ScriptFactory>* (*)();
    const auto getTypes = loaded->library.GetFunction<GetTypes>("ZealScriptTypes");
    if (!getTypes) {
        throw std::runtime_error("Incompatible GameModule (missing ZealScriptTypes export).");
    }

    factories = getTypes();
    //GetRegistry type: pointer to a function with no parameters and return const ComponentRegistry*
    using GetRegistry = const ComponentRegistry* (*)();
    const GetRegistry getRegistry = loaded->library.GetFunction<GetRegistry>("ZealComponentRegistry");
    registry = getRegistry ? getRegistry() : nullptr;
    module = std::move(loaded);
}

const std::map<std::string, ScriptFactory>& LiveScripts::Types() const {
    return factories ? *factories : ScriptTypes();
}

const ComponentRegistry& LiveScripts::Registry() const
{
    return registry ? *registry : DefaultComponentRegistry();
}

