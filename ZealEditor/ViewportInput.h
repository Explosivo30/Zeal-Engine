#pragma once

#include "InputState.h"

struct GLFWwindow;

// Pure GLFW input reader (no ImGui dependency) reusable ZealEditor and ZealPlayer.
class GlfwInputReader
{
public:
    using ScrollCallbackFn = void(*)(GLFWwindow*, double, double);

    ~GlfwInputReader();

    // Installs the GLFW scroll callback while chaining any previous callback examp ImGui.
    void Attach(GLFWwindow* targetWindow);
    void Detach();

    // Clears cached mouse coordinates so the next frame does not produce a delta spike.
    void ResetMouse();

    // Reads keyboard, mouse, scroll, and gamepad directly from GLFW.
    InputSample Sample(bool includeMouse, Vector2 viewportOrigin = {});

private:
    static void HandleScroll(GLFWwindow* window, double xOffset, double yOffset);

    GLFWwindow* window = nullptr;
    ScrollCallbackFn previousScrollCallback = nullptr;
    bool hasLastMouse = false;
    double lastMouseX = 0.0;
    double lastMouseY = 0.0;
    Vector2 pendingScroll;
};