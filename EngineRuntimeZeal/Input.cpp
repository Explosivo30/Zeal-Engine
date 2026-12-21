#include "InputState.h"

#include <cctype>
#include <sstream>

namespace {
thread_local InputState* activeInput = nullptr;

const char* const kKeyNames[] = {
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
    "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    "Digit0", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9",
    "Up", "Down", "Left", "Right", "Space", "Enter", "Escape", "Tab", "Backspace",
    "LeftShift", "RightShift", "LeftControl", "RightControl", "LeftAlt", "RightAlt",
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    "Insert", "Delete", "Home", "End", "PageUp", "PageDown",
    "Minus", "Equal", "LeftBracket", "RightBracket", "Backslash", "Semicolon", "Apostrophe", "GraveAccent", "Comma", "Period", "Slash", "CapsLock"
};
static_assert(sizeof(kKeyNames) / sizeof(kKeyNames[0]) == static_cast<std::size_t>(Key::Count),
              "kKeyNames must match Key enum");

const char* const kMouseNames[] = { "Left", "Right", "Middle", "Back", "Forward" };
static_assert(sizeof(kMouseNames) / sizeof(kMouseNames[0]) == static_cast<std::size_t>(MouseButton::Count),
              "kMouseNames must match MouseButton enum");

const char* const kGamepadNames[] = {
    "South", "East", "West", "North",
    "LeftBumper", "RightBumper", "Back", "Start", "Guide", "LeftStick", "RightStick",
    "DpadUp", "DpadRight", "DpadDown", "DpadLeft"
};
static_assert(sizeof(kGamepadNames) / sizeof(kGamepadNames[0]) == static_cast<std::size_t>(GamepadButton::Count),
              "kGamepadNames must match GamepadButton enum");

std::string LowerTrimmed(const std::string& input) {
    std::size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start])) != 0) {
        ++start;
    }
    std::size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
        --end;
    }
    std::string out = input.substr(start, end - start);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    }
    return out;
}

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

void InputState::BindAction(const char* name, const std::vector<InputButton>& bindings)
{
    if (name == nullptr || name[0] == '\0')
    {
        return;
    }
    actions[name] = bindings;
}

bool InputState::BindActionFromString(const char* name, const std::string& bindingSpec)
{
    if (name == nullptr || name[0] == '\0')
    {
        return false;
    }
    std::vector<InputButton> parsed;
    std::size_t start = 0;
    while (start <= bindingSpec.size())
    {
        const std::size_t comma = bindingSpec.find(',', start);
        const std::string tok = (comma == std::string::npos)
            ? bindingSpec.substr(start)
            : bindingSpec.substr(start, comma - start);
        const std::optional<InputButton> btn = Input::ParseButton(tok);
        if (btn.has_value())
        {
            parsed.push_back(*btn);
        }
        if (comma == std::string::npos)
        {
            break;
        }
        start = comma + 1;
    }
    if (parsed.empty())
    {
        return false;
    }
    actions[name] = std::move(parsed);
    return true;
}

std::string InputState::GetActionBindingString(const char* name) const
{
    if (name == nullptr)
    {
        return {};
    }
    const std::unordered_map<std::string, std::vector<InputButton>>::const_iterator it = actions.find(name);
    if (it == actions.end() || it->second.empty())
    {
        return {};
    }
    std::ostringstream out;
    for (std::size_t i = 0; i < it->second.size(); ++i)
    {
        if (i > 0)
        {
            out << ',';
        }
        out << Input::ButtonToString(it->second[i]);
    }
    return out.str();
}

std::map<std::string, std::string> InputState::ExportBindings() const
{
    std::map<std::string, std::string> result;
    for (std::unordered_map<std::string, std::vector<InputButton>>::const_iterator it = actions.begin();
         it != actions.end(); ++it)
    {
        const std::string spec = GetActionBindingString(it->first.c_str());
        if (!spec.empty())
        {
            result[it->first] = spec;
        }
    }
    return result;
}

void InputState::ApplyBindings(const std::map<std::string, std::string>& bindings)
{
    for (std::map<std::string, std::string>::const_iterator it = bindings.begin();
         it != bindings.end(); ++it)
    {
        BindActionFromString(it->first.c_str(), it->second);
    }
}

std::optional<InputButton> InputState::DetectAnyPressedButton() const
{
    for (int i = 0; i < static_cast<int>(Key::Count); ++i)
    {
        const InputButton btn(static_cast<Key>(i));
        if (current.Held(btn) && !previous.Held(btn))
        {
            return btn;
        }
    }
    for (int i = 0; i < static_cast<int>(MouseButton::Count); ++i)
    {
        const InputButton btn(static_cast<MouseButton>(i));
        if (current.Held(btn) && !previous.Held(btn))
        {
            return btn;
        }
    }
    for (int i = 0; i < static_cast<int>(GamepadButton::Count); ++i)
    {
        const InputButton btn(static_cast<GamepadButton>(i));
        if (current.Held(btn) && !previous.Held(btn))
        {
            return btn;
        }
    }
    return std::nullopt;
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

bool InputState::HasAction(const char* name) const
{
    if (name == nullptr)
    {
        return false;
    }
    const auto it = actions.find(name);
    return it != actions.end() && !it->second.empty();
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

std::string Input::ButtonToString(InputButton button)
{
    if (button.device == InputButton::Device::Keyboard && button.index >= 0 &&
        button.index < static_cast<int>(Key::Count))
    {
        return std::string("Key.") + kKeyNames[button.index];
    }
    if (button.device == InputButton::Device::Mouse && button.index >= 0 &&
        button.index < static_cast<int>(MouseButton::Count))
    {
        return std::string("Mouse.") + kMouseNames[button.index];
    }
    if (button.device == InputButton::Device::Gamepad && button.index >= 0 &&
        button.index < static_cast<int>(GamepadButton::Count))
    {
        return std::string("Gamepad.") + kGamepadNames[button.index];
    }
    return {};
}

std::optional<InputButton> Input::ParseButton(const std::string& token)
{
    const std::string norm = LowerTrimmed(token);
    if (norm.empty())
    {
        return std::nullopt;
    }

    const std::size_t dot = norm.find('.');
    const std::string prefix = (dot == std::string::npos) ? std::string("key") : norm.substr(0, dot);
    const std::string name = (dot == std::string::npos) ? norm : norm.substr(dot + 1);

    if (prefix == "key")
    {
        for (int i = 0; i < static_cast<int>(Key::Count); ++i)
        {
            if (LowerTrimmed(kKeyNames[i]) == name)
            {
                return InputButton(static_cast<Key>(i));
            }
        }
    }
    else if (prefix == "mouse")
    {
        for (int i = 0; i < static_cast<int>(MouseButton::Count); ++i)
        {
            if (LowerTrimmed(kMouseNames[i]) == name)
            {
                return InputButton(static_cast<MouseButton>(i));
            }
        }
    }
    else if (prefix == "gamepad")
    {
        for (int i = 0; i < static_cast<int>(GamepadButton::Count); ++i)
        {
            if (LowerTrimmed(kGamepadNames[i]) == name)
            {
                return InputButton(static_cast<GamepadButton>(i));
            }
        }
    }
    return std::nullopt;
}

bool Input::BindActionFromString(const char* name, const std::string& bindingSpec)
{
    return (activeInput != nullptr) && activeInput->BindActionFromString(name, bindingSpec);
}

std::string Input::GetActionBindingString(const char* name)
{
    return (activeInput != nullptr) ? activeInput->GetActionBindingString(name) : std::string();
}

void Input::RebindAction(const char* name, InputButton primaryButton)
{
    if (activeInput == nullptr || name == nullptr || name[0] == '\0')
    {
        return;
    }
    const std::string existing = activeInput->GetActionBindingString(name);
    std::vector<InputButton> updated;
    updated.push_back(primaryButton);

    // Preserve secondary bindings from other device categories (e.g. keep Gamepad when rebinding Keyboard)
    std::size_t start = 0;
    while (!existing.empty() && start <= existing.size())
    {
        const std::size_t comma = existing.find(',', start);
        const std::string tok = (comma == std::string::npos)
            ? existing.substr(start)
            : existing.substr(start, comma - start);
        const std::optional<InputButton> prev = ParseButton(tok);
        if (prev.has_value() && prev->device != primaryButton.device)
        {
            updated.push_back(*prev);
        }
        if (comma == std::string::npos)
        {
            break;
        }
        start = comma + 1;
    }
    activeInput->BindAction(name, updated);
}

std::optional<InputButton> Input::DetectAnyPressedButton()
{
    return (activeInput != nullptr) ? activeInput->DetectAnyPressedButton() : std::nullopt;
}

std::map<std::string, std::string> Input::ExportBindings()
{
    return (activeInput != nullptr) ? activeInput->ExportBindings() : std::map<std::string, std::string>{};
}

void Input::ApplyBindings(const std::map<std::string, std::string>& bindings)
{
    if (activeInput != nullptr)
    {
        activeInput->ApplyBindings(bindings);
    }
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
