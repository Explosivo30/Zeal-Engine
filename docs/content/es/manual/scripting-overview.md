# Scripts C++ en Vivo y Campos

La lógica de juego en Zeal-Engine se programa en **C++17** heredando de `Component` (`EngineRuntimeZeal/Component.h`). Los archivos `.cpp` colocados en la carpeta `Scripts/` del proyecto se compilan en caliente a un `GameModule` DLL/SO mediante `LiveScripts` dentro de `ZealEditor`, y se empaquetan en la build final con `GamePackager`.

## Crear un Script

Todo script hereda de `Component`, reutiliza el constructor con `using Component::Component;`, sobrescribe los eventos del ciclo de vida que necesite y se registra por nombre con `RegisterScript<T>("Nombre")`:

```cpp
#include "Component.h"
#include "Input.h"
#include "Debug.h"

namespace {
class SpinAndBoost : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Header("Movimiento");
        fields.FloatRange("speed", "Velocidad Giro (deg/s)", speed, 0.0f, 360.0f);
        fields.Bool("reverse", "Invertir Sentido", reverse);
        fields.Object("target", "Objetivo", lookTarget);
    }

    void Start() override {
        Debug::Log("SpinAndBoost inicializado");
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
> Envuelve la clase del script y la constante `registered` en un `namespace { ... }` anónimo (o usa `static`) para evitar colisiones de símbolos al compilar varios `.cpp` dentro del mismo `GameModule`.

## Exponer Campos al Inspector (`SerializeFields`)

Sobrescribe `SerializeFields(FieldVisual& fields)` para mostrar variables miembro en el **Inspector**, guardarlas en `.zealscene` / `.prefab` y restaurarlas automáticamente en ejecución mediante `ScriptFieldApplier`.

Tipos soportados por `FieldVisual` (`ScriptFields.h`):

| Método | Tipo C++ | Control en el Inspector |
| --- | --- | --- |
| `fields.Int(key, label, value)` | `int` | Campo numérico entero |
| `fields.IntRange(key, label, value, min, max)` | `int` | Slider entero acotado |
| `fields.Float(key, label, value)` | `float` | Campo decimal arrastrable |
| `fields.FloatRange(key, label, value, min, max)` | `float` | Slider decimal |
| `fields.Bool(key, label, value)` | `bool` | Casilla de verificación |
| `fields.String(key, label, value)` | `std::string` | Campo de texto |
| `fields.Vector2Field(key, label, value)` | `Vector2` | Vector de 2 componentes |
| `fields.Vector3Field(key, label, value)` / `fields.Vector(...)` | `Vector3` | Vector de 3 componentes |
| `fields.ColorField(key, label, value)` | `Color` | Selector RGBA |
| `fields.EnumField(key, label, value, options, count)` | `int` | Menú desplegable |
| `fields.Object(key, label, value)` | `GameObjectReference` | Selector de objeto de escena (por ID) |
| `fields.Asset(key, label, value)` | `AssetReference` | Selector de asset filtrado por `AssetRefKind` |
| `fields.Header(title)` | — | Encabezado visual de sección en el Inspector |

### Resolver Referencias en Ejecución

`GameObjectReference` almacena un ID seguro (`uint32_t id = 0`). Resuélvelo a un `ScriptTransform` cuando lo necesites:

```cpp
void Start() override {
    if (auto targetTransform = transform.FindTransform(lookTarget)) {
        transform.LookAt(targetTransform->GetPosition());
    }
}
```

### Comunicación entre Scripts

Usa `gameObject.GetComponent<T>()` para obtener otro `Component` C++ en el mismo `GameObject`, o busca primero otro objeto con `gameObject.Find("Nombre")` / `gameObject.FindWithTag("Tag")`:

```cpp
if (auto playerObj = gameObject.FindWithTag("Player")) {
    if (auto* health = playerObj->GetComponent<HealthComponent>()) {
        health->ApplyDamage(15.0f);
    }
}
```

## Compilación en Vivo (`LiveScripts`)

`ZealEditor` vigila las marcas de tiempo de `Scripts/` (`LiveScripts::Sources()`). Al guardar o añadir un archivo `.cpp`:

1. `LiveScripts::Build()` compila un nuevo `GameModule` en un hilo de trabajo en segundo plano sin congelar la interfaz del editor.
2. Al finalizar, `LiveScripts::Load()` intercambia el módulo activo en el hilo principal, actualiza `ComponentRegistry` y refresca los nuevos campos de `SerializeFields()` en el Inspector.
3. Los errores o advertencias del compilador se muestran directamente en el panel **Console**.

> [!IMPORTANT]
> Como los scripts corren dentro de `GameModule`, incluye siempre los headers de `EngineRuntimeZeal` (`Component.h`, `Input.h`, `PhysicsWorld.h`, `Audio.h`, `UISystem.h`, `Animation.h`, `NavMeshWorld.h`, `SceneManager.h`, `SaveSystem.h`, `PlayerPrefs.h`, `Localization.h`, `PlatformServices.h`) y utiliza sus fachadas estáticas (`Physics::`, `Audio::`, `GameUI::`, `Animator::`, `NavMesh::`, `Destruction::`, `Cloth::`, `Loc::`, `PlatformServices::`).

## Referencia API Relacionada

- [Component](#/es/api/component)
- [FieldVisual y ScriptFields](#/es/api/script-fields)
- [Ciclo de Vida y Orden de Ejecución](#/es/manual/execution-order)
