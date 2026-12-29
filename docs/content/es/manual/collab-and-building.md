# Edición Colaborativa y Exportación

## Edición Colaborativa en Tiempo Real

`ZealEditor` permite que varios desarrolladores editen la misma escena simultáneamente mediante `CollabServer`, `CollabClient` y `CollabPeerBridge` (`ZealEditor/Collab*.h`):

- **Host Autoritativo (`CollabServer`)**: Ejecuta un servidor TCP no bloqueante impulsado desde `Editor::Frame()` mediante `Poll()`. Cada nuevo cliente recibe automáticamente un `SceneSnapshot` completo al conectarse.
- **IDs Aislados por Participante**: `Scene::SetIdNamespace(peerNamespace)` reserva rangos de ID por peer para evitar colisiones si dos personas crean objetos a la vez.
- **Bloqueos de Selección**: Seleccionar un objeto solicita un bloqueo autoritativo (`SetHostSelectionLock` / `LockOwner` / `IsLockedByOther`), evitando ediciones conflictivas simultáneas sobre el mismo `GameObject`.
- **Presencia 3D**: Los participantes comparten la posición de su cámara y puntero 3D (`CollabPresence`), visibles directamente en el viewport.
- **Puente WebRTC Opcional (`ZealEditor/CollabWeb/`)**: Incluye `bridge.js`, `helper.html` y soporte PeerJS para trabajar por Internet sin abrir puertos manualmente en el router.

---

## Empaquetado de Juegos Standalone (`GamePackager` y `ZealPlayer`)

Para distribuir un juego ejecutable sin `ZealEditor` ni Dear ImGui:

### 1. Configurar `game.zbuild`

Abre **Build Game Dialog** en `ZealEditor` (o edita `game.zbuild` en la raíz del proyecto). `Zeal::BuildSpec` (`ZealBoot.h`) define:

- **Identidad de la Aplicación (`ZealApp` → `game.zapp`)**: `appName`, `executableName`, `version`, `company`, `iconAsset` y `steamAppId` opcional.
- **Manifiesto de Arranque (`ZealBoot` → `game.zboot`)**: `startupScene`, `gameModule`, `windowWidth`, `windowHeight`, `fullscreen`, `vsync`, `resizable` y `runtimeApiVersion` (`8`).
- **Plataforma Destino (`Zeal::BuildPlatform`)**: `WindowsX64` o `LinuxX64` (compatible con Steam Runtime mediante RPATH `$ORIGIN` y cero enlace con ImGui).

### 2. Plantillas de `ZealPlayer`

`GamePackager::InspectPlatformAvailability()` busca las plantillas en `Templates/win-x64/` o `Templates/linux-x64/` (generadas también por `.github/workflows/build.yml`):

| Plataforma | Archivos de Plantilla |
| --- | --- |
| **Windows x64** | `ZealPlayer.exe`, `EngineRuntimeZeal.dll`, `glew32.dll`, `NVIDIA-Blast-LICENSE.txt` |
| **Linux x64** | `ZealPlayer`, `libEngineRuntimeZeal.so`, `NVIDIA-Blast-LICENSE.txt` |

### 3. Estructura de la Build Exportada

`GamePackager::Package()` compila los scripts C++ del proyecto en `GameModule` (cuando `compileScripts == true` y existen scripts), copia `Assets/` y las librerías de runtime en `Builds/<Platform>/`, renombra `ZealPlayer` según `executableName` y escribe `game.zboot` + `game.zapp`:

```text
Builds/win-x64/
├── MiJuego.exe              # Ejecutable ZealPlayer renombrado
├── EngineRuntimeZeal.dll
├── GameModule.dll           # Scripts C++ compilados del proyecto
├── glew32.dll
├── game.zapp                # Metadatos y Steam AppID
├── game.zboot               # Escena inicial, ventana y comprobación Runtime API v8
├── Plugins/                 # Plugins opcionales (ej. ZealPlatformSteam.dll)
└── Assets/                  # Escenas, mallas, texturas, audio, navmesh y localización
```

Al ejecutarse, `ZealPlayer` (`ZealPlayer/PlayerApp.cpp`) valida `ZealBoot::IsCompatibleWithCurrentRuntime()`, carga `GameModule`, inicializa `PlatformServiceHost`, `SaveStore`, `LocalizationTable`, `AudioEngine`, `PhysicsWorld`, `DestructionWorld`, `ClothWorld`, `NavMeshWorld` y `UISystem`, y arranca directamente la escena inicial.
