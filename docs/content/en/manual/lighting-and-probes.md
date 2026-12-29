# Clustered Lighting, Fog & Probes

Zeal-Engine combines **GPU Clustered Forward+ Lighting**, **2nd-order Spherical Harmonics (L2) Light Probes**, **height/scattering fog**, and an integrated **Day/Night Cycle**.

## Light Types (`LightComponent`)

Attach a `LightComponent` to any `GameObject` and select its `LightType`:

| `LightType` | Behavior | Key Parameters |
| --- | --- | --- |
| `Directional` | Infinite parallel light (sun/moon), casts directional shadows | `color`, `intensity` |
| `Point` | Omnidirectional local light attenuated over distance | `color`, `intensity`, `range` |
| `Spot` | Cone-shaped local light with smooth penumbra | `color`, `intensity`, `range`, `innerAngle`, `outerAngle` |

Set `followCamera = true` on a light to create a camera-attached flashlight or headlight without scripting.

## GPU Clustered Lighting (`ClusteredLighting.h`)

To support many dynamic point and spot lights without per-fragment brute-force loops:

1. `ClusterBounds.comp` computes axis-aligned bounding boxes (`ClusterAabb`) for every frustum cluster slice in view space.
2. `ClusterCullLights.comp` tests active point and spot lights against each cluster's AABB and builds a compact GPU light index list (`ClusterLightGridEntry`).
3. During forward shading, `ZealLighting.glsl` determines the fragment's cluster from screen XY and view Z, then evaluates only the lights affecting that cluster.

## Light Probes (`LightProbes.h`)

Instead of sampling expensive cubemaps per pixel for diffuse GI, Zeal-Engine stores directional ambient irradiance as **9 RGB Spherical Harmonics L2 coefficients** (`SphericalHarmonicsL2`): 1 constant band, 3 linear bands, and 5 quadratic bands—matching the conceptual model of Unity Light Probes.

### `LightProbeGroupComponent`

| Field | Default | Description |
| --- | --- | --- |
| `enabled` | `true` | Enables probe irradiance upload to `ProbeUniformData` (UBO binding `3`). |
| `gridSize` | `(2, 2, 2)` | 3D probe volume dimensions. |
| `spacing` | `(4.0, 3.0, 4.0)` | Distance in meters between adjacent probe samples. |
| `bakedIrradiance` | `SphericalHarmonicsL2` | 9 RGB L2 SH coefficients evaluated by `ZealProbes.glsl`. |
| `baked` | `false` | Indicates whether procedural sky/sun baking has been stored. |

Procedural sky and sun hemispheres can be baked directly in C++ via `SphericalHarmonicsL2::BakeSkyAndSun(skyZenith, skyHorizon, groundColor, sunDir, sunColor)`.

## Atmospheric Fog (`SceneFog`)

Configured per scene in **Scene Settings** (`Scene::lighting.fog`) and evaluated in `ZealFog.glsl`:

- `enabled` — Toggles fog calculation.
- `color` / `sunScatterColor` — Base fog color and directional in-scattering tint toward the sun.
- `density` / `startDistance` / `maxOpacity` — Exponential distance falloff and opacity clamp.
- `heightFalloff` / `baseHeight` — Exponential height fog density near low elevations.
- `sunScatterIntensity` / `skyFogBlend` — Controls sun halo scatter and horizon blend with the skybox.

## Day/Night Cycle (`DayNightCycle`)

`Scene::dayNight` automates sun and moon orbital movement via `Scene::UpdateDayNight(deltaTime)`:

- `angle` — Current orbital angle of the cycle.
- `duration` — Full cycle length in seconds.
- `radius` — Orbital radius for positioning the optional `sunVisual` and `moonVisual` objects.
- `sun` / `moon` — Object IDs of directional lights updated automatically as the sky cycles.
