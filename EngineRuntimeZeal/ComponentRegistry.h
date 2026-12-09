#pragma once

#include "Component.h"
#include "EngineExport.h"
#include <map>
#include <string>
#include <vector>

struct ComponentDescriptor
{
	std::string name;
	std::string category = "Scripts";
	bool allowMultiple = false;
	ScriptFactory create = nullptr;
};

class ComponentRegistry
{
public:
	ENGINE_API bool Register(const ComponentDescriptor& descriptor);
	ENGINE_API bool Unregister(const std::string& name);
	ENGINE_API bool Contains(const std::string& name) const;
	ENGINE_API const ComponentDescriptor* Find(const std::string& name) const;
	ENGINE_API std::unique_ptr<Component> Create(const std::string& name, ScriptGameObject owner) const;
	ENGINE_API std::vector<const ComponentDescriptor*> All() const;
	ENGINE_API void Clear();

	template <class TComponent>
	bool RegisterType(
		const std::string& name,
		const std::string& category = "Scripts",
		bool allowMultiple = false
	)
	{
		ComponentDescriptor descriptor;
		descriptor.name = name;
		descriptor.category = category;
		descriptor.allowMultiple = allowMultiple;
		descriptor.create = +[](ScriptGameObject owner) -> std::unique_ptr<Component>
			{
				return std::make_unique<TComponent>(owner);
			};
		return Register(descriptor);
	}


private:
	std::map<std::string, ComponentDescriptor> descriptors;
};



#ifdef ZEAL_SCRIPT_MODULE
ComponentRegistry& DefaultComponentRegistry();
#else
ENGINE_API ComponentRegistry& DefaultComponentRegistry();
#endif

template <class TComponent>
bool RegisterComponent(
	const char* name,
	const char* category = "Scripts",
	bool allowMultiple = false
)
{
	const bool registered = DefaultComponentRegistry().RegisterType<TComponent>(name, category, allowMultiple);
	if (registered)
	{
		RegisterScript<TComponent>(name);
	}
	return registered;
}