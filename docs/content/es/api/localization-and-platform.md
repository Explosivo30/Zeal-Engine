# Loc, PlatformServices y JobSystem

**Headers:** `#include "Localization.h"`, `#include "PlatformServices.h"`, `#include "JobSystem.h"` · **Módulo:** `EngineRuntimeZeal`

## Namespace `Loc::` (Localización)

Enlazado a la `LocalizationTable` activa cargada desde `Assets/Localization/` (archivos `.json` y `.csv` multi-idioma).

| Firma | Descripción |
| --- | --- |
| `void Loc::SetLanguage(const std::string& languageCode)` | Cambia el idioma activo (ej. `"en"`, `"es"`). |
| `std::string Loc::GetLanguage()` | Devuelve el código del idioma activo. |
| `std::vector<std::string> Loc::AvailableLanguages()` | Lista todos los códigos de idioma cargados. |
| `std::string Loc::Get(const std::string& key)` | Resuelve `key` en idioma activo → idioma fallback → clave sin traducir. |
| `std::string Loc::Format(const std::string& key, std::initializer_list<std::string> args)` | Resuelve `key` sustituyendo marcadores `{0}`, `{1}`, ... |

```cpp
GameUI::SetText(ammoLabel.id, Loc::Format("hud.ammo", {std::to_string(ammo), std::to_string(maxAmmo)}));
```

---

## Namespace `PlatformServices::` (Tiendas y Sistema Operativo)

Fachada agnóstica respaldada por `LocalPlatformServices` o por un plugin externo cargado dinámicamente (como `Plugins/ZealPlatformSteam`).

| Firma | Descripción |
| --- | --- |
| `PlatformBackendKind BackendKind()` / `const char* BackendName()` | Identifica el backend activo (`Local`, `Steam`, `Epic`, `Nintendo`, `PlayStation`, `Xbox`, `Mobile`, `Custom`). |
| `bool IsLoggedIn()` / `std::string GetUserName()` / `std::string GetUserLanguage()` | Consulta perfil e idioma preferido de la plataforma. |
| `bool IsOverlayActive()` | Devuelve `true` si el overlay del sistema/tienda está abierto (pausa la partida cuando es `true`). |
| `void SetRichPresence(key, value)` / `ClearRichPresence()` | Actualiza o limpia etiquetas de presencia (ej. `"status"`, `"En Arena Jefe"`). |
| `bool UnlockAchievement(id)` / `IsAchievementUnlocked(id)` / `ClearAchievement(id)` / `ListAchievements()` | Gestión de logros del jugador. |
| `bool SetStatInt(id, val)` / `GetStatInt(id, fallback)` / `SetStatFloat(id, val)` / `GetStatFloat(id, fallback)` / `FlushStats()` | Lectura, escritura y sincronización de estadísticas. |
| `bool IsCloudEnabled()` / `WriteCloudFile(name, bytes)` / `ReadCloudFile(name)` / `DeleteCloudFile(name)` / `ListCloudFiles()` | Almacenamiento en la nube con respaldo automático en disco local. |
| `GamepadGlyphStyle GetGlyphStyle()` | Devuelve `KeyboardMouse`, `Xbox`, `PlayStation`, `Nintendo`, `SteamDeck` o `Generic` para iconos de mando en el HUD. |

---

## `Zeal::JobSystem` (Pool de Hilos Compartido)

Pool único compartido por Jolt Physics, fractura Voronoi, telas PBD y sistemas propios en C++. Todas las entradas DLL usan punteros a función seguros por ABI + `void*`.

| Firma | Descripción |
| --- | --- |
| `static void Initialize(uint32_t workerThreads = 0, bool explicitSingleThread = false)` | Inicializa el pool (`0` detecta automáticamente `max(1, hardware_concurrency - 1)`). |
| `static void Shutdown()` / `IsInitialized()` / `WorkerCount()` / `TotalConcurrency()` | Ciclo de vida y consultas de concurrencia. |
| `static void Submit(JobFn fn, void* userData)` | Envía una tarea individual asíncrona. |
| `static void SubmitBatch(JobFn fn, void* const* userDataItems, size_t count)` | Envía `count` tareas bajo un único lock y señal de activación. |
| `static void ParallelFor(size_t count, size_t grainSize, ParallelRangeFn fn, void* userData)` | Ejecuta `[0, count)` repartido entre workers y el hilo llamador (seguro para llamadas anidadas). |
| `template <typename Fn> static void ParallelFor(size_t count, size_t grainSize, Fn&& fn)` | Sobrecarga header-only para lambdas: `fn(size_t index, size_t workerIndex)`. |
| `static void WaitIdle()` | Bloquea hasta que terminen todas las tareas en cola y en ejecución. |
