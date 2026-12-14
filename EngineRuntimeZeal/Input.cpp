#include "InputState.h"

namespace {
thread_local InputState* activeInput = nullptr;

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
    cursorLocked = false;
}

void InputState::SetCursorLocked(bool locked)
{
    cursorLocked = locked;
}

bool InputState::IsCursorLocked() const
{
    return cursorLocked;
}

void InputState::BindAction(const char* name, std::initializer_list<InputButton> bindings)
{
    if (name == nullptr || name[0] == '\0')
    {
        return;
    }

    // Store bindings in a vector so we can check them later on any frame
    actions[name] = std::vector<InputButton>(bindings.begin(), bindings.end());
}

void InputState::ClearAction(const char* name)
{
    if (name == nullptr)
    {
        return;
    }
    actions.erase(name);
}

void InputState::ClearAllActions()
{
    actions.clear();
}

bool InputState::IsActionHeld(const InputSample& sample, const char* name) const
{
    if (name == nullptr)
    {
        return false;
    }

    const std::unordered_map<std::string, std::vector<InputButton>>::const_iterator it = actions.find(name);
    if (it == actions.end())
    {
        return false;
    }

    const std::vector<InputButton>& bindings = it->second;
    for (std::size_t i = 0; i < bindings.size(); i++)
    {
        if (sample.Held(bindings[i]))
        {
            return true;
        }
    }
    return false;
}

ScopedScriptInput::ScopedScriptInput(InputState& state) : previous(activeInput)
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
void Input::BindAction(const char* name, std::initializer_list<InputButton> bindings)
{
    if (activeInput != nullptr)
    {
        activeInput->BindAction(name, bindings);
    }
}

void Input::ClearAction(const char* name)
{
    if (activeInput != nullptr)
    {
        activeInput->ClearAction(name);
    }
}

bool Input::GetAction(const char* name)
{
    return activeInput != nullptr && activeInput->IsActionHeld(activeInput->Current(), name);
}

bool Input::GetActionDown(const char* name)
{
    return activeInput != nullptr
        && activeInput->IsActionHeld(activeInput->Current(), name)
        && !activeInput->IsActionHeld(activeInput->Previous(), name);
}

bool Input::GetActionUp(const char* name)
{
    return activeInput != nullptr
        && !activeInput->IsActionHeld(activeInput->Current(), name)
        && activeInput->IsActionHeld(activeInput->Previous(), name);
}

Vector2 Input::GetMousePosition()
{
    return activeInput != nullptr ? activeInput->Current().mousePosition : Vector2{};
}

void Input::SetCursorLocked(bool locked)
{
    if (activeInput != nullptr)
    {
        activeInput->SetCursorLocked(locked);
    }
}

bool Input::IsCursorLocked()
{
    return activeInput != nullptr && activeInput->IsCursorLocked();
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
