# GameUI y UISystem

**Headers:** `#include "UISystem.h"`, `#include "UIComponents.h"` · **Módulo:** `EngineRuntimeZeal`

Fachada de scripts (`GameUI::`) para leer interacciones de widgets y actualizar elementos HUD/menú durante Play y en `ZealPlayer`.

## Consultas de Interacción y Foco (`GameUI::`)

| Firma | Descripción |
| --- | --- |
| `bool GameUI::WasClicked(uint32_t objectId)` | Devuelve `true` en el frame en que se pulsa o activa un `UIButtonComponent`. |
| `bool GameUI::ValueChanged(uint32_t objectId)` | Devuelve `true` en el frame en que cambia el valor de un `UISliderComponent` o `UIToggleComponent`. |
| `bool GameUI::IsHovered(uint32_t objectId)` | Devuelve `true` mientras el puntero está sobre `objectId`. |
| `bool GameUI::WantsMouseCapture()` | Devuelve `true` cuando un canvas (`blocksGameplayInput`) o widget interactivo captura el puntero. |
| `bool GameUI::WasActionTriggered(const std::string& actionId)` | Devuelve `true` si cualquier botón con ese `actionId` se disparó este frame. |
| `void GameUI::SetFocused(uint32_t objectId)` / `uint32_t GetFocused()` | Establece o consulta el widget enfocado para navegación con teclado/mando. |

## Valores y Apariencia de Widgets (`GameUI::`)

| Firma | Descripción |
| --- | --- |
| `void GameUI::SetText(uint32_t objectId, const std::string& text)` / `std::string GetText(uint32_t objectId)` | Modifica o lee `UITextComponent::text`. |
| `void GameUI::SetImageColor(uint32_t objectId, const glm::vec4& color)` | Modifica `UIImageComponent::color`. |
| `void GameUI::SetFillAmount(uint32_t objectId, float amount)` | Ajusta `UIImageComponent::fillAmount` (`0.0` a `1.0`) para barras de progreso o vida. |
| `float GameUI::GetSliderValue(uint32_t objectId)` / `SetSliderValue(uint32_t objectId, float value)` | Lee o actualiza `UISliderComponent::value`. |
| `bool GameUI::GetToggleValue(uint32_t objectId)` / `SetToggleValue(uint32_t objectId, bool isOn)` | Lee o actualiza `UIToggleComponent::isOn`. |
| `void GameUI::SetInteractable(uint32_t objectId, bool interactable)` / `IsInteractable(uint32_t objectId)` | Habilita o deshabilita la interacción en botones, sliders y toggles. |

## Visibilidad y Layout `RectTransform` (`GameUI::`)

| Firma | Descripción |
| --- | --- |
| `void GameUI::SetCanvasVisible(uint32_t canvasId, bool visible)` | Muestra u oculta un `UICanvasComponent` completo. |
| `void GameUI::SetVisible(uint32_t objectId, bool visible)` / `IsVisible(uint32_t objectId)` | Muestra u oculta cualquier elemento UI. |
| `void GameUI::SetPosition(uint32_t objectId, const glm::vec2& anchoredPosition)` / `GetPosition(uint32_t objectId)` | Ajusta o lee `RectTransformComponent::anchoredPosition`. |
| `void GameUI::SetSize(uint32_t objectId, const glm::vec2& sizeDelta)` / `GetSize(uint32_t objectId)` | Ajusta o lee `RectTransformComponent::sizeDelta`. |
| `void GameUI::SetAnchors(uint32_t objectId, const glm::vec2& anchorMin, const glm::vec2& anchorMax)` | Actualiza las esquinas de anclaje normalizadas `(0..1)`. |
| `void GameUI::SetPivot(uint32_t objectId, const glm::vec2& pivot)` | Actualiza el pivote normalizado del elemento. |

## Ejemplo: Slider de Volumen en Menú de Opciones

```cpp
if (GameUI::ValueChanged(musicSlider.id)) {
    GameSettings s = SaveSystem::ActiveSettings();
    s.musicVolume = GameUI::GetSliderValue(musicSlider.id);
    SaveSystem::ApplySettings(s);
    SaveSystem::SaveSettings(s);
}
```
