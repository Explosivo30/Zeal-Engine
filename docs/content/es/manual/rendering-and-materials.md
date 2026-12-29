# Pipeline de Render y Materiales

Zeal-Engine renderiza mediante un backend **OpenGL 4.6 Core** (`EngineRuntimeZeal/RHI.h` y `ZealEditor/Renderer.cpp`) basado en Direct State Access (DSA), Shader Storage Buffer Objects (SSBOs), Compute Shaders y post-procesado HDR.

![Pipeline de renderizado OpenGL 4.6](assets/diagrams/render-pipeline.svg)

## Pases de Renderizado

1. **Pirámide Hi-Z y GPU Culling**: `HiZDownsample.comp` construye el buffer de profundidad jerárquico del frame anterior, y `GpuCull.comp` ejecuta frustum + occlusion culling escribiendo comandos indirectos (`DrawElementsIndirectCommand`).
2. **Pre-Pase Depth & Normal**: `DepthNormal.vert` / `DepthNormal.frag` genera profundidad y normales en espacio de vista para SSAO y decals proyectados.
3. **Pase de Sombras (Shadow Map)**: `ShadowDepth.vert` / `ShadowDepth.frag` (y `ImpostorShadow.vert` / `.frag`) produce los mapas de sombras direccionales.
4. **Pase SSAO**: `SSAO.frag` + `SSAOBlur.frag` calcula oclusión ambiental en espacio de pantalla.
5. **Asignación de Luces Clustered**: `ClusterBounds.comp` y `ClusterCullLights.comp` dividen el frustum en clusters 3D y asignan luces puntuales y focos directamente en la GPU.
6. **Sombreado Forward Lit**:
   - Geometría opaca y alpha-cutout con shaders `StandardPBR`, `StylizedToon`, `Unlit` o `Custom` (`ZealLighting.glsl`, `ZealProbes.glsl`, `ZealFog.glsl`).
   - Decals proyectados (`Decal.vert` / `Decal.frag`) ordenados por `DecalComponent::sortOrder` con atenuación `normalAngleFade` en ángulos rasantes.
   - Mallas lejanas dibujadas como impostors octaédricos (`Impostor.vert` / `Impostor.frag`).
   - Skybox (`Skybox.vert` / `Skybox.frag`).
7. **Transparentes y Partículas Instanciadas**: Materiales en cola transparente y partículas billboard instanciadas en GPU (`Particle.vert` / `Particle.frag`) con soporte HDR.
8. **Post-Procesado**: Bloom HDR (`BloomExtract.frag` + `BloomBlur.frag`) y tone mapping (`PostProcess.frag`).
9. **GameUI 2D y Líneas Debug**: Pase de interfaz en pantalla (`GameUI.vert` / `GameUI.frag`) y primitivas 3D de `Debug::DrawLine`.

## Sistema de Materiales (`.zealmat`)

Los materiales son assets JSON reutilizables (`MaterialAsset` en `EngineRuntimeZeal/Material.h`) asignados por submalla en `GameObject::materials`.

### Shaders Integrados (`MaterialShader`)

| Shader | Archivo | Uso |
| --- | --- | --- |
| `StandardPBR` | `StandardPBR.vert` / `.frag` | Sombreado PBR metálico-rugosidad compatible con glTF 2.0 (`albedoMap`, `normalMap`, `metallicRoughnessMap`, `aoMap`, `emissiveMap`). |
| `StylizedToon` | `StylizedToon.frag` | Cel-shading escalonado controlado por `toonSteps`, `toonSmoothness`, `rimColor` y `rimStrength`. |
| `Unlit` | `Unlit.frag` | Salida plana de albedo/emisivo sin iluminación de escena. |
| `Custom` | Rutas propias | Vertex y fragment shaders GLSL personalizados (`customVertexShader`, `customFragmentShader`) relativos al proyecto o a `Shaders/`. |

### Colas de Render (`RenderQueue`)

- `Opaque` — Se dibuja primero con escritura en el buffer de profundidad.
- `AlphaCutout` — Descarta fragmentos por debajo de `alphaCutoff`.
- `Transparent` — Se dibuja después de la geometría opaca con mezcla alfa.

### Propiedades Principales de `MaterialAsset`

| Propiedad | Tipo | Descripción |
| --- | --- | --- |
| `albedoColor` | `glm::vec4` | Tinte RGBA base multiplicado con `albedoMap`. |
| `metallic` / `roughness` | `float` | Factores escalares metálico (0–1) y rugosidad (0–1). |
| `aoStrength` / `normalScale` | `float` | Intensidad de oclusión ambiental y escala de mapa de normales. |
| `emissiveColor` / `emissiveIntensity` | `glm::vec3` / `float` | Autoiluminación; valores mayores que 1.0 activan el HDR Bloom. |
| `doubleSided` | `bool` | Desactiva el back-face culling cuando es `true`. |
| `toonSteps`, `toonSmoothness`, `rimColor`, `rimStrength` | `int`, `float`, `vec3`, `float` | Parámetros activos cuando `shader == MaterialShader::StylizedToon`. |

## Cámara Física y Compresión KTX2

- **Lente física de cámara**: `CameraComponent` soporta `fov` vertical estándar o parámetros físicos (`usePhysicalLens`, `focalLengthMm`, `sensorHeightMm`).
- **Compresión de texturas KTX2**: `TextureCompression.h` carga texturas `Ktx2Texture` en formatos comprimidos GPU (`CompressedFormat`) con cadena completa de mipmaps.
- **Módulos GLSL compartidos**: Los shaders personalizados pueden reutilizar `ZealCamera.glsl`, `ZealLighting.glsl`, `ZealProbes.glsl`, `ZealFog.glsl`, `Color.glsl` y `GpuInstance.glsl`.
