# Scripting API Reference

Complete C++17 runtime API reference for **Zeal-Engine v1.3.0** (`Runtime API v8`, `EngineRuntimeZeal`). All signatures and types are documented directly from the public headers in `EngineRuntimeZeal/`.

## Core Scripting

| Class / Namespace | Header | Summary |
| --- | --- | --- |
| [`Component`](#/en/api/component) | `Component.h` | Base class for all gameplay scripts, lifecycle callbacks, collision/trigger hooks, and `RegisterScript<T>()`. |
| [`ScriptGameObject`](#/en/api/gameobject) | `Component.h` | ID-safe handle to a scene object: naming, tags, active state, lookup, instantiation, destruction, components, and selective time. |
| [`ScriptTransform`](#/en/api/transform) | `Component.h` | World and local position, rotation, scale, direction vectors (`Forward`, `Right`, `Up`), `LookAt`, and parenting. |
| [`FieldVisual & ScriptFields`](#/en/api/script-fields) | `ScriptFields.h` | Exposes typed fields, sliders, colors, enums, object references, and asset references to the Inspector. |

## Input, Time, Debug & Math

| Class / Namespace | Header | Summary |
| --- | --- | --- |
| [`Input`](#/en/api/input) | `Input.h` | Keyboard, mouse, gamepad sticks/triggers, named action bindings, persistent remapping, and cursor locking. |
| [`Time & TimeChannels`](#/en/api/time) | `ZealTime.h` | Global delta time, fixed timestep, frame counter, and multi-channel selective time scales. |
| [`Debug`](#/en/api/debug) | `Debug.h` | Console logging (`Log`, `LogWarning`, `LogError`) and 3D viewport debug geometry (`DrawLine`, `DrawRay`, `DrawBox`, `DrawSphere`). |
| [`Math Types`](#/en/api/math) | `Vector2.h`, `Vector3.h`, `Quaternion.h`, `Polar.h` | `Vector2`, `Vector3`, `Quaternion`, `Polar2`, and `Spherical3` value types with GLM interoperability. |

## Scene & Simulation

| Class / Namespace | Header | Summary |
| --- | --- | --- |
| [`Scene, SceneManager & PrefabSystem`](#/en/api/scene-and-prefabs) | `Scene.h`, `SceneManager.h`, `PrefabSystem.h` | Scene loading/async transitions, `DontDestroyOnLoad`, scene graph queries, and linked prefab operations. |
| [`Physics & PhysicsWorld`](#/en/api/physics) | `PhysicsWorld.h` | JoltPhysics forces, impulses, velocity, joints, collision contacts, raycasts, shape casts, and overlaps. |
| [`Destruction & Cloth`](#/en/api/destruction-and-cloth) | `Destruction.h`, `Cloth.h` | Voronoi/Blast impact & explosion triggers, debris budgets, cloth grabbing, wind, impulses, and tear events. |
| [`Animator & AnimatorInstance`](#/en/api/animation) | `Animation.h` | Skeletal clip playback, `CrossFade`, bone world sockets, random-access evaluation, and animation events. |
| [`NavMesh & NavMeshWorld`](#/en/api/navmesh) | `NavMeshWorld.h` | Recast/Detour baking, pathfinding, raycasts, and DetourCrowd agent steering. |

## Audio, UI & Platform Services

| Class / Namespace | Header | Summary |
| --- | --- | --- |
| [`Audio & AudioEngine`](#/en/api/audio) | `Audio.h` | 2D/3D playback, one-shots, weighted `SoundCueAsset` cues, mixer groups, bus ducking, and occlusion. |
| [`GameUI & UISystem`](#/en/api/game-ui) | `UISystem.h`, `UIComponents.h` | Screen-space Canvas controls: buttons, text, images, fill bars, sliders, toggles, layout, and focus. |
| [`SaveSystem, SaveData & PlayerPrefs`](#/en/api/save-and-prefs) | `SaveSystem.h`, `PlayerPrefs.h` | Atomic save slots, typed `SaveData`, persistent `GameSettings`, and Unity-style `PlayerPrefs`. |
| [`Loc, PlatformServices & JobSystem`](#/en/api/localization-and-platform) | `Localization.h`, `PlatformServices.h`, `JobSystem.h` | Multi-language string lookup/formatting, store achievements/stats/cloud/glyphs, and shared worker pool. |

## Assets, Rendering & Platform Core

| Class / Namespace | Header | Summary |
| --- | --- | --- |
| [`ComponentRegistry & ScriptRunner`](#/en/api/component-registry) | `ComponentRegistry.h`, `ScriptRunner.h` | Categorized `RegisterComponent<T>()` registration and runtime script execution lifecycle scheduler. |
| [`AssetManager, Materials, Probes & Impostors`](#/en/api/assets-and-materials) | `Assets.h`, `AssetRegistry.h`, `Material.h`, `Particles.h`, `LightProbes.h`, `Impostor.h` | GUID asset registry, async mesh/texture loading, `.zealmat` materials, GPU particles, SH L2 probes, and octahedral impostors. |
| [`Zeal::Platform, CrashHandler & ZealBoot`](#/en/api/platform-and-boot) | `Platform.h`, `CrashHandler.h`, `ZealBoot.h`, `EngineAPI.h` | Cross-platform OS helpers, `DynamicLibrary`, memory/VRAM snapshots, crash dumps, and standalone boot manifests. |

## Engine Version Queries (`EngineAPI.h`)

```cpp
#include "EngineAPI.h"

const char* version = GetEngineVersionString(); // "1.3.0"
int apiVersion = GetRuntimeApiVersion();        // 8
```
