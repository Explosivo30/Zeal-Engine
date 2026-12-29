# Scene, SceneManager y PrefabSystem

**Headers:** `#include "Scene.h"`, `#include "SceneManager.h"`, `#include "PrefabSystem.h"` · **Módulo:** `EngineRuntimeZeal`

## `SceneManager` (API Estática de Gameplay)

Controla la carga de escenas, transiciones asíncronas y objetos persistentes durante Play y en `ZealPlayer`.

| Firma | Descripción |
| --- | --- |
| `static const char* GetActiveSceneName()` | Devuelve el nombre de la escena activa. |
| `static void DontDestroyOnLoad(ScriptGameObject object)` | Marca `object` y sus hijos para sobrevivir a cambios de escena. |
| `static bool LoadScene(const char* sceneKeyOrPath)` | Carga una escena de forma síncrona por nombre corto (ej. `"Level2"`), ruta relativa o ruta completa. |
| `static bool LoadSceneAsync(const char* sceneKeyOrPath)` | Inicia una carga asíncrona en segundo plano. |
| `static bool IsLoading()` | Devuelve `true` mientras haya una carga asíncrona en curso. |
| `static float GetProgress()` | Progreso normalizado de la carga asíncrona en `[0.0, 1.0]`. |
| `static bool Pump()` | Finaliza las cargas asíncronas completadas en una frontera segura del hilo principal. |
| `static const std::unordered_map<uint32_t, uint32_t>& LastPersistentIdMap()` | Mapa de IDs antiguos a nuevos para objetos `DontDestroyOnLoad` tras la última transición. |

## `Scene` (Clase Principal de Runtime)

Campos principales: `std::vector<GameObject> objects`, `SceneLighting lighting`, `SceneView view`, `DayNightCycle dayNight`, `int maxActiveDebris = 512`.

| Firma | Descripción |
| --- | --- |
| `uint32_t Add(GameObject object)` | Inserta un nuevo `GameObject` y le asigna un ID `uint32_t` único. |
| `bool Upsert(GameObject object)` | Actualiza un objeto existente por ID o lo inserta si no existe. |
| `bool Remove(uint32_t id)` | Elimina un objeto de la escena y actualiza el índice de IDs. |
| `GameObject* Find(uint32_t id)` | Búsqueda O(1) por ID (con sobrecarga `const`). |
| `glm::mat4 WorldMatrix(uint32_t id) const` | Calcula y cachea la matriz de transformación global a lo largo de la jerarquía. |
| `bool SetWorldMatrix(uint32_t id, const glm::mat4& matrix)` | Establece la matriz global actualizando la transformación local respecto al padre. |
| `bool SetParent(uint32_t id, uint32_t parent)` | Reemparenta `id` bajo `parent` (`0` = raíz). |
| `bool IsVisible(uint32_t id) const` | Comprueba visibilidad jerárquica. |
| `void MarkTransformDirty(uint32_t id)` / `InvalidateWorldCache()` | Invalida las matrices de mundo cacheadas. |
| `void UpdateDayNight(float deltaTime)` | Avanza el estado orbital del ciclo día/noche. |
| `void Save(const std::filesystem::path& path) const` / `static Scene Load(path)` | Serializa/deserializa archivos `.zealscene` JSON. |
| `std::string ToJsonString() const` / `static Scene FromJsonString(text)` | Serialización JSON en memoria (snapshots de Collab y restauración de Play). |
| `uint32_t InstantiatePrefab(const PrefabAsset& prefab, const glm::vec3& position)` | Instancia un subárbol `PrefabAsset` en `position`. |

## `PrefabSystem` (API Estática de Prefabs Vinculados)

| Firma | Descripción |
| --- | --- |
| `static uint32_t InstantiateLinked(Scene&, const AssetManager&, const std::string& prefabKeyOrGuid, const glm::vec3& pos, uint32_t parentId = 0)` | Instancia un prefab vinculado resolviendo recursivamente prefabs anidados. |
| `static bool SaveAndLinkPrefab(Scene&, AssetManager&, uint32_t rootId, const std::filesystem::path& path)` | Guarda un subárbol como `.prefab` y enlaza los objetos activos a su GUID. |
| `static uint32_t FindInstanceRoot(const Scene&, uint32_t objectId)` | Devuelve el ID raíz de la instancia prefab propietaria (`0` si es un objeto normal). |
| `static std::vector<PrefabFieldOverride> ComputeOverrides(Scene&, const AssetManager&, uint32_t instanceRootId)` | Calcula las diferencias campo por campo frente al `.prefab` fuente. |
| `static bool ApplyInstance(Scene&, const AssetManager&, uint32_t instanceRootId, std::vector<uint32_t>* outAffectedIds = nullptr)` | Escribe los cambios de la instancia al `.prefab` y los propaga a las instancias hermanas. |
| `static bool RevertInstance(...)` / `RevertField(...)` | Revierte todos los overrides o un único campo a los valores originales del prefab. |
| `static bool UnpackInstance(Scene&, uint32_t instanceRootId, bool completely = false, std::vector<uint32_t>* outAffectedIds = nullptr)` | Rompe el enlace con el archivo `.prefab`. |
