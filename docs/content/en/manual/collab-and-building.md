# Collaborative Editing & Builds

## Real-Time Collaborative Editing

`ZealEditor` supports multi-user live scene editing through `CollabServer`, `CollabClient`, and `CollabPeerBridge` (`ZealEditor/Collab*.h`):

- **Authoritative Host (`CollabServer`)**: Runs a non-blocking TCP server driven inside `Editor::Frame()` via `Poll()`. New clients automatically receive a full `SceneSnapshot` upon joining.
- **Scoped Object IDs**: `Scene::SetIdNamespace(peerNamespace)` isolates ID ranges per peer so two editors creating objects simultaneously never collide on IDs.
- **Selection Locks**: Selecting an object requests an authoritative lock (`SetHostSelectionLock` / `LockOwner` / `IsLockedByOther`), preventing conflicting concurrent edits on the same `GameObject`.
- **3D Presence**: Peers broadcast live viewport camera positions and 3D pointers (`CollabPresence`) visible inside the editor viewport.
- **Optional WebRTC Bridge (`ZealEditor/CollabWeb/`)**: Includes `bridge.js`, `helper.html`, and PeerJS support for NAT traversal across remote networks without manual router port forwarding.

---

## Packaging Standalone Games (`GamePackager` & `ZealPlayer`)

To ship a standalone playable game without `ZealEditor` or Dear ImGui:

### 1. Configure `game.zbuild`

Open **Build Game Dialog** in `ZealEditor` (or edit `game.zbuild` at the project root). `Zeal::BuildSpec` (`ZealBoot.h`) controls:

- **Application Identity (`ZealApp` → `game.zapp`)**: `appName`, `executableName`, `version`, `company`, `iconAsset`, and optional `steamAppId`.
- **Boot Configuration (`ZealBoot` → `game.zboot`)**: `startupScene`, `gameModule`, `windowWidth`, `windowHeight`, `fullscreen`, `vsync`, `resizable`, and `runtimeApiVersion` (`8`).
- **Target Platform (`Zeal::BuildPlatform`)**: `WindowsX64` or `LinuxX64` (Steam Runtime compatible with `$ORIGIN` RPATH and zero ImGui linkage).

### 2. Player Templates

`GamePackager::InspectPlatformAvailability()` checks for staged player templates under `Templates/win-x64/` or `Templates/linux-x64/` (also produced by `.github/workflows/build.yml`):

| Platform | Template Files |
| --- | --- |
| **Windows x64** | `ZealPlayer.exe`, `EngineRuntimeZeal.dll`, `glew32.dll`, `NVIDIA-Blast-LICENSE.txt` |
| **Linux x64** | `ZealPlayer`, `libEngineRuntimeZeal.so`, `NVIDIA-Blast-LICENSE.txt` |

### 3. Build Output Structure

`GamePackager::Package()` compiles the project's C++ scripts into `GameModule` (when `compileScripts == true` and scripts exist), copies project `Assets/` and platform runtime binaries into `Builds/<Platform>/`, renames `ZealPlayer` to `executableName`, and writes `game.zboot` + `game.zapp`:

```text
Builds/win-x64/
├── MyGame.exe               # Renamed ZealPlayer executable
├── EngineRuntimeZeal.dll
├── GameModule.dll           # Compiled project C++ scripts
├── glew32.dll
├── game.zapp                # App metadata & Steam AppID
├── game.zboot               # Startup scene, window settings & Runtime API v8 check
├── Plugins/                 # Optional store plugins (e.g. ZealPlatformSteam.dll)
└── Assets/                  # Packaged scenes, meshes, textures, audio, navmesh, localization
```

On launch, `ZealPlayer` (`ZealPlayer/PlayerApp.cpp`) verifies `ZealBoot::IsCompatibleWithCurrentRuntime()`, loads `GameModule`, initializes `PlatformServiceHost`, `SaveStore`, `LocalizationTable`, `AudioEngine`, `PhysicsWorld`, `DestructionWorld`, `ClothWorld`, `NavMeshWorld`, and `UISystem`, and enters the startup scene directly.
