#pragma once

#include "Input.h"
#include <array>
#include <cstddef>

struct InputSample {
    std::array<bool, static_cast<std::size_t>(Key::Count)> keys{};
    std::array<bool, static_cast<std::size_t>(MouseButton::Count)> mouse{};
    std::array<bool, static_cast<std::size_t>(GamepadButton::Count)> gamepad{};
    Vector2 mouseDelta;
    Vector2 mouseScroll;
    Vector2 leftStick;
    Vector2 rightStick;
    float leftTrigger = 0.f;
    float rightTrigger = 0.f;
    bool hasGamepad = false;

   ENGINE_API bool Held(InputButton button) const;
};

class InputState {
public:
    ENGINE_API void Advance(const InputSample& sample);
    ENGINE_API void Reset();

    const InputSample& Current() const { return current; }
    const InputSample& Previous() const { return previous; }

private:
    InputSample current;
    InputSample previous;
    bool ready = false;
};

class ScopedScriptInput {
public:
    ENGINE_API explicit ScopedScriptInput(const InputState& state);
    ENGINE_API ~ScopedScriptInput();
    ScopedScriptInput(const ScopedScriptInput&) = delete;
    ScopedScriptInput& operator=(const ScopedScriptInput&) = delete;

private:
    const InputState* previous;
};
