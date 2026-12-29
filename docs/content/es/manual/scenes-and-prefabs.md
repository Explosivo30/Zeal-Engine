# Escenas, GameObjects y Prefabs

Un mundo en Zeal-Engine se representa mediante `Scene`, que almacena un vector plano de estructuras `GameObject` (`Scene::objects`) indexado por ID `uint32_t`, junto con la configuración global de `SceneLighting`, `SceneFog`, `DayNightCycle` y `SceneView`.

## Composición de un GameObject

En lugar de herencias profundas, cada `GameObject` contiene sus datos base de transformación/render, componentes integrados como `std::optional<T>` y la lista de scripts C++ adjuntos:

| Categoría | Componentes Integrados en `GameObject` |
| --- | --- |
| **Renderizado** | `mesh`, `texture`, `materials` (ranuras `.zealmat`), `LightComponent`, `CameraComponent`, `DecalComponent`, `LightProbeGroupComponent`, `ParticleSystemComponent` |
| **Física y Simulación** | `ColliderComponent`, `RigidBodyComponent`, `JointComponent`, `PlayerComponent`, `DestructibleComponent`, `ClothComponent` |
| **Animación e IA** | `SkinnedMeshRendererComponent`, `AnimatorComponent`, `NavMeshSurfaceComponent`, `NavMeshAgentComponent` |
| **Audio** | `AudioListenerComponent`, `AudioSourceComponent` |
| **Interfaz de Usuario** | `UICanvasComponent`, `RectTransformComponent`, `UIImageComponent`, `UITextComponent`, `UIButtonComponent`, `UISliderComponent`, `UIToggleComponent` |
| **Metadatos y Scripting** | `id`, `parent`, `name`, `tag`, `visible`, `meshVisible`, `includeInNavMesh`, `dontDestroyOnLoad`, `timeChannel`, `timeScale`, `scripts`, `scriptFields`, `PrefabInstanceData` |

## Jerarquía y Caché de Matrices de Mundo

- Cada `GameObject` guarda el ID de su padre (`parent == 0` indica objeto raíz).
- `Scene::WorldMatrix(id)` resuelve las matrices padre-hijo usando una caché versionada (`WorldMatrixCache`) y recalcula únicamente los subárboles sucios (`MarkTransformDirty(id)`).
- `Scene::IsVisible(id)` evalúa toda la jerarquía: ocultar un padre oculta a sus descendientes.
- `meshVisible = false` con `visible = true` permite mantener colisionadores o volúmenes trigger activos sin dibujar geometría.

## Serialización y Transiciones de Escena

Las escenas se serializan a JSON legible (`.zealscene`) mediante `Scene::Save()` y `Scene::Load()`. En tiempo de ejecución, los scripts cambian de escena a través de `SceneManager`:

```cpp
#include "Component.h"
#include "SceneManager.h"

class PortalNivel : public Component {
public:
    using Component::Component;

    void OnTriggerEnter(ScriptGameObject other) override {
        if (other.CompareTag("Player")) {
            // Carga síncrona o asíncrona por nombre de escena o ruta relativa
            SceneManager::LoadSceneAsync("Level2");
        }
    }
};
```

### Objetos Persistentes (`DontDestroyOnLoad`)

Al llamar a `gameObject.DontDestroyOnLoad()` (o `SceneManager::DontDestroyOnLoad(gameObject)`), el objeto, sus hijos y sus instancias activas de `Component` sobreviven al cambio de escena. Tras cargar la nueva escena, `ScriptRunner::RetainPersistent()` remapea automáticamente los IDs internos (`Component::RemapOwnerId`) usando `SceneManager::LastPersistentIdMap()`.

## Prefabs Vinculados y Overrides

`PrefabSystem` implementa prefabs vinculados al estilo Unity (`.prefab`):

1. **Guardar y Vincular**: `PrefabSystem::SaveAndLinkPrefab()` guarda un subárbol como `.prefab` y vincula los objetos activos a su GUID.
2. **Prefabs Anidados**: `PrefabSystem::InstantiateLinked()` resuelve recursivamente prefabs anidados dentro de otros prefabs.
3. **Overrides por Campo**: Modificar propiedades en una instancia registra diferencias respecto al `.prefab` original. `PrefabSystem::ComputeOverrides()` devuelve la lista de diferencias activas (`PrefabFieldOverride`).
4. **Apply, Revert y Unpack**:
   - `ApplyInstance()` guarda los cambios de la instancia en el `.prefab` y los propaga a las instancias hermanas conservando los overrides propios de cada una (`PropagatePrefabChanges()`).
   - `RevertInstance()` y `RevertField()` restablecen todos los overrides o un campo concreto.
   - `UnpackInstance(scene, rootId, completely)` rompe el vínculo con el prefab (conservando prefabs anidados si `completely == false`, o eliminando todos los vínculos si `completely == true`).

## Referencia API Relacionada

- [Scene, SceneManager y PrefabSystem](#/es/api/scene-and-prefabs)
- [ScriptGameObject](#/es/api/gameobject)
- [ScriptTransform](#/es/api/transform)
