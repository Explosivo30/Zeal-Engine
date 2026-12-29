# NavMesh & NavMeshWorld

**Headers:** `#include "NavMeshWorld.h"`, `#include "NavMeshComponents.h"` · **Module:** `EngineRuntimeZeal`

Recast/Detour pathfinding, spatial queries, and DetourCrowd local avoidance API.

## `NavMesh::` Namespace (Gameplay Script Facade)

| Signature | Description |
| --- | --- |
| `bool NavMesh::HasNavMesh()` | Returns `true` if a baked NavMesh is loaded for the active scene. |
| `std::optional<glm::vec3> NavMesh::SamplePosition(const glm::vec3& position, float searchRadius = 2.0f)` | Finds the closest walkable point on the NavMesh within `searchRadius`. |
| `bool NavMesh::FindPath(const glm::vec3& start, const glm::vec3& end, std::vector<glm::vec3>& outWaypoints)` | Computes a straight-path waypoint list from `start` to `end`. |
| `bool NavMesh::Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHitPoint = nullptr)` | Checks whether the segment from `start` to `end` hits a NavMesh boundary edge (`true` if blocked). |
| `bool NavMesh::SetDestination(uint32_t objectId, const glm::vec3& target)` | Assigns a navigation target to a `GameObject` with `NavMeshAgentComponent`. |
| `void NavMesh::Stop(uint32_t objectId)` | Stops the agent's current path movement. |
| `bool NavMesh::Warp(uint32_t objectId, const glm::vec3& position)` | Teleports an agent cleanly onto `position` and resets crowd velocity. |
| `bool NavMesh::HasPath(uint32_t objectId)` | Returns `true` while the agent has an active path. |
| `float NavMesh::RemainingDistance(uint32_t objectId)` | Returns estimated remaining distance in meters to the target. |
| `glm::vec3 NavMesh::Velocity(uint32_t objectId)` | Returns the agent's current crowd steering velocity. |

## `NavMeshWorld` (Engine / Tooling Class)

| Signature | Description |
| --- | --- |
| `bool BakeFromScene(const Scene&, AssetManager*, const NavMeshSurfaceComponent& settings)` | Bakes a walkable NavMesh from static scene geometry (`includeInNavMesh == true`). |
| `bool BakeFromTriangles(const std::vector<glm::vec3>& vertices, const std::vector<int>& indices, const NavMeshSurfaceComponent& settings)` | Low-level NavMesh bake from raw world triangles. |
| `bool SaveToFile(const std::filesystem::path& path) const` / `LoadFromFile(path)` | Atomic binary `.zealnav` cache persistence. |
| `NavMeshBakeStats Stats() const` | Returns `{ polygonCount, vertexCount, triangleInputCount, valid }`. |
| `void DrawDebugOverlay(const glm::vec3& color = {0.18f, 0.78f, 0.96f}) const` | Submits cached NavMesh polygon edges to `Debug::DrawLine`. |

## Example

```cpp
if (NavMesh::HasNavMesh()) {
    if (auto validPoint = NavMesh::SamplePosition({12.0f, 0.0f, -4.0f}, 3.0f)) {
        NavMesh::SetDestination(gameObject.Id(), *validPoint);
    }
}
```
