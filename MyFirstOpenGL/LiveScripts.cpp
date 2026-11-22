#include "LiveScripts.h"
#include <windows.h>
#include <atomic>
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

fs::path LiveScripts::Build(const fs::path& project,const fs::path& scripts) {
    wchar_t executable[32768];
    const DWORD size=GetModuleFileNameW(nullptr,executable,32768);
    if(!size||size==32768)throw std::runtime_error("Could not locate the editor.");
    fs::path host=fs::path(executable).replace_extension(L".lib");
    const fs::path builder=ZEAL_MSBUILD_EXE;
    if(!fs::exists(builder)||!fs::exists(host))throw std::runtime_error("MSBuild or the editor import library is missing.");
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
