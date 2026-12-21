#pragma once

#include "Input.h"
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <unordered_map>

struct InputSample 
{
    std::array<bool, static_cast<std::size_t>(Key::Count)> keys{};
    std::array<bool, static_cast<std::size_t>(MouseButton::Count)> mouse{};
    std::array<bool, static_cast<std::size_t>(GamepadButton::Count)> gamepad{};
    Vector2 mouseDelta;
    Vector2 mouseScroll;
    Vector2 mousePosition;
    Vector2 leftStick;
    Vector2 rightStick;
    float leftTrigger = 0.f;
    float rightTrigger = 0.f;
    bool hasGamepad = false;

   
   ENGINE_API bool Held(InputButton button) const;
};

class InputState 
{
public:
    ENGINE_API void Advance(const InputSample& sample);
    ENGINE_API void Reset();


    //Cursor lock state requested by gameplay scripts
    ENGINE_API void SetCursorLocked(bool locked);
    ENGINE_API bool IsCursorLocked()const;

    //Action Binding sotred per InputState 
    ENGINE_API void BindAction(const char* name, std::initializer_list<InputButton> bindings);
    ENGINE_API void BindAction(const char* name, const std::vector<InputButton>& bindings);
    ENGINE_API bool BindActionFromString(const char* name, const std::string& bindingSpec);
    ENGINE_API std::string GetActionBindingString(const char* name) const;
    ENGINE_API std::map<std::string, std::string> ExportBindings() const;
    ENGINE_API void ApplyBindings(const std::map<std::string, std::string>& bindings);
    ENGINE_API std::optional<InputButton> DetectAnyPressedButton() const;
    ENGINE_API void ClearAction(const char* name);
    ENGINE_API void ClearAllActions();
    ENGINE_API bool HasAction(const char* name) const;
    ENGINE_API bool IsActionHeld(const InputSample& sample, const char* name) const;


    const InputSample& Current() const { return current; }
    const InputSample& Previous() const { return previous; }

private:
    InputSample current;
    InputSample previous;
    bool ready = false;

    bool cursorLocked = false;
    std::unordered_map<std::string, std::vector<InputButton>> actions;
};

class ScopedScriptInput 
{
public:
    ENGINE_API explicit ScopedScriptInput(InputState& state);
    ENGINE_API ~ScopedScriptInput();
    ScopedScriptInput(const ScopedScriptInput&) = delete;
    ScopedScriptInput& operator=(const ScopedScriptInput&) = delete;

private:
    InputState* previous;
};
