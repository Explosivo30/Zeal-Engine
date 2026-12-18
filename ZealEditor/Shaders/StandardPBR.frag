#version 460 core
#include "Color.glsl"
#include "ZealCamera.glsl"
#include "ZealLighting.glsl"
#include "ZealProbes.glsl"

in vec2 vUV;
in vec3 vNormal;
in vec3 vWorldPos;
in mat3 vTBN;

uniform sampler2D uAlbedoMap;
uniform sampler2D uNormalMap;
uniform sampler2D uMetallicRoughnessMap;
uniform sampler2D uAoMap;
uniform sampler2D uEmissiveMap;

uniform vec4 uAlbedoColor;
uniform vec3 uEmissiveColor;
uniform float uMetallic;
uniform float uRoughness;
uniform float uAoStrength;
uniform float uNormalScale;
uniform float uEmissiveIntensity;
uniform float uAlphaCutoff;
uniform int uHasNormalMap;
uniform float uLodFade;
uniform uint uObjectId;
uniform vec3 uAmbientSky;
uniform vec3 uAmbientGround;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void main() {
    ZealApplyLodDither(uLodFade);

    vec4 albedoSample = texture(uAlbedoMap, vUV);
    float alpha = albedoSample.a * uAlbedoColor.a;
    if (uAlphaCutoff > 0.0 && alpha < uAlphaCutoff) discard;
    vec3 albedo = albedoSample.rgb * SRGBToLinear(uAlbedoColor.rgb);

    vec3 N = normalize(vNormal);
    if (uHasNormalMap != 0) {
        vec3 mapN = texture(uNormalMap, vUV).xyz * 2.0 - 1.0;
        mapN.xy *= uNormalScale;
        N = normalize(vTBN * mapN);
    }
    if (!gl_FrontFacing) N = -N;

    vec4 mr = texture(uMetallicRoughnessMap, vUV);
    float roughness = clamp(mr.g * uRoughness, 0.04, 1.0);
    float metallic = clamp(mr.b * uMetallic, 0.0, 1.0);
    float ao = mix(1.0, texture(uAoMap, vUV).r, uAoStrength);

    vec3 V = normalize(uCamera.positionAndNear.xyz - vWorldPos);
    vec3 direct = vec3(0.0);
    for (int i = 0; i < uLightCount; ++i) {
        direct += ZealEvalPbrLight(uLights[i], vWorldPos, N, V, albedo, metallic, roughness);
    }

    vec3 ambient = ZealEvaluationAmbient(N, albedo * (1.0 - metallic * 0.5), ao, uAmbientSky, uAmbientGround);
    vec3 emissive = texture(uEmissiveMap, vUV).rgb * SRGBToLinear(uEmissiveColor) * uEmissiveIntensity;

    color = vec4(DisplayColor(direct + ambient + emissive), alpha);
    pickingId = uObjectId;
}