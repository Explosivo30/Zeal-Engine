# Construcción de Geometría CSG

Zeal-Engine incluye un sistema no destructivo de **Geometría Constructiva de Sólidos (CSG)** para blockout y diseño de niveles (`EngineRuntimeZeal/Csg.h`, `ZealEditor/EditorCsg.cpp`, `CsgInspector.cpp`, `CsgViewportTools.cpp`) que evalúa operaciones ordenadas de brushes en una malla en tiempo real con materiales por cara, controles UV, Deshacer/Rehacer y bloqueos colaborativos.

> [!NOTE]
> La edición CSG se encuentra en desarrollo activo en la rama `feature/GeometryConstruction` junto con **Collab Protocol v2**.

## Modelo de Datos (`CsgGroupComponent`)

Añade un `CsgGroupComponent` a un `GameObject` para gestionar una lista ordenada de operaciones `CsgBrush`:

- **`CsgOperation`**:
  - `Add` — Suma volumen sólido (paredes, losas, rampas, escaleras).
  - `Subtract` — Recorta puertas, ventanas o huecos sobre brushes anteriores (o sobre un `targetBrushId` / `targetFaceIndex` concreto).
  - `Intersect` — Conserva únicamente el volumen solapado.
- **`CsgShape`**: `Box`, `Wedge` (rampa), `Stairs` (con `stairSteps` configurable) y `Prism`.
- **`CsgCutDepthMode`**:
  - `Through` — Atraviesa completamente el grosor del brush objetivo.
  - `Manual` — Recorta hasta una profundidad explícita (`manualDepth`) en metros.
- **Materiales por Cara (`CsgFaceMaterial`)**: Cada brush define un `defaultMaterial` y sobrescrituras opcionales por cara (`faceMaterials`) con `uvScale`, `uvOffset` y `uvRotationDeg`.

## Herramientas en el Viewport

Al activar un grupo CSG en `ZealEditor`, la barra del viewport muestra las herramientas de creación y los modos de selección:

| Herramienta | Flujo de uso |
| --- | --- |
| **Pared (Wall)** | Arrastra la huella sobre el suelo, suelta, mueve el ratón para ajustar la altura y confirma. |
| **Recortar (Cut)** | Arrastra un rectángulo de puerta o ventana directamente sobre cualquier cara CSG. Alterna entre **Atravesar** y **Manual Z** antes de confirmar. |
| **Rampa (Ramp)** | Arrastra la huella, ajusta la altura, pulsa **`Q`** para rotar la dirección de subida (`0° / 90° / 180° / 270°`) y confirma. |
| **Escalera (Stairs)** | Arrastra la huella, define altura y número de **Escalones**, pulsa **`Q`** para orientar la subida y confirma. |

### Modos de Selección

| Modo | Uso |
| --- | --- |
| **1 Pieza** | Selecciona, mueve, rota o escala brushes individuales (`CsgBrush`) con su propio gizmo de pieza. |
| **2 Cara** | Haz clic en cualquier cara y arrastra su manejador 3D para empujar/estirar su grosor, o edita su material y escala/desplazamiento/rotación UV en el Inspector. |
| **3 Grupo** | Mueve o rota el objeto completo del grupo CSG como una sola unidad. |

### Atajos de Gestos

| Tecla | Acción |
| --- | --- |
| `Q` | Rotar dirección de subida `90°` (Rampa / Escalera) |
| `Intro` (`Enter`) | Confirmar la creación o recorte actual |
| `Esc` | Cancelar el gesto activo sin modificar el grupo |

## Primitivas de Blockout y Auto-Rebuild

Además de grupos CSG, `ZealEditor` incorpora **primitivas de blockout** listas para usar (`builtin:cube`, `builtin:plane`, `builtin:sphere`, `builtin:cylinder`, `builtin:capsule`, `builtin:ramp`) con sus colisionadores por defecto (`Box`, `Sphere`, `Capsule`, `ConvexHull`).

Los grupos CSG soportan **Auto-rebuild** al editar (o botón manual **Reconstruir** para grupos grandes), crean instancias independientes para Play (`UnregisterPlayCsgMeshes()` al salir) y almacenan el origen de cada triángulo (`CsgTriangleOrigin`) para que los raycasts del viewport (`RaycastCsgBuild()`) identifiquen al instante el brush y la cara.

## Advertencias y Edición Colaborativa (Protocol v2)

- **Advertencias de Orden (`CsgBrushWarning`)**: Los recortes sustractivos señalan `MissingTarget` o `OrderedBeforeTarget` en el Inspector si falta el objetivo o aparece después del recorte.
- **Bloqueos / Leases CSG**: Bajo **Collab Protocol v2** (`kCollabProtocolVersion = 2`, capacidad `CollabCap_CsgGroups`), editar un grupo CSG solicita un lease autoritativo (`CsgGroupLockRequest`) y confirma cambios versionados (`CsgGroupCommit` con `expectedVersion`). Los conflictos se rechazan devolviendo el estado autoritativo del `GameObject`.

## Referencia API Relacionada

- [Csg, AsyncSceneLoadOperation y LoadProfiler](#/es/api/csg-and-loading)
- [Interfaz de ZealEditor](#/es/manual/editor-interface)
