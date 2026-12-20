#version 460 core
#include "Color.glsl"
#include "ZealCamera.glsl"
#include "ZealLighting.glsl"
#include "ZealProbes.glsl"
#include "ZealFog.glsl"
#include "ImpostorCommon.glsl"

in vec3 vLocalPos;
in vec3 vLocalCamPos;
in vec3 vLocalViewDir;
flat in ivec2 vCell0;
flat in ivec2 vCell1;
flat in ivec2 vCell2;
flat in vec3 vWeights;
flat in mat4 vModel;
flat in vec4 vTint;
flat in float vLodFade;
flat in uint vObjectId;

uniform sampler2D uAlbedoAtlas;
uniform sampler2D uNormalDepthAtlas;
uniform sampler2D uSsaoMap;

uniform mat4 uModel;
uniform vec3 uBoundsCenter;
uniform float uBoundsRadius;
uniform int uGridSize;
uniform float uAtlasSize;
uniform int uHemiOctahedron;
uniform float uRoughness;
uniform float uMetallic;
uniform vec4 uTint;
uniform float uLodFade;
uniform uint uObjectId;
uniform vec3 uAmbientSky;
uniform vec3 uAmbientGround;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void SampleOctahedronCell(ivec2 cell, vec3 rayOrigin, vec3 rayDir, bool hemi,
                          out vec4 outAlbedoAlpha, out vec4 outNormalDepth) {
    vec3 bakeDir = ZealOctahedronGridToDir(cell, uGridSize, hemi);
    vec3 right;
    vec3 up;
    ZealImpostorBasis(bakeDir, right, up);

    float denom = dot(rayDir, bakeDir);
    vec3 hitCenter = vLocalPos - uBoundsCenter;
    if (abs(denom) > 0.15) {
        float t = dot(uBoundsCenter - rayOrigin, bakeDir) / denom;
        hitCenter = rayOrigin + rayDir * t - uBoundsCenter;
    }

    float invDiameter = 1.0 / max(2.0 * uBoundsRadius, 0.0001);
    vec2 uv = vec2(dot(hitCenter, right), dot(hitCenter, up)) * invDiameter + 0.5;

    // One-step parallax refinement using the baked bounding-sphere depth
    vec2 atlasUv0 = ZealImpostorAtlasUv(cell, uv, uGridSize, uAtlasSize);
    float depth0 = texture(uNormalDepthAtlas, atlasUv0).a;
    if (abs(denom) > 0.25) {
        float heightOffset = (0.5 - depth0) * (2.0 * uBoundsRadius);
        vec3 shiftedPlanePoint = uBoundsCenter + bakeDir * heightOffset;
        float tParallax = dot(shiftedPlanePoint - rayOrigin, bakeDir) / denom;
        vec3 hitParallax = rayOrigin + rayDir * tParallax - uBoundsCenter;
        vec2 uvParallax = vec2(dot(hitParallax, right), dot(hitParallax, up)) * invDiameter + 0.5;
        uv = mix(uv, uvParallax, 0.85);
    }

    float inBounds = (uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0) ? 1.0 : 0.0;
    vec2 finalAtlasUv = ZealImpostorAtlasUv(cell, uv, uGridSize, uAtlasSize);
    outAlbedoAlpha = texture(uAlbedoAtlas, finalAtlasUv);
    outAlbedoAlpha.a *= inBounds;
    outNormalDepth = texture(uNormalDepthAtlas, finalAtlasUv);
}

void main() {
    ZealApplyLodDither(vLodFade);

    vec3 rayDir = normalize(vLocalPos - vLocalCamPos);
    bool hemi = (uHemiOctahedron != 0);

    vec4 a0, nd0, a1, nd1, a2, nd2;
    SampleOctahedronCell(vCell0, vLocalCamPos, rayDir, hemi, a0, nd0);
    SampleOctahedronCell(vCell1, vLocalCamPos, rayDir, hemi, a1, nd1);
    SampleOctahedronCell(vCell2, vLocalCamPos, rayDir, hemi, a2, nd2);

    float alpha = vWeights.x * a0.a + vWeights.y * a1.a + vWeights.z * a2.a;
    if (alpha < 0.5) discard;

    vec3 aw = vWeights * vec3(a0.a, a1.a, a2.a);
    float awSum = max(aw.x + aw.y + aw.z, 0.0001);

    vec3 albedo = (a0.rgb * aw.x + a1.rgb * aw.y + a2.rgb * aw.z) / awSum;
    albedo *= SRGBToLinear(vTint.rgb);

    vec3 objNormalSum = (nd0.xyz * 2.0 - 1.0) * aw.x
                      + (nd1.xyz * 2.0 - 1.0) * aw.y
                      + (nd2.xyz * 2.0 - 1.0) * aw.z;
    vec3 objN = length(objNormalSum) > 0.0001 ? normalize(objNormalSum) : vec3(0.0, 1.0, 0.0);
    float depth01 = (nd0.a * aw.x + nd1.a * aw.y + nd2.a * aw.z) / awSum;

    mat3 normalMat = transpose(inverse(mat3(vModel)));
    vec3 N = normalize(normalMat * objN);

    float localOffset = (0.5 - depth01) * (2.0 * uBoundsRadius);
    vec3 localSurfPos = vLocalPos + normalize(vLocalViewDir) * localOffset;
    vec3 worldPos = (vModel * vec4(localSurfPos, 1.0)).xyz;

    vec4 clipPos = uCamera.viewProjection * vec4(worldPos, 1.0);
    gl_FragDepth = clamp((clipPos.z / max(clipPos.w, 0.0001)) * 0.5 + 0.5, 0.0, 1.0);

    vec3 V = normalize(uCamera.positionAndNear.xyz - worldPos);
    float viewDepth = -(uCamera.view * vec4(worldPos, 1.0)).z;
    float roughness = clamp(uRoughness, 0.04, 1.0);
    float metallic = clamp(uMetallic, 0.0, 1.0);

    vec3 direct = vec3(0.0);
    uint activeClusterLights = 0u;
    if (uClusteredEnabled != 0) {
        uint cIdx = ZealComputeClusterIndex(gl_FragCoord.xy, uCamera.viewportAndJitter.xy, viewDepth, uCamera.positionAndNear.w);
        uvec2 slice = uClusterGrid[cIdx];
        activeClusterLights = slice.y;
        for (uint k = 0u; k < slice.y; ++k) {
            int i = int(uClusterLightIndices[slice.x + k]);
            vec3 L;
            vec3 rad;
            ZealComputeLightVector(uLights[i], worldPos, L, rad);
            int lType = int(uLights[i].positionAndType.w + 0.5);
            float shadow = ZealEvalShadowFactor(i, lType, worldPos, N, L, viewDepth);
            direct += ZealEvalPbrLight(uLights[i], worldPos, N, V, albedo, metallic, roughness) * shadow;
        }
    } else {
        activeClusterLights = uint(max(uLightCount, 0));
        for (int i = 0; i < uLightCount; ++i) {
            vec3 L;
            vec3 rad;
            ZealComputeLightVector(uLights[i], worldPos, L, rad);
            int lType = int(uLights[i].positionAndType.w + 0.5);
            float shadow = ZealEvalShadowFactor(i, lType, worldPos, N, L, viewDepth);
            direct += ZealEvalPbrLight(uLights[i], worldPos, N, V, albedo, metallic, roughness) * shadow;
        }
    }

    vec2 screenUV = gl_FragCoord.xy / max(uCamera.viewportAndJitter.xy, vec2(1.0));
    float ssao = texture(uSsaoMap, screenUV).r;
    vec3 ambient = ZealEvaluationAmbient(N, albedo * (1.0 - metallic * 0.5), ssao, uAmbientSky, uAmbientGround);

    vec3 finalRgb = ZealApplyAtmosphericFog(direct + ambient, worldPos, uCamera.positionAndNear.xyz);
    if (uClusterHeatmap != 0) {
        finalRgb = mix(finalRgb, ZealClusterHeatmapColor(activeClusterLights), 0.60);
    }

    color = vec4(finalRgb, 1.0);
    pickingId = vObjectId;
}
