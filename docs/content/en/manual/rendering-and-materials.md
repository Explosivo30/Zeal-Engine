# Rendering Pipeline & Materials

Zeal-Engine renders through an **OpenGL 4.6 Core** backend (`EngineRuntimeZeal/RHI.h` and `ZealEditor/Renderer.cpp`) using Direct State Access (DSA), Shader Storage Buffer Objects (SSBOs), Compute Shaders, and HDR post-processing.

![OpenGL 4.6 Render Pipeline](assets/diagrams/render-pipeline.svg)

## Render Passes

1. **Hi-Z Depth Pyramid & GPU Culling**: `HiZDownsample.comp` builds the hierarchical depth buffer from the previous frame, and `GpuCull.comp` performs frustum + Hi-Z occlusion culling into indirect draw commands (`DrawElementsIndirectCommand`).
2. **Depth & Normal Pre-Pass**: `DepthNormal.vert` / `DepthNormal.frag` populates scene depth and view-space normals for SSAO and projected decals.
3. **Shadow Map Pass**: `ShadowDepth.vert` / `ShadowDepth.frag` (and `ImpostorShadow.vert` / `.frag`) generates directional shadow maps.
4. **SSAO Pass**: `SSAO.frag` + `SSAOBlur.frag` computes screen-space ambient occlusion from depth and normals.
5. **Clustered Light Assignment**: `ClusterBounds.comp` and `ClusterCullLights.comp` partition the view frustum into 3D clusters and bin point/spot lights on the GPU.
6. **Forward Lit Shading**:
   - Opaque and alpha-cutout geometry shaded with `StandardPBR`, `StylizedToon`, `Unlit`, or `Custom` shaders (`ZealLighting.glsl`, `ZealProbes.glsl`, `ZealFog.glsl`).
   - Projected decals (`Decal.vert` / `Decal.frag`) sorted by `DecalComponent::sortOrder` with `normalAngleFade` on grazing faces.
   - Distant meshes rendered as octahedral impostors (`Impostor.vert` / `Impostor.frag`).
   - Skybox (`Skybox.vert` / `Skybox.frag`).
7. **Transparent & Instanced Particles**: Transparent queue materials and GPU-instanced billboard particles (`Particle.vert` / `Particle.frag`) with HDR emissive boost.
8. **Post-Processing**: HDR bloom (`BloomExtract.frag` + `BloomBlur.frag`) and tone mapping (`PostProcess.frag`).
9. **2D GameUI & Debug Lines**: Screen-space UI pass (`GameUI.vert` / `GameUI.frag`) and 3D `Debug::DrawLine` primitives.

## Material System (`.zealmat`)

Materials are reusable JSON assets (`MaterialAsset` in `EngineRuntimeZeal/Material.h`) assigned per submesh via `GameObject::materials`.

### Built-in Material Shaders (`MaterialShader`)

| Shader | File | Use Case |
| --- | --- | --- |
| `StandardPBR` | `StandardPBR.vert` / `.frag` | Physically-based metallic-roughness shading matching the glTF 2.0 workflow (`albedoMap`, `normalMap`, `metallicRoughnessMap`, `aoMap`, `emissiveMap`). |
| `StylizedToon` | `StylizedToon.frag` | Stepped cel-shading controlled by `toonSteps`, `toonSmoothness`, `rimColor`, and `rimStrength`. |
| `Unlit` | `Unlit.frag` | Flat albedo/emissive output unaffected by scene lighting. |
| `Custom` | User paths | Custom GLSL vertex and fragment shaders (`customVertexShader`, `customFragmentShader`) relative to the project root or `Shaders/` folder. |

### Render Queues (`RenderQueue`)

- `Opaque` — Drawn first with depth writes enabled.
- `AlphaCutout` — Discards fragments below `alphaCutoff` (default controlled by `ZealConstants::MaterialAsset::DefaultAlphaCutoff`).
- `Transparent` — Drawn after opaque geometry with alpha blending.

### Key `MaterialAsset` Properties

| Property | Type | Description |
| --- | --- | --- |
| `albedoColor` | `glm::vec4` | Base RGBA tint multiplied with `albedoMap`. |
| `metallic` / `roughness` | `float` | Scalar metallic (0–1) and roughness (0–1) factors. |
| `aoStrength` / `normalScale` | `float` | Ambient occlusion intensity and tangent-space normal map strength. |
| `emissiveColor` / `emissiveIntensity` | `glm::vec3` / `float` | Self-illumination; values above 1.0 feed into HDR Bloom. |
| `doubleSided` | `bool` | Disables back-face culling when `true`. |
| `toonSteps`, `toonSmoothness`, `rimColor`, `rimStrength` | `int`, `float`, `vec3`, `float` | Parameters active when `shader == MaterialShader::StylizedToon`. |

## Camera & Texture Compression

- **Physical Camera Lens**: `CameraComponent` supports standard vertical `fov` or physical lens parameters (`usePhysicalLens`, `focalLengthMm`, `sensorHeightMm`).
- **KTX2 Texture Compression**: `TextureCompression.h` provides `Ktx2Texture` loading and GPU compressed formats (`CompressedFormat`) with full mip chains.
- **Built-in Shader Includes**: Custom shaders can reuse shared engine GLSL modules (`ZealCamera.glsl`, `ZealLighting.glsl`, `ZealProbes.glsl`, `ZealFog.glsl`, `Color.glsl`, `GpuInstance.glsl`).
