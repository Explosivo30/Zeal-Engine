#include "Component.h"
#include "EngineAPI.h"
#include "ComponentRegistry.h"


#if defined(_WIN32) || defined(__CYGWIN__)
    #define ZEAL_SCRIPT_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
    #define ZEAL_SCRIPT_EXPORT __attribute__((visibility("default")))
#else
    #define ZEAL_SCRIPT_EXPORT
#endif

std::map<std::string, ScriptFactory>& ScriptTypes() {
    static std::map<std::string, ScriptFactory> types;
    return types;
}

extern "C" ZEAL_SCRIPT_EXPORT int ZealGameModuleApiVersion() {
    return Zeal::kRuntimeApiVersion;
}

extern "C" ZEAL_SCRIPT_EXPORT const std::map<std::string, ScriptFactory>* ZealScriptTypes() {
    return &ScriptTypes();
}

ComponentRegistry& DefaultComponentRegistry()
{
    static ComponentRegistry registry;
    return registry;
}

extern "C" ZEAL_SCRIPT_EXPORT const ComponentRegistry*
ZealComponentRegistry()
{
    return &DefaultComponentRegistry();
}