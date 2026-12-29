# Architecture Overview

Zeal-Engine is an open-source C++17 3D game engine licensed under **GNU LGPLv2.1**. It separates core runtime systems, the 3D authoring editor, the standalone game player, and user gameplay scripts into distinct binary modules.

> [!NOTE]
> Current engine release: **v1.3.0** (`kEngineVersionMajor = 1`, `kEngineVersionMinor = 3`, `kEngineVersionPatch = 0`), **Runtime API v8** (`kRuntimeApiVersion = 8`).

## Module Layout

![Zeal-Engine binary and runtime architecture](assets/diagrams/architecture.svg)

| Module | Output Binary | Responsibility |
| --- | --- | --- |
| `EngineRuntimeZeal` | `EngineRuntimeZeal.dll` / `libEngineRuntimeZeal.so` | Shared runtime library exporting `ENGINE_API`: Scene graph, Transform math, Component/ScriptRunner, Jolt Physics, Blast Destruction, PBD Cloth, Animation, Recast/Detour NavMesh, Miniaudio, GameUI, SaveSystem, Localization, JobSystem, PlatformServices, and OpenGL 4.6 RHI. |
| `ZealEditor` | `ZealEditor.exe` / `ZealEditor` | ImGui/ImGuizmo authoring environment, live C++ script compiler (`LiveScripts`), OpenGL 4.6 renderer, asset importers, prefab/material/impostor inspectors, collaborative editing host/client, and `GamePackager`. |
| `ZealPlayer` | `ZealPlayer.exe` / `ZealPlayer` | Lightweight standalone game executable without ImGui linkage. Reads `game.zboot` and `game.zapp`, loads the packaged `GameModule`, and runs the startup scene. |
| `GameModule` | `GameModule.dll` / `libGameModule.so` | Dynamically loaded C++ library built from a project's `Scripts/` directory containing user `Component` subclasses registered via `RegisterScript<T>()`. |
| `Plugins/` | e.g. `ZealPlatformSteam` | Optional store/platform plugins loaded dynamically at runtime via the C-ABI contract in `PlatformServices.h`. |
| `ZealTests` | `ZealTests.exe` / `ZealTests` | Headless unit and integration test suite registered with CTest covering physics, cloth, destruction, NavMesh, prefabs, UI, GPU culling, impostors, collab, and player builds. |

## Core Design Principles

- **ID-based scene handles**: `GameObject` instances live in `Scene::objects`. Gameplay scripts always reference objects by `uint32_t` ID (`ScriptGameObject`, `ScriptTransform`, `GameObjectReference`) so adding or removing objects never invalidates script handles.
- **Stable runtime boundary (`ENGINE_API`)**: Cross-DLL functions avoid passing `std::function` across module boundaries and expose explicit ABI version checks (`GetRuntimeApiVersion()`).
- **Shared worker pool (`Zeal::JobSystem`)**: Jolt Physics, Voronoi fracture generation, and PBD Cloth share a single thread pool instead of spawning competing thread pools.
- **Selective Time (`TimeChannels`)**: Global time, per-channel time (`World`, `Player`, `Enemies`, `Effects`, `UI`, or custom channels), and per-object `timeScale` drive scripts, physics, animation, particles, and NavMesh agents consistently.
- **LGPLv2.1 game ownership**: Your game's scripts, assets, and compiled `GameModule` can remain proprietary and commercial without royalties; modifications to `EngineRuntimeZeal` itself remain open under LGPLv2.1.

## Project File Formats

| Extension | Format | Purpose |
| --- | --- | --- |
| `.zeal` | JSON | Project definition (e.g. `Projects/Starter/Starter.zeal`). |
| `.zealscene` | JSON | Scene hierarchy, lighting, fog, day/night cycle, and components. |
| `.prefab` | JSON | Reusable GameObject subtree with GUID linking and override tracking. |
| `.zealmat` | JSON | Material definition (`StandardPBR`, `StylizedToon`, `Unlit`, `Custom`). |
| `.zealcue` | JSON | Weighted randomized `SoundCueAsset` definition. |
| `.zealnav` | Binary | Baked Recast/Detour navigation mesh cache. |
| `.zealfracture` | Binary | Pre-baked Voronoi / NVIDIA Blast fracture chunk cache. |
| `.zealimp` | JSON | Octahedral impostor metadata pointing to albedo and normal-depth atlases. |
| `game.zbuild` | JSON | Editor build recipe saved at the project root (`Zeal::BuildSpec`). |
| `game.zboot` / `game.zapp` | JSON | Runtime boot manifest and app identity shipped beside `ZealPlayer`. |

## Related Pages

- [Building & Getting Started](#/en/manual/getting-started)
- [Live C++ Scripting & Fields](#/en/manual/scripting-overview)
- [Scripting API Index](#/en/api/index)
