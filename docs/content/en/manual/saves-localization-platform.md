# Saves, Localization & Platforms

Zeal-Engine provides production-ready runtime services for player progression, user settings, multi-language strings, and store/platform integration.

## Save Slots & Game Settings (`SaveSystem.h`)

`SaveStore` writes atomic JSON files so sudden power loss or crashes do not corrupt player progress:

- **Save Slots (`SaveData`)**: Store `sceneKey`, `summary`, `timestampUnix`, `version`, and arbitrary typed entries (`int`, `float`, `bool`, `std::string`, `Vector2`, `Vector3`). Manage slots with `SaveSystem::SaveSlot()`, `LoadSlot()`, `HasSlot()`, `DeleteSlot()`, and `ListSlots()`.
- **User Settings (`GameSettings`)**: Persists independently from save slots—covering display (`windowWidth`, `windowHeight`, `windowMode`, `vsync`, `fov`, `qualityPreset`, `renderScale`), audio bus volumes (`masterVolume`, `sfxVolume`, `musicVolume`, `voiceVolume`), controls (`mouseSensitivity`, `invertY`, `keyBindings`), and `language`. Calling `SaveSystem::ApplySettings(settings)` updates video, audio, and input bindings live.

## Quick Preferences (`PlayerPrefs.h`)

For lightweight key-value persistence (high scores, tutorial flags, last selected profile), use the Unity-style static `PlayerPrefs` API backed by atomic JSON (`SetInt/Float/Bool/String`, `GetInt/Float/Bool/String`, `HasKey`, `DeleteKey`, `DeleteAll`, `Save`). `SaveSystem::Bind()` automatically binds `PlayerPrefs` to the active save directory.

## Localization (`Localization.h`)

`LocalizationTable` loads UTF-8 translation strings from a project's `Assets/Localization/` folder (`LoadDirectory()`):

- **JSON files** (`en.json`, `es.json`): Flat or nested key maps.
- **Multi-language CSV files**: Header row `key,en,es,...` with RFC-4180 quoted field support.
- **Fallback Resolution**: `Loc::Get("menu.play")` checks the active language, falls back to the fallback language (`en`), and returns the raw key if missing.
- **String Formatting**: `Loc::Format("hud.ammo", {"12", "30"})` substitutes indexed placeholders (`{0}`, `{1}`).

## Store & Platform Services (`PlatformServices.h`)

`IPlatformServices` abstracts store APIs behind a store-agnostic interface (`Local`, `Steam`, `Epic`, `Nintendo`, `PlayStation`, `Xbox`, `Mobile`, `Custom`):

- **Zero-Dependency Default**: `LocalPlatformServices` persists achievements, integer/float stats, and cloud files to local disk when running in the editor, offline, or DRM-free.
- **Dynamic Store Plugins**: `PlatformServiceHost` loads external C-ABI plugins (`kZealPlatformPluginApiVersion = 1`) such as `Plugins/ZealPlatformSteam` at startup and falls back gracefully to `LocalPlatformServices` if no plugin is present.
- **Gameplay Integration (`PlatformServices::`)**:
  - `IsOverlayActive()` — Pause gameplay automatically when Steam Overlay or a console system menu opens.
  - `UnlockAchievement(id)`, `SetStatInt/Float()`, `FlushStats()`.
  - `WriteCloudFile()` / `ReadCloudFile()` — Sync save data with cloud storage.
  - `GetGlyphStyle()` — Query `GamepadGlyphStyle` (`KeyboardMouse`, `Xbox`, `PlayStation`, `Nintendo`, `SteamDeck`, `Generic`) to display matching button icons in HUD prompts.

## Related API Reference

- [SaveSystem, SaveData & PlayerPrefs](#/en/api/save-and-prefs)
- [Loc, PlatformServices & JobSystem](#/en/api/localization-and-platform)
