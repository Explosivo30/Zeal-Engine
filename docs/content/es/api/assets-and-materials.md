# AssetManager, Materiales, Probes e Impostors

**Headers:** `#include "Assets.h"`, `#include "AssetRegistry.h"`, `#include "Material.h"`, `#include "Particles.h"`, `#include "LightProbes.h"`, `#include "Impostor.h"` · **Módulo:** `EngineRuntimeZeal`

APIs centrales de runtime para resolución de assets por GUID, precarga asíncrona de mallas/texturas, materiales PBR/Toon, partículas GPU, Light Probes con armónicos esféricos e impostors octaédricos.

## `AssetRegistry` (Seguimiento por GUID de 128 bits)

Gestiona archivos `.meta` que asocian GUIDs hexadecimales estables de 32 caracteres a claves relativas del proyecto.

| Firma | Descripción |
| --- | --- |
| `static std::string GenerateGuid()` / `IsValidGuid(text)` | Genera o valida GUIDs hexadecimales de 128 bits. |
| `static std::filesystem::path MetaPathFor(const std::filesystem::path& assetPath)` | Devuelve la ruta `<asset>.meta`. |
| `std::string EnsureMetaAndRegister(const std::string& key, const std::filesystem::path& fullPath)` | Carga o crea el `.meta` y registra el mapa `guid <-> key`. |
| `std::string FindKey(const std::string& guid) const` / `FindGuid(const std::string& key) const` | Búsqueda bidireccional entre GUID y clave relativa. |
| `std::string ResolveKey(const std::string& keyOrGuid) const` | Resuelve `"<32hex>"`, `"guid:<32hex>"` o una ruta relativa clásica. |

## `AssetManager`

| Firma | Descripción |
| --- | --- |
| `void Scan()` | Escanea la raíz de assets, actualiza `Entries()` (`AssetKind`: `Mesh`, `Texture`, `Material`, `Prefab`, `Scene`, `Script`, `Audio`) y sincroniza los GUIDs. |
| `const MeshAsset* GetMeshAsset(key)` / `const GpuMesh* GetGpuMesh(key)` / `const Model& GetModel(key)` | Carga y cachea mallas estáticas y buffers GPU. |
| `const SkinnedModelAsset* GetSkinnedAsset(key)` / `const Model* GetSkinnedModel(key)` | Carga y cachea modelos riggeados glTF/GLB. |
| `const MaterialAsset* GetMaterial(key)` / `void ReloadMaterial(key)` | Carga o recarga materiales `.zealmat`. |
| `const ImpostorAsset* GetImpostor(meshKey)` / `ReloadImpostor(meshKey)` / `DeleteImpostor(meshKey)` | Carga, recarga o elimina metadatos `.zealimp`. |
| `GLuint GetTexture(key, bool sRGB = true)` / `ReloadTexture(key)` / `GetTextureInfo(key)` | Carga texturas PNG/TGA/KTX2 y consulta formato BC5 / `Ktx2HeaderInfo`. |
| `void RegisterRuntimeMesh(key, MeshAsset asset, bool dynamic = false)` / `UpdateRuntimeMeshVertices(...)` / `UnregisterRuntimeMesh(key)` | Registra mallas procedurales o dinámicas en tiempo de ejecución (usado por telas PBD y fragmentos Voronoi). |
| `void Preload(meshes, textures, bool sRGB)` / `PumpLoading()` / `CancelLoading()` / `IsLoading()` / `LoadingProgress()` | Decodifica assets en hilos worker y sube como máximo un recurso por frame en el hilo OpenGL. |

## `MaterialAsset`, `ParticleSystemRuntime`, `SphericalHarmonicsL2` e `Impostor`

- **`MaterialAsset`**: `Save(path)` / `static Load(path)`, `MaterialShaderToString/FromString`, `RenderQueueToString/FromString`.
- **`ParticleSystemRuntime`**: `Reset()`, `EmitBurst(cfg, emitterWorld, count)`, `Update(cfg, emitterWorld, dt)`, `BuildInstances(cfg, cameraPos, outInstances)`, `ActiveCount()`, `ElapsedTime()`.
- **`SphericalHarmonicsL2`**: `Clear()`, `AddDirectionalSample(dir, radiance, weight)`, `Evaluate(normal)`, `static BakeSkyAndSun(skyZenith, skyHorizon, groundColor, sunDir, sunColor)` y `ProbeUniformData::FromSH(...)` (UBO binding `3`).
- **`Impostor.h`**: `OctahedronUvToDir()`, `OctahedronGridToDir()`, `DirToOctahedronUv()`, `EvaluateOctahedronBlend()`, `ComputeImpostorOrthoBasis()`, `SaveImpostorAsset()`, `LoadImpostorAsset()`, `DilateRgbaImage()`, `DilateRgbaImageWithMask()`, `WriteRgbaTga()`, `ReadRgbaTga()`.
