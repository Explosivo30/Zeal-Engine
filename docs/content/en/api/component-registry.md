# ComponentRegistry & ScriptRunner

**Headers:** `#include "ComponentRegistry.h"`, `#include "ScriptRunner.h"` · **Module:** `EngineRuntimeZeal`

Provides categorized script component registration (`RegisterComponent<T>()`) and the runtime scheduler (`ScriptRunner`) driving script initialization, fixed ticks, frame updates, and persistent `DontDestroyOnLoad` transitions.

## `ComponentDescriptor` & `RegisterComponent<T>()`

While `RegisterScript<T>("Name")` registers a script factory directly, `RegisterComponent<T>()` additionally registers inspector metadata (`category`, `allowMultiple`) in `DefaultComponentRegistry()`:

```cpp
struct ComponentDescriptor {
    std::string name;
    std::string category = "Scripts";
    bool allowMultiple = false;
    ScriptFactory create = nullptr;
};

template <class TComponent>
bool RegisterComponent(
    const char* name,
    const char* category = "Scripts",
    bool allowMultiple = false
);
```

### Example

```cpp
#include "ComponentRegistry.h"

namespace {
class HealthComponent : public Component {
public:
    using Component::Component;
};

const bool registered = RegisterComponent<HealthComponent>("Health", "Gameplay/Combat", false);
}
```

## `ComponentRegistry` Methods

| Signature | Description |
| --- | --- |
| `bool Register(const ComponentDescriptor& descriptor)` | Registers a component descriptor by name. |
| `bool Unregister(const std::string& name)` | Removes a registered descriptor. |
| `bool Contains(const std::string& name) const` | Checks whether a script name is registered. |
| `const ComponentDescriptor* Find(const std::string& name) const` | Looks up descriptor metadata or returns `nullptr`. |
| `std::unique_ptr<Component> Create(const std::string& name, ScriptGameObject owner) const` | Instantiates a registered component for `owner`. |
| `std::vector<const ComponentDescriptor*> All() const` | Lists all registered descriptors (used by `ZealEditor` Add Component menus). |
| `void Clear()` | Clears all registered descriptors. |

## `ScriptRunner`

| Signature | Description |
| --- | --- |
| `void Add(std::unique_ptr<Component> component)` | Adds a constructed component to the active play runner. |
| `void Step(float deltaTime)` | Syncs `Awake`/`OnEnable`/`OnDisable`/`Start`, steps `FixedUpdate`, and runs `Update` + `LateUpdate`. |
| `void Clear()` | Calls `OnDisable()` and `OnDestroy()` on all live components and resets the runner. |
| `std::unordered_set<uint32_t> RetainPersistent(const std::unordered_map<uint32_t, uint32_t>& oldToNewIdMap)` | Retains components belonging to `DontDestroyOnLoad` objects across scene transitions and remaps their owner IDs. |
| `void InstantiateObjectScripts(Scene& scene, uint32_t objectId)` | Instantiates scripts for an object spawned dynamically at runtime. |
| `std::vector<Component*> GetComponents(uint32_t objectId) const` | Returns all live C++ components attached to `objectId`. |
| `uint64_t Generation() const` | Monotonic counter incremented when the runner resets or transitions scenes. |
| `static void SetActive(ScriptRunner* runner)` / `static ScriptRunner* Active()` | Binds or queries the active runtime `ScriptRunner`. |
