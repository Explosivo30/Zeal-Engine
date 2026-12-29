# AssetManager, Materials, Probes & Impostors

**Headers:** `#include "Assets.h"`, `#include "AssetRegistry.h"`, `#include "Material.h"`, `#include "Particles.h"`, `#include "LightProbes.h"`, `#include "Impostor.h"` · **Module:** `EngineRuntimeZeal`

Core runtime APIs for GUID asset resolution, asynchronous mesh/texture preloading, PBR/Toon materials, GPU particles, spherical harmonics light probes, and octahedral impostors.

## `AssetRegistry` (128-bit GUID Tracking)

Tracks `.meta` files mapping stable 32-hex GUIDs to project-relative asset keys.

| Signature | Description |
| --- | --- |
| `static std::string GenerateGuid()` / `IsValidGuid(text)` | Generates or validates 128-bit hex asset GUIDs. |
| `static std::filesystem::path MetaPathFor(const std::filesystem::path& assetPath)` | Returns the `<asset>.meta` path. |
| `std::string EnsureMetaAndRegister(const std::string& key, const std::filesystem::path& fullPath)` | Loads or creates `.meta` and registers the `guid <-> key` mapping. |
| `std::string FindKey(const std::string& guid) const` / `FindGuid(const std::string& key) const` | Bidirectional lookup between GUID and relative asset key. |
| `std::string ResolveKey(const std::string& keyOrGuid) const` | Resolves either `"<32hex>"`, `"guid:<32hex>"`, or a legacy relative path key. |

## `AssetManager`

| Signature | Description |
| --- | --- |
| `void Scan()` | Scans the project asset root, updates `Entries()` (`AssetKind`: `Mesh`, `Texture`, `Material`, `Prefab`, `Scene`, `Script`, `Audio`), and refreshes GUIDs. |
| `const MeshAsset* GetMeshAsset(key)` / `const GpuMesh* GetGpuMesh(key)` / `const Model& GetModel(key)` | Loads and caches static mesh data and GPU buffers. |
| `const SkinnedModelAsset* GetSkinnedAsset(key)` / `const Model* GetSkinnedModel(key)` | Loads and caches rigged glTF/GLB assets. |
| `const MaterialAsset* GetMaterial(key)` / `void ReloadMaterial(key)` | Loads or reloads `.zealmat` materials. |
| `const ImpostorAsset* GetImpostor(meshKey)` / `ReloadImpostor(meshKey)` / `DeleteImpostor(meshKey)` | Loads, reloads, or deletes `.zealimp` impostor metadata. |
| `GLuint GetTexture(key, bool sRGB = true)` / `ReloadTexture(key)` / `GetTextureInfo(key)` | Loads PNG/TGA/KTX2 textures and queries BC5 / `Ktx2HeaderInfo`. |
| `void RegisterRuntimeMesh(key, MeshAsset asset, bool dynamic = false)` / `UpdateRuntimeMeshVertices(...)` / `UnregisterRuntimeMesh(key)` | Registers procedural or dynamic runtime meshes (used by PBD Cloth and Voronoi fracture chunks). |
| `void Preload(meshes, textures, bool sRGB)` / `PumpLoading()` / `CancelLoading()` / `IsLoading()` / `LoadingProgress()` | Decodes assets on worker threads and uploads at most one resource per frame on the OpenGL thread. |

## `MaterialAsset`, `ParticleSystemRuntime`, `SphericalHarmonicsL2` & `Impostor`

- **`MaterialAsset`**: `Save(path)` / `static Load(path)`, `MaterialShaderToString/FromString`, `RenderQueueToString/FromString`.
- **`ParticleSystemRuntime`**: `Reset()`, `EmitBurst(cfg, emitterWorld, count)`, `Update(cfg, emitterWorld, dt)`, `BuildInstances(cfg, cameraPos, outInstances)`, `ActiveCount()`, `ElapsedTime()`.
- **`SphericalHarmonicsL2`**: `Clear()`, `AddDirectionalSample(dir, radiance, weight)`, `Evaluate(normal)`, `static BakeSkyAndSun(skyZenith, skyHorizon, groundColor, sunDir, sunColor)` and `ProbeUniformData::FromSH(...)` (UBO binding `3`).
- **`Impostor.h`**: `OctahedronUvToDir()`, `OctahedronGridToDir()`, `DirToOctahedronUv()`, `EvaluateOctahedronBlend()`, `ComputeImpostorOrthoBasis()`, `SaveImpostorAsset()`, `LoadImpostorAsset()`, `DilateRgbaImage()`, `DilateRgbaImageWithMask()`, `WriteRgbaTga()`, `ReadRgbaTga()`.
