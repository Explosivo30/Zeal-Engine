#include "LiveScripts.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <shlobj.h>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs=std::filesystem;

LiveScripts::Stamp LiveScripts::Sources(const fs::path& scripts) {
    Stamp stamp;
    if(fs::is_directory(scripts))
        for(const auto& file:fs::recursive_directory_iterator(scripts))
            if(file.is_regular_file())stamp.emplace(file.path(),file.last_write_time());
    return stamp;
}

namespace {
fs::path FindScriptBuilder()
{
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
                result.resize(result.find_last_not_of("\r\n") + 1);
                if (status == 0 && !result.empty()) {
                    const fs::path candidate = fs::u8path(result);
                    if (fs::is_regular_file(candidate)) return candidate;
                }
            }
        }
    }
    throw std::runtime_error("No C++ compiler detected. Install Visual Studio or Build Tools with Desktop development with C++ (x64 MSVC and Windows SDK), then press Play again.");
}
}

fs::path LiveScripts::Build(const fs::path& project,const fs::path& scripts) {
    wchar_t executable[32768];
    const DWORD size=GetModuleFileNameW(nullptr,executable,32768);
    if(!size||size==32768)throw std::runtime_error("Could not locate the editor.");
    fs::path host=fs::path(executable).replace_extension(L".lib");
    const fs::path builder = FindScriptBuilder();
    if (!fs::is_regular_file(host)) throw std::runtime_error("Missing editor import library: " + host.string());
    static std::atomic<unsigned> revision{0};
    const fs::path folder=fs::temp_directory_path()/("ZealScripts-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64())+"-"+std::to_string(++revision));
    fs::create_directories(folder);
    const fs::path log=folder/"build.log";
    try {
        std::wstring command=L"\""+builder.wstring()+L"\" \""+(project/"ScriptModule.vcxproj").wstring()+L"\" /nologo /noconsolelogger /nr:false /p:Platform=x64"
#ifdef _DEBUG
            L" /p:Configuration=Debug"
#else
            L" /p:Configuration=Release"
#endif
            L" \"/p:HostLibrary="+host.wstring()+L"\" \"/p:ScriptsFolder="+scripts.wstring()+L"\" \"/p:BuildFolder="+folder.wstring()+L"\" \"/flp:logfile="+log.wstring()+L";verbosity=minimal;encoding=UTF-8\"";
        STARTUPINFOW startup{};startup.cb=sizeof(startup);
        PROCESS_INFORMATION process{};
        if(!CreateProcessW(builder.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,project.c_str(),&startup,&process))
            throw std::runtime_error("Could not start MSBuild to compile scripts.");
        CloseHandle(process.hThread);
        WaitForSingleObject(process.hProcess,INFINITE);
        DWORD code=1;GetExitCodeProcess(process.hProcess,&code);CloseHandle(process.hProcess);
        if(code!=0) {
            std::ifstream input(log);std::ostringstream details;details<<input.rdbuf();
            throw std::runtime_error("Script compilation failed:\n"+details.str());
        }
        return folder/"ScriptModule.dll";
    }catch(...) {std::error_code ignored;fs::remove_all(folder,ignored);throw;}
}

void LiveScripts::Load(const fs::path& dll) {
    HMODULE loaded=LoadLibraryW(dll.c_str());
    std::shared_ptr<void> next(loaded,[folder=dll.parent_path()](void* ptr) {
        if(ptr)FreeLibrary(static_cast<HMODULE>(ptr));
        std::error_code ignored;fs::remove_all(folder,ignored);
    });
    if(!loaded)throw std::runtime_error("Could not load the script DLL.");
    using GetTypes=const std::map<std::string,ScriptFactory>*(*)();
    const auto getTypes=reinterpret_cast<GetTypes>(GetProcAddress(loaded,"ZealScriptTypes"));
    if(!getTypes)throw std::runtime_error("Incompatible script DLL.");
    factories=getTypes();module=std::move(next);
}

const std::map<std::string,ScriptFactory>& LiveScripts::Types() const {
    return factories?*factories:ScriptTypes();
}
