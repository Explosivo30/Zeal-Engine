# Loc, PlatformServices & JobSystem

**Headers:** `#include "Localization.h"`, `#include "PlatformServices.h"`, `#include "JobSystem.h"` · **Module:** `EngineRuntimeZeal`

## `Loc::` Namespace (Localization)

Bound to the active `LocalizationTable` loaded from `Assets/Localization/` (`.json` and multi-language `.csv` files).

| Signature | Description |
| --- | --- |
| `void Loc::SetLanguage(const std::string& languageCode)` | Switches the active language (e.g. `"en"`, `"es"`). |
| `std::string Loc::GetLanguage()` | Returns the active language code. |
| `std::vector<std::string> Loc::AvailableLanguages()` | Lists all loaded language codes. |
| `std::string Loc::Get(const std::string& key)` | Resolves `key` in active language → fallback language → raw key. |
| `std::string Loc::Format(const std::string& key, std::initializer_list<std::string> args)` | Resolves `key` and substitutes `{0}`, `{1}`, ... placeholders. |

```cpp
GameUI::SetText(ammoLabel.id, Loc::Format("hud.ammo", {std::to_string(ammo), std::to_string(maxAmmo)}));
```

---

## `PlatformServices::` Namespace (Store & OS Integration)

Store-agnostic facade backed by `LocalPlatformServices` or a dynamically loaded store plugin (such as `Plugins/ZealPlatformSteam`).

| Signature | Description |
| --- | --- |
| `PlatformBackendKind BackendKind()` / `const char* BackendName()` | Identifies active backend (`Local`, `Steam`, `Epic`, `Nintendo`, `PlayStation`, `Xbox`, `Mobile`, `Custom`). |
| `bool IsLoggedIn()` / `std::string GetUserName()` / `std::string GetUserLanguage()` | Queries user profile and preferred store language. |
| `bool IsOverlayActive()` | Returns `true` when the store/system overlay is open (pause gameplay when `true`). |
| `void SetRichPresence(key, value)` / `ClearRichPresence()` | Updates or clears rich presence tags (e.g. `"status"`, `"In Boss Arena"`). |
| `bool UnlockAchievement(id)` / `IsAchievementUnlocked(id)` / `ClearAchievement(id)` / `ListAchievements()` | Manages player achievements. |
| `bool SetStatInt(id, val)` / `GetStatInt(id, fallback)` / `SetStatFloat(id, val)` / `GetStatFloat(id, fallback)` / `FlushStats()` | Reads, writes, and flushes player statistics. |
| `bool IsCloudEnabled()` / `WriteCloudFile(name, bytes)` / `ReadCloudFile(name)` / `DeleteCloudFile(name)` / `ListCloudFiles()` | Cloud file storage with automatic local fallback. |
| `GamepadGlyphStyle GetGlyphStyle()` | Returns `KeyboardMouse`, `Xbox`, `PlayStation`, `Nintendo`, `SteamDeck`, or `Generic` for HUD button icons. |

---

## `Zeal::JobSystem` (Shared Multithreaded Worker Pool)

Single worker pool shared by Jolt Physics, Voronoi fracture, PBD Cloth, and user C++ systems. All DLL entry points use ABI-safe function pointers + `void*` context.

| Signature | Description |
| --- | --- |
| `static void Initialize(uint32_t workerThreads = 0, bool explicitSingleThread = false)` | Initializes pool (`0` auto-detects `max(1, hardware_concurrency - 1)`). |
| `static void Shutdown()` / `IsInitialized()` / `WorkerCount()` / `TotalConcurrency()` | Lifecycle and concurrency queries. |
| `static void Submit(JobFn fn, void* userData)` | Submits a single fire-and-forget job. |
| `static void SubmitBatch(JobFn fn, void* const* userDataItems, size_t count)` | Submits `count` jobs under a single queue lock + wake signal. |
| `static void ParallelFor(size_t count, size_t grainSize, ParallelRangeFn fn, void* userData)` | Executes `[0, count)` across workers and the calling thread (nested-safe). |
| `template <typename Fn> static void ParallelFor(size_t count, size_t grainSize, Fn&& fn)` | Header-only lambda convenience overload: `fn(size_t index, size_t workerIndex)`. |
| `static void WaitIdle()` | Blocks until all queued and running jobs complete. |
