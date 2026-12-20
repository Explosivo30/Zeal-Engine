#version 460 core
#include "Color.glsl"
#include "ZealCamera.glsl"
#include "ZealProbes.glsl"
#include "ZealFog.glsl"

in vec2 vUV;
in vec3 vWorldPos;
flat in vec4 vTint;
flat in float vLodFade;
flat in uint vObjectId;

uniform sampler2D uAlbedoMap;
uniform sampler2D uEmissiveMap;
uniform vec4 uAlbedoColor;
uniform vec3 uEmissiveColor;
uniform float uEmissiveIntensity;
uniform float uAlphaCutoff;
uniform float uLodFade;
uniform uint uObjectId;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void main() {
    ZealApplyLodDither(vLodFade);

    vec4 albedoSample = texture(uAlbedoMap, vUV);
    float alpha = albedoSample.a * vTint.a;
    if (uAlphaCutoff > 0.0 && alpha < uAlphaCutoff) discard;

    vec3 base = albedoSample.rgb * SRGBToLinear(vTint.rgb);
    vec3 emissive = texture(uEmissiveMap, vUV).rgb * SRGBToLinear(uEmissiveColor) * uEmissiveIntensity;
    vec3 finalRgb = ZealApplyAtmosphericFog(base + emissive, vWorldPos, uCamera.positionAndNear.xyz);
    color = vec4(finalRgb, alpha);
    pickingId = vObjectId;
}