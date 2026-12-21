#include "ViewportInput.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <iterator>

namespace {

    // Active reader receiving GLFW scroll events for the current editor/player session.
    GlfwInputReader* g_activeScrollReader = nullptr;

    constexpr int keyboardMap[] = {
        GLFW_KEY_A, GLFW_KEY_B, GLFW_KEY_C, GLFW_KEY_D, GLFW_KEY_E, GLFW_KEY_F, GLFW_KEY_G,
        GLFW_KEY_H, GLFW_KEY_I, GLFW_KEY_J, GLFW_KEY_K, GLFW_KEY_L, GLFW_KEY_M, GLFW_KEY_N,
        GLFW_KEY_O, GLFW_KEY_P, GLFW_KEY_Q, GLFW_KEY_R, GLFW_KEY_S, GLFW_KEY_T, GLFW_KEY_U,
        GLFW_KEY_V, GLFW_KEY_W, GLFW_KEY_X, GLFW_KEY_Y, GLFW_KEY_Z,
        GLFW_KEY_0, GLFW_KEY_1, GLFW_KEY_2, GLFW_KEY_3, GLFW_KEY_4,
        GLFW_KEY_5, GLFW_KEY_6, GLFW_KEY_7, GLFW_KEY_8, GLFW_KEY_9,
        GLFW_KEY_UP, GLFW_KEY_DOWN, GLFW_KEY_LEFT, GLFW_KEY_RIGHT,
        GLFW_KEY_SPACE, GLFW_KEY_ENTER, GLFW_KEY_ESCAPE, GLFW_KEY_TAB, GLFW_KEY_BACKSPACE,
        GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT, GLFW_KEY_LEFT_CONTROL, GLFW_KEY_RIGHT_CONTROL,
        GLFW_KEY_LEFT_ALT, GLFW_KEY_RIGHT_ALT,
        GLFW_KEY_F1, GLFW_KEY_F2, GLFW_KEY_F3, GLFW_KEY_F4, GLFW_KEY_F5, GLFW_KEY_F6,
        GLFW_KEY_F7, GLFW_KEY_F8, GLFW_KEY_F9, GLFW_KEY_F10, GLFW_KEY_F11, GLFW_KEY_F12,
        GLFW_KEY_INSERT, GLFW_KEY_DELETE, GLFW_KEY_HOME, GLFW_KEY_END, GLFW_KEY_PAGE_UP, GLFW_KEY_PAGE_DOWN,
        GLFW_KEY_MINUS, GLFW_KEY_EQUAL, GLFW_KEY_LEFT_BRACKET, GLFW_KEY_RIGHT_BRACKET, GLFW_KEY_BACKSLASH,
        GLFW_KEY_SEMICOLON, GLFW_KEY_APOSTROPHE, GLFW_KEY_GRAVE_ACCENT, GLFW_KEY_COMMA, GLFW_KEY_PERIOD,
        GLFW_KEY_SLASH, GLFW_KEY_CAPS_LOCK
    };
    static_assert(std::size(keyboardMap) == static_cast<std::size_t>(Key::Count));

    constexpr int mouseMap[] = {
        GLFW_MOUSE_BUTTON_LEFT,
        GLFW_MOUSE_BUTTON_RIGHT,
        GLFW_MOUSE_BUTTON_MIDDLE,
        GLFW_MOUSE_BUTTON_4,
        GLFW_MOUSE_BUTTON_5
    };
    static_assert(std::size(mouseMap) == static_cast<std::size_t>(MouseButton::Count));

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
        if (magnitude <= deadZone)
        {
            return {};
        }
        const float strength = (std::min(magnitude, 1.0f) - deadZone) / (1.0f - deadZone);
        return stick * (strength / magnitude);
    }

} // namespace

GlfwInputReader::~GlfwInputReader()
{
    Detach();
}

void GlfwInputReader::Attach(GLFWwindow* targetWindow)
{
    if (window == targetWindow)
    {
        return;
    }

    // Detach any previous reader before installing a new callback on the same window.
    if (g_activeScrollReader != nullptr && g_activeScrollReader != this)
    {
        g_activeScrollReader->Detach();
    }
    Detach();

    window = targetWindow;
    ResetMouse();
    pendingScroll = {};

    if (window != nullptr)
    {
        g_activeScrollReader = this;
        previousScrollCallback = glfwSetScrollCallback(window, &GlfwInputReader::HandleScroll);
    }
}

void GlfwInputReader::Detach()
{
    if (window != nullptr && g_activeScrollReader == this)
    {
        glfwSetScrollCallback(window, previousScrollCallback);
        g_activeScrollReader = nullptr;
    }
    window = nullptr;
    previousScrollCallback = nullptr;
    ResetMouse();
    pendingScroll = {};
}

void GlfwInputReader::ResetMouse()
{
    hasLastMouse = false;
    lastMouseX = 0.0;
    lastMouseY = 0.0;
    pendingScroll = {};
}

void GlfwInputReader::HandleScroll(GLFWwindow* targetWindow, double xOffset, double yOffset)
{
    GlfwInputReader* reader = g_activeScrollReader;
    if (reader != nullptr && reader->window == targetWindow)
    {
        reader->pendingScroll.x += static_cast<float>(xOffset);
        reader->pendingScroll.y += static_cast<float>(yOffset);

        // Chain the previous callback (e.g. ImGui) so editor panels keep scrolling.
        if (reader->previousScrollCallback != nullptr)
        {
            reader->previousScrollCallback(targetWindow, xOffset, yOffset);
        }
    }
}

InputSample GlfwInputReader::Sample(bool includeMouse, Vector2 viewportOrigin)
{
    InputSample sample;

    // Always consume accumulated scroll so old UI wheel events never leak into Play later.
    const Vector2 scrollThisFrame = pendingScroll;
    pendingScroll = {};

    if (window != nullptr)
    {
        for (std::size_t i = 0; i < sample.keys.size(); i++)
        {
            sample.keys[i] = glfwGetKey(window, keyboardMap[i]) == GLFW_PRESS;
        }

        if (includeMouse)
        {
            for (std::size_t i = 0; i < sample.mouse.size(); i++)
            {
                sample.mouse[i] = glfwGetMouseButton(window, mouseMap[i]) == GLFW_PRESS;
            }

            double cursorX = 0.0;
            double cursorY = 0.0;
            glfwGetCursorPos(window, &cursorX, &cursorY);

            sample.mousePosition = Vector2(
                static_cast<float>(cursorX) - viewportOrigin.x,
                static_cast<float>(cursorY) - viewportOrigin.y
            );

            if (hasLastMouse)
            {
                sample.mouseDelta = Vector2(
                    static_cast<float>(cursorX - lastMouseX),
                    static_cast<float>(cursorY - lastMouseY)
                );
            }
            lastMouseX = cursorX;
            lastMouseY = cursorY;
            hasLastMouse = true;
            sample.mouseScroll = scrollThisFrame;
        }
        else
        {
            ResetMouse();
        }
    }

    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; id++)
    {
        GLFWgamepadstate state{};
        if (!glfwGetGamepadState(id, &state))
        {
            continue;
        }

        sample.hasGamepad = true;
        for (std::size_t i = 0; i < sample.gamepad.size(); i++)
        {
            sample.gamepad[i] = state.buttons[gamepadMap[i]] == GLFW_PRESS;
        }

        sample.leftStick = ReadStick(state.axes[GLFW_GAMEPAD_AXIS_LEFT_X], state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y]);
        sample.rightStick = ReadStick(state.axes[GLFW_GAMEPAD_AXIS_RIGHT_X], state.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y]);
        sample.leftTrigger = std::clamp((state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] + 1.0f) * 0.5f, 0.0f, 1.0f);
        sample.rightTrigger = std::clamp((state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] + 1.0f) * 0.5f, 0.0f, 1.0f);
        break;
    }

    return sample;
}