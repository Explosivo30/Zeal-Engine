# Live C++ Scripting & Fields

Gameplay behavior in Zeal-Engine is written in standard **C++17** by subclassing `Component` (`EngineRuntimeZeal/Component.h`). Scripts placed in a project's `Scripts/` directory are compiled into a hot-reloadable `GameModule` DLL/SO by `LiveScripts` inside `ZealEditor`, and packaged into the final build by `GamePackager`.

## Writing a Script

Every script inherits from `Component`, forwards its constructor with `using Component::Component;`, overrides the lifecycle hooks it needs, and registers itself by name with `RegisterScript<T>("Name")`:

```cpp
#include "Component.h"
#include "Input.h"
#include "Debug.h"

namespace {
class SpinAndBoost : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Header("Motion");
        fields.FloatRange("speed", "Rotation Speed (deg/s)", speed, 0.0f, 360.0f);
        fields.Bool("reverse", "Reverse Direction", reverse);
        fields.Object("target", "Look Target", lookTarget);
    }

    void Start() override {
        Debug::Log("SpinAndBoost initialized");
    }

    void Update(float deltaTime) override {
        float dir = reverse ? -1.0f : 1.0f;
        if (Input::GetKey(Key::Space)) {
            dir *= 2.5f;
        }
        transform.Rotate(0.0f, speed * dir * deltaTime, 0.0f);
    }

private:
    float speed = 90.0f;
    bool reverse = false;
    GameObjectReference lookTarget;
};

const bool registered = RegisterScript<SpinAndBoost>("SpinAndBoost");
}
```

> [!TIP]
> Wrap your script class and `registered` constant in an anonymous `namespace { ... }` (or mark the registration variable `static`) so multiple `.cpp` files compiled into the same `GameModule` never collide on symbol names.

## Exposing Fields to the Inspector (`SerializeFields`)

Override `SerializeFields(FieldVisual& fields)` to expose member variables to the **Inspector**, save them into `.zealscene` / `.prefab` files, and apply saved values automatically at runtime via `ScriptFieldApplier`.

Supported field types in `FieldVisual` (`ScriptFields.h`):

| Method | C++ Type | Inspector Widget |
| --- | --- | --- |
| `fields.Int(key, label, value)` | `int` | Integer input |
| `fields.IntRange(key, label, value, min, max)` | `int` | Clamped integer slider |
| `fields.Float(key, label, value)` | `float` | Float drag input |
| `fields.FloatRange(key, label, value, min, max)` | `float` | Float slider |
| `fields.Bool(key, label, value)` | `bool` | Checkbox |
| `fields.String(key, label, value)` | `std::string` | Text input |
| `fields.Vector2Field(key, label, value)` | `Vector2` | 2-component vector input |
| `fields.Vector3Field(key, label, value)` / `fields.Vector(...)` | `Vector3` | 3-component vector input |
| `fields.ColorField(key, label, value)` | `Color` | RGBA color picker |
| `fields.EnumField(key, label, value, options, count)` | `int` | Dropdown menu |
| `fields.Object(key, label, value)` | `GameObjectReference` | Scene object picker (by ID) |
| `fields.Asset(key, label, value)` | `AssetReference` | Filtered project asset picker (`AssetRefKind`) |
| `fields.Header(title)` | — | Visual section header in Inspector |

### Resolving References at Runtime

`GameObjectReference` stores an ID (`uint32_t id = 0`). Resolve it safely to a `ScriptTransform` whenever needed:

```cpp
void Start() override {
    if (auto targetTransform = transform.FindTransform(lookTarget)) {
        transform.LookAt(targetTransform->GetPosition());
    }
}
```

### Communicating Between Scripts

Use `gameObject.GetComponent<T>()` to find another C++ `Component` on the same `GameObject`, or find another object first with `gameObject.Find("Name")` / `gameObject.FindWithTag("Tag")`:

```cpp
if (auto playerObj = gameObject.FindWithTag("Player")) {
    if (auto* health = playerObj->GetComponent<HealthComponent>()) {
        health->ApplyDamage(15.0f);
    }
}
```

## Live Compilation (`LiveScripts`)

`ZealEditor` monitors file timestamps in the project's `Scripts/` directory (`LiveScripts::Sources()`). When a script is added or edited:

1. `LiveScripts::Build()` compiles the script sources into a fresh `GameModule` DLL/SO on a background worker thread without freezing the editor UI.
2. On completion, `LiveScripts::Load()` swaps the active module on the editor thread, updates the reflected `ComponentRegistry`, and re-exposes any new `SerializeFields()` keys in the Inspector.
3. Compiler errors and warnings appear directly in the **Console** panel.

> [!IMPORTANT]
> Because scripts run inside `GameModule`, always include runtime headers from `EngineRuntimeZeal` (`Component.h`, `Input.h`, `PhysicsWorld.h`, `Audio.h`, `UISystem.h`, `Animation.h`, `NavMeshWorld.h`, `SceneManager.h`, `SaveSystem.h`, `PlayerPrefs.h`, `Localization.h`, `PlatformServices.h`) and call their static/namespace facades (`Physics::`, `Audio::`, `GameUI::`, `Animator::`, `NavMesh::`, `Destruction::`, `Cloth::`, `Loc::`, `PlatformServices::`).

## Related API Reference

- [Component](#/en/api/component)
- [FieldVisual & ScriptFields](#/en/api/script-fields)
- [Lifecycle & Execution Order](#/en/manual/execution-order)
