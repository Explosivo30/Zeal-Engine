# Guardado, Localización y Plataformas

Zeal-Engine incluye servicios de runtime listos para producción para gestionar partidas guardadas, ajustes de usuario, traducciones e integración con tiendas y plataformas.

## Ranuras de Guardado y Ajustes (`SaveSystem.h`)

`SaveStore` guarda archivos JSON de forma atómica para evitar corrupción de datos ante cierres inesperados:

- **Ranuras de Partida (`SaveData`)**: Almacenan `sceneKey`, `summary`, `timestampUnix`, `version` y pares clave-valor tipados (`int`, `float`, `bool`, `std::string`, `Vector2`, `Vector3`). Se gestionan con `SaveSystem::SaveSlot()`, `LoadSlot()`, `HasSlot()`, `DeleteSlot()` y `ListSlots()`.
- **Ajustes del Juego (`GameSettings`)**: Persisten de forma independiente a las partidas—incluyendo vídeo (`windowWidth`, `windowHeight`, `windowMode`, `vsync`, `fov`, `qualityPreset`, `renderScale`), volúmenes de buses (`masterVolume`, `sfxVolume`, `musicVolume`, `voiceVolume`), controles (`mouseSensitivity`, `invertY`, `keyBindings`) y `language`. `SaveSystem::ApplySettings(settings)` aplica vídeo, audio y controles en vivo.

## Preferencias Rápidas (`PlayerPrefs.h`)

Para persistencia clave-valor ligera (récords, tutoriales vistos, último perfil), Zeal ofrece la API estática `PlayerPrefs` respaldada por JSON atómico (`SetInt/Float/Bool/String`, `GetInt/Float/Bool/String`, `HasKey`, `DeleteKey`, `DeleteAll`, `Save`). `SaveSystem::Bind()` enlaza `PlayerPrefs` automáticamente.

## Localización (`Localization.h`)

`LocalizationTable` carga cadenas UTF-8 desde la carpeta `Assets/Localization/` del proyecto (`LoadDirectory()`):

- **Archivos JSON** (`en.json`, `es.json`): Mapas planos o anidados.
- **Archivos CSV multi-idioma**: Cabecera `key,en,es,...` con soporte para campos entrecomillados RFC-4180.
- **Resolución con Fallback**: `Loc::Get("menu.play")` busca en el idioma activo, recurre al idioma de respaldo (`en`) y devuelve la clave original si no existe.
- **Formateo de Cadenas**: `Loc::Format("hud.ammo", {"12", "30"})` sustituye marcadores posicionales (`{0}`, `{1}`).

## Servicios de Plataforma y Tiendas (`PlatformServices.h`)

`IPlatformServices` abstrae las APIs de tienda detrás de una interfaz agnóstica (`Local`, `Steam`, `Epic`, `Nintendo`, `PlayStation`, `Xbox`, `Mobile`, `Custom`):

- **Backend Local sin Dependencias**: `LocalPlatformServices` guarda logros, estadísticas enteras/decimales y archivos de nube en disco local dentro del editor, offline o en versiones DRM-free.
- **Plugins Dinámicos de Tienda**: `PlatformServiceHost` carga plugins externos con ABI en C (`kZealPlatformPluginApiVersion = 1`) como `Plugins/ZealPlatformSteam` al arrancar, y vuelve limpiamente a `LocalPlatformServices` si no está presente.
- **Integración en Gameplay (`PlatformServices::`)**:
  - `IsOverlayActive()` — Pausa automáticamente la partida cuando se abre el overlay de Steam o del sistema.
  - `UnlockAchievement(id)`, `SetStatInt/Float()`, `FlushStats()`.
  - `WriteCloudFile()` / `ReadCloudFile()` — Sincroniza guardados con almacenamiento en la nube.
  - `GetGlyphStyle()` — Consulta `GamepadGlyphStyle` (`KeyboardMouse`, `Xbox`, `PlayStation`, `Nintendo`, `SteamDeck`, `Generic`) para mostrar los iconos de botones correctos en el HUD.

## Referencia API Relacionada

- [SaveSystem, SaveData y PlayerPrefs](#/es/api/save-and-prefs)
- [Loc, PlatformServices y JobSystem](#/es/api/localization-and-platform)
