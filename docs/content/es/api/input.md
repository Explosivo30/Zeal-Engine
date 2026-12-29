# Input

**Header:** `#include "Input.h"` (incluido automáticamente por `Component.h`) · **Módulo:** `EngineRuntimeZeal`

API estática de consulta y mapeo de acciones para teclado, ratón y mandos, con soporte de remapeo persistente integrado con `GameSettings::keyBindings`.

## Enumeraciones e `InputButton`

- **`Key`**: `A`–`Z`, `Digit0`–`Digit9`, `Up`, `Down`, `Left`, `Right`, `Space`, `Enter`, `Escape`, `Tab`, `Backspace`, `LeftShift`, `RightShift`, `LeftControl`, `RightControl`, `LeftAlt`, `RightAlt`, `F1`–`F12`, `Insert`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`, teclas de puntuación (`Minus`, `Equal`, `LeftBracket`, `RightBracket`, `Backslash`, `Semicolon`, `Apostrophe`, `GraveAccent`, `Comma`, `Period`, `Slash`, `CapsLock`).
- **`MouseButton`**: `Left`, `Right`, `Middle`, `Back`, `Forward`.
- **`GamepadButton`**: `South`, `East`, `West`, `North`, `LeftBumper`, `RightBumper`, `Back`, `Start`, `Guide`, `LeftStick`, `RightStick`, `DpadUp`, `DpadRight`, `DpadDown`, `DpadLeft`.
- **`GamepadStick`**: `Left`, `Right` (eje Y positivo hacia arriba).
- **`GamepadTrigger`**: `Left`, `Right` (rango `0.0` a `1.0`).
- **`InputButton`**: Construible implícitamente desde `Key`, `MouseButton` o `GamepadButton`.

## Entrada Digital y Acciones con Nombre

| Firma | Descripción |
| --- | --- |
| `static bool GetButton(InputButton button)` | `true` mientras se mantiene pulsado. |
| `static bool GetButtonDown(InputButton button)` | `true` en el frame en que se pulsa. |
| `static bool GetButtonUp(InputButton button)` | `true` en el frame en que se suelta. |
| `static bool GetKey(Key key)` / `GetKeyDown` / `GetKeyUp` | Atajos directos para teclas de teclado. |
| `static bool GetAction(std::initializer_list<InputButton> bindings)` | `true` mientras cualquiera de los botones esté pulsado (`GetActionDown` / `GetActionUp` para flancos). |
| `static void BindAction(const char* name, std::initializer_list<InputButton> bindings)` | Registra una acción con nombre vinculada a varios botones de teclado/ratón/mando. |
| `static void ClearAction(const char* name)` | Elimina todos los enlaces de `name`. |
| `static bool GetAction(const char* name)` | `true` mientras alguno de los enlaces de `name` esté activo (`GetActionDown` / `GetActionUp` para flancos). |

## Remapeo Persistente

| Firma | Descripción |
| --- | --- |
| `static std::string ButtonToString(InputButton button)` | Serializa un `InputButton` a texto legible. |
| `static std::optional<InputButton> ParseButton(const std::string& token)` | Convierte una cadena serializada de vuelta a `InputButton`. |
| `static bool BindActionFromString(const char* name, const std::string& bindingSpec)` | Enlaza una acción desde una especificación de texto. |
| `static std::string GetActionBindingString(const char* name)` | Devuelve la cadena actual de enlaces para mostrar en menús UI. |
| `static void RebindAction(const char* name, InputButton primaryButton)` | Sustituye el botón principal de una acción (ideal para menús de controles). |
| `static std::optional<InputButton> DetectAnyPressedButton()` | Devuelve el primer botón de teclado/ratón/mando pulsado en este frame ("Pulsa una tecla..."). |
| `static std::map<std::string, std::string> ExportBindings()` | Exporta los enlaces actuales a `GameSettings::keyBindings`. |
| `static void ApplyBindings(const std::map<std::string, std::string>& bindings)` | Restaura los enlaces guardados desde `GameSettings`. |

## Ratón y Entradas Analógicas de Mando

| Firma | Descripción |
| --- | --- |
| `static Vector2 GetMousePosition()` | Posición del cursor en coordenadas del viewport/ventana. |
| `static Vector2 GetMouseDelta()` | Desplazamiento del cursor desde el frame anterior. |
| `static Vector2 GetMouseScroll()` | Delta de la rueda de desplazamiento `(x, y)`. |
| `static void SetCursorLocked(bool locked)` | Bloquea y oculta el cursor para controles en primera persona. |
| `static bool IsCursorLocked()` | Indica si el cursor está bloqueado. |
| `static bool HasGamepad()` | Devuelve `true` si hay al menos un mando conectado. |
| `static Vector2 GetStick(GamepadStick stick)` | Ejes normalizados del stick (`Y` positivo hacia arriba). |
| `static float GetTrigger(GamepadTrigger trigger)` | Presión analógica del gatillo en `[0.0, 1.0]`. |

## Ejemplo

```cpp
void Start() override {
    Input::BindAction("Jump", {Key::Space, GamepadButton::South});
    Input::BindAction("Fire", {MouseButton::Left, GamepadButton::RightBumper});
}

void Update(float dt) override {
    Vector2 move = Input::GetStick(GamepadStick::Left);
    if (Input::GetKey(Key::W)) move.y += 1.0f;
    if (Input::GetKey(Key::S)) move.y -= 1.0f;
    if (Input::GetKey(Key::D)) move.x += 1.0f;
    if (Input::GetKey(Key::A)) move.x -= 1.0f;

    if (Input::GetActionDown("Jump")) {
        // Ejecutar salto
    }
}
```
