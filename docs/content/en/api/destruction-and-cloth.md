# Destruction & Cloth

**Headers:** `#include "Destruction.h"`, `#include "Cloth.h"` · **Module:** `EngineRuntimeZeal`

Static gameplay facades bound to `DestructionWorld` (Voronoi / NVIDIA Blast) and `ClothWorld` (multithreaded PBD Cloth) during Play Mode and `ZealPlayer`.

## `Destruction::` Namespace

### Event Payloads (`Component::OnEvent`)

```cpp
// Delivered with eventName == "Destruction.Fractured"
struct DestructionFractureEvent {
    std::uint32_t sourceObjectId = 0;
    std::uint32_t chunkCount = 0;
    std::uint32_t detachedCount = 0;
    Vector3 impactPoint;
};

// Delivered with eventName == "Destruction.ChunkDetached"
struct DestructionChunkDetachedEvent {
    std::uint32_t sourceObjectId = 0;
    std::uint32_t chunkObjectId = 0;
    std::uint32_t chunkIndex = 0;
};
```

### Functions

| Signature | Description |
| --- | --- |
| `void Destruction::ApplyImpact(uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius = 0.75f)` | Queues a localized impact on a `DestructibleComponent` object, damaging Support Graph bonds within `radius`. |
| `void Destruction::ApplyExplosion(const Vector3& center, float radius, float impulse)` | Queues a radial explosion affecting all destructible objects and detached chunks inside `radius`. |
| `void Destruction::FractureObject(uint32_t objectId)` | Forces immediate atomic fracture swap of `objectId` on the next step boundary. |
| `bool Destruction::IsFractured(uint32_t objectId)` | Returns `true` if `objectId` has already been fractured. |
| `std::size_t Destruction::ActiveDebrisCount()` | Returns the total number of live detached debris chunks in the scene. |
| `void Destruction::SetMaxActiveDebris(int maxDebris)` / `GetMaxActiveDebris()` | Configures or queries the global debris budget (`Scene::maxActiveDebris`, default `512`). |

---

## `Cloth::` Namespace

### Event Payload (`Component::OnEvent`)

```cpp
// Delivered with eventName == "Cloth.Torn"
struct ClothTearEvent {
    std::uint32_t objectId = 0;
    int tearCount = 0;
    Vector3 worldPoint;
};
```

### Functions

| Signature | Description |
| --- | --- |
| `bool Cloth::TryBeginGrab(uint32_t objectId, const Vector3& rayOrigin, const Vector3& rayDirection, Vector3& outAnchor)` | Raycasts against the cloth mesh and pins the closest particle for interactive dragging; writes hit point to `outAnchor`. |
| `void Cloth::MoveGrab(uint32_t objectId, const Vector3& worldTarget)` | Moves the currently grabbed cloth particle toward `worldTarget`. |
| `void Cloth::EndGrab(uint32_t objectId)` | Releases the active cloth grab. |
| `void Cloth::AddImpulse(uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius = 0.5f)` | Applies a localized velocity impulse to cloth particles within `radius`. |
| `void Cloth::SetWind(uint32_t objectId, const Vector3& wind, float turbulence = 0.35f)` | Updates the cloth's directional wind vector and turbulence factor live. |
| `int Cloth::GetTearCount(uint32_t objectId)` | Returns total topological tears that have occurred on `objectId`. |

## Example: Reacting to Destruction & Cloth Events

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
