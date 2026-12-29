# Component

**Header:** `#include "Component.h"` · **Module:** `EngineRuntimeZeal`

Base class for every C++ gameplay script attached to a `GameObject`. Subclasses inherit protected `gameObject` (`ScriptGameObject`) and `transform` (`ScriptTransform`) handles and register themselves into `ScriptTypes()` using `RegisterScript<T>()`.

## Protected Members

| Member | Type | Description |
| --- | --- | --- |
| `gameObject` | `ScriptGameObject` | ID-safe handle to the owning `GameObject`. |
| `transform` | `ScriptTransform` | ID-safe handle to the owning object's transform. |

## Constructor & State Methods

| Signature | Description |
| --- | --- |
| `explicit Component(ScriptGameObject owner)` | Base constructor; forward in subclasses with `using Component::Component;`. |
| `const ScriptGameObject& GetGameObject() const` | Returns a const reference to the owning `ScriptGameObject`. |
| `bool IsEnabled() const` | Returns whether this script component is enabled. |
| `void SetEnabled(bool value)` | Enables or disables the component (`OnEnable` / `OnDisable` sync on the next runner step). |
| `void RemapOwnerId(uint32_t newOwner)` | Remaps internal IDs on `gameObject` and `transform` after a `DontDestroyOnLoad` scene transition. |

## Lifecycle Callbacks (Virtual)

| Callback | When Called |
| --- | --- |
| `virtual void SerializeFields(FieldVisual& fields)` | Called by the Inspector and `ScriptFieldApplier` to expose and load editable fields. |
| `virtual void Awake()` | Called once when the component is created and registered, before `Start()`. |
| `virtual void OnEnable()` | Called when the component becomes enabled and its object is active in the hierarchy. |
| `virtual void Start()` | Called once before the first `Update()` if active and enabled. |
| `virtual void FixedUpdate(float fixedDeltaTime)` | Called on every fixed physics tick (`Time::FixedDeltaTime()`). |
| `virtual void Update(float deltaTime)` | Called every frame with the object's selective `deltaTime`. |
| `virtual void LateUpdate(float deltaTime)` | Called every frame after all `Update()` calls finish. |
| `virtual void OnDisable()` | Called when the component or object becomes inactive, and prior to destruction. |
| `virtual void OnDestroy()` | Called immediately before the component is destroyed or Play Mode exits. |

## Physics & System Event Callbacks (Virtual)

| Callback | When Called |
| --- | --- |
| `virtual void OnCollisionEnter(ScriptGameObject other)` | Solid collider contact begins. Call `Physics::GetCurrentCollision()` for contact details. |
| `virtual void OnCollisionStay(ScriptGameObject other)` | Solid collider contact persists on subsequent physics steps. |
| `virtual void OnCollisionExit(ScriptGameObject other)` | Solid collider contact ends. |
| `virtual void OnTriggerEnter(ScriptGameObject other)` | Trigger collider overlap begins (`ColliderComponent::isTrigger == true`). |
| `virtual void OnTriggerStay(ScriptGameObject other)` | Trigger collider overlap persists. |
| `virtual void OnTriggerExit(ScriptGameObject other)` | Trigger collider overlap ends. |
| `virtual void OnEvent(const char* eventName, const void* payload)` | Extensible dispatch for animation events (`AnimationEventPayload`), destruction (`DestructionFractureEvent`, `DestructionChunkDetachedEvent`), and cloth (`ClothTearEvent`). |

## Script Registration

```cpp
template<class Script>
bool RegisterScript(const char* name);

std::map<std::string, ScriptFactory>& ScriptTypes();
```

### Example

```cpp
#include "Component.h"

namespace {
class Rotator : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Float("speed", "Degrees / Sec", speed);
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

## See Also

- [Live C++ Scripting & Fields](#/en/manual/scripting-overview)
- [Lifecycle & Execution Order](#/en/manual/execution-order)
- [ScriptGameObject](#/en/api/gameobject)
