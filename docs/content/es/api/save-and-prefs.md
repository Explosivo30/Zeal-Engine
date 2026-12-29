# SaveSystem, SaveData y PlayerPrefs

**Headers:** `#include "SaveSystem.h"`, `#include "PlayerPrefs.h"` · **Módulo:** `EngineRuntimeZeal`

APIs de persistencia JSON atómica para múltiples ranuras de guardado, ajustes de usuario portables y preferencias rápidas clave-valor.

## `SaveData`

Contenedor tipado clave-valor almacenado en cada ranura. Metadatos: `std::string sceneKey`, `std::string summary`, `std::int64_t timestampUnix`, `int version = 1`.

| Firma | Descripción |
| --- | --- |
| `void SetInt/SetFloat/SetBool/SetString/SetVector2/SetVector3(const std::string& key, value)` | Escribe un valor tipado en la ranura. |
| `GetInt/GetFloat/GetBool/GetString/GetVector2/GetVector3(const std::string& key, fallback = ...)` | Lee un valor tipado o devuelve `fallback` si no existe. |
| `bool HasKey(const std::string& key) const` | Comprueba si existe `key`. |
| `void Remove(const std::string& key)` / `void Clear()` | Elimina una entrada o vacía todo el contenedor. |

## Namespace `SaveSystem::`

| Firma | Descripción |
| --- | --- |
| `bool SaveSystem::SaveSlot(const std::string& slotName, const SaveData& data)` | Guarda atómicamente una ranura con nombre en disco. |
| `std::optional<SaveData> SaveSystem::LoadSlot(const std::string& slotName)` | Carga una ranura si existe y es válida. |
| `bool SaveSystem::HasSlot(const std::string& slotName)` | Indica si existe la ranura `slotName`. |
| `bool SaveSystem::DeleteSlot(const std::string& slotName)` | Elimina el archivo de una ranura. |
| `std::vector<SaveSlotInfo> SaveSystem::ListSlots()` | Lista metadatos (`slotName`, `sceneKey`, `summary`, `timestampUnix`, `version`) de todas las ranuras guardadas. |
| `GameSettings SaveSystem::LoadSettings()` | Carga `GameSettings` desde disco. |
| `bool SaveSystem::SaveSettings(const GameSettings& settings)` | Guarda `GameSettings` atómicamente. |
| `const GameSettings& SaveSystem::ActiveSettings()` | Devuelve los ajustes activos actuales. |
| `void SaveSystem::ApplySettings(const GameSettings& settings)` | Aplica en vivo modo de vídeo, volúmenes de buses y asignaciones de teclas. |
| `std::vector<DisplayResolution> SaveSystem::GetAvailableResolutions()` | Devuelve las resoluciones soportadas por el monitor (`width`, `height`, `refreshRate`). |

## `PlayerPrefs` (Almacenamiento Estático Clave-Valor)

| Firma | Descripción |
| --- | --- |
| `static void SetInt/SetFloat/SetBool/SetString(const std::string& key, value)` | Guarda una preferencia en memoria. |
| `static int/float/bool/std::string GetInt/GetFloat/GetBool/GetString(const std::string& key, defaultValue = ...)` | Lee una preferencia o devuelve `defaultValue`. |
| `static bool HasKey(const std::string& key)` | Comprueba si `key` está almacenada. |
| `static void DeleteKey(const std::string& key)` / `DeleteAll()` | Borra una clave o limpia todas. |
| `static std::vector<std::string> Keys()` | Lista todas las claves almacenadas. |
| `static bool Save()` / `static bool Reload()` | Guarda atómicamente en JSON o recarga desde disco. |

## Ejemplo

```cpp
SaveData slot;
slot.sceneKey = SceneManager::GetActiveSceneName();
slot.summary = "Punto de Control 2";
slot.SetVector3("playerPos", transform.GetPosition());
slot.SetInt("coins", coinCount);
SaveSystem::SaveSlot("slot_01", slot);

PlayerPrefs::SetInt("high_score", bestScore);
PlayerPrefs::Save();
```
