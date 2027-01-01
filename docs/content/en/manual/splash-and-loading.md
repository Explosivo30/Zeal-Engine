# Splash Screen, Async Loading & Load Profiler

Standalone `ZealPlayer` builds and runtime scene transitions now use a fast OpenGL 4.6 **Splash Screen Renderer** (`EngineRuntimeZeal/SplashScreen.h`), a **time-sliced asynchronous scene loader** (`SceneManager.h`), and a thread-safe **Load Profiler** (`LoadProfiler.h`).

## Splash Screen (`SplashScreenConfig`)

`SplashScreenRenderer` initializes in milliseconds before `AssetManager` and `Renderer` so exported games never display a blank white window on startup. Its configuration is stored inside `game.zbuild` (`Zeal::BuildSpec::splash`) and packaged into `game.zboot` (`Zeal::ZealBoot::splash`).

Customize and preview it live inside `ZealEditor`'s **Build Game Dialog** (**Splash** tab):

| Setting Group | Fields |
| --- | --- |
| **Background** | `enabled`, `backgroundImage`, `backgroundScaleMode` (`Contain`, `Cover`, `Stretch`, `Native`), `backgroundColor` |
| **Logo** | `logoImage`, normalized `logoPosition` `(0..1)`, `logoSize` `(0..1)`, `logoScaleMode` |
| **Text & Status** | `loadingText`, `showPhaseText`, `textSize`, `textColor` |
| **Spinner** | `showSpinner`, `spinnerStyle` (`Ring`, `Dots`, `Pulse`), `spinnerColor` |
| **Progress Bar** | `showProgressBar`, `progressBarPosition`, `progressBarSize`, `progressTrackColor`, `progressFillColor` |
| **Transitions** | `fadeInDuration`, `fadeOutDuration`, `minDisplayDuration` |

## Asynchronous Scene Loading (`AsyncSceneLoadOperation`)

`SceneManager::LoadSceneAsync()` runs in three stages:
1. Background JSON parsing of the `.zealscene` file.
2. Parallel asset decoding on `Zeal::JobSystem` workers.
3. Time-sliced main-thread GPU upload bounded by `SceneManager::Pump(maxGpuUploadBudgetMs)` (default `8.0 ms` per frame).

`LoadSceneAsync()` returns an ABI-safe `AsyncSceneLoadOperation` handle allowing scripts to drive loading screens and delay activation until ready:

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

Measure startup and scene transition bottlenecks across threads using `LoadProfiler` and RAII `ScopedLoadTimer`:

- Tracks `EngineInit`, `SceneDeserialize`, `Textures`, `Meshes`, `Animations`, `Audio`, `Shaders`, `GpuUpload`, `PhysicsInit`, and `ScriptInit`.
- Records `timeToFirstVisibleFrameMs`, `totalTimeToInteractiveMs`, OS `peakRamBytes` / `currentRamBytes`, and DXGI VRAM usage (`vramUsedBytes`, `vramBudgetBytes`).
- Prints a formatted summary via `LoadProfiler::FormatSummary()` when `EndSession()` is called.

## Related Recent Additions

- **Material UV Controls (`MaterialAsset`)**: Added `uvTiling` and `uvOffset` (`glm::vec2`) supported across `StandardPBR`, `StylizedToon`, and `Unlit` shaders.
- **Scene Post-Process Controls (`SceneLighting`)**: Added per-scene toggles and values: `shadowsEnabled`, `ssaoEnabled`, `skyboxEnabled`, `bloomEnabled`, `fxaaEnabled`, `exposure`, `bloomThreshold`, and `bloomIntensity`.
- **Collab Protocol v2 (`CollabCommand.h`)**: Upgraded collaborative editing with capability negotiation (`kCollabProtocolVersion = 2`), chunked scene snapshots (`SceneSnapshotBegin/Chunk/End`), `SceneSettingsDelta` sync, multi-object locking, and CSG group commit leases.
- **Automated Smoke Test (`ZealPlayer`)**: Exported games accept `--smoke-test --smoke-frames 120 --strict-scripts --screenshot orbit.tga` and `--scene <path>` for automated verification.

## Related API Reference

- [Csg, AsyncSceneLoadOperation & LoadProfiler](#/en/api/csg-and-loading)
- [Scene, SceneManager & PrefabSystem](#/en/api/scene-and-prefabs)
- [Collaborative Editing & Builds](#/en/manual/collab-and-building)
