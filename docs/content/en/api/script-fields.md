# FieldVisual & ScriptFields

**Header:** `#include "ScriptFields.h"` (included automatically by `Component.h`) · **Module:** `EngineRuntimeZeal`

Types and visitor interface used inside `Component::SerializeFields(FieldVisual& fields)` to expose script variables to the `ZealEditor` Inspector and serialize them into `.zealscene` and `.prefab` files.

## Reference & Value Structs

### `GameObjectReference`

```cpp
struct GameObjectReference {
    std::uint32_t id = 0;
};
```

Safe ID handle assigned in the Inspector by dragging any scene `GameObject`. Resolve via `transform.FindTransform(ref)` or `Scene::Find(ref.id)`.

### `Color`

```cpp
struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};
```

### `AssetRefKind` & `AssetReference`

```cpp
enum class AssetRefKind {
    Any, Mesh, Texture, Prefab, Scene, Script, Material, Audio
};

struct AssetReference {
    std::string key;
    AssetRefKind kind = AssetRefKind::Any;
};
```

Initialize `kind` in your script member declaration (for example `AssetReference clip{ "", AssetRefKind::Audio };`) so the Inspector asset picker automatically filters to matching files.

### Storage Aliases

```cpp
using ScriptFieldValue = std::variant<
    int, float, bool, std::string,
    Vector2, Vector3, Color,
    GameObjectReference, AssetReference
>;

using ScriptFieldMap = std::map<std::string, ScriptFieldValue>;
```

## `FieldVisual` Methods

| Signature | Description |
| --- | --- |
| `void Int(const char* key, const char* label, int& value)` | Integer field. |
| `void IntRange(const char* key, const char* label, int& value, int minValue, int maxValue)` | Bounded integer slider clamped to `[minValue, maxValue]`. |
| `void Float(const char* key, const char* label, float& value)` | Floating-point field. |
| `void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue)` | Bounded floating-point slider. |
| `void Bool(const char* key, const char* label, bool& value)` | Boolean toggle checkbox. |
| `void String(const char* key, const char* label, std::string& value)` | UTF-8 string input. |
| `void Vector2Field(const char* key, const char* label, Vector2& value)` | 2D vector `(x, y)` editor. |
| `void Vector3Field(const char* key, const char* label, Vector3& value)` | 3D vector `(x, y, z)` editor. |
| `void Vector(const std::string& key, const std::string& label, Vector3& value)` | Backwards-compatible helper forwarding to `Vector3Field`. |
| `void ColorField(const char* key, const char* label, Color& value)` | RGBA color picker. |
| `void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount)` | Dropdown selector backed by an `int` index. |
| `void Object(const char* key, const char* label, GameObjectReference& value)` | Scene `GameObject` slot. |
| `void Asset(const char* key, const char* label, AssetReference& value)` | Project asset picker filtered by `value.kind`. |
| `void Header(const char* title)` | Renders a section heading inside the Inspector. |

## Example

```cpp
void SerializeFields(FieldVisual& fields) override {
    static const char* kModes[] = { "Patrol", "Chase", "Guard" };

    fields.Header("Behavior");
    fields.EnumField("mode", "AI Mode", modeIndex, kModes, 3);
    fields.FloatRange("speed", "Move Speed", moveSpeed, 0.5f, 15.0f);
    fields.IntRange("hp", "Max Health", maxHealth, 1, 500);

    fields.Header("References");
    fields.Object("patrolPoint", "Patrol Target", patrolTarget);
    fields.Asset("alertSound", "Alert SFX", alertClip);
    fields.ColorField("tint", "Debug Color", debugColor);
}
```
