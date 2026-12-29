# Navegación y NavMesh

Zeal-Engine integra **Recast**, **Detour** y **DetourCrowd** (`EngineRuntimeZeal/NavMeshWorld.h` y `NavMeshComponents.h`) para horneado de superficies navegables, cálculo de rutas, consultas espaciales y evitación local de multitudes.

## Hornear un NavMesh (`NavMeshSurfaceComponent`)

Añade un `NavMeshSurfaceComponent` a un objeto de escena para definir el volumen de horneado y las restricciones del agente:

| Campo | Descripción |
| --- | --- |
| `agentRadius` / `agentHeight` | Radio mínimo de paso y altura libre necesaria para considerar navegable una zona. |
| `maxSlope` / `maxClimb` | Pendiente máxima transitable (en grados) y altura máxima de escalón (en metros). |
| `cellSize` / `cellHeight` | Resolución de voxelización (celdas más pequeñas ofrecen bordes más precisos con mayor coste de horneado). |
| `useBounds`, `boundsCenter`, `boundsSize` | Volumen envolvente opcional para acotar la región horneada. |
| `showDebugMesh` | Dibuja las aristas de los polígonos del NavMesh en el viewport (`DrawDebugOverlay`). |
| `bakedAsset` | Ruta al archivo binario `.zealnav` persistido para que Play y `ZealPlayer` carguen sin volver a hornear. |

> [!TIP]
> Establece `GameObject::includeInNavMesh = false` en objetos decorativos, vegetación o puertas dinámicas (se hereda en la jerarquía hija) para excluirlos del horneado estático del NavMesh.

## Agentes Autónomos (`NavMeshAgentComponent`)

Añade `NavMeshAgentComponent` a enemigos o NPCs para moverlos por el NavMesh con evitación local de obstáculos y otros agentes:

- `speed`, `acceleration`, `angularSpeed` — Dinámica lineal y angular.
- `radius`, `height` — Huella de colisión del agente en DetourCrowd.
- `stoppingDistance`, `autoBraking` — Frenado suave al aproximarse al destino.
- `updateRotation` — Orienta automáticamente el objeto hacia su vector de velocidad.
- `avoidanceQuality` — Nivel de calidad de la evitación local de multitudes.
- `timeChannel` — Por defecto usa `TimeChannels::Enemies` (`2`), integrándose directamente con mecánicas de cámara lenta o congelación de enemigos.

## Control de Agentes desde C++ (`NavMesh::`)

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

Usa `NavMesh::SamplePosition()` para proyectar coordenadas arbitrarias al punto navegable más cercano, `NavMesh::FindPath()` para obtener la lista de waypoints, `NavMesh::Raycast()` para comprobar línea de paso en el NavMesh y `NavMesh::Warp()` para teletransportar agentes limpiamente.

## Referencia API Relacionada

- [NavMesh y NavMeshWorld](#/es/api/navmesh)
