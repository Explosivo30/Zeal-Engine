# Interfaz de ZealEditor

`ZealEditor` está construido con **Dear ImGui**, **ImGuizmo** y el toolkit propio **RebelUI** (superficies oscuras tipo obsidiana, acento crimson `#D11A30` personalizable e iconos vectoriales procedurales). La interfaz soporta **Inglés** y **Español** desde `EditorPreferences`.

## Paneles del Editor

Los paneles viven en `ZealEditor/Panels/` y se acoplan libremente guardando su disposición en `editor-layout.ini`:

| Panel | Archivo | Función |
| --- | --- | --- |
| **Viewport** | `ViewportPanel.cpp` | Cámara 3D interactiva, gizmos de Traslación/Rotación/Escala con ImGuizmo, rejilla, resaltado de selección, overlays de NavMesh/Debug y controles Play/Pause/Stop. |
| **Hierarchy** | `HierarchyPanel.cpp` | Árbol de `GameObject` de la escena con emparentamiento por arrastre, visibilidad, indicadores de instancias prefab y selección múltiple. |
| **Inspector** | `InspectorPanel.cpp` | Muestra `Transform`, componentes integrados (`Light`, `Camera`, `Collider`, `RigidBody`, `Joint`, `Destructible`, `Cloth`, `Animator`, `AudioSource`, `UI`, `NavMesh`, etc.) y campos reflejados mediante `SerializeFields()`. |
| **Project** | `ProjectPanel.cpp` | Navegador de assets (`Assets/` y `Scripts/`) con vista de lista o miniaturas, búsqueda, creación de assets y arrastre a escena o inspector. |
| **Console** | `ConsolePanel.cpp` | Visor de logs en tiempo real para `Debug::Log`, `LogWarning`, `LogError`, diagnósticos de compilación de `LiveScripts` y eventos de Collab. Soporta colapso y limpieza al pulsar Play. |
| **Scene Settings** | `SceneSettingsPanel.cpp` | Luz ambiental, color de fondo, niebla exponencial y de altura (`SceneFog`), `DayNightCycle` y límite global de escombros (`maxActiveDebris`). |
| **Materials Inspector** | `MaterialsInspector.cpp` | Edición de archivos `.zealmat` (`StandardPBR`, `StylizedToon`, `Unlit`, `Custom`), ranuras de texturas y cola de render. |
| **Prefab Inspector** | `PrefabInspector.cpp` | Inspección de overrides de prefabs vinculados (`PrefabSystem::ComputeOverrides`) con acciones **Apply**, **Revert**, revertir campo individual y **Unpack**. |
| **Impostor Inspector** | `ImpostorInspector.cpp` | Configuración de `ImpostorBakeSettings` y horneado de atlas octaédricos (`.zealimp`) para mallas. |
| **Profiler** | `ProfilerPanel.cpp` | Tiempos de frame en tiempo real, métricas de pases CPU/GPU y contadores de entidades, voces de audio y escombros (`EditorProfiler.h`). |
| **History** | `HistoryPanel.cpp` | Pila de comandos Deshacer/Rehacer (`EditCommand`) para cambios de escena. |
| **Build Game Dialog** | `BuildGameDialog.cpp` | Configura `Zeal::BuildSpec` (`game.zbuild`) y ejecuta `GamePackager::Package()` para Windows x64 o Linux x64. |

## Controles del Viewport y Modo Play

- **Navegación de cámara**: Mantén el botón derecho en el Viewport para volar con `WASD` + `Q`/`E` y ajusta la velocidad con la rueda del ratón.
- **Gizmos de transformación**: Alterna entre **Mover**, **Rotar** y **Escalar**, espacio **Local / Mundo** y ajuste a rejilla desde la barra superior del viewport.
- **Play / Pause / Stop**:
  - Al pulsar **Play**, el editor guarda una instantánea de la escena de edición, enlaza `PhysicsWorld`, `DestructionWorld`, `ClothWorld`, `NavMeshWorld`, `AudioEngine`, `UISystem`, `SceneManager`, `SaveSystem`, `Loc` y `PlatformServices`, e instancia todos los scripts C++ adjuntos.
  - Al pulsar **Stop**, silencia las voces de audio, libera los mundos de simulación y restaura intacta la escena previa a Play.
  - El tinte opcional de modo Play (`playModeTintEnabled`) resalta visualmente el marco del editor para distinguir cambios temporales de los guardados.

## Preferencias del Editor

Se guardan automáticamente en `Zeal::Platform::PreferencesFilePath()` (`EditorPreferences.h`):

- **Idioma**: Inglés (`en`) o Español (`es`)
- **Presets de tema**: `Crimson` (`#D11A30`), `Cobalt`, `Emerald`, `Amber`, `Violet`, `Slate` o color RGB `Custom`, además de `surfaceLift` y `rounding`
- **Editor de código externo**: Ruta a VS Code, Visual Studio o CLion al abrir scripts
- **Autoguardado**: Intervalo configurable (`autosaveEnabled`, `autosaveIntervalMinutes`)
- **Escenas recientes**: Historial de las últimas 8 escenas `.zealscene` abiertas
