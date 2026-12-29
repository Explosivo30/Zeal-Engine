# ComponentRegistry y ScriptRunner

**Headers:** `#include "ComponentRegistry.h"`, `#include "ScriptRunner.h"` · **Módulo:** `EngineRuntimeZeal`

Ofrece registro categorizado de scripts (`RegisterComponent<T>()`) y el planificador de runtime (`ScriptRunner`) que impulsa la inicialización, pasos fijos, actualizaciones por frame y objetos persistentes `DontDestroyOnLoad`.

## `ComponentDescriptor` y `RegisterComponent<T>()`

Mientras `RegisterScript<T>("Nombre")` registra directamente una factoría de script, `RegisterComponent<T>()` añade metadatos para el Inspector (`category`, `allowMultiple`) en `DefaultComponentRegistry()`:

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

### Ejemplo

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

## Métodos de `ComponentRegistry`

| Firma | Descripción |
| --- | --- |
| `bool Register(const ComponentDescriptor& descriptor)` | Registra un descriptor de componente por nombre. |
| `bool Unregister(const std::string& name)` | Elimina un descriptor registrado. |
| `bool Contains(const std::string& name) const` | Comprueba si un nombre de script está registrado. |
| `const ComponentDescriptor* Find(const std::string& name) const` | Busca los metadatos del descriptor o devuelve `nullptr`. |
| `std::unique_ptr<Component> Create(const std::string& name, ScriptGameObject owner) const` | Instancia un componente registrado para `owner`. |
| `std::vector<const ComponentDescriptor*> All() const` | Lista todos los descriptores registrados (usado en los menús *Add Component* de `ZealEditor`). |
| `void Clear()` | Limpia todos los descriptores registrados. |

## `ScriptRunner`

| Firma | Descripción |
| --- | --- |
| `void Add(std::unique_ptr<Component> component)` | Añade un componente construido al runner activo. |
| `void Step(float deltaTime)` | Sincroniza `Awake`/`OnEnable`/`OnDisable`/`Start`, avanza `FixedUpdate` y ejecuta `Update` + `LateUpdate`. |
| `void Clear()` | Llama a `OnDisable()` y `OnDestroy()` en todos los componentes activos y reinicia el runner. |
| `std::unordered_set<uint32_t> RetainPersistent(const std::unordered_map<uint32_t, uint32_t>& oldToNewIdMap)` | Conserva los componentes de objetos `DontDestroyOnLoad` al cambiar de escena y remapea sus IDs. |
| `void InstantiateObjectScripts(Scene& scene, uint32_t objectId)` | Instancia los scripts de un objeto creado dinámicamente en ejecución. |
| `std::vector<Component*> GetComponents(uint32_t objectId) const` | Devuelve todos los componentes C++ activos adjuntos a `objectId`. |
| `uint64_t Generation() const` | Contador monótono que se incrementa al reiniciar el runner o cambiar de escena. |
| `static void SetActive(ScriptRunner* runner)` / `static ScriptRunner* Active()` | Enlaza o consulta el `ScriptRunner` activo. |
