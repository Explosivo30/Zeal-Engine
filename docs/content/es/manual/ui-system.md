# Sistema de UI en Tiempo Real

Zeal-Engine incluye un sistema de UI 2D en espacio de pantalla inspirado en Unity (`UIComponents.h`, `UISystem.h`, `UIRenderer.h`, `UIFont.h`) que funciona tanto en **Modo Play** como en builds independientes de **ZealPlayer** sin depender de Dear ImGui.

## Canvas y Layout con RectTransform

1. **`UICanvasComponent`** (contenedor raíz):
   - `scaleMode`: `ConstantPixelSize` o `ScaleWithScreenSize` (escala respecto a `referenceResolution`, por defecto `1920×1080`, ponderado por `matchWidthOrHeight`).
   - `sortOrder`: Controla el orden de dibujado cuando conviven múltiples canvas.
   - `blocksGameplayInput`: Cuando es `true`, informa a `GameUI::WantsMouseCapture()` para bloquear la entrada de cámara o disparo mientras se interactúa con menús.
2. **`RectTransformComponent`** (layout 2D en objetos hijos de UI):
   - `anchorMin` / `anchorMax`: Esquinas normalizadas `(0..1)` sobre el padre (origen arriba-izquierda).
   - `pivot`: Punto de pivote normalizado dentro del elemento.
   - `anchoredPosition`: Desplazamiento en píxeles respecto a los anclajes.
   - `sizeDelta`: Tamaño explícito en píxeles (o margen interior cuando se estira entre anclajes).

## Componentes de Widgets UI

| Componente | Capacidades |
| --- | --- |
| `UIImageComponent` | Paneles sólidos o texturizados, `cornerRadius`, `borderWidth`/`borderColor`, `raycastTarget` y relleno parcial (`UIFillMethod::Horizontal` o `Vertical` con `fillAmount` para barras de vida/progreso). |
| `UITextComponent` | Fuente personalizada `fontAsset` (`.ttf` con `UIFont`), `fontSize`, `color`, alineación (`Left`, `Center`, `Right`) y `wordWrap`. |
| `UIButtonComponent` | Estados interactivos (`normalColor`, `hoverColor`, `pressedColor`, `disabledColor`), `interactable` y `actionId` opcional consultable con `GameUI::WasActionTriggered()`. |
| `UISliderComponent` | Deslizador horizontal (`minValue`, `maxValue`, `value`, `wholeNumbers`) con enlace opcional `settingKey` hacia `GameSettings`. |
| `UIToggleComponent` | Casilla de verificación (`isOn`, `onColor`, `offColor`, `checkColor`) con enlace opcional `settingKey`. |

## Navegación por Teclado y Mando

`UISystem::Update()` recibe `UIInputState` incluyendo `navPrev`, `navNext`, `navLeft`, `navRight` y `navSubmit`, gestionando el foco activo (`GameUI::SetFocused()` / `GameUI::GetFocused()`) junto con el ratón.

## Controlar la UI desde C++ (`GameUI::`)

```cpp
#include "Component.h"
#include "UISystem.h"
#include "SceneManager.h"

namespace {
class MainMenuController : public Component {
public:
    using Component::Component;

    void SerializeFields(FieldVisual& fields) override {
        fields.Object("playBtn", "Botón Jugar", playButton);
        fields.Object("hpBar", "Barra de Vida", hpBar);
        fields.Object("titleText", "Etiqueta Título", titleLabel);
    }

    void Update(float) override {
        if (GameUI::WasClicked(playButton.id) || GameUI::WasActionTriggered("start_game")) {
            SceneManager::LoadScene("Level1");
        }
        GameUI::SetFillAmount(hpBar.id, currentHealth / 100.0f);
        GameUI::SetText(titleLabel.id, "Listo");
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

## Referencia API Relacionada

- [GameUI y UISystem](#/es/api/game-ui)
