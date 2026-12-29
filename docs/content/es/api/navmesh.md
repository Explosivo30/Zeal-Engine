# NavMesh y NavMeshWorld

**Headers:** `#include "NavMeshWorld.h"`, `#include "NavMeshComponents.h"` · **Módulo:** `EngineRuntimeZeal`

API de navegación, búsqueda de rutas, consultas espaciales y evitación local de multitudes basada en Recast, Detour y DetourCrowd.

## Namespace `NavMesh::` (Fachada de Scripts)

| Firma | Descripción |
| --- | --- |
| `bool NavMesh::HasNavMesh()` | Devuelve `true` si la escena activa tiene un NavMesh cargado. |
| `std::optional<glm::vec3> NavMesh::SamplePosition(const glm::vec3& position, float searchRadius = 2.0f)` | Encuentra el punto navegable más cercano dentro de `searchRadius`. |
| `bool NavMesh::FindPath(const glm::vec3& start, const glm::vec3& end, std::vector<glm::vec3>& outWaypoints)` | Calcula una lista de waypoints en línea recta desde `start` hasta `end`. |
| `bool NavMesh::Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHitPoint = nullptr)` | Comprueba si el segmento choca con un borde del NavMesh (`true` si está bloqueado). |
| `bool NavMesh::SetDestination(uint32_t objectId, const glm::vec3& target)` | Asigna un destino a un `GameObject` con `NavMeshAgentComponent`. |
| `void NavMesh::Stop(uint32_t objectId)` | Detiene el desplazamiento actual del agente. |
| `bool NavMesh::Warp(uint32_t objectId, const glm::vec3& position)` | Teletransporta un agente limpiamente a `position` reiniciando su velocidad. |
| `bool NavMesh::HasPath(uint32_t objectId)` | Devuelve `true` mientras el agente siga una ruta activa. |
| `float NavMesh::RemainingDistance(uint32_t objectId)` | Devuelve la distancia restante estimada en metros hasta el destino. |
| `glm::vec3 NavMesh::Velocity(uint32_t objectId)` | Devuelve el vector de velocidad actual del agente en DetourCrowd. |

## `NavMeshWorld` (Clase de Motor / Herramientas)

| Firma | Descripción |
| --- | --- |
| `bool BakeFromScene(const Scene&, AssetManager*, const NavMeshSurfaceComponent& settings)` | Hornea un NavMesh navegable a partir de la geometría estática (`includeInNavMesh == true`). |
| `bool BakeFromTriangles(const std::vector<glm::vec3>& vertices, const std::vector<int>& indices, const NavMeshSurfaceComponent& settings)` | Horneado de bajo nivel a partir de triángulos en espacio de mundo. |
| `bool SaveToFile(const std::filesystem::path& path) const` / `LoadFromFile(path)` | Persistencia binaria atómica de caché `.zealnav`. |
| `NavMeshBakeStats Stats() const` | Devuelve `{ polygonCount, vertexCount, triangleInputCount, valid }`. |
| `void DrawDebugOverlay(const glm::vec3& color = {0.18f, 0.78f, 0.96f}) const` | Envía las aristas cacheadas del NavMesh a `Debug::DrawLine`. |

## Ejemplo

```cpp
if (NavMesh::HasNavMesh()) {
    if (auto validPoint = NavMesh::SamplePosition({12.0f, 0.0f, -4.0f}, 3.0f)) {
        NavMesh::SetDestination(gameObject.Id(), *validPoint);
    }
}
```
