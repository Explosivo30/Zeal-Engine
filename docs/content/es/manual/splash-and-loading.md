# Pantalla de Carga, Carga Asíncrona y Load Profiler

Las builds standalone de `ZealPlayer` y las transiciones entre escenas disponen ahora de un **Splash Screen Renderer** ligero en OpenGL 4.6 (`EngineRuntimeZeal/SplashScreen.h`), un **cargador asíncrono de escenas con presupuesto por frame** (`SceneManager.h`) y un **Load Profiler** multihilo (`LoadProfiler.h`).

## Pantalla de Carga (`SplashScreenConfig`)

`SplashScreenRenderer` se inicializa en milisegundos antes que `AssetManager` y `Renderer` para que el juego exportado nunca muestre una ventana blanca al arrancar. Su configuración se guarda en `game.zbuild` (`Zeal::BuildSpec::splash`) y se empaqueta en `game.zboot` (`Zeal::ZealBoot::splash`).

Se personaliza con vista previa en vivo dentro de **Build Game Dialog** (pestaña **Splash**):

| Sección | Campos |
| --- | --- |
| **Fondo** | `enabled`, `backgroundImage`, `backgroundScaleMode` (`Contain`, `Cover`, `Stretch`, `Native`), `backgroundColor` |
| **Logo** | `logoImage`, `logoPosition` normalizado `(0..1)`, `logoSize` `(0..1)`, `logoScaleMode` |
| **Texto y Estado** | `loadingText`, `showPhaseText`, `textSize`, `textColor` |
| **Spinner** | `showSpinner`, `spinnerStyle` (`Ring`, `Dots`, `Pulse`), `spinnerColor` |
| **Barra de Progreso** | `showProgressBar`, `progressBarPosition`, `progressBarSize`, `progressTrackColor`, `progressFillColor` |
| **Transiciones** | `fadeInDuration`, `fadeOutDuration`, `minDisplayDuration` |

## Carga Asíncrona de Escenas (`AsyncSceneLoadOperation`)

`SceneManager::LoadSceneAsync()` opera en tres fases:
1. Lectura y parseo JSON del archivo `.zealscene` en segundo plano.
2. Decodificación paralela de assets en workers de `Zeal::JobSystem`.
3. Subida incremental a GPU en el hilo principal limitada por `SceneManager::Pump(maxGpuUploadBudgetMs)` (por defecto `8.0 ms` por frame).

`LoadSceneAsync()` devuelve un handle `AsyncSceneLoadOperation` seguro por ABI para actualizar pantallas de carga y decidir cuándo activar la escena:

```cpp
#include "Component.h"
#include "SceneManager.h"
#include "UISystem.h"

namespace {
class SceneLoaderUI : public Component {
public:
    using Component::Component;

    void BeginLoad(const char* sceneName) {
        op = SceneManager::LoadSceneAsync(sceneName);
        if (op.IsValid()) {
            op.SetAllowSceneActivation(false);
        }
    }

    void Update(float) override {
        if (!op.IsValid()) return;

        GameUI::SetFillAmount(progressBar.id, op.GetProgress());
        GameUI::SetText(phaseLabel.id, op.GetPhaseName());

        if (op.IsReadyToActivate()) {
            op.SetAllowSceneActivation(true);
        }
    }

private:
    AsyncSceneLoadOperation op;
    GameObjectReference progressBar;
    GameObjectReference phaseLabel;
};

const bool registered = RegisterScript<SceneLoaderUI>("SceneLoaderUI");
}
```

## Load Profiler (`Zeal::LoadProfiler`)

Mide cuellos de botella de arranque y transiciones entre hilos con `LoadProfiler` y `ScopedLoadTimer` (RAII):

- Registra `EngineInit`, `SceneDeserialize`, `Textures`, `Meshes`, `Animations`, `Audio`, `Shaders`, `GpuUpload`, `PhysicsInit` y `ScriptInit`.
- Mide `timeToFirstVisibleFrameMs`, `totalTimeToInteractiveMs`, `peakRamBytes` / `currentRamBytes` del SO y uso de VRAM vía DXGI (`vramUsedBytes`, `vramBudgetBytes`).
- Emite un resumen legible con `LoadProfiler::FormatSummary()` al invocar `EndSession()`.

## Otras Novedades Recientes

- **Controles UV en Materiales (`MaterialAsset`)**: Se han añadido `uvTiling` y `uvOffset` (`glm::vec2`) en `StandardPBR`, `StylizedToon` y `Unlit`.
- **Controles de Post-Procesado por Escena (`SceneLighting`)**: Nuevos campos `shadowsEnabled`, `ssaoEnabled`, `skyboxEnabled`, `bloomEnabled`, `fxaaEnabled`, `exposure`, `bloomThreshold` y `bloomIntensity`.
- **Collab Protocol v2 (`CollabCommand.h`)**: Negociación de capacidades (`kCollabProtocolVersion = 2`), snapshots fragmentados (`SceneSnapshotBegin/Chunk/End`), deltas de escena (`SceneSettingsDelta`), bloqueo multi-objeto y leases de grupos CSG.
- **Smoke Test Automático (`ZealPlayer`)**: Las builds exportadas aceptan `--smoke-test --smoke-frames 120 --strict-scripts --screenshot orbit.tga` y `--scene <ruta>`.

## Referencia API Relacionada

- [Csg, AsyncSceneLoadOperation y LoadProfiler](#/es/api/csg-and-loading)
- [Scene, SceneManager y PrefabSystem](#/es/api/scene-and-prefabs)
- [Edición Colaborativa y Exportación](#/es/manual/collab-and-building)
