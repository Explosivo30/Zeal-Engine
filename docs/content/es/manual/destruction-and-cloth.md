# Destrucción (Blast) y Telas PBD

Zeal-Engine incorpora dos subsistemas especializados de simulación en tiempo real dentro de `EngineRuntimeZeal`: **Destrucción Voronoi / NVIDIA Blast** (`Destruction.h`) y **Telas PBD Multihilo** (`Cloth.h`).

## Destrucción Estructural (`DestructionWorld`)

### Arquitectura

- **Generación de Fractura**: `VoronoiFracturer::FractureBox()` recorta cajas de forma nativa en C++17 sobre `Zeal::JobSystem::ParallelFor`, mientras que `VoronoiFracturer::FractureMesh()` usa **NVIDIA Blast** sobre mallas cerradas arbitrarias (LOD0). Los resultados pueden pre-hornearse en archivos `.zealfracture` (`FractureAsset`) para intercambio instantáneo en Play y `ZealPlayer`.
- **Grafo de Soporte Puro (sin explosión de Joints)**: En lugar de crear cientos de `FixedJoint` inestables, `DestructionWorld` mantiene un **Support Graph** (`FractureSupportEdge`) conectado a caras ancladas (`FractureAnchor`: `AnchorBottom`, `AnchorTop`, `AnchorLeft`, `AnchorRight`, `AnchorFront`, `AnchorBack`). Cuando un impacto rompe enlaces, un recorrido BFS detecta las islas sin soporte y las convierte atómicamente en escombros dinámicos.
- **Presupuesto de Escombros y Aislamiento de BroadPhase**: `Scene::maxActiveDebris` (por defecto `512`) limita globalmente los fragmentos sueltos, `maxTimerDestruction` limpia escombros antiguos y `debrisCollideWithDebris = false` coloca los fragmentos en una capa de BroadPhase separada para evitar que saturen el solver de Jolt.

### Campos Principales de `DestructibleComponent`

| Campo | Defecto | Descripción |
| --- | --- | --- |
| `anchor` | `AnchorBottom` | Máscara de caras ancladas que mantienen estable la estructura intacta. |
| `chunks` / `seed` | `24` / `1337` | Número objetivo de celdas Voronoi y semilla determinista. |
| `internalStrength` | `100.0` | Resistencia de los enlaces entre fragmentos vecinos en el Support Graph. |
| `impactThreshold` | `8.0` | Impulso mínimo de colisión para dañar o fracturar automáticamente. |
| `fractureToughness` | `0.0` | Daño acumulado requerido antes de producirse la primera fractura. |
| `insideMaterial` / `outsideMaterial` | — | Claves `.zealmat` de doble submalla (submalla `0` = exterior, submalla `1` = interior fracturado). |
| `bakedAsset` | — | Ruta opcional a la caché `.zealfracture`. |

### Activar Destrucción desde C++

```cpp
#include "Component.h"
#include "Destruction.h"

// Explosión radial en una posición de mundo
Destruction::ApplyExplosion({0.0f, 1.5f, 0.0f}, 6.0f, 45.0f);

// O impacto directo sobre un objeto destructible concreto
Destruction::ApplyImpact(targetId, hitPoint, impulseVec, 0.75f);
```

Los scripts adjuntos reciben `Component::OnEvent("Destruction.Fractured", const DestructionFractureEvent*)` y `Component::OnEvent("Destruction.ChunkDetached", const DestructionChunkDetachedEvent*)`.

---

## Telas PBD (`ClothWorld`)

`ClothWorld` (`EngineRuntimeZeal/Cloth.h`) simula tejidos deformables mediante **Position-Based Dynamics (PBD)** paralelizado con **Graph Coloring** sobre `Zeal::JobSystem` y actualización de malla GPU con doble buffer.

### Capacidades Clave

- **Plano Procedural o Malla Propia**: Deja `GameObject::mesh` vacío (o `"builtin:cloth_plane"`) para generar una malla `gridCols × gridRows` de tamaño `planeSize`, o usa una malla personalizada.
- **Modos de Fijación (`ClothPinningMethod`)**: `None`, `TopVerticesByY` (fija el porcentaje superior `topVerticesPinPercentage`) o `CustomIndices` (`customFixedVertexIndices`).
- **Control de Estiramiento**: Combina rigidez PBD (`stiffnessFactor`), amortiguación relativa de estiramiento (`stretchDamping`, que no frena el balanceo rígido) y un límite geométrico estricto `maxStretchPercent`.
- **Colisiones con la Escena**: Resuelve partículas contra colisionadores `Sphere`, `Box` (OBB) y `Capsule` filtrados por `collisionLayerMask` con margen `collisionOffset`.
- **Rasgado Topológico**: Activa `allowTearing = true` con `tearStretchRatio`, `minTearExtension` y `maxTears` (`-1` = ilimitado). Al rasgarse, divide la topología en tiempo real y envía `Component::OnEvent("Cloth.Torn", const ClothTearEvent*)`.
- **Agarre Interactivo y Viento**: Usa `Cloth::TryBeginGrab()`, `Cloth::MoveGrab()`, `Cloth::EndGrab()`, `Cloth::AddImpulse()` y `Cloth::SetWind()` desde scripts.

## Referencia API Relacionada

- [API de Destruction y Cloth](#/es/api/destruction-and-cloth)
