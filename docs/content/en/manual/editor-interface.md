# ZealEditor Workspace

`ZealEditor` is built with **Dear ImGui**, **ImGuizmo**, and Zeal's custom **RebelUI** toolkit (layered obsidian surfaces, customizable accent presets with signature crimson `#D11A30`, and procedural vector icons). The interface supports **English** and **Spanish** via `EditorPreferences`.

## Editor Panels

Each workspace panel lives under `ZealEditor/Panels/` and docks freely using `editor-layout.ini`:

| Panel | Source | Purpose |
| --- | --- | --- |
| **Viewport** | `ViewportPanel.cpp` | Interactive 3D scene camera, ImGuizmo Translate/Rotate/Scale gizmos, grid, selection outlines, NavMesh/debug overlays, and Play/Pause/Stop simulation. |
| **Hierarchy** | `HierarchyPanel.cpp` | Scene object tree with parent/child reparenting, visibility toggles, prefab instance indicators, drag-and-drop, and multi-selection. |
| **Inspector** | `InspectorPanel.cpp` | Displays `Transform`, built-in components (`Light`, `Camera`, `Collider`, `RigidBody`, `Joint`, `Destructible`, `Cloth`, `Animator`, `AudioSource`, `UI`, `NavMesh`, etc.), and reflected `SerializeFields()` script fields. |
| **Project** | `ProjectPanel.cpp` | Asset browser (`Assets/` and `Scripts/`) with list or thumbnail grid view, search filtering, asset creation, and drag-and-drop into the scene or inspector slots. |
| **Console** | `ConsolePanel.cpp` | Runtime log viewer capturing `Debug::Log`, `Debug::LogWarning`, `Debug::LogError`, live script compile diagnostics, and collab events. Supports collapse and clear-on-play. |
| **Scene Settings** | `SceneSettingsPanel.cpp` | Ambient lighting, background color, exponential/height fog (`SceneFog`), `DayNightCycle`, and scene-wide debris budgets (`maxActiveDebris`). |
| **Materials Inspector** | `MaterialsInspector.cpp` | Authoring `.zealmat` assets (`StandardPBR`, `StylizedToon`, `Unlit`, `Custom`) with texture slots and render queue selection. |
| **Prefab Inspector** | `PrefabInspector.cpp` | Inspects linked prefab overrides (`PrefabSystem::ComputeOverrides`) with **Apply**, **Revert**, per-field revert, and **Unpack** actions. |
| **Impostor Inspector** | `ImpostorInspector.cpp` | Configures `ImpostorBakeSettings` and bakes octahedral impostor atlases (`.zealimp`) for meshes. |
| **Profiler** | `ProfilerPanel.cpp` | Real-time frame timings, CPU/GPU pass metrics, and active entity/voice/debris counters (`EditorProfiler.h`). |
| **History** | `HistoryPanel.cpp` | Undo/Redo command stack (`EditCommand`) for scene edits. |
| **Build Game Dialog** | `BuildGameDialog.cpp` | Configures `Zeal::BuildSpec` (`game.zbuild`) and invokes `GamePackager::Package()` for Windows x64 or Linux x64. |

## Viewport Controls & Play Mode

- **Camera Navigation**: Hold Right Mouse Button in the Viewport to fly with `WASD` + `Q`/`E`, and scroll to adjust movement speed.
- **Transform Gizmos**: Switch between **Move**, **Rotate**, and **Scale** gizmos, toggle **Local / World** space, and enable grid snapping directly from the viewport toolbar.
- **Play / Pause / Stop**:
  - Entering **Play Mode** snapshots the editing scene, binds `PhysicsWorld`, `DestructionWorld`, `ClothWorld`, `NavMeshWorld`, `AudioEngine`, `UISystem`, `SceneManager`, `SaveSystem`, `Loc`, and `PlatformServices`, and instantiates all attached C++ scripts.
  - Leaving Play Mode stops all audio voices, releases runtime worlds, and restores the pre-play editing scene cleanly.
  - An optional **Play Mode Tint** (`playModeTintEnabled`) visually highlights the editor frame while running so scene edits are not mistaken for persistent changes.

## Editor Preferences

User preferences are stored via `Zeal::Platform::PreferencesFilePath()` (`EditorPreferences.h`):

- **Language**: English (`en`) or Spanish (`es`)
- **Theme Presets**: `Crimson` (`#D11A30`), `Cobalt`, `Emerald`, `Amber`, `Violet`, `Slate`, or `Custom` RGB accent, plus `surfaceLift` and `rounding`
- **External Code Editor**: Path to VS Code, Visual Studio, CLion, or any preferred editor opened when double-clicking scripts
- **Autosave**: Configurable interval (`autosaveEnabled`, `autosaveIntervalMinutes`)
- **Recent Scenes**: Tracks the 8 most recently opened `.zealscene` files
