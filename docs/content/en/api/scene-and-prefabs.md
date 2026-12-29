# Scene, SceneManager & PrefabSystem

**Headers:** `#include "Scene.h"`, `#include "SceneManager.h"`, `#include "PrefabSystem.h"` · **Module:** `EngineRuntimeZeal`

## `SceneManager` (Static Gameplay API)

Controls scene loading, asynchronous transitions, and persistent objects during Play Mode and inside `ZealPlayer`.

| Signature | Description |
| --- | --- |
| `static const char* GetActiveSceneName()` | Returns the active scene's name. |
| `static void DontDestroyOnLoad(ScriptGameObject object)` | Marks `object` and its descendants to survive scene transitions. |
| `static bool LoadScene(const char* sceneKeyOrPath)` | Synchronously loads a scene by short name (e.g. `"Level2"`), relative path, or full path. |
| `static bool LoadSceneAsync(const char* sceneKeyOrPath)` | Starts an asynchronous background scene load. |
| `static bool IsLoading()` | Returns `true` while an async scene load is in progress. |
| `static float GetProgress()` | Returns normalized async loading progress in `[0.0, 1.0]`. |
| `static bool Pump()` | Finalizes completed async loads at the main-thread frame boundary (called by the runtime loop). |
| `static const std::unordered_map<uint32_t, uint32_t>& LastPersistentIdMap()` | Maps pre-transition IDs to new IDs for `DontDestroyOnLoad` objects after the most recent transition. |

## `Scene` (Core Runtime Class)

Key fields: `std::vector<GameObject> objects`, `SceneLighting lighting`, `SceneView view`, `DayNightCycle dayNight`, `int maxActiveDebris = 512`.

| Signature | Description |
| --- | --- |
| `uint32_t Add(GameObject object)` | Inserts a new `GameObject` and assigns a unique `uint32_t` ID. |
| `bool Upsert(GameObject object)` | Updates an existing object by ID or inserts it if absent. |
| `bool Remove(uint32_t id)` | Deletes an object from the scene and updates the ID index. |
| `GameObject* Find(uint32_t id)` | O(1) lookup by object ID (`const` overload available). |
| `glm::mat4 WorldMatrix(uint32_t id) const` | Computes/caches the world transform matrix across parent chains. |
| `bool SetWorldMatrix(uint32_t id, const glm::mat4& matrix)` | Sets world transform while updating local transform relative to parent. |
| `bool SetParent(uint32_t id, uint32_t parent)` | Reparents `id` under `parent` (`0` = root). |
| `bool IsVisible(uint32_t id) const` | Checks hierarchical visibility. |
| `void MarkTransformDirty(uint32_t id)` / `InvalidateWorldCache()` | Invalidates cached world matrices. |
| `void UpdateDayNight(float deltaTime)` | Advances `dayNight` sun/moon orbital state. |
| `void Save(const std::filesystem::path& path) const` / `static Scene Load(path)` | Serializes/deserializes `.zealscene` JSON files. |
| `std::string ToJsonString() const` / `static Scene FromJsonString(text)` | In-memory JSON serialization (used by Collab snapshots & Play restore). |
| `uint32_t InstantiatePrefab(const PrefabAsset& prefab, const glm::vec3& position)` | Instantiates a loaded `PrefabAsset` subtree at `position`. |

## `PrefabSystem` (Static Linked Prefab API)

| Signature | Description |
| --- | --- |
| `static uint32_t InstantiateLinked(Scene&, const AssetManager&, const std::string& prefabKeyOrGuid, const glm::vec3& pos, uint32_t parentId = 0)` | Instantiates a linked prefab instance, recursively resolving nested prefabs. |
| `static bool SaveAndLinkPrefab(Scene&, AssetManager&, uint32_t rootId, const std::filesystem::path& path)` | Saves a subtree as `.prefab` and links the live objects to its GUID. |
| `static uint32_t FindInstanceRoot(const Scene&, uint32_t objectId)` | Finds the owning linked prefab root ID (`0` if plain object). |
| `static std::vector<PrefabFieldOverride> ComputeOverrides(Scene&, const AssetManager&, uint32_t instanceRootId)` | Computes per-field diffs against the source `.prefab` asset. |
| `static bool ApplyInstance(Scene&, const AssetManager&, uint32_t instanceRootId, std::vector<uint32_t>* outAffectedIds = nullptr)` | Writes instance edits back to `.prefab` and propagates to sibling instances. |
| `static bool RevertInstance(...)` / `RevertField(...)` | Resets all overrides or a single field back to source prefab values. |
| `static bool UnpackInstance(Scene&, uint32_t instanceRootId, bool completely = false, std::vector<uint32_t>* outAffectedIds = nullptr)` | Detaches a linked instance from its source `.prefab`. |
