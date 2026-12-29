# Scenes, GameObjects & Prefabs

A Zeal-Engine world is represented by a `Scene` containing a flat array of `GameObject` structs (`Scene::objects`) indexed by `uint32_t` IDs, together with global `SceneLighting`, `SceneFog`, `DayNightCycle`, and `SceneView` settings.

## GameObject Composition

Instead of deep inheritance hierarchies, every `GameObject` holds core transform/rendering data plus optional `std::optional<T>` built-in components and a list of attached C++ script names:

| Category | Built-in Optional Components on `GameObject` |
| --- | --- |
| **Rendering** | `mesh`, `texture`, `materials` (`.zealmat` slots), `LightComponent`, `CameraComponent`, `DecalComponent`, `LightProbeGroupComponent`, `ParticleSystemComponent` |
| **Physics & Simulation** | `ColliderComponent`, `RigidBodyComponent`, `JointComponent`, `PlayerComponent`, `DestructibleComponent`, `ClothComponent` |
| **Animation & AI** | `SkinnedMeshRendererComponent`, `AnimatorComponent`, `NavMeshSurfaceComponent`, `NavMeshAgentComponent` |
| **Audio** | `AudioListenerComponent`, `AudioSourceComponent` |
| **User Interface** | `UICanvasComponent`, `RectTransformComponent`, `UIImageComponent`, `UITextComponent`, `UIButtonComponent`, `UISliderComponent`, `UIToggleComponent` |
| **Metadata & Scripting** | `id`, `parent`, `name`, `tag`, `visible`, `meshVisible`, `includeInNavMesh`, `dontDestroyOnLoad`, `timeChannel`, `timeScale`, `scripts`, `scriptFields`, `PrefabInstanceData` |

## Hierarchy & World Matrix Caching

- Every `GameObject` stores its parent's ID (`parent == 0` indicates a root object).
- `Scene::WorldMatrix(id)` resolves parent-to-child matrices through a versioned `WorldMatrixCache`, recomputing only dirty subtrees (`MarkTransformDirty(id)`).
- `Scene::IsVisible(id)` walks the hierarchy so hiding a parent hides its descendants.
- `meshVisible` can be set to `false` while `visible` remains `true` to keep invisible trigger volumes or colliders active without rendering geometry.

## Scene Serialization & Transitions

Scenes serialize to human-readable JSON (`.zealscene`) via `Scene::Save()` and `Scene::Load()`. During Play Mode or in `ZealPlayer`, gameplay scripts switch scenes through `SceneManager`:

```cpp
#include "Component.h"
#include "SceneManager.h"

class LevelPortal : public Component {
public:
    using Component::Component;

    void OnTriggerEnter(ScriptGameObject other) override {
        if (other.CompareTag("Player")) {
            // Load synchronously or asynchronously by scene name or relative path
            SceneManager::LoadSceneAsync("Level2");
        }
    }
};
```

### Persistent Objects (`DontDestroyOnLoad`)

Calling `gameObject.DontDestroyOnLoad()` (or `SceneManager::DontDestroyOnLoad(gameObject)`) preserves the object, its descendants, and its live C++ `Component` instances across scene loads. After the transition, `ScriptRunner::RetainPersistent()` automatically remaps internal owner IDs (`Component::RemapOwnerId`) using `SceneManager::LastPersistentIdMap()`.

## Linked Prefabs & Overrides

Zeal-Engine implements Unity-style linked prefabs in `PrefabSystem` (`.prefab` files):

1. **Save & Link**: `PrefabSystem::SaveAndLinkPrefab()` saves a subtree as a `.prefab` asset and links the live objects to that asset GUID.
2. **Nested Prefabs**: `PrefabSystem::InstantiateLinked()` recursively resolves nested prefab references inside a parent prefab.
3. **Field Overrides**: Editing properties on an instance records diffs against the source `.prefab`. `PrefabSystem::ComputeOverrides()` computes live per-field diffs (`PrefabFieldOverride`).
4. **Apply & Revert**:
   - `ApplyInstance()` writes instance changes back to the `.prefab` asset and propagates updates to sibling instances while preserving each sibling's own overrides (`PropagatePrefabChanges()`).
   - `RevertInstance()` or `RevertField()` resets all or individual overridden fields.
   - `UnpackInstance(scene, rootId, completely)` breaks the prefab link (either keeping nested prefabs linked when `completely == false`, or stripping all links when `completely == true`).

## Related API Reference

- [Scene, SceneManager & PrefabSystem](#/en/api/scene-and-prefabs)
- [ScriptGameObject](#/en/api/gameobject)
- [ScriptTransform](#/en/api/transform)
