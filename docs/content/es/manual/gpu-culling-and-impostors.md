# GPU Culling e Impostors Octaédricos

Las escenas grandes con miles de mallas mantienen un alto rendimiento mediante dos técnicas complementarias en GPU: **Frustum + Hi-Z Occlusion Culling en GPU** e **Impostors Octaédricos**.

## GPU Culling (`GpuCulling.h` y `GpuCuller.h`)

En lugar de comprobar cada instancia en CPU y emitir miles de draw calls individuales, Zeal-Engine agrupa las instancias y ejecuta el culling directamente en Compute Shaders:

1. **Pirámide de Profundidad Hi-Z (`HiZDownsample.comp`)**: Reduce el depth buffer en una cadena conservadora de mipmaps con la profundidad más lejana de cada bloque de pantalla.
2. **Culling en Compute (`GpuCull.comp`)**:
   - Extrae los 6 planos del frustum (`FrustumPlanes`).
   - Comprueba los volúmenes envolventes de cada instancia contra el frustum.
   - Proyecta las instancias visibles sobre la pirámide Hi-Z y descarta las totalmente ocluidas tras geometría cercana.
   - Rellena los buffers de comandos indirectos (`DrawElementsIndirectCommand` / `DrawArraysIndirectCommand`) para `glMultiDrawElementsIndirect`.

> [!NOTE]
> El GPU culling requiere soporte de Compute Shaders y SSBOs de OpenGL 4.6 Core. Puedes validar tu driver ejecutando `ZealEditor.exe --gl-test`.

## Impostors Octaédricos (`Impostor.h` e `ImpostorBaker.h`)

Los impostors octaédricos sustituyen mallas lejanas de alta carga poligonal por un único quad orientado a cámara que mezcla 3 vistas pre-horneadas de un atlas octaédrico (o hemisférico), manteniendo iluminación PBR dinámica y sombras con una fracción mínima de vértices.

### Hornear un Impostor

Abre el panel **Impostor Inspector** en `ZealEditor` (o usa `ImpostorBaker`) con `ImpostorBakeSettings`:

| Parámetro | Descripción |
| --- | --- |
| `gridSize` | Número de celdas de vista por eje en el atlas (ej. `8×8` o `12×12`). |
| `atlasSize` | Resolución total de la textura de salida en píxeles (ej. `1024` o `2048`). |
| `hemiOctahedron` | Si es `true`, dedica el atlas completo al hemisferio superior (ideal para árboles, edificios y props vistos sobre el suelo). |
| `compressKtx2` | Comprime opcionalmente los atlas generados a formato KTX2. |
| `dilationPixels` | Ejecuta dilatación de bordes respetando el canal alfa (`DilateRgbaImageWithMask`) para evitar halos oscuros al generar mipmaps. |
| `screenSizeThreshold` | Proporción de altura en pantalla bajo la cual el renderer cambia la malla 3D por su impostor. |

### Archivos Generados

El horneado genera tres archivos vinculados junto a la malla:

- `<malla>.zealimp` — Metadatos JSON (`ImpostorAsset`: tamaño de rejilla, centro/radio de bounds, rugosidad, metálico, umbral y claves de atlas).
- **Atlas de Albedo** (`albedoAtlasKey`) — Color base y cobertura alfa horneados por `ImpostorBake.vert` / `.frag`.
- **Atlas de Normal y Profundidad** (`normalDepthAtlasKey`) — Normales en espacio de mundo y profundidad consumidos por `Impostor.frag` e `ImpostorShadow.frag` para sombreado y sombras en tiempo real.

En ejecución, `EvaluateOctahedronBlend()` (y su equivalente GLSL en `ImpostorCommon.glsl`) calcula las tres celdas envolventes (`cell0`, `cell1`, `cell2`) y sus pesos baricéntricos (`weights.x + weights.y + weights.z == 1`) logrando transiciones suaves al orbitar la cámara.
