#version 460 core
#include "Color.glsl"
#include "ZealCamera.glsl"
#include "ZealLighting.glsl"
#include "ZealProbes.glsl"
#include "ZealFog.glsl"

in vec2 vUV;
in vec3 vNormal;
in vec3 vWorldPos;
in mat3 vTBN;
flat in vec4 vTint;
flat in float vLodFade;
flat in uint vObjectId;

uniform sampler2D uAlbedoMap;
uniform sampler2D uNormalMap;
uniform sampler2D uMetallicRoughnessMap;
uniform sampler2D uAoMap;
uniform sampler2D uEmissiveMap;
uniform sampler2D uSsaoMap;

uniform vec4 uAlbedoColor;
uniform vec3 uEmissiveColor;
uniform vec2 uUvTiling = vec2(1.0);
uniform vec2 uUvOffset = vec2(0.0);
uniform float uMetallic;
uniform float uRoughness;
uniform float uAoStrength;
uniform float uNormalScale;
uniform float uEmissiveIntensity;
uniform float uAlphaCutoff;
uniform int uHasNormalMap;
uniform int uNormalMapIsBC5;
uniform float uLodFade;
uniform uint uObjectId;
uniform vec3 uAmbientSky;
uniform vec3 uAmbientGround;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void main() {
    ZealApplyLodDither(vLodFade);

    vec2 uv = vUV * uUvTiling + uUvOffset;
    vec4 albedoSample = texture(uAlbedoMap, uv);
    float alpha = albedoSample.a * vTint.a;
    if (alpha <= 0.002) discard;
    if (uAlphaCutoff > 0.0 && alpha < uAlphaCutoff) discard;
    vec3 albedo = albedoSample.rgb * SRGBToLinear(vTint.rgb);

    vec3 N = normalize(vNormal);
    if (uHasNormalMap != 0) {
        vec3 mapN = ZealDecodeNormal(uNormalMap, uv, uNormalMapIsBC5, uNormalScale);
        N = normalize(vTBN * mapN);
    }
    if (!gl_FrontFacing) N = -N;

    vec4 mr = texture(uMetallicRoughnessMap, uv);
    float roughness = clamp(mr.g * uRoughness, 0.04, 1.0);
    float metallic = clamp(mr.b * uMetallic, 0.0, 1.0);
    float ao = mix(1.0, texture(uAoMap, uv).r, uAoStrength);

    vec3 V = normalize(uCamera.positionAndNear.xyz - vWorldPos);
    vec3 direct = vec3(0.0);
    float viewDepth = -(uCamera.view * vec4(vWorldPos, 1.0)).z;
    uint activeClusterLights = 0u;

    if (uClusteredEnabled != 0) {
        uint cIdx = ZealComputeClusterIndex(gl_FragCoord.xy, uCamera.viewportAndJitter.xy, viewDepth, uCamera.positionAndNear.w);
        uvec2 slice = uClusterGrid[cIdx];
        activeClusterLights = slice.y;
        for (uint k = 0u; k < slice.y; ++k) {
            int i = int(uClusterLightIndices[slice.x + k]);
            vec3 L; vec3 rad;
            ZealComputeLightVector(uLights[i], vWorldPos, L, rad);
            int lType = int(uLights[i].positionAndType.w + 0.5);
            float shadow = ZealEvalShadowFactor(i, lType, vWorldPos, N, L, viewDepth);
            direct += ZealEvalPbrLight(uLights[i], vWorldPos, N, V, albedo, metallic, roughness) * shadow;
        }
    } else {
        activeClusterLights = uint(max(uLightCount, 0));
        for (int i = 0; i < uLightCount; ++i) {
            vec3 L; vec3 rad;
            ZealComputeLightVector(uLights[i], vWorldPos, L, rad);
            int lType = int(uLights[i].positionAndType.w + 0.5);
            float shadow = ZealEvalShadowFactor(i, lType, vWorldPos, N, L, viewDepth);
            direct += ZealEvalPbrLight(uLights[i], vWorldPos, N, V, albedo, metallic, roughness) * shadow;
        }
    }

    vec2 screenUV = gl_FragCoord.xy / max(uCamera.viewportAndJitter.xy, vec2(1.0));
    float ssao = texture(uSsaoMap, screenUV).r;
    vec3 ambient = ZealEvaluationAmbient(N, albedo * (1.0 - metallic * 0.5), ao * ssao, uAmbientSky, uAmbientGround);
    vec3 emissive = texture(uEmissiveMap, uv).rgb * SRGBToLinear(uEmissiveColor) * uEmissiveIntensity;

    vec3 finalRgb = ZealApplyAtmosphericFog(direct + ambient + emissive, vWorldPos, uCamera.positionAndNear.xyz);
    if (uClusterHeatmap != 0) {
        finalRgb = mix(finalRgb, ZealClusterHeatmapColor(activeClusterLights), 0.60);
    }

    color = vec4(finalRgb, alpha);
    pickingId = vObjectId;
}