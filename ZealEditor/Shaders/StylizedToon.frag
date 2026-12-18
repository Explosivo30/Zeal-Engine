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
uniform sampler2D uEmissiveMap;

uniform vec4 uAlbedoColor;
uniform vec3 uEmissiveColor;
uniform float uEmissiveIntensity;
uniform float uNormalScale;
uniform float uAlphaCutoff;
uniform int uHasNormalMap;
uniform int uToonSteps;
uniform float uToonSmoothness;
uniform vec3 uRimColor;
uniform float uRimStrength;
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

    vec3 direct = vec3(0.0);
    for (int i = 0; i < uLightCount; ++i) {
        direct += ZealEvalToonLight(uLights[i], vWorldPos, N, albedo, uToonSteps, uToonSmoothness);
    }

    vec3 V = normalize(uCamera.positionAndNear.xyz - vWorldPos);
    float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0) * uRimStrength;
    vec3 rimLight = SRGBToLinear(uRimColor) * rim;
    vec3 ambient = ZealEvaluationAmbient(N, albedo, 1.0, uAmbientSky, uAmbientGround);
    vec3 emissive = texture(uEmissiveMap, vUV).rgb * SRGBToLinear(uEmissiveColor) * uEmissiveIntensity;

    color = vec4(DisplayColor(direct + ambient + rimLight + emissive), alpha);
    pickingId = uObjectId;
}