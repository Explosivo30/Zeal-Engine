#pragma once

#include "../EngineRuntimeZeal/Vector2.h"
#include <initializer_list>

#if defined(_WIN32) || defined(__CYGWIN__)
    #ifdef ZEAL_SCRIPT_MODULE
        #define ZEAL_INPUT_API __declspec(dllimport)
    #else
        #define ZEAL_INPUT_API __declspec(dllexport)
    #endif
#elif defined(__GNUC__) || defined(__clang__)
    #define ZEAL_INPUT_API __attribute__((visibility("default")))
#else
    #define ZEAL_INPUT_API
#endif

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
    static ZEAL_INPUT_API bool GetButton(InputButton button);
    static ZEAL_INPUT_API bool GetButtonDown(InputButton button);
    static ZEAL_INPUT_API bool GetButtonUp(InputButton button);

    static bool GetKey(Key key) { return GetButton(key); }
    static bool GetKeyDown(Key key) { return GetButtonDown(key); }
    static bool GetKeyUp(Key key) { return GetButtonUp(key); }

    // An action is held while any of its bindings is held.
    static ZEAL_INPUT_API bool GetAction(std::initializer_list<InputButton> bindings);
    static ZEAL_INPUT_API bool GetActionDown(std::initializer_list<InputButton> bindings);
    static ZEAL_INPUT_API bool GetActionUp(std::initializer_list<InputButton> bindings);

    static ZEAL_INPUT_API Vector2 GetMouseDelta();
    static ZEAL_INPUT_API Vector2 GetMouseScroll();
    static ZEAL_INPUT_API bool HasGamepad();

    // Stick Y is positive up, and triggers range from 0 to 1.
    static ZEAL_INPUT_API Vector2 GetStick(GamepadStick stick);
    static ZEAL_INPUT_API float GetTrigger(GamepadTrigger trigger);
};

#undef ZEAL_INPUT_API
