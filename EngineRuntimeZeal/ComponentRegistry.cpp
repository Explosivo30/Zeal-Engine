#include "ComponentRegistry.h"

ENGINE_API bool ComponentRegistry::Register(const ComponentDescriptor& descriptor)
{
    
    if (descriptor.name.empty() || descriptor.create == nullptr || Contains(descriptor.name))
    {
        return false;
    }
    else
    {
        descriptors[descriptor.name] = descriptor;
        return true;
    }
}

ENGINE_API bool ComponentRegistry::Unregister(const std::string& name)
{
    return descriptors.erase(name) > 0;
}

ENGINE_API bool ComponentRegistry::Contains(const std::string& name) const
{
    return descriptors.find(name) != descriptors.end();
}

ENGINE_API const ComponentDescriptor* ComponentRegistry::Find(const std::string& name) const
{
    const std::map<std::string, ComponentDescriptor>::const_iterator it = descriptors.find(name);

    if (it == descriptors.end())
    {
        return nullptr;
    }
    else
    {
        return &it->second;
    }
}

ENGINE_API std::unique_ptr<Component> ComponentRegistry::Create(const std::string& name, ScriptGameObject owner) const
{
    const ComponentDescriptor* descriptor = Find(name);

    if (descriptor == nullptr || descriptor->create == nullptr)
    {
        return nullptr;
    }
    else
    {
        return descriptor->create(owner); 
    }

}

ENGINE_API std::vector<const ComponentDescriptor*> ComponentRegistry::All() const
{
    std::vector<const ComponentDescriptor*> result;
    result.reserve(descriptors.size());
    for (std::map<std::string, ComponentDescriptor>::const_iterator it = descriptors.begin();
        it != descriptors.end();
        it++)
    {
        result.push_back(&it->second);
    }

    return result;
}

ENGINE_API void ComponentRegistry::Clear() {
    descriptors.clear();
}


ComponentRegistry& DefaultComponentRegistry()
{
    static ComponentRegistry registry;
    return registry;
}
