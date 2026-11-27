#include "InputState.h"

namespace {
thread_local const InputState* activeInput = nullptr;

template <std::size_t Size>
bool HeldAt(const std::array<bool, Size>& buttons, int index)
{
    return index >= 0 && static_cast<std::size_t>(index) < Size && buttons[index];
}

bool AnyHeld(const InputSample& sample, std::initializer_list<InputButton> bindings)
{
    for (const InputButton button : bindings) {
        if (sample.Held(button)) return true;
    }
    return false;
}
}

bool InputSample::Held(InputButton button) const
{
    switch (button.device) {
    case InputButton::Device::Keyboard: return HeldAt(keys, button.index);
    case InputButton::Device::Mouse: return HeldAt(mouse, button.index);
    case InputButton::Device::Gamepad: return HeldAt(gamepad, button.index);
    }
    return false;
}

void InputState::Advance(const InputSample& sample)
{
    // A button held when the viewport regains focus should not trigger a press.
    previous = ready ? current : sample;
    current = sample;
    ready = true;
}

void InputState::Reset()
{
    current = {};
    previous = {};
    ready = false;
}

ScopedScriptInput::ScopedScriptInput(const InputState& state) : previous(activeInput)
{
    activeInput = &state;
}

ScopedScriptInput::~ScopedScriptInput()
{
    activeInput = previous;
}

bool Input::GetButton(InputButton button)
{
    return activeInput && activeInput->Current().Held(button);
}

bool Input::GetButtonDown(InputButton button)
{
    return GetActionDown({button});
}

bool Input::GetButtonUp(InputButton button)
{
    return GetActionUp({button});
}

bool Input::GetAction(std::initializer_list<InputButton> bindings)
{
    return activeInput && AnyHeld(activeInput->Current(), bindings);
}

bool Input::GetActionDown(std::initializer_list<InputButton> bindings)
{
    return GetAction(bindings) && !AnyHeld(activeInput->Previous(), bindings);
}

bool Input::GetActionUp(std::initializer_list<InputButton> bindings)
{
    return activeInput && !GetAction(bindings) && AnyHeld(activeInput->Previous(), bindings);
}

Vector2 Input::GetMouseDelta()
{
    return activeInput ? activeInput->Current().mouseDelta : Vector2{};
}

Vector2 Input::GetMouseScroll()
{
    return activeInput ? activeInput->Current().mouseScroll : Vector2{};
}

bool Input::HasGamepad()
{
    return activeInput && activeInput->Current().hasGamepad;
}

Vector2 Input::GetStick(GamepadStick stick)
{
    if (!activeInput) return {};
    const InputSample& sample = activeInput->Current();
    return stick == GamepadStick::Left ? sample.leftStick : sample.rightStick;
}

float Input::GetTrigger(GamepadTrigger trigger)
{
    if (!activeInput) return 0.f;
    const InputSample& sample = activeInput->Current();
    return trigger == GamepadTrigger::Left ? sample.leftTrigger : sample.rightTrigger;
}
