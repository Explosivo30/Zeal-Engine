#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"
#include "UIComponents.h"

#include <glm.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Scene;

struct UIRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    bool Contains(float px, float py) const {
        return px >= x && px <= (x + width) && py >= y && py <= (y + height);
    }
};

struct UIInputState {
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    bool pointerValid = false;
    bool mouseDown = false;
    bool mousePressed = false;
    bool mouseReleased = false;
    bool navPrev = false;
    bool navNext = false;
    bool navLeft = false;
    bool navRight = false;
    bool navSubmit = false;
};

// Render-agnostic 2D UI draw command consumed by UIRenderer
struct UIDrawCommand {
    UIRect rect;
    glm::vec4 color{1.0f};
    glm::vec4 borderColor{0.0f};
    float cornerRadius = 0.0f;
    float borderWidth = 0.0f;
    std::string texture;
    glm::vec4 uvRect{0.0f, 0.0f, 1.0f, 1.0f};
    bool isText = false;
    std::string text;
    std::string fontAsset;
    float fontSize = ZealConstants::UIDrawCommand::DefaultFontSize;
    UITextAlign alignment = UITextAlign::Center;
    bool wordWrap = false;
};

struct UILayoutEntry {
    std::uint32_t objectId = 0;
    std::uint32_t canvasId = 0;
    UIRect rect;
    UIRect parentRect;
    float canvasScale = 1.0f;
};

// Evaluates Canvas hierarchies, RectTransform layout, pointer/keyboard interaction, and draw commands
class UISystem {
public:
    ENGINE_API void Update(Scene& scene,
                           float viewportWidth,
                           float viewportHeight,
                           const UIInputState& input,
                           bool interactive = true);
    ENGINE_API void Clear();

    const std::vector<UIDrawCommand>& DrawList() const { return drawCommands; }
    const std::vector<UILayoutEntry>& LayoutOrder() const { return layoutOrder; }
    ENGINE_API std::optional<UIRect> GetScreenRect(std::uint32_t objectId) const;
    ENGINE_API std::optional<UILayoutEntry> GetLayoutEntry(std::uint32_t objectId) const;
    ENGINE_API std::uint32_t PickTopmost(float px, float py) const;

    ENGINE_API bool WasClicked(std::uint32_t objectId) const;
    ENGINE_API bool ValueChanged(std::uint32_t objectId) const;
    ENGINE_API bool IsHovered(std::uint32_t objectId) const;
    ENGINE_API bool WantsMouseCapture() const { return wantsMouseCapture; }
    ENGINE_API std::uint32_t FocusedId() const { return focusedId; }
    ENGINE_API void SetFocused(std::uint32_t objectId);
    const std::vector<std::string>& TriggeredActions() const { return triggeredActions; }

private:
    std::vector<UIDrawCommand> drawCommands;
    std::vector<UILayoutEntry> layoutOrder;
    std::unordered_map<std::uint32_t, UIRect> screenRects;
    std::unordered_set<std::uint32_t> clickedIds;
    std::unordered_set<std::uint32_t> changedIds;
    std::vector<std::string> triggeredActions;
    std::uint32_t hoveredId = 0;
    std::uint32_t pressedId = 0;
    std::uint32_t draggingSliderId = 0;
    std::uint32_t focusedId = 0;
    bool wantsMouseCapture = false;
};

// Runtime script facade for Unity-style UI manipulation during Play and standalone runtime
namespace GameUI {
    ENGINE_API void Bind(UISystem* system, Scene* scene);
    ENGINE_API void Unbind();

    ENGINE_API bool WasClicked(std::uint32_t objectId);
    ENGINE_API bool ValueChanged(std::uint32_t objectId);
    ENGINE_API bool IsHovered(std::uint32_t objectId);
    ENGINE_API bool WantsMouseCapture();
    ENGINE_API bool WasActionTriggered(const std::string& actionId);

    ENGINE_API void SetText(std::uint32_t objectId, const std::string& text);
    ENGINE_API std::string GetText(std::uint32_t objectId);

    ENGINE_API void SetImageColor(std::uint32_t objectId, const glm::vec4& color);
    ENGINE_API void SetFillAmount(std::uint32_t objectId, float amount);

    ENGINE_API float GetSliderValue(std::uint32_t objectId);
    ENGINE_API void SetSliderValue(std::uint32_t objectId, float value);

    ENGINE_API bool GetToggleValue(std::uint32_t objectId);
    ENGINE_API void SetToggleValue(std::uint32_t objectId, bool isOn);

    ENGINE_API void SetCanvasVisible(std::uint32_t canvasId, bool visible);
    ENGINE_API void SetVisible(std::uint32_t objectId, bool visible);
    ENGINE_API bool IsVisible(std::uint32_t objectId);

    ENGINE_API void SetPosition(std::uint32_t objectId, const glm::vec2& anchoredPosition);
    ENGINE_API glm::vec2 GetPosition(std::uint32_t objectId);
    ENGINE_API void SetSize(std::uint32_t objectId, const glm::vec2& sizeDelta);
    ENGINE_API glm::vec2 GetSize(std::uint32_t objectId);
    ENGINE_API void SetAnchors(std::uint32_t objectId, const glm::vec2& anchorMin, const glm::vec2& anchorMax);
    ENGINE_API void SetPivot(std::uint32_t objectId, const glm::vec2& pivot);

    ENGINE_API void SetInteractable(std::uint32_t objectId, bool interactable);
    ENGINE_API bool IsInteractable(std::uint32_t objectId);
    ENGINE_API void SetFocused(std::uint32_t objectId);
    ENGINE_API std::uint32_t GetFocused();
}
