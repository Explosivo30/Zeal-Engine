# Csg, AsyncSceneLoadOperation & LoadProfiler

**Headers:** `#include "Csg.h"`, `#include "SceneManager.h"`, `#include "LoadProfiler.h"`, `#include "SplashScreen.h"`, `#include "ZealBoot.h"`, `#include "EngineAPI.h"` · **Module:** `EngineRuntimeZeal`

Reference for the latest core APIs: non-destructive CSG geometry construction, `AsyncSceneLoadOperation` handles, startup `LoadProfiler`, `SplashScreenRenderer`, and Runtime API v9 updates.

> [!NOTE]
> `Zeal::kRuntimeApiVersion` is now **`9`** (`EngineAPI.h`).

## CSG Geometry (`Csg.h`)

### Enums & Structs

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
- **`CsgGroupComponent`**: `version`, `nextLocalBrushId`, `std::vector<CsgBrush> operations`, plus `FindBrush(id)` and `AllocateBrushId(peerNamespace)`.
- **`CsgBuildResult`**: `MeshAsset mesh`, `triangleOrigins`, `warnings`, `resolvedDepths`, `materialSlots`.

### Functions

| Signature | Description |
| --- | --- |
| `std::string CsgRuntimeMeshKey(uint32_t groupObjectId, bool playInstance = false)` | Returns the runtime `AssetManager` mesh key for a CSG group. |
| `bool ComputeCsgBrushFaceFrame(const CsgBrush&, int faceIndex, outCenterLocal, outNormalLocal, outTangentU, outTangentV, outWidth, outHeight, outThickness)` | Computes local orthonormal face frame and dimensions for cut placement and push/pull handles. |
| `CsgBuildResult EvaluateCsgGroup(const CsgGroupComponent& group)` | Evaluates ordered CSG operations into a `MeshAsset` with triangle provenance and warnings. |
| `CsgBuildResult RebuildCsgGroupMesh(GameObject& groupObject, AssetManager& assets, bool playInstance = false)` | Evaluates and registers/updates the group's runtime mesh in `AssetManager`. |
| `void RebuildSceneCsgMeshes(Scene&, AssetManager&, bool playInstance = false)` | Rebuilds all CSG groups in a scene. |
| `void UnregisterPlayCsgMeshes(const Scene& playScene, AssetManager&)` | Cleans up temporary Play-mode CSG meshes. |
| `bool RaycastCsgBuild(const CsgBuildResult&, const glm::mat4& worldMatrix, rayOrigin, rayDir, outT, outOrigin, outWorldNormal, outWorldPoint)` | Raycasts evaluated CSG triangles and returns owning `brushId`, `faceIndex`, and `isCutCap`. |

---

## `AsyncSceneLoadOperation` & Updated `SceneManager` (`SceneManager.h`)

`SceneManager::LoadSceneAsync(const char* sceneKeyOrPath)` now returns `AsyncSceneLoadOperation` (implicitly convertible to `bool` for backward compatibility):

| Method | Description |
| --- | --- |
| `bool IsValid() const noexcept` | `true` if the operation handle references an active or finished load. |
| `float GetProgress() const noexcept` | Real loading progress (`0.0..1.0`). |
| `bool IsIndeterminate() const noexcept` | `true` during steps without fine-grained byte/item counts. |
| `const char* GetPhaseName() const noexcept` | Human-readable label of the current loading phase. |
| `bool IsDone() const noexcept` / `HasFailed() const noexcept` / `GetError() const noexcept` | Completion and error inspection. |
| `void SetAllowSceneActivation(bool allow)` / `GetAllowSceneActivation()` / `IsReadyToActivate()` | Holds final scene activation until your loading UI is ready. |

Additional `SceneManager::` methods: `SetAssetManager(AssetManager*)`, `GetCurrentOperation()`, `IsIndeterminate()`, `GetPhaseName()`, and `Pump(double maxGpuUploadBudgetMs = 8.0)`.

---

## `Zeal::LoadProfiler` & `ScopedLoadTimer` (`LoadProfiler.h`)

| Symbol | Description |
| --- | --- |
| `enum class LoadMetricCategory` | `EngineInit`, `SceneDeserialize`, `Textures`, `Meshes`, `Animations`, `Audio`, `Shaders`, `GpuUpload`, `PhysicsInit`, `ScriptInit`. |
| `LoadProfiler::BeginSession(label)` / `MarkFirstVisibleFrame()` / `EndSession(queryOpenGLVram, logSummary)` / `Reset()` | Session lifecycle markers. |
| `LoadProfiler::RecordPhase(category, milliseconds, itemCount = 1)` | Thread-safe phase timing accumulation (safe inside `JobSystem` workers). |
| `LoadProfiler::SampleMemory(queryOpenGLVram)` | Samples OS RAM working set/peak and DXGI VRAM usage. |
| `LoadProfiler::GetMetrics()` / `FormatSummary()` / `IsSessionActive()` | Returns `LoadMetrics` struct or formatted summary text. |
| `class ScopedLoadTimer` | RAII helper recording elapsed milliseconds into `LoadProfiler` on scope exit. |

---

## `SplashScreenRenderer` (`SplashScreen.h` & `ZealBoot.h`)

- **`SplashScaleMode`**: `Contain`, `Cover`, `Stretch`, `Native` (`SplashScaleModeId` / `SplashScaleModeFromId`).
- **`SplashSpinnerStyle`**: `Ring`, `Dots`, `Pulse` (`SplashSpinnerStyleId` / `SplashSpinnerStyleFromId`).
- **`SplashScreenConfig`**: Embedded in both `Zeal::BuildSpec::splash` (`game.zbuild`) and `Zeal::ZealBoot::splash` (`game.zboot`).
- **`SplashScreenRenderer`**: `Initialize(shadersRoot, gameRoot, config)`, `Render(w, h, elapsed, progress, isIndeterminate, phaseName, fadeAlpha)`, `RenderFadeOverlay(w, h, overlayAlpha)`, `Shutdown()`.

## Minor Runtime Header Additions

- **`AssetKind`** (`Assets.h`): Added `Clip`, `AnimatorGraph`, `ControlRig`, `Expressions`, and `SoundCue`.
- **`MaterialAsset`** (`Material.h`): Added `glm::vec2 uvTiling{ 1.0f, 1.0f }` and `glm::vec2 uvOffset{ 0.0f, 0.0f }`.
- **`SceneLighting`** (`Scene.h`): Added `shadowsEnabled`, `ssaoEnabled`, `skyboxEnabled`, `bloomEnabled`, `fxaaEnabled`, `exposure`, `bloomThreshold`, and `bloomIntensity`.
- **`kCollabProtocolVersion = 2`** (`CollabCommand.h`): Added `CollabCapabilities` (`CollabCap_ChunkedSnapshot`, `CollabCap_SceneSettingsDelta`, `CollabCap_MultiLock`, `CollabCap_CsgGroups`).
