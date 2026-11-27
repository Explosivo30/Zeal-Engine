#include "ViewportInput.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <algorithm>
#include <iterator>

namespace {
constexpr ImGuiKey keyboardMap[] = {
    ImGuiKey_A, ImGuiKey_B, ImGuiKey_C, ImGuiKey_D, ImGuiKey_E, ImGuiKey_F, ImGuiKey_G,
    ImGuiKey_H, ImGuiKey_I, ImGuiKey_J, ImGuiKey_K, ImGuiKey_L, ImGuiKey_M, ImGuiKey_N,
    ImGuiKey_O, ImGuiKey_P, ImGuiKey_Q, ImGuiKey_R, ImGuiKey_S, ImGuiKey_T, ImGuiKey_U,
    ImGuiKey_V, ImGuiKey_W, ImGuiKey_X, ImGuiKey_Y, ImGuiKey_Z,
    ImGuiKey_0, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4,
    ImGuiKey_5, ImGuiKey_6, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9,
    ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
    ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_Escape, ImGuiKey_Tab, ImGuiKey_Backspace,
    ImGuiKey_LeftShift, ImGuiKey_RightShift, ImGuiKey_LeftCtrl, ImGuiKey_RightCtrl,
    ImGuiKey_LeftAlt, ImGuiKey_RightAlt
};
static_assert(std::size(keyboardMap) == static_cast<std::size_t>(Key::Count));

constexpr int gamepadMap[] = {
    GLFW_GAMEPAD_BUTTON_A,
    GLFW_GAMEPAD_BUTTON_B,
    GLFW_GAMEPAD_BUTTON_X,
    GLFW_GAMEPAD_BUTTON_Y,
    GLFW_GAMEPAD_BUTTON_LEFT_BUMPER,
    GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER,
    GLFW_GAMEPAD_BUTTON_BACK,
    GLFW_GAMEPAD_BUTTON_START,
    GLFW_GAMEPAD_BUTTON_GUIDE,
    GLFW_GAMEPAD_BUTTON_LEFT_THUMB,
    GLFW_GAMEPAD_BUTTON_RIGHT_THUMB,
    GLFW_GAMEPAD_BUTTON_DPAD_UP,
    GLFW_GAMEPAD_BUTTON_DPAD_RIGHT,
    GLFW_GAMEPAD_BUTTON_DPAD_DOWN,
    GLFW_GAMEPAD_BUTTON_DPAD_LEFT
};
static_assert(std::size(gamepadMap) == static_cast<std::size_t>(GamepadButton::Count));

Vector2 ReadStick(float x, float y)
{
    const Vector2 stick(x, -y);
    constexpr float deadZone = 0.2f;
    const float magnitude = stick.Magnitude();
    if (magnitude <= deadZone) return {};
    const float strength = (std::min(magnitude, 1.f) - deadZone) / (1.f - deadZone);
    return stick * (strength / magnitude);
}
}

InputSample ReadViewportInput(bool includeMouse)
{
    InputSample sample;
    for (std::size_t i = 0; i < sample.keys.size(); ++i) {
        sample.keys[i] = ImGui::IsKeyDown(keyboardMap[i]);
    }
    if (includeMouse) {
        for (std::size_t i = 0; i < sample.mouse.size(); ++i) {
            sample.mouse[i] = ImGui::IsMouseDown(static_cast<int>(i));
        }
        const ImGuiIO& io = ImGui::GetIO();
        sample.mouseDelta = {io.MouseDelta.x, io.MouseDelta.y};
        sample.mouseScroll = {io.MouseWheelH, io.MouseWheel};
    }

    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id) {
        GLFWgamepadstate state{};
        if (!glfwGetGamepadState(id, &state)) continue;

        sample.hasGamepad = true;
        for (std::size_t i = 0; i < sample.gamepad.size(); ++i) {
            sample.gamepad[i] = state.buttons[gamepadMap[i]] == GLFW_PRESS;
        }

        sample.leftStick = ReadStick(state.axes[GLFW_GAMEPAD_AXIS_LEFT_X], state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y]);
        sample.rightStick = ReadStick(state.axes[GLFW_GAMEPAD_AXIS_RIGHT_X], state.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y]);
        sample.leftTrigger = (state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] + 1.f) * .5f;
        sample.rightTrigger = (state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] + 1.f) * .5f;
        break;
    }

    return sample;
}
