# CSG Geometry Construction

Zeal-Engine includes a non-destructive **Constructive Solid Geometry (CSG)** blockout and level-building system (`EngineRuntimeZeal/Csg.h`, `ZealEditor/EditorCsg.cpp`, `CsgInspector.cpp`, `CsgViewportTools.cpp`) that turns ordered brush operations into a real-time mesh with per-face materials, UV controls, Undo/Redo, and collaborative editing locks.

> [!NOTE]
> CSG editing is currently in active development on the `feature/GeometryConstruction` branch alongside **Collab Protocol v2**.

## Data Model (`CsgGroupComponent`)

Attach a `CsgGroupComponent` to a `GameObject` to manage an ordered stack of `CsgBrush` operations:

- **`CsgOperation`**:
  - `Add` — Adds solid volume (walls, slabs, ramps, stairs).
  - `Subtract` — Carves doorways, windows, or recesses out of earlier brushes (or a specific `targetBrushId` / `targetFaceIndex`).
  - `Intersect` — Retains only overlapping volume.
- **`CsgShape`**: `Box`, `Wedge` (ramp), `Stairs` (configurable `stairSteps`), and `Prism`.
- **`CsgCutDepthMode`**:
  - `Through` — Punches cleanly through the entire target brush thickness.
  - `Manual` — Carves to an explicit `manualDepth` in meters.
- **Per-Face Materials (`CsgFaceMaterial`)**: Each brush has a `defaultMaterial` and optional per-face overrides (`faceMaterials`) with `uvScale`, `uvOffset`, and `uvRotationDeg`.

## Viewport Tools & Workflow

When a CSG group is active in `ZealEditor`, the viewport toolbar exposes creation tools and selection modes:

| Tool | Workflow |
| --- | --- |
| **Wall** | Click and drag footprint on the ground plane, release, move mouse to set height, confirm. |
| **Cut** | Drag a doorway or window rectangle directly onto any CSG face. Toggle **Through** vs **Manual Z** depth before confirming. |
| **Ramp** | Drag footprint, set height, press **`Q`** to cycle ascent direction (`0° / 90° / 180° / 270°`), confirm. |
| **Stairs** | Drag footprint, set height and **Steps** count, press **`Q`** to rotate ascent direction, confirm. |

### Selection Modes

| Mode | Purpose |
| --- | --- |
| **1 Piece** | Select, move, rotate, or scale individual `CsgBrush` walls, ramps, stairs, or cutouts with a dedicated piece gizmo. |
| **2 Face** | Click any brush face and drag its 3D handle to push/pull thickness, or edit that face's material and UV tiling/offset/rotation in the Inspector. |
| **3 Group** | Move or rotate the entire CSG group object as a single unit. |

### Gesture Shortcuts

| Key | Action |
| --- | --- |
| `Q` | Rotate ascent direction by `90°` (Ramp / Stairs tools) |
| `Enter` | Confirm active brush or cut gesture |
| `Esc` | Cancel active gesture without modifying the group |

## Blockout Primitives & Auto-Rebuild

In addition to CSG groups, `ZealEditor` also ships ready-to-use **blockout mesh primitives** (`builtin:cube`, `builtin:plane`, `builtin:sphere`, `builtin:cylinder`, `builtin:capsule`, `builtin:ramp`) with matching default colliders (`Box`, `Sphere`, `Capsule`, `ConvexHull`).

CSG groups support **Auto-rebuild** while editing (or manual **Rebuild** for very complex groups), rebuild seamlessly into dedicated Play instances (`UnregisterPlayCsgMeshes()` on exit), and generate collision/triangle origin metadata (`CsgTriangleOrigin`) so viewport raycasts (`RaycastCsgBuild()`) map straight back to the owning brush and face.

## Warnings & Collaborative Editing (Protocol v2)

- **Ordering Warnings (`CsgBrushWarning`)**: Subtractive cuts flag `MissingTarget` or `OrderedBeforeTarget` in the Inspector when a target brush is missing or ordered after the cut.
- **CSG Edit Leases**: Under **Collab Protocol v2** (`kCollabProtocolVersion = 2`, capability `CollabCap_CsgGroups`), editing a CSG group acquires an authoritative lease (`CsgGroupLockRequest`) and commits versioned changes (`CsgGroupCommit` with `expectedVersion`). Conflicting edits are rejected with the authoritative `GameObject` snapshot so peers never overwrite each other's geometry.

## Related API Reference

- [Csg, AsyncSceneLoadOperation & LoadProfiler](#/en/api/csg-and-loading)
- [ZealEditor Workspace](#/en/manual/editor-interface)
