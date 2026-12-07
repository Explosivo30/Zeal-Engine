#include "LiveScripts.h"
#include "../EngineRuntimeZeal/Platform.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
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
    wchar_t overridePath[32768];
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
                char buffer[1024];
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
    static std::atomic<unsigned> revision{0};
    const fs::path folder = fs::temp_directory_path() /
        ("ZealScripts-" + std::to_string(Zeal::Platform::ProcessId()) + "-" +
         std::to_string(Zeal::Platform::MonotonicMilliseconds()) + "-" +
         std::to_string(++revision));
    fs::create_directories(folder);
    const fs::path log = folder / "build.log";

    try {
#if defined(_WIN32)
        const fs::path host = Zeal::Platform::ExecutablePath().replace_extension(L".lib");
        const fs::path builder = FindScriptBuilder();
        if (!fs::is_regular_file(host)) {
            throw std::runtime_error("Missing editor import library: " + host.u8string());
        }
        std::wstring command = L"\"" + builder.wstring() + L"\" \"" + (project / "ScriptModule.vcxproj").wstring() +
            L"\" /nologo /noconsolelogger /nr:false /p:Platform=x64"
#ifdef _DEBUG
            L" /p:Configuration=Debug"
#else
            L" /p:Configuration=Release"
#endif
            L" \"/p:HostLibrary=" + host.wstring() + L"\" \"/p:ScriptsFolder=" + scripts.wstring() +
            L"\" \"/p:BuildFolder=" + folder.wstring() +
            L"\" \"/flp:logfile=" + log.wstring() + L";verbosity=minimal;encoding=UTF-8\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(builder.c_str(), command.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, project.c_str(), &startup, &process)) {
            throw std::runtime_error("Could not start MSBuild to compile scripts.");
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
            throw std::runtime_error("Script compilation failed:\n" + details.str());
        }
        return folder / (std::string("ScriptModule") + Zeal::Platform::DynamicLibrary::SharedLibraryExtension());
#else
        const char* compilerEnv = std::getenv("CXX");
        const std::string compiler = (compilerEnv && *compilerEnv) ? std::string(compilerEnv) : std::string("c++");
        const fs::path output = folder / (std::string("libScriptModule") + Zeal::Platform::DynamicLibrary::SharedLibraryExtension());
        std::ostringstream cmd;
        cmd << ShellQuote(compiler)
            << " -shared -fPIC -std=c++17 -DZEAL_SCRIPT_MODULE"
            << " -I" << ShellQuote(project.string())
            << " -I" << ShellQuote((project.parent_path() / "Dependencies/GLM/include").string())
            << " " << ShellQuote((project / "ScriptModule.cpp").string());
        if (fs::is_directory(scripts)) {
            for (const auto& entry : fs::recursive_directory_iterator(scripts)) {
                if (entry.is_regular_file() && entry.path().extension() == ".cpp") {
                    cmd << " " << ShellQuote(entry.path().string());
                }
            }
        }
        cmd << " -o " << ShellQuote(output.string())
            << " > " << ShellQuote(log.string()) << " 2>&1";
        const int rc = std::system(cmd.str().c_str());
        if (rc != 0) {
            std::ifstream input(log);
            std::ostringstream details;
            details << input.rdbuf();
            throw std::runtime_error("Script compilation failed:\n" + details.str());
        }
        return output;
#endif
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
        throw;
    }
}

void LiveScripts::Load(const fs::path& libraryPath) {
    struct LoadedModule {
        Zeal::Platform::DynamicLibrary library;
        fs::path tempFolder;
        ~LoadedModule() {
            library.Unload();
            std::error_code ignored;
            fs::remove_all(tempFolder, ignored);
        }
    };

    auto loaded = std::make_shared<LoadedModule>();
    loaded->tempFolder = libraryPath.parent_path();

    std::string error;
    if (!loaded->library.Load(libraryPath, &error)) {
        throw std::runtime_error("Could not load the script library: " + error);
    }

    using GetTypes = const std::map<std::string, ScriptFactory>* (*)();
    const auto getTypes = loaded->library.GetFunction<GetTypes>("ZealScriptTypes");
    if (!getTypes) {
        throw std::runtime_error("Incompatible script library (missing ZealScriptTypes export).");
    }

    factories = getTypes();
    module = std::move(loaded);
}

const std::map<std::string, ScriptFactory>& LiveScripts::Types() const {
    return factories ? *factories : ScriptTypes();
}
