#pragma once

#include "Vector2.h"
#include "EngineExport.h"
#include <initializer_list>

enum class Key {
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
    Up, Down, Left, Right, Space, Enter, Escape, Tab, Backspace, LeftShift, RightShift, LeftControl, RightControl, LeftAlt, RightAlt, Count
};

enum class MouseButton { Left, Right, Middle, Back, Forward, Count };

enum class GamepadButton {
    South, East, West, North,
    LeftBumper, RightBumper, Back, Start, Guide, LeftStick, RightStick,
    DpadUp, DpadRight, DpadDown, DpadLeft, Count
};

enum class GamepadStick { Left, Right };
enum class GamepadTrigger { Left, Right };

class InputButton {
public:
    InputButton(Key key) : device(Device::Keyboard), index(static_cast<int>(key)) {}
    InputButton(MouseButton button) : device(Device::Mouse), index(static_cast<int>(button)) {}
    InputButton(GamepadButton button) : device(Device::Gamepad), index(static_cast<int>(button)) {}

private:
    friend struct InputSample;
    enum class Device { Keyboard, Mouse, Gamepad };
    Device device;
    int index;
};

class Input {
public:
    static ENGINE_API bool GetButton(InputButton button);
    static ENGINE_API bool GetButtonDown(InputButton button);
    static ENGINE_API bool GetButtonUp(InputButton button);

    static bool GetKey(Key key) { return GetButton(key); }
    static bool GetKeyDown(Key key) { return GetButtonDown(key); }
    static bool GetKeyUp(Key key) { return GetButtonUp(key); }

    // An action is held while any of its bindings is held.
    static ENGINE_API bool GetAction(std::initializer_list<InputButton> bindings);
    static ENGINE_API bool GetActionDown(std::initializer_list<InputButton> bindings);
    static ENGINE_API bool GetActionUp(std::initializer_list<InputButton> bindings);

    static ENGINE_API void BindAction(const char* name, std::initializer_list<InputButton> bindings);
    static ENGINE_API void ClearAction(const char* name);
    static ENGINE_API bool GetAction(const char* name);
    static ENGINE_API bool GetActionDown(const char* name);
    static ENGINE_API bool GetActionUp(const char* name);

    static ENGINE_API Vector2 GetMousePosition();
    static ENGINE_API Vector2 GetMouseDelta();
    static ENGINE_API Vector2 GetMouseScroll();
    static ENGINE_API bool HasGamepad();

    static ENGINE_API void SetCursorLocked(bool locked);
    static ENGINE_API bool IsCursorLocked();

    // Stick Y is positive up, and triggers range from 0 to 1.
    static ENGINE_API Vector2 GetStick(GamepadStick stick);
    static ENGINE_API float GetTrigger(GamepadTrigger trigger);
};
