# Destruction y Cloth

**Headers:** `#include "Destruction.h"`, `#include "Cloth.h"` · **Módulo:** `EngineRuntimeZeal`

Fachadas estáticas de gameplay enlazadas a `DestructionWorld` (Voronoi / NVIDIA Blast) y `ClothWorld` (telas PBD multihilo) durante Play y en `ZealPlayer`.

## Namespace `Destruction::`

### Payloads de Eventos (`Component::OnEvent`)

```cpp
// Enviado con eventName == "Destruction.Fractured"
struct DestructionFractureEvent {
    std::uint32_t sourceObjectId = 0;
    std::uint32_t chunkCount = 0;
    std::uint32_t detachedCount = 0;
    Vector3 impactPoint;
};

// Enviado con eventName == "Destruction.ChunkDetached"
struct DestructionChunkDetachedEvent {
    std::uint32_t sourceObjectId = 0;
    std::uint32_t chunkObjectId = 0;
    std::uint32_t chunkIndex = 0;
};
```

### Funciones

| Firma | Descripción |
| --- | --- |
| `void Destruction::ApplyImpact(uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius = 0.75f)` | Encola un impacto localizado sobre un `DestructibleComponent`, dañando los enlaces del Support Graph dentro de `radius`. |
| `void Destruction::ApplyExplosion(const Vector3& center, float radius, float impulse)` | Encola una explosión radial que afecta a todos los objetos destructibles y escombros dentro de `radius`. |
| `void Destruction::FractureObject(uint32_t objectId)` | Fuerza el intercambio atómico a fragmentos en el siguiente paso de simulación. |
| `bool Destruction::IsFractured(uint32_t objectId)` | Devuelve `true` si `objectId` ya ha sido fracturado. |
| `std::size_t Destruction::ActiveDebrisCount()` | Devuelve el número total de fragmentos desprendidos activos en la escena. |
| `void Destruction::SetMaxActiveDebris(int maxDebris)` / `GetMaxActiveDebris()` | Ajusta o consulta el presupuesto global de escombros (`Scene::maxActiveDebris`, por defecto `512`). |

---

## Namespace `Cloth::`

### Payload de Evento (`Component::OnEvent`)

```cpp
// Enviado con eventName == "Cloth.Torn"
struct ClothTearEvent {
    std::uint32_t objectId = 0;
    int tearCount = 0;
    Vector3 worldPoint;
};
```

### Funciones

| Firma | Descripción |
| --- | --- |
| `bool Cloth::TryBeginGrab(uint32_t objectId, const Vector3& rayOrigin, const Vector3& rayDirection, Vector3& outAnchor)` | Lanza un rayo contra la tela y fija la partícula más cercana para arrastrarla; escribe el punto de agarre en `outAnchor`. |
| `void Cloth::MoveGrab(uint32_t objectId, const Vector3& worldTarget)` | Mueve la partícula agarrada hacia `worldTarget`. |
| `void Cloth::EndGrab(uint32_t objectId)` | Suelta el agarre activo de la tela. |
| `void Cloth::AddImpulse(uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius = 0.5f)` | Aplica un impulso de velocidad a las partículas dentro de `radius`. |
| `void Cloth::SetWind(uint32_t objectId, const Vector3& wind, float turbulence = 0.35f)` | Actualiza el vector de viento y su turbulencia en tiempo real. |
| `int Cloth::GetTearCount(uint32_t objectId)` | Devuelve el total de rasgaduras topológicas ocurridas en `objectId`. |

## Ejemplo: Reaccionar a Eventos de Fractura y Rasgado

```cpp
void OnEvent(const char* eventName, const void* payload) override {
    if (std::strcmp(eventName, "Destruction.Fractured") == 0 && payload) {
        const auto* ev = static_cast<const DestructionFractureEvent*>(payload);
        Audio::PlayOneShot("Audio/concrete_shatter.wav", 1.0f, 1.0f, AudioBus::SFX, glm::vec3(ev->impactPoint), 1.0f);
    } else if (std::strcmp(eventName, "Cloth.Torn") == 0 && payload) {
        const auto* ev = static_cast<const ClothTearEvent*>(payload);
        Audio::PlayOneShot("Audio/fabric_rip.wav", 0.9f, 1.0f, AudioBus::SFX, glm::vec3(ev->worldPoint), 1.0f);
    }
}
```
