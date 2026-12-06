#include "Component.h"

std::map<std::string, ScriptFactory>& ScriptTypes() {
    static std::map<std::string, ScriptFactory> types;
    return types;
}

extern "C" __declspec(dllexport) const std::map<std::string, ScriptFactory>* ZealScriptTypes() {
    return &ScriptTypes();
}
