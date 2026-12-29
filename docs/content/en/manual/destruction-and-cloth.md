# Destruction (Blast) & PBD Cloth

Zeal-Engine ships two specialized real-time simulation subsystems in `EngineRuntimeZeal`: **Voronoi / NVIDIA Blast Destruction** (`Destruction.h`) and **Multithreaded Position-Based Dynamics (PBD) Cloth** (`Cloth.h`).

## Structural Destruction (`DestructionWorld`)

### Architecture

- **Authoring & Fracture**: `VoronoiFracturer::FractureBox()` clips boxes natively in C++17 across `Zeal::JobSystem::ParallelFor`, while `VoronoiFracturer::FractureMesh()` uses **NVIDIA Blast** on arbitrary closed LOD0 meshes. Results can be pre-baked to `.zealfracture` files (`FractureAsset`) so Play Mode and `ZealPlayer` swap instantaneously.
- **Pure Support Graph (No Joint Explosion)**: Instead of creating hundreds of unstable fixed joints, `DestructionWorld` maintains a structural **Support Graph** (`FractureSupportEdge`) between anchored faces (`FractureAnchor`: `AnchorBottom`, `AnchorTop`, `AnchorLeft`, `AnchorRight`, `AnchorFront`, `AnchorBack`). When an impact breaks bonds, a BFS traversal finds any unsupported island of chunks and atomically converts them into dynamic rigid-body debris.
- **Debris Budget & BroadPhase Isolation**: `Scene::maxActiveDebris` (default `512`) caps active detached chunks globally, `maxTimerDestruction` despawns old debris, and `debrisCollideWithDebris = false` places debris on a dedicated Jolt broadphase layer so rubble does not stall the solver.

### `DestructibleComponent` Key Fields

| Field | Default | Description |
| --- | --- | --- |
| `anchor` | `AnchorBottom` | Bitmask of anchored faces keeping unbroken chunks supported. |
| `chunks` / `seed` | `24` / `1337` | Target Voronoi cell count and deterministic RNG seed. |
| `internalStrength` | `100.0` | Bond strength between neighboring chunks in the Support Graph. |
| `impactThreshold` | `8.0` | Minimum collision impulse required to damage/fracture the object automatically. |
| `fractureToughness` | `0.0` | Cumulative damage threshold required before the first fracture occurs. |
| `insideMaterial` / `outsideMaterial` | — | Dual-submesh `.zealmat` keys (submesh `0` = exterior, submesh `1` = fractured interior). |
| `bakedAsset` | — | Optional `.zealfracture` cache file path. |

### Triggering Destruction from C++

```cpp
#include "Component.h"
#include "Destruction.h"

// Trigger a radial explosion at world position
Destruction::ApplyExplosion({0.0f, 1.5f, 0.0f}, 6.0f, 45.0f);

// Or target a specific destructible object
Destruction::ApplyImpact(targetId, hitPoint, impulseVec, 0.75f);
```

Scripts on the destructible object receive `Component::OnEvent("Destruction.Fractured", const DestructionFractureEvent*)` and `Component::OnEvent("Destruction.ChunkDetached", const DestructionChunkDetachedEvent*)`.

---

## PBD Cloth (`ClothWorld`)

`ClothWorld` (`EngineRuntimeZeal/Cloth.h`) simulates deformable fabric using **Position-Based Dynamics (PBD)** parallelized via **Graph Coloring** on `Zeal::JobSystem`, with double-buffered dynamic GPU mesh updates.

### Key Capabilities

- **Procedural or Mesh-Based**: Leave `GameObject::mesh` empty (or `"builtin:cloth_plane"`) to generate a `gridCols × gridRows` plane of `planeSize`, or attach to a custom cloth mesh.
- **Pinning Modes (`ClothPinningMethod`)**: `None`, `TopVerticesByY` (pins the top `topVerticesPinPercentage` of vertices), or `CustomIndices` (`customFixedVertexIndices`).
- **Stretch Control**: Combines PBD `stiffnessFactor`, `stretchDamping` (damps relative stretch velocity without damping rigid swing motion), and a hard `maxStretchPercent` geometric limiter.
- **Scene Collisions**: Resolves cloth particles against scene `Sphere`, `Box` (OBB), and `Capsule` colliders filtered by `collisionLayerMask` and padded by `collisionOffset`.
- **Topological Tearing**: Enable `allowTearing = true` with `tearStretchRatio`, `minTearExtension`, and `maxTears` (`-1` = unlimited). When fabric rips, `ClothWorld` splits the mesh topology live and dispatches `Component::OnEvent("Cloth.Torn", const ClothTearEvent*)`.
- **Interactive Grabbing & Wind**: Use `Cloth::TryBeginGrab()`, `Cloth::MoveGrab()`, `Cloth::EndGrab()`, `Cloth::AddImpulse()`, and `Cloth::SetWind()` from gameplay scripts.

## Related API Reference

- [Destruction & Cloth API](#/en/api/destruction-and-cloth)
