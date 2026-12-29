# Runtime UI System

Zeal-Engine includes a Unity-style screen-space 2D UI system (`UIComponents.h`, `UISystem.h`, `UIRenderer.h`, `UIFont.h`) that renders inside both **Play Mode** and standalone **ZealPlayer** builds without depending on Dear ImGui.

## Canvas & RectTransform Layout

1. **`UICanvasComponent`** (root container):
   - `scaleMode`: `ConstantPixelSize` or `ScaleWithScreenSize` (scales relative to `referenceResolution`, default `1920×1080`, blended by `matchWidthOrHeight`).
   - `sortOrder`: Controls draw order when multiple canvases coexist.
   - `blocksGameplayInput`: When `true`, signals `GameUI::WantsMouseCapture()` to block gameplay camera/fire input while interacting with menus.
2. **`RectTransformComponent`** (2D layout on child UI objects):
   - `anchorMin` / `anchorMax`: Normalized `(0..1)` parent anchor corners (top-left origin).
   - `pivot`: Normalized pivot point inside the element.
   - `anchoredPosition`: Pixel offset relative to anchors.
   - `sizeDelta`: Explicit width/height (or inset delta when stretched across anchors).

## UI Widget Components

| Component | Capabilities |
| --- | --- |
| `UIImageComponent` | Textured or solid panels, `cornerRadius`, `borderWidth`/`borderColor`, `raycastTarget`, and radial/bar fill (`UIFillMethod::Horizontal` or `Vertical` via `fillAmount` for health/progress bars). |
| `UITextComponent` | Custom `fontAsset` (`.ttf` via `UIFont`), `fontSize`, `color`, `alignment` (`Left`, `Center`, `Right`), and `wordWrap`. |
| `UIButtonComponent` | Interactive states (`normalColor`, `hoverColor`, `pressedColor`, `disabledColor`), `interactable`, and optional string `actionId` queried via `GameUI::WasActionTriggered()`. |
| `UISliderComponent` | Horizontal slider (`minValue`, `maxValue`, `value`, `wholeNumbers`) with optional automatic `settingKey` binding to `GameSettings`. |
| `UIToggleComponent` | Checkbox toggle (`isOn`, `onColor`, `offColor`, `checkColor`) with optional `settingKey` binding. |

## Keyboard & Gamepad UI Navigation

`UISystem::Update()` accepts `UIInputState` including `navPrev`, `navNext`, `navLeft`, `navRight`, and `navSubmit`, tracking keyboard/controller focus (`GameUI::SetFocused()` / `GameUI::GetFocused()`) alongside mouse hover and click states.

## Controlling UI from C++ (`GameUI::`)

```cpp
#include "Component.h"
#include "UISystem.h"
#include "SceneManager.h"

namespace {
class MainMenuController : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("playBtn", "Play Button", playButton);
        fields.Object("hpBar", "Health Fill Image", hpBar);
        fields.Object("titleText", "Title Label", titleLabel);
    }

    void Update(float) override {
        if (GameUI::WasClicked(playButton.id) || GameUI::WasActionTriggered("start_game")) {
            SceneManager::LoadScene("Level1");
        }
        GameUI::SetFillAmount(hpBar.id, currentHealth / 100.0f);
        GameUI::SetText(titleLabel.id, "Ready");
    }

private:
    GameObjectReference playButton;
    GameObjectReference hpBar;
    GameObjectReference titleLabel;
    float currentHealth = 100.0f;
};

const bool registered = RegisterScript<MainMenuController>("MainMenuController");
}
```

## Related API Reference

- [GameUI & UISystem](#/en/api/game-ui)
