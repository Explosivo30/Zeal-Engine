# SaveSystem, SaveData & PlayerPrefs

**Headers:** `#include "SaveSystem.h"`, `#include "PlayerPrefs.h"` · **Module:** `EngineRuntimeZeal`

Atomic JSON persistence APIs for multi-slot save games, portable user settings, and lightweight key-value preferences.

## `SaveData`

Typed key-value container stored per save slot. Metadata fields: `std::string sceneKey`, `std::string summary`, `std::int64_t timestampUnix`, `int version = 1`.

| Signature | Description |
| --- | --- |
| `void SetInt/SetFloat/SetBool/SetString/SetVector2/SetVector3(const std::string& key, value)` | Writes a typed value into the slot payload. |
| `GetInt/GetFloat/GetBool/GetString/GetVector2/GetVector3(const std::string& key, fallback = ...)` | Reads a typed value or returns `fallback` if absent. |
| `bool HasKey(const std::string& key) const` | Checks whether `key` exists. |
| `void Remove(const std::string& key)` / `void Clear()` | Removes one entry or clears all entries. |

## `SaveSystem::` Namespace

| Signature | Description |
| --- | --- |
| `bool SaveSystem::SaveSlot(const std::string& slotName, const SaveData& data)` | Atomically writes a named save slot to disk. |
| `std::optional<SaveData> SaveSystem::LoadSlot(const std::string& slotName)` | Loads a save slot if present and valid. |
| `bool SaveSystem::HasSlot(const std::string& slotName)` | Checks whether `slotName` exists. |
| `bool SaveSystem::DeleteSlot(const std::string& slotName)` | Deletes a save slot file. |
| `std::vector<SaveSlotInfo> SaveSystem::ListSlots()` | Lists metadata (`slotName`, `sceneKey`, `summary`, `timestampUnix`, `version`) for all existing slots. |
| `GameSettings SaveSystem::LoadSettings()` | Loads `GameSettings` from disk. |
| `bool SaveSystem::SaveSettings(const GameSettings& settings)` | Persists `GameSettings` atomically. |
| `const GameSettings& SaveSystem::ActiveSettings()` | Returns the currently active runtime settings. |
| `void SaveSystem::ApplySettings(const GameSettings& settings)` | Applies video mode, audio bus volumes, and input key bindings live. |
| `std::vector<DisplayResolution> SaveSystem::GetAvailableResolutions()` | Queries supported monitor resolutions (`width`, `height`, `refreshRate`). |

## `PlayerPrefs` (Static Key-Value Store)

| Signature | Description |
| --- | --- |
| `static void SetInt/SetFloat/SetBool/SetString(const std::string& key, value)` | Sets a preference value in memory. |
| `static int/float/bool/std::string GetInt/GetFloat/GetBool/GetString(const std::string& key, defaultValue = ...)` | Reads a preference value or returns `defaultValue`. |
| `static bool HasKey(const std::string& key)` | Checks whether `key` is stored. |
| `static void DeleteKey(const std::string& key)` / `DeleteAll()` | Removes one key or wipes all keys. |
| `static std::vector<std::string> Keys()` | Lists all stored preference keys. |
| `static bool Save()` / `static bool Reload()` | Flushes preferences atomically to JSON or reloads from disk. |

## Example

```cpp
SaveData slot;
slot.sceneKey = SceneManager::GetActiveSceneName();
slot.summary = "Checkpoint 2";
slot.SetVector3("playerPos", transform.GetPosition());
slot.SetInt("coins", coinCount);
SaveSystem::SaveSlot("slot_01", slot);

PlayerPrefs::SetInt("high_score", bestScore);
PlayerPrefs::Save();
```
