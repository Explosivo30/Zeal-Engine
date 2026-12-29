# Input

**Header:** `#include "Input.h"` (included automatically by `Component.h`) · **Module:** `EngineRuntimeZeal`

Static polling and action-binding API for keyboard, mouse, and gamepads, including persistent key remapping compatible with `GameSettings::keyBindings`.

## Input Enums & `InputButton`

- **`Key`**: `A`–`Z`, `Digit0`–`Digit9`, `Up`, `Down`, `Left`, `Right`, `Space`, `Enter`, `Escape`, `Tab`, `Backspace`, `LeftShift`, `RightShift`, `LeftControl`, `RightControl`, `LeftAlt`, `RightAlt`, `F1`–`F12`, `Insert`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`, punctuation keys (`Minus`, `Equal`, `LeftBracket`, `RightBracket`, `Backslash`, `Semicolon`, `Apostrophe`, `GraveAccent`, `Comma`, `Period`, `Slash`, `CapsLock`).
- **`MouseButton`**: `Left`, `Right`, `Middle`, `Back`, `Forward`.
- **`GamepadButton`**: `South`, `East`, `West`, `North`, `LeftBumper`, `RightBumper`, `Back`, `Start`, `Guide`, `LeftStick`, `RightStick`, `DpadUp`, `DpadRight`, `DpadDown`, `DpadLeft`.
- **`GamepadStick`**: `Left`, `Right` (stick Y is positive up).
- **`GamepadTrigger`**: `Left`, `Right` (range `0.0` to `1.0`).
- **`InputButton`**: Implicitly constructible from `Key`, `MouseButton`, or `GamepadButton`.

## Digital Input & Named Actions

| Signature | Description |
| --- | --- |
| `static bool GetButton(InputButton button)` | `true` while held. |
| `static bool GetButtonDown(InputButton button)` | `true` on the frame pressed. |
| `static bool GetButtonUp(InputButton button)` | `true` on the frame released. |
| `static bool GetKey(Key key)` / `GetKeyDown` / `GetKeyUp` | Shorthand wrappers for keyboard keys. |
| `static bool GetAction(std::initializer_list<InputButton> bindings)` | `true` while any button in the list is held (`GetActionDown` / `GetActionUp` for edges). |
| `static void BindAction(const char* name, std::initializer_list<InputButton> bindings)` | Registers a named action bound to multiple keyboard/mouse/gamepad buttons. |
| `static void ClearAction(const char* name)` | Removes all bindings for `name`. |
| `static bool GetAction(const char* name)` | `true` while any binding of named action `name` is held (`GetActionDown` / `GetActionUp` for edges). |

## Persistent Remapping Helpers

| Signature | Description |
| --- | --- |
| `static std::string ButtonToString(InputButton button)` | Serializes an `InputButton` to a human-readable token. |
| `static std::optional<InputButton> ParseButton(const std::string& token)` | Parses a serialized token back to an `InputButton`. |
| `static bool BindActionFromString(const char* name, const std::string& bindingSpec)` | Binds an action from a serialized string spec. |
| `static std::string GetActionBindingString(const char* name)` | Exports an action's current binding string for UI display. |
| `static void RebindAction(const char* name, InputButton primaryButton)` | Replaces the primary binding of an action (useful in Controls menus). |
| `static std::optional<InputButton> DetectAnyPressedButton()` | Returns the first pressed key/mouse/gamepad button on this frame (for "Press any key to rebind"). |
| `static std::map<std::string, std::string> ExportBindings()` | Exports all bindings for `GameSettings::keyBindings`. |
| `static void ApplyBindings(const std::map<std::string, std::string>& bindings)` | Restores saved bindings from `GameSettings`. |

## Mouse & Gamepad Analog Input

| Signature | Description |
| --- | --- |
| `static Vector2 GetMousePosition()` | Cursor position in viewport/window coordinates. |
| `static Vector2 GetMouseDelta()` | Cursor movement delta since the previous frame. |
| `static Vector2 GetMouseScroll()` | Scroll wheel delta `(x, y)`. |
| `static void SetCursorLocked(bool locked)` | Locks and hides the cursor for FPS camera controls. |
| `static bool IsCursorLocked()` | Returns whether the cursor is currently locked. |
| `static bool HasGamepad()` | Returns `true` when at least one gamepad is connected. |
| `static Vector2 GetStick(GamepadStick stick)` | Normalized analog stick axes (`Y` positive up). |
| `static float GetTrigger(GamepadTrigger trigger)` | Analog trigger pressure in `[0.0, 1.0]`. |

## Example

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
        // Trigger jump
    }
}
```
