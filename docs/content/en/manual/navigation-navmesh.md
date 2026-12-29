# Navigation & NavMesh

Zeal-Engine integrates **Recast**, **Detour**, and **DetourCrowd** (`EngineRuntimeZeal/NavMeshWorld.h` and `NavMeshComponents.h`) for walkable surface baking, pathfinding, spatial queries, and multi-agent crowd avoidance.

## Baking a NavMesh (`NavMeshSurfaceComponent`)

Attach a `NavMeshSurfaceComponent` to a scene object to define the baking volume and agent constraints:

| Field | Description |
| --- | --- |
| `agentRadius` / `agentHeight` | Minimum clearance radius and ceiling height required for navigable surfaces. |
| `maxSlope` / `maxClimb` | Maximum walkable slope angle (degrees) and step height (meters). |
| `cellSize` / `cellHeight` | Voxelization resolution (smaller cells produce tighter edges at higher bake cost). |
| `useBounds`, `boundsCenter`, `boundsSize` | Optional bounding volume restricting where the NavMesh is generated. |
| `showDebugMesh` | Draws cached NavMesh polygon edges in the viewport (`DrawDebugOverlay`). |
| `bakedAsset` | Path to the persisted `.zealnav` binary cache so Play Mode and `ZealPlayer` load immediately without re-baking. |

> [!TIP]
> Set `GameObject::includeInNavMesh = false` on decorative props, foliage, or dynamic doors (inherited down child hierarchies) to exclude them from the static NavMesh bake.

## Autonomous Agents (`NavMeshAgentComponent`)

Attach `NavMeshAgentComponent` to AI characters or NPCs to steer them across the baked NavMesh with local obstacle and crowd avoidance:

- `speed`, `acceleration`, `angularSpeed` — Linear and rotational steering dynamics.
- `radius`, `height` — Agent collision footprint in DetourCrowd.
- `stoppingDistance`, `autoBraking` — Smooth deceleration when approaching the target destination.
- `updateRotation` — Automatically faces the movement velocity vector.
- `avoidanceQuality` — Local RVO/crowd avoidance quality level.
- `timeChannel` — Defaults to `TimeChannels::Enemies` (`2`), enabling bullet-time or enemy freeze mechanics automatically.

## Controlling Agents from C++ (`NavMesh::`)

```cpp
#include "Component.h"
#include "NavMeshWorld.h"

namespace {
class EnemyChaser : public Component {
public:
    using Component::Component;

    void Update(float) override {
        if (auto player = gameObject.FindWithTag("Player")) {
            const Vector3 pos = player->GetTransform().GetPosition();
            NavMesh::SetDestination(gameObject.Id(), glm::vec3(pos.x, pos.y, pos.z));
        }
    }
};

const bool registered = RegisterScript<EnemyChaser>("EnemyChaser");
}
```

Use `NavMesh::SamplePosition()` to snap arbitrary world coordinates onto the nearest valid NavMesh point, `NavMesh::FindPath()` for raw waypoint lists, `NavMesh::Raycast()` for line-of-sight checks on the walkable surface, and `NavMesh::Warp()` to teleport an agent cleanly.

## Related API Reference

- [NavMesh & NavMeshWorld](#/en/api/navmesh)
