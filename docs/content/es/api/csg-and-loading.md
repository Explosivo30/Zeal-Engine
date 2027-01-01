# Csg, AsyncSceneLoadOperation y LoadProfiler

**Headers:** `#include "Csg.h"`, `#include "SceneManager.h"`, `#include "LoadProfiler.h"`, `#include "SplashScreen.h"`, `#include "ZealBoot.h"`, `#include "EngineAPI.h"` · **Módulo:** `EngineRuntimeZeal`

Referencia de las APIs recientes del núcleo: construcción geométrica CSG no destructiva, handles `AsyncSceneLoadOperation`, `LoadProfiler`, `SplashScreenRenderer` y cambios de Runtime API v9.

> [!NOTE]
> `Zeal::kRuntimeApiVersion` es ahora **`9`** (`EngineAPI.h`).

## Geometría CSG (`Csg.h`)

### Enumeraciones y Estructuras

```cpp
enum class CsgOperation { Add = 0, Subtract = 1, Intersect = 2 };
enum class CsgShape { Box = 0, Wedge = 1, Stairs = 2, Prism = 3 };
enum class CsgCutDepthMode { Through = 0, Manual = 1 };
enum class CsgBrushWarning { None = 0, MissingTarget = 1, OrderedBeforeTarget = 2 };

struct CsgFaceMaterial {
    std::string material;
    glm::vec2 uvScale{ 1.0f, 1.0f };
    glm::vec2 uvOffset{ 0.0f, 0.0f };
    float uvRotationDeg = 0.0f;
};
```

- **`CsgBrush`**: `brushId`, `name`, `op`, `shape`, `localTransform`, `size`, `depthMode`, `manualDepth`, `targetBrushId`, `targetFaceIndex` (`0:+X, 1:-X, 2:+Y, 3:-Y, 4:+Z, 5:-Z`), `stairSteps`, `defaultMaterial`, `faceMaterials`.
- **`CsgGroupComponent`**: `version`, `nextLocalBrushId`, `std::vector<CsgBrush> operations`, además de `FindBrush(id)` y `AllocateBrushId(peerNamespace)`.
- **`CsgBuildResult`**: `MeshAsset mesh`, `triangleOrigins`, `warnings`, `resolvedDepths`, `materialSlots`.

### Funciones

| Firma | Descripción |
| --- | --- |
| `std::string CsgRuntimeMeshKey(uint32_t groupObjectId, bool playInstance = false)` | Devuelve la clave de malla en `AssetManager` para un grupo CSG. |
| `bool ComputeCsgBrushFaceFrame(const CsgBrush&, int faceIndex, outCenterLocal, outNormalLocal, outTangentU, outTangentV, outWidth, outHeight, outThickness)` | Calcula el marco ortonormal local y las dimensiones de una cara para recortes y tiradores push/pull. |
| `CsgBuildResult EvaluateCsgGroup(const CsgGroupComponent& group)` | Evalúa las operaciones ordenadas generando un `MeshAsset` con origen de triángulos y advertencias. |
| `CsgBuildResult RebuildCsgGroupMesh(GameObject& groupObject, AssetManager& assets, bool playInstance = false)` | Evalúa y registra/actualiza la malla de runtime del grupo en `AssetManager`. |
| `void RebuildSceneCsgMeshes(Scene&, AssetManager&, bool playInstance = false)` | Reconstruye todos los grupos CSG de una escena. |
| `void UnregisterPlayCsgMeshes(const Scene& playScene, AssetManager&)` | Libera las mallas temporales CSG de modo Play. |
| `bool RaycastCsgBuild(const CsgBuildResult&, const glm::mat4& worldMatrix, rayOrigin, rayDir, outT, outOrigin, outWorldNormal, outWorldPoint)` | Lanza un rayo contra los triángulos CSG devolviendo `brushId`, `faceIndex` e `isCutCap`. |

---

## `AsyncSceneLoadOperation` y `SceneManager` Actualizado (`SceneManager.h`)

`SceneManager::LoadSceneAsync(const char* sceneKeyOrPath)` devuelve ahora `AsyncSceneLoadOperation` (convertible implícitamente a `bool` por compatibilidad):

| Método | Descripción |
| --- | --- |
| `bool IsValid() const noexcept` | `true` si el handle referencia una carga activa o finalizada. |
| `float GetProgress() const noexcept` | Progreso real de carga (`0.0..1.0`). |
| `bool IsIndeterminate() const noexcept` | `true` durante fases que no admiten medición exacta por elemento. |
| `const char* GetPhaseName() const noexcept` | Nombre legible de la fase de carga actual. |
| `bool IsDone() const noexcept` / `HasFailed() const noexcept` / `GetError() const noexcept` | Estado de finalización y error. |
| `void SetAllowSceneActivation(bool allow)` / `GetAllowSceneActivation()` / `IsReadyToActivate()` | Permite posponer la activación final hasta que la pantalla de carga esté lista. |

Nuevos métodos en `SceneManager::`: `SetAssetManager(AssetManager*)`, `GetCurrentOperation()`, `IsIndeterminate()`, `GetPhaseName()` y `Pump(double maxGpuUploadBudgetMs = 8.0)`.

---

## `Zeal::LoadProfiler` y `ScopedLoadTimer` (`LoadProfiler.h`)

| Símbolo | Descripción |
| --- | --- |
| `enum class LoadMetricCategory` | `EngineInit`, `SceneDeserialize`, `Textures`, `Meshes`, `Animations`, `Audio`, `Shaders`, `GpuUpload`, `PhysicsInit`, `ScriptInit`. |
| `LoadProfiler::BeginSession(label)` / `MarkFirstVisibleFrame()` / `EndSession(queryOpenGLVram, logSummary)` / `Reset()` | Control del ciclo de sesión de perfilado. |
| `LoadProfiler::RecordPhase(category, milliseconds, itemCount = 1)` | Acumulación segura entre hilos (válida desde workers de `JobSystem`). |
| `LoadProfiler::SampleMemory(queryOpenGLVram)` | Muestrea RAM del proceso/pico del SO y VRAM mediante DXGI. |
| `LoadProfiler::GetMetrics()` / `FormatSummary()` / `IsSessionActive()` | Devuelve `LoadMetrics` o un resumen formateado. |
| `class ScopedLoadTimer` | Temporizador RAII que registra milisegundos al salir de ámbito. |

---

## `SplashScreenRenderer` (`SplashScreen.h` y `ZealBoot.h`)

- **`SplashScaleMode`**: `Contain`, `Cover`, `Stretch`, `Native` (`SplashScaleModeId` / `SplashScaleModeFromId`).
- **`SplashSpinnerStyle`**: `Ring`, `Dots`, `Pulse` (`SplashSpinnerStyleId` / `SplashSpinnerStyleFromId`).
- **`SplashScreenConfig`**: Integrado en `Zeal::BuildSpec::splash` (`game.zbuild`) y `Zeal::ZealBoot::splash` (`game.zboot`).
- **`SplashScreenRenderer`**: `Initialize(shadersRoot, gameRoot, config)`, `Render(w, h, elapsed, progress, isIndeterminate, phaseName, fadeAlpha)`, `RenderFadeOverlay(w, h, overlayAlpha)`, `Shutdown()`.

## Otras Adiciones Menores en Headers

- **`AssetKind`** (`Assets.h`): Se añadieron `Clip`, `AnimatorGraph`, `ControlRig`, `Expressions` y `SoundCue`.
- **`MaterialAsset`** (`Material.h`): Se añadieron `glm::vec2 uvTiling{ 1.0f, 1.0f }` y `glm::vec2 uvOffset{ 0.0f, 0.0f }`.
- **`SceneLighting`** (`Scene.h`): Se añadieron `shadowsEnabled`, `ssaoEnabled`, `skyboxEnabled`, `bloomEnabled`, `fxaaEnabled`, `exposure`, `bloomThreshold` y `bloomIntensity`.
- **`kCollabProtocolVersion = 2`** (`CollabCommand.h`): Se añadieron `CollabCapabilities` (`CollabCap_ChunkedSnapshot`, `CollabCap_SceneSettingsDelta`, `CollabCap_MultiLock`, `CollabCap_CsgGroups`).
