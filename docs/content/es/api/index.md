# Índice de la Scripting API

Referencia completa de la API de runtime en C++17 para **Zeal-Engine v1.3.0** (`Runtime API v8`, `EngineRuntimeZeal`). Todas las firmas, estructuras y enumeraciones están documentadas directamente desde los headers públicos de `EngineRuntimeZeal/`.

## Núcleo de Scripting

| Clase / Namespace | Header | Resumen |
| --- | --- | --- |
| [`Component`](#/es/api/component) | `Component.h` | Clase base de todos los scripts de juego, callbacks de ciclo de vida, colisiones/triggers y `RegisterScript<T>()`. |
| [`ScriptGameObject`](#/es/api/gameobject) | `Component.h` | Identificador seguro por ID de un objeto de escena: nombre, tags, estado activo, búsqueda, instanciación, destrucción, componentes y tiempo selectivo. |
| [`ScriptTransform`](#/es/api/transform) | `Component.h` | Posición, rotación y escala global/local, vectores de dirección (`Forward`, `Right`, `Up`), `LookAt` y jerarquía. |
| [`FieldVisual y ScriptFields`](#/es/api/script-fields) | `ScriptFields.h` | Expone campos tipados, sliders, colores, enums, referencias a objetos y assets en el Inspector. |

## Input, Tiempo, Debug y Matemáticas

| Clase / Namespace | Header | Resumen |
| --- | --- | --- |
| [`Input`](#/es/api/input) | `Input.h` | Teclado, ratón, sticks y gatillos de mando, acciones con nombre, remapeo persistente y bloqueo del cursor. |
| [`Time y TimeChannels`](#/es/api/time) | `ZealTime.h` | Delta time global, paso fijo de física, contador de frames y escalas de tiempo selectivo por canal. |
| [`Debug`](#/es/api/debug) | `Debug.h` | Logs de consola (`Log`, `LogWarning`, `LogError`) y primitivas 3D de depuración (`DrawLine`, `DrawRay`, `DrawBox`, `DrawSphere`). |
| [`Tipos Matemáticos`](#/es/api/math) | `Vector2.h`, `Vector3.h`, `Quaternion.h`, `Polar.h` | `Vector2`, `Vector3`, `Quaternion`, `Polar2` y `Spherical3` con interoperabilidad con GLM. |

## Escena y Simulación

| Clase / Namespace | Header | Resumen |
| --- | --- | --- |
| [`Scene, SceneManager y PrefabSystem`](#/es/api/scene-and-prefabs) | `Scene.h`, `SceneManager.h`, `PrefabSystem.h` | Carga de escenas síncrona/asíncrona, `DontDestroyOnLoad`, consultas de grafo y prefabs vinculados. |
| [`Physics y PhysicsWorld`](#/es/api/physics) | `PhysicsWorld.h` | Fuerzas, impulsos, velocidades, articulaciones, contactos, raycasts, shape casts y overlaps en JoltPhysics. |
| [`Destruction y Cloth`](#/es/api/destruction-and-cloth) | `Destruction.h`, `Cloth.h` | Impactos y explosiones Voronoi/Blast, límite de escombros, agarre de tela, viento, impulsos y eventos de rasgado. |
| [`Animator y AnimatorInstance`](#/es/api/animation) | `Animation.h` | Reproducción de clips esqueléticos, `CrossFade`, matrices de huesos para sockets, evaluación puntual y eventos. |
| [`NavMesh y NavMeshWorld`](#/es/api/navmesh) | `NavMeshWorld.h` | Horneado Recast/Detour, búsqueda de caminos, raycasts y agentes de DetourCrowd. |

## Audio, UI y Servicios de Plataforma

| Clase / Namespace | Header | Resumen |
| --- | --- | --- |
| [`Audio y AudioEngine`](#/es/api/audio) | `Audio.h` | Reproducción 2D/3D, one-shots, `SoundCueAsset` aleatorios, grupos de mezcla, ducking y oclusión física. |
| [`GameUI y UISystem`](#/es/api/game-ui) | `UISystem.h`, `UIComponents.h` | Controles de Canvas en pantalla: botones, texto, imágenes, barras de relleno, sliders, toggles, layout y foco. |
| [`SaveSystem, SaveData y PlayerPrefs`](#/es/api/save-and-prefs) | `SaveSystem.h`, `PlayerPrefs.h` | Ranuras de guardado atómicas, `SaveData` tipado, `GameSettings` y `PlayerPrefs` al estilo Unity. |
| [`Loc, PlatformServices y JobSystem`](#/es/api/localization-and-platform) | `Localization.h`, `PlatformServices.h`, `JobSystem.h` | Cadenas multi-idioma, logros/estadísticas/nube/iconos de tienda y pool de hilos compartido. |

## Assets, Renderizado y Plataforma

| Clase / Namespace | Header | Resumen |
| --- | --- | --- |
| [`ComponentRegistry y ScriptRunner`](#/es/api/component-registry) | `ComponentRegistry.h`, `ScriptRunner.h` | Registro categorizado con `RegisterComponent<T>()` y planificador del ciclo de vida de scripts. |
| [`AssetManager, Materiales, Probes e Impostors`](#/es/api/assets-and-materials) | `Assets.h`, `AssetRegistry.h`, `Material.h`, `Particles.h`, `LightProbes.h`, `Impostor.h` | Registro de assets por GUID, carga asíncrona de mallas/texturas, materiales `.zealmat`, partículas GPU, Light Probes SH L2 e impostors. |
| [`Zeal::Platform, CrashHandler y ZealBoot`](#/es/api/platform-and-boot) | `Platform.h`, `CrashHandler.h`, `ZealBoot.h`, `EngineAPI.h` | Abstracción de SO, `DynamicLibrary`, métricas RAM/VRAM, minidumps de fallos y manifiestos standalone. |

## Consultar Versión del Motor (`EngineAPI.h`)

```cpp
#include "EngineAPI.h"

const char* version = GetEngineVersionString(); // "1.3.0"
int apiVersion = GetRuntimeApiVersion();        // 8
```
