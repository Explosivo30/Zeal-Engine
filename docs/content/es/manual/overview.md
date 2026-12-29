# Arquitectura del Motor

Zeal-Engine es un motor de videojuegos 3D open-source escrito en C++17 bajo licencia **GNU LGPLv2.1**. Separa el runtime principal, el editor 3D, el ejecutable standalone del juego y los scripts C++ de usuario en módulos binarios independientes.

> [!NOTE]
> Versión actual del motor: **v1.3.0** (`kEngineVersionMajor = 1`, `kEngineVersionMinor = 3`, `kEngineVersionPatch = 0`), **Runtime API v8** (`kRuntimeApiVersion = 8`).

## Distribución de Módulos

![Arquitectura de módulos binarios y runtime de Zeal-Engine](assets/diagrams/architecture.svg)

| Módulo | Binario de Salida | Responsabilidad |
| --- | --- | --- |
| `EngineRuntimeZeal` | `EngineRuntimeZeal.dll` / `libEngineRuntimeZeal.so` | Librería compartida que exporta `ENGINE_API`: grafo de escena, matemáticas de Transform, `Component`/`ScriptRunner`, física Jolt, destrucción Blast, telas PBD, animación esquelética, NavMesh Recast/Detour, audio miniaudio, GameUI, `SaveSystem`, localización, `JobSystem`, `PlatformServices` y RHI OpenGL 4.6. |
| `ZealEditor` | `ZealEditor.exe` / `ZealEditor` | Entorno de autoría con ImGui/ImGuizmo, compilación de scripts C++ en vivo (`LiveScripts`), renderer OpenGL 4.6, importadores de assets, inspectores de prefabs/materiales/impostors, edición colaborativa y `GamePackager`. |
| `ZealPlayer` | `ZealPlayer.exe` / `ZealPlayer` | Ejecutable standalone ligero sin dependencias de ImGui. Lee `game.zboot` y `game.zapp`, carga el `GameModule` empaquetado y arranca la escena inicial. |
| `GameModule` | `GameModule.dll` / `libGameModule.so` | Librería C++ cargada dinámicamente y compilada desde la carpeta `Scripts/` del proyecto con tus subclases de `Component` registradas mediante `RegisterScript<T>()`. |
| `Plugins/` | ej. `ZealPlatformSteam` | Plugins opcionales de tiendas/plataformas cargados en tiempo de ejecución mediante la ABI en C de `PlatformServices.h`. |
| `ZealTests` | `ZealTests.exe` / `ZealTests` | Suite de pruebas unitarias y de integración headless registrada en CTest (física, cloth, destrucción, NavMesh, prefabs, UI, GPU culling, impostors, collab y builds del player). |

## Principios de Diseño

- **Identificadores seguros por ID**: Los `GameObject` residen en `Scene::objects`. Los scripts siempre los referencian por su `uint32_t` ID (`ScriptGameObject`, `ScriptTransform`, `GameObjectReference`), de modo que crear o destruir objetos nunca invalida referencias activas.
- **Frontera binaria estable (`ENGINE_API`)**: Las funciones exportadas entre DLLs evitan `std::function` a través de límites binarios y validan compatibilidad mediante `GetRuntimeApiVersion()`.
- **Pool de hilos compartido (`Zeal::JobSystem`)**: JoltPhysics, la fractura Voronoi y la simulación PBD de telas comparten un único pool de workers para evitar contención de hilos.
- **Tiempo Selectivo (`TimeChannels`)**: El tiempo global, los canales independientes (`World`, `Player`, `Enemies`, `Effects`, `UI` o canales propios) y el `timeScale` por objeto controlan de forma coherente scripts, física, animación, partículas y agentes de NavMesh.
- **Propiedad del juego bajo LGPLv2.1**: Tus scripts, assets y `GameModule` compilado pueden ser propietarios y comerciales sin royalties; únicamente las modificaciones directas al núcleo del motor se mantienen abiertas bajo LGPLv2.1.

## Formatos de Archivo del Proyecto

| Extensión | Formato | Uso |
| --- | --- | --- |
| `.zeal` | JSON | Definición de proyecto (ej. `Projects/Starter/Starter.zeal`). |
| `.zealscene` | JSON | Jerarquía de escena, iluminación, niebla, ciclo día/noche y componentes. |
| `.prefab` | JSON | Subárbol reutilizable de `GameObject` con enlace por GUID y seguimiento de overrides. |
| `.zealmat` | JSON | Definición de material (`StandardPBR`, `StylizedToon`, `Unlit`, `Custom`). |
| `.zealcue` | JSON | Definición de `SoundCueAsset` aleatorio ponderado. |
| `.zealnav` | Binario | Caché precalculada de malla de navegación Recast/Detour. |
| `.zealfracture` | Binario | Caché precalculada de fragmentos Voronoi / NVIDIA Blast. |
| `.zealimp` | JSON | Metadatos de impostor octaédrico apuntando a sus atlas de albedo y normal-profundidad. |
| `game.zbuild` | JSON | Receta de compilación del editor guardada en la raíz del proyecto (`Zeal::BuildSpec`). |
| `game.zboot` / `game.zapp` | JSON | Manifiesto de arranque e identidad de la aplicación empaquetados junto a `ZealPlayer`. |

## Páginas Relacionadas

- [Compilación y Primeros Pasos](#/es/manual/getting-started)
- [Scripts C++ en Vivo y Campos](#/es/manual/scripting-overview)
- [Índice de la Scripting API](#/es/api/index)
