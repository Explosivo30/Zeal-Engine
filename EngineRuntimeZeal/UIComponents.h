#pragma once

#include "ZealConstants.h"
#include <glm.hpp>

#include <cstdint>
#include <string>

enum class UICanvasScaleMode {
    ConstantPixelSize = 0,
    ScaleWithScreenSize = 1
};

enum class UITextAlign {
    Left = 0,
    Center = 1,
    Right = 2
};

enum class UIFillMethod {
    None = 0,
    Horizontal = 1,
    Vertical = 2
};

// Root container for screen-space UI elements inside a Scene
struct UICanvasComponent {
    bool enabled = true;
    UICanvasScaleMode scaleMode = UICanvasScaleMode::ScaleWithScreenSize;
    glm::vec2 referenceResolution{ZealConstants::Display::FullHdWidth, ZealConstants::Display::FullHdHeight};
    float matchWidthOrHeight = ZealConstants::UICanvas::DefaultMatchWidthOrHeight;
    int sortOrder = 0;
    bool blocksGameplayInput = false;
};

// 2D anchored layout transform matching Unity RectTransform semantics (top-left origin)
struct RectTransformComponent {
    bool enabled = true;
    glm::vec2 anchorMin{0.5f, 0.5f};
    glm::vec2 anchorMax{0.5f, 0.5f};
    glm::vec2 pivot{0.5f, 0.5f};
    glm::vec2 anchoredPosition{0.0f, 0.0f};
    glm::vec2 sizeDelta{200.0f, 50.0f};
};

// Draws a colored, textured, rounded, or partially filled 2D panel/bar
struct UIImageComponent {
    bool enabled = true;
    std::string texture;
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float cornerRadius = 0.0f;
    float borderWidth = 0.0f;
    glm::vec4 borderColor{1.0f, 1.0f, 1.0f, 0.0f};
    UIFillMethod fillMethod = UIFillMethod::None;
    float fillAmount = 1.0f;
    bool raycastTarget = true;
};

// Draws 2D UI text inside the object's RectTransform bounds
struct UITextComponent {
    bool enabled = true;
    std::string text = "New Text";
    std::string fontAsset;
    float fontSize = ZealConstants::UIText::DefaultFontSize;
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    UITextAlign alignment = UITextAlign::Center;
    bool wordWrap = false;
};

// Interactive clickable button with hover/press visual states
struct UIButtonComponent {
    bool enabled = true;
    bool interactable = true;
    glm::vec4 normalColor{0.18f, 0.22f, 0.28f, 0.95f};
    glm::vec4 hoverColor{0.26f, 0.34f, 0.45f, 1.0f};
    glm::vec4 pressedColor{0.14f, 0.52f, 0.88f, 1.0f};
    glm::vec4 disabledColor{0.14f, 0.15f, 0.18f, 0.60f};
    std::string actionId;
};

// Interactive horizontal slider optionally bound to a GameSettings key
struct UISliderComponent {
    bool enabled = true;
    bool interactable = true;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float value = ZealConstants::UISlider::DefaultValue;
    bool wholeNumbers = false;
    glm::vec4 trackColor{0.14f, 0.16f, 0.22f, 0.95f};
    glm::vec4 fillColor{0.20f, 0.62f, 0.96f, 1.0f};
    glm::vec4 handleColor{0.94f, 0.96f, 1.0f, 1.0f};
    std::string settingKey;
};

// Interactive checkbox toggle optionally bound to a GameSettings key
struct UIToggleComponent {
    bool enabled = true;
    bool interactable = true;
    bool isOn = false;
    glm::vec4 offColor{0.16f, 0.18f, 0.24f, 0.95f};
    glm::vec4 onColor{0.20f, 0.68f, 0.44f, 1.0f};
    glm::vec4 checkColor{0.96f, 0.98f, 1.0f, 1.0f};
    std::string settingKey;
};
