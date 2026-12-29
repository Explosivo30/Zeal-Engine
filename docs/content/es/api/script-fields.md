# FieldVisual y ScriptFields

**Header:** `#include "ScriptFields.h"` (incluido automáticamente por `Component.h`) · **Módulo:** `EngineRuntimeZeal`

Tipos e interfaz visitante usados dentro de `Component::SerializeFields(FieldVisual& fields)` para exponer variables al Inspector de `ZealEditor` y serializarlas en archivos `.zealscene` y `.prefab`.

## Estructuras de Valores y Referencias

### `GameObjectReference`

```cpp
struct GameObjectReference {
    std::uint32_t id = 0;
};
```

Referencia segura por ID que se asigna arrastrando cualquier `GameObject` en el Inspector. Se resuelve con `transform.FindTransform(ref)` o `Scene::Find(ref.id)`.

### `Color`

```cpp
struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};
```

### `AssetRefKind` y `AssetReference`

```cpp
enum class AssetRefKind {
    Any, Mesh, Texture, Prefab, Scene, Script, Material, Audio
};

struct AssetReference {
    std::string key;
    AssetRefKind kind = AssetRefKind::Any;
};
```

Inicializa `kind` al declarar el miembro en tu script (por ejemplo `AssetReference clip{ "", AssetRefKind::Audio };`) para que el selector del Inspector filtre automáticamente los archivos compatibles.

### Alias de Almacenamiento

```cpp
using ScriptFieldValue = std::variant<
    int, float, bool, std::string,
    Vector2, Vector3, Color,
    GameObjectReference, AssetReference
>;

using ScriptFieldMap = std::map<std::string, ScriptFieldValue>;
```

## Métodos de `FieldVisual`

| Firma | Descripción |
| --- | --- |
| `void Int(const char* key, const char* label, int& value)` | Campo entero. |
| `void IntRange(const char* key, const char* label, int& value, int minValue, int maxValue)` | Slider entero acotado al rango `[minValue, maxValue]`. |
| `void Float(const char* key, const char* label, float& value)` | Campo decimal. |
| `void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue)` | Slider decimal acotado. |
| `void Bool(const char* key, const char* label, bool& value)` | Casilla booleana. |
| `void String(const char* key, const char* label, std::string& value)` | Texto UTF-8. |
| `void Vector2Field(const char* key, const char* label, Vector2& value)` | Editor de vector 2D `(x, y)`. |
| `void Vector3Field(const char* key, const char* label, Vector3& value)` | Editor de vector 3D `(x, y, z)`. |
| `void Vector(const std::string& key, const std::string& label, Vector3& value)` | Helper retrocompatible que llama a `Vector3Field`. |
| `void ColorField(const char* key, const char* label, Color& value)` | Selector de color RGBA. |
| `void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount)` | Menú desplegable respaldado por índice `int`. |
| `void Object(const char* key, const char* label, GameObjectReference& value)` | Ranura para objeto de escena. |
| `void Asset(const char* key, const char* label, AssetReference& value)` | Selector de asset filtrado por `value.kind`. |
| `void Header(const char* title)` | Dibuja un encabezado de sección en el Inspector. |

## Ejemplo

```cpp
void SerializeFields(FieldVisual& fields) override {
    static const char* kModes[] = { "Patrulla", "Perseguir", "Guardia" };

    fields.Header("Comportamiento");
    fields.EnumField("mode", "Modo IA", modeIndex, kModes, 3);
    fields.FloatRange("speed", "Velocidad", moveSpeed, 0.5f, 15.0f);
    fields.IntRange("hp", "Vida Máxima", maxHealth, 1, 500);

    fields.Header("Referencias");
    fields.Object("patrolPoint", "Punto Patrulla", patrolTarget);
    fields.Asset("alertSound", "Sonido Alerta", alertClip);
    fields.ColorField("tint", "Color Debug", debugColor);
}
```
