#version 460 core
#include "Color.glsl"
#include "ZealProbes.glsl"

in vec2 vUV;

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
    ZealApplyLodDither(uLodFade);

    vec4 albedoSample = texture(uAlbedoMap, vUV);
    float alpha = albedoSample.a * uAlbedoColor.a;
    if (uAlphaCutoff > 0.0 && alpha < uAlphaCutoff) discard;

    vec3 base = albedoSample.rgb * SRGBToLinear(uAlbedoColor.rgb);
    vec3 emissive = texture(uEmissiveMap, vUV).rgb * SRGBToLinear(uEmissiveColor) * uEmissiveIntensity;
    color = vec4(DisplayColor(base + emissive), alpha);
    pickingId = uObjectId;
}