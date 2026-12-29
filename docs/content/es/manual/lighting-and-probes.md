# Iluminación Clustered, Niebla y Probes

Zeal-Engine combina **iluminación Forward+ Clustered en GPU**, **Light Probes con Armónicos Esféricos L2**, **niebla atmosférica de distancia/altura** y un **Ciclo Día/Noche** integrado.

## Tipos de Luz (`LightComponent`)

Añade un `LightComponent` a cualquier `GameObject` seleccionando su `LightType`:

| `LightType` | Comportamiento | Parámetros Clave |
| --- | --- | --- |
| `Directional` | Luz paralela infinita (sol/luna), proyecta sombras direccionales | `color`, `intensity` |
| `Point` | Luz local omnidireccional atenuada por distancia | `color`, `intensity`, `range` |
| `Spot` | Luz cónica local con penumbra suave | `color`, `intensity`, `range`, `innerAngle`, `outerAngle` |

Activa `followCamera = true` para crear una linterna acoplada a la cámara sin necesidad de escribir un script.

## Iluminación Clustered en GPU (`ClusteredLighting.h`)

Para soportar decenas o cientos de luces dinámicas sin evaluar todas en cada fragmento:

1. `ClusterBounds.comp` calcula las cajas envolventes (`ClusterAabb`) de cada celda del frustum en espacio de vista.
2. `ClusterCullLights.comp` prueba cada luz puntual y focal contra las AABB de los clusters generando listas compactas de índices (`ClusterLightGridEntry`).
3. Durante el sombreado forward, `ZealLighting.glsl` obtiene el cluster del fragmento a partir de XY en pantalla y Z en vista, y solo evalúa las luces que lo afectan.

## Light Probes (`LightProbes.h`)

En lugar de muestrear cubemaps pesados por píxel para iluminación ambiental difusa, Zeal-Engine almacena la irradiancia en 360° como **9 coeficientes RGB de Armónicos Esféricos de orden 2** (`SphericalHarmonicsL2`): 1 banda constante, 3 lineales y 5 cuadráticas, siguiendo el modelo de los Light Probes de Unity.

### `LightProbeGroupComponent`

| Campo | Valor Inicial | Descripción |
| --- | --- | --- |
| `enabled` | `true` | Activa la subida de irradiancia al UBO `ProbeUniformData` (binding `3`). |
| `gridSize` | `(2, 2, 2)` | Dimensiones 3D de la rejilla de probes. |
| `spacing` | `(4.0, 3.0, 4.0)` | Separación en metros entre probes adyacentes. |
| `bakedIrradiance` | `SphericalHarmonicsL2` | 9 coeficientes RGB L2 evaluados en `ZealProbes.glsl`. |
| `baked` | `false` | Indica si se ha horneado irradiancia de cielo y sol. |

También puedes hornear cielos procedurales en C++ con `SphericalHarmonicsL2::BakeSkyAndSun(skyZenith, skyHorizon, groundColor, sunDir, sunColor)`.

## Niebla Atmosférica (`SceneFog`)

Se configura por escena en **Scene Settings** (`Scene::lighting.fog`) y se evalúa en `ZealFog.glsl`:

- `enabled` — Activa o desactiva la niebla.
- `color` / `sunScatterColor` — Color base de niebla y tinte de dispersión direccional hacia el sol.
- `density` / `startDistance` / `maxOpacity` — Atenuación exponencial por distancia y opacidad máxima.
- `heightFalloff` / `baseHeight` — Densidad exponencial de niebla en cotas bajas.
- `sunScatterIntensity` / `skyFogBlend` — Controla el halo solar y la fusión con el horizonte del skybox.

## Ciclo Día/Noche (`DayNightCycle`)

`Scene::dayNight` automatiza el movimiento orbital de sol y luna mediante `Scene::UpdateDayNight(deltaTime)`:

- `angle` — Ángulo orbital actual.
- `duration` — Duración del ciclo completo en segundos.
- `radius` — Radio orbital para posicionar los objetos opcionales `sunVisual` y `moonVisual`.
- `sun` / `moon` — IDs de las luces direccionales que se actualizan durante el ciclo.
