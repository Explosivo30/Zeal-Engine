# GPU Culling & Octahedral Impostors

Large scenes with thousands of meshes stay responsive through two complementary GPU optimization systems: **GPU Frustum + Hi-Z Occlusion Culling** and **Octahedral Impostors**.

## GPU Culling (`GpuCulling.h` & `GpuCuller.h`)

Instead of testing every mesh instance on the CPU and issuing individual draw calls, Zeal-Engine batches instanced geometry and executes culling directly on the GPU:

1. **Hi-Z Depth Pyramid (`HiZDownsample.comp`)**: Downsamples the scene depth buffer into a conservative mip chain representing the farthest depth per screen tile.
2. **Compute Culling (`GpuCull.comp`)**:
   - Extracts the 6 camera frustum planes (`FrustumPlanes`).
   - Tests each instance's world bounding sphere/AABB against the frustum.
   - Projects visible instances onto the Hi-Z pyramid and discards instances fully occluded behind foreground geometry.
   - Writes surviving instance indices and fills `DrawElementsIndirectCommand` / `DrawArraysIndirectCommand` buffers for `glMultiDrawElementsIndirect`.

> [!NOTE]
> GPU culling requires OpenGL 4.6 Core compute shaders and SSBO support. Verify driver compatibility at any time with `ZealEditor.exe --gl-test`.

## Octahedral Impostors (`Impostor.h` & `ImpostorBaker.h`)

Octahedral impostors replace distant high-polygon meshes with a single view-aligned quad that blends 3 pre-baked viewing angles from an octahedral (or hemispherical octahedral) texture atlas—preserving accurate PBR lighting and shadows at a fraction of the vertex cost.

### Baking an Impostor

Open the **Impostor Inspector** panel in `ZealEditor` (or invoke `ImpostorBaker`) with `ImpostorBakeSettings`:

| Setting | Description |
| --- | --- |
| `gridSize` | Atlas resolution in viewing cells along each axis (e.g. `8×8` or `12×12` views). |
| `atlasSize` | Output texture resolution in pixels (e.g. `1024` or `2048`). |
| `hemiOctahedron` | When `true`, dedicates the entire atlas to the upper hemisphere (ideal for trees, buildings, props viewed from above ground). |
| `compressKtx2` | Optionally compresses output atlases to KTX2. |
| `dilationPixels` | Runs alpha-aware edge dilation (`DilateRgbaImageWithMask`) to eliminate dark border halos during mipmapping. |
| `screenSizeThreshold` | Projected screen height ratio below which the renderer switches from the 3D mesh to the impostor. |

### Output Files

Baking produces three linked files alongside the mesh:

- `<mesh>.zealimp` — JSON metadata (`ImpostorAsset`: grid size, bounds center/radius, roughness, metallic, threshold, and atlas keys).
- **Albedo Atlas** (`albedoAtlasKey`) — Base color + alpha coverage baked by `ImpostorBake.vert` / `ImpostorBake.frag`.
- **Normal-Depth Atlas** (`normalDepthAtlasKey`) — World-space normal and depth used by `Impostor.frag` and `ImpostorShadow.frag` for dynamic lighting and shadow casting.

At runtime, `EvaluateOctahedronBlend()` (and its GPU twin in `ImpostorCommon.glsl`) computes the three enclosing octahedral cells (`cell0`, `cell1`, `cell2`) and barycentric weights (`weights.x + weights.y + weights.z == 1`) for smooth parallax blending as the camera orbits.
