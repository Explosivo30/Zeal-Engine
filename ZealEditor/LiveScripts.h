#pragma once
#include "Component.h"
#include "ComponentRegistry.h"
#include <future>

class LiveScripts {
public:
    using Stamp=std::map<std::filesystem::path,std::filesystem::file_time_type>;
    static Stamp Sources(const std::filesystem::path& scripts);
    // Build on a worker thread. Load and release modules on the editor thread.
    static std::filesystem::path Build(const std::filesystem::path& project,const std::filesystem::path& scripts);
    void Load(const std::filesystem::path& dll, bool deleteParentOnUnload = true);
    const std::map<std::string,ScriptFactory>& Types() const;

    const ComponentRegistry& Registry() const;

    
private:
    std::shared_ptr<void> module;
    const std::map<std::string,ScriptFactory>* factories=nullptr;

    const ComponentRegistry* registry = nullptr;
};
