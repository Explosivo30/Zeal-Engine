# Component

**Header:** `#include "Component.h"` · **Módulo:** `EngineRuntimeZeal`

Clase base para todo script C++ de lógica de juego adjunto a un `GameObject`. Las subclases heredan los miembros protegidos `gameObject` (`ScriptGameObject`) y `transform` (`ScriptTransform`), y se registran en `ScriptTypes()` mediante `RegisterScript<T>()`.

## Miembros Protegidos

| Miembro | Tipo | Descripción |
| --- | --- | --- |
| `gameObject` | `ScriptGameObject` | Referencia segura por ID al `GameObject` propietario. |
| `transform` | `ScriptTransform` | Referencia segura por ID a la transformación del objeto propietario. |

## Constructor y Estado

| Firma | Descripción |
| --- | --- |
| `explicit Component(ScriptGameObject owner)` | Constructor base; reenvíalo en subclases con `using Component::Component;`. |
| `const ScriptGameObject& GetGameObject() const` | Devuelve una referencia constante al `ScriptGameObject` propietario. |
| `bool IsEnabled() const` | Indica si este componente está habilitado. |
| `void SetEnabled(bool value)` | Habilita o deshabilita el componente (sincroniza `OnEnable` / `OnDisable`). |
| `void RemapOwnerId(uint32_t newOwner)` | Remapea los IDs internos de `gameObject` y `transform` tras una transición `DontDestroyOnLoad`. |

## Callbacks de Ciclo de Vida (Virtuales)

| Callback | Cuándo se ejecuta |
| --- | --- |
| `virtual void SerializeFields(FieldVisual& fields)` | Llamado por el Inspector y `ScriptFieldApplier` para exponer y cargar campos editables. |
| `virtual void Awake()` | Se ejecuta una sola vez al crearse y registrarse el componente, antes de `Start()`. |
| `virtual void OnEnable()` | Se ejecuta cuando el componente está habilitado y su objeto está activo en la jerarquía. |
| `virtual void Start()` | Se ejecuta una sola vez antes del primer `Update()` si está activo y habilitado. |
| `virtual void FixedUpdate(float fixedDeltaTime)` | Se ejecuta en cada paso fijo de física (`Time::FixedDeltaTime()`). |
| `virtual void Update(float deltaTime)` | Se ejecuta cada frame con el `deltaTime` selectivo del objeto. |
| `virtual void LateUpdate(float deltaTime)` | Se ejecuta cada frame tras finalizar todos los `Update()`. |
| `virtual void OnDisable()` | Se ejecuta al desactivarse el componente o su objeto, y antes de destruirse. |
| `virtual void OnDestroy()` | Se ejecuta justo antes de destruir el componente o al detener el modo Play. |

## Callbacks de Física y Eventos del Motor (Virtuales)

| Callback | Cuándo se ejecuta |
| --- | --- |
| `virtual void OnCollisionEnter(ScriptGameObject other)` | Al comenzar un contacto sólido. Usa `Physics::GetCurrentCollision()` para leer detalles del impacto. |
| `virtual void OnCollisionStay(ScriptGameObject other)` | Mientras continúa el contacto sólido en pasos sucesivos. |
| `virtual void OnCollisionExit(ScriptGameObject other)` | Al finalizar el contacto sólido. |
| `virtual void OnTriggerEnter(ScriptGameObject other)` | Al entrar en un colisionador trigger (`ColliderComponent::isTrigger == true`). |
| `virtual void OnTriggerStay(ScriptGameObject other)` | Mientras persiste la superposición en el trigger. |
| `virtual void OnTriggerExit(ScriptGameObject other)` | Al salir del volumen trigger. |
| `virtual void OnEvent(const char* eventName, const void* payload)` | Canal extensible para eventos de animación (`AnimationEventPayload`), destrucción (`DestructionFractureEvent`, `DestructionChunkDetachedEvent`) y telas (`ClothTearEvent`). |

## Registro de Scripts

```cpp
template<class Script>
bool RegisterScript(const char* name);

std::map<std::string, ScriptFactory>& ScriptTypes();
```

### Ejemplo

```cpp
#include "Component.h"

namespace {
class Rotator : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Float("speed", "Grados / Seg", speed);
    }

    void Update(float deltaTime) override {
        transform.Rotate(0.0f, speed * deltaTime, 0.0f);
    }

private:
    float speed = 90.0f;
};

const bool registered = RegisterScript<Rotator>("Rotator");
}
```

## Ver También

- [Scripts C++ en Vivo y Campos](#/es/manual/scripting-overview)
- [Ciclo de Vida y Orden de Ejecución](#/es/manual/execution-order)
- [ScriptGameObject](#/es/api/gameobject)
