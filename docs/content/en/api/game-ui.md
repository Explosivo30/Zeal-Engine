# GameUI & UISystem

**Headers:** `#include "UISystem.h"`, `#include "UIComponents.h"` · **Module:** `EngineRuntimeZeal`

Runtime UI script facade (`GameUI::`) for reading widget interactions and updating HUD/menu visuals during Play Mode and in `ZealPlayer`.

## Interaction & Input Queries (`GameUI::`)

| Signature | Description |
| --- | --- |
| `bool GameUI::WasClicked(uint32_t objectId)` | Returns `true` on the frame a `UIButtonComponent` was clicked or submitted. |
| `bool GameUI::ValueChanged(uint32_t objectId)` | Returns `true` on the frame a `UISliderComponent` or `UIToggleComponent` changed value. |
| `bool GameUI::IsHovered(uint32_t objectId)` | Returns `true` while the pointer hovers over `objectId`. |
| `bool GameUI::WantsMouseCapture()` | Returns `true` when pointer input is captured by a UI canvas (`blocksGameplayInput`) or interactive widget. |
| `bool GameUI::WasActionTriggered(const std::string& actionId)` | Returns `true` if any button with matching `UIButtonComponent::actionId` was triggered this frame. |
| `void GameUI::SetFocused(uint32_t objectId)` / `uint32_t GetFocused()` | Sets or queries the currently focused interactive widget for keyboard/gamepad navigation. |

## Widget Values & Appearance (`GameUI::`)

| Signature | Description |
| --- | --- |
| `void GameUI::SetText(uint32_t objectId, const std::string& text)` / `std::string GetText(uint32_t objectId)` | Sets or reads `UITextComponent::text`. |
| `void GameUI::SetImageColor(uint32_t objectId, const glm::vec4& color)` | Sets `UIImageComponent::color`. |
| `void GameUI::SetFillAmount(uint32_t objectId, float amount)` | Sets `UIImageComponent::fillAmount` (`0.0` to `1.0`) for horizontal/vertical progress bars. |
| `float GameUI::GetSliderValue(uint32_t objectId)` / `SetSliderValue(uint32_t objectId, float value)` | Reads or updates `UISliderComponent::value`. |
| `bool GameUI::GetToggleValue(uint32_t objectId)` / `SetToggleValue(uint32_t objectId, bool isOn)` | Reads or updates `UIToggleComponent::isOn`. |
| `void GameUI::SetInteractable(uint32_t objectId, bool interactable)` / `IsInteractable(uint32_t objectId)` | Enables or disables user interaction on buttons, sliders, and toggles. |

## Visibility & `RectTransform` Layout (`GameUI::`)

| Signature | Description |
| --- | --- |
| `void GameUI::SetCanvasVisible(uint32_t canvasId, bool visible)` | Shows or hides an entire `UICanvasComponent` root. |
| `void GameUI::SetVisible(uint32_t objectId, bool visible)` / `IsVisible(uint32_t objectId)` | Shows or hides any UI element. |
| `void GameUI::SetPosition(uint32_t objectId, const glm::vec2& anchoredPosition)` / `GetPosition(uint32_t objectId)` | Sets or gets `RectTransformComponent::anchoredPosition`. |
| `void GameUI::SetSize(uint32_t objectId, const glm::vec2& sizeDelta)` / `GetSize(uint32_t objectId)` | Sets or gets `RectTransformComponent::sizeDelta`. |
| `void GameUI::SetAnchors(uint32_t objectId, const glm::vec2& anchorMin, const glm::vec2& anchorMax)` | Updates normalized anchor corners `(0..1)`. |
| `void GameUI::SetPivot(uint32_t objectId, const glm::vec2& pivot)` | Updates normalized element pivot. |

## Example: Settings Menu Slider

```cpp
if (GameUI::ValueChanged(musicSlider.id)) {
    GameSettings s = SaveSystem::ActiveSettings();
    s.musicVolume = GameUI::GetSliderValue(musicSlider.id);
    SaveSystem::ApplySettings(s);
    SaveSystem::SaveSettings(s);
}
```
