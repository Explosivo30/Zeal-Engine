#version 460 core
#include "ZealProbes.glsl"

in vec2 vUV;
in vec3 vViewNormal;
flat in vec4 vTint;
flat in float vLodFade;

uniform sampler2D uAlbedoMap;
uniform vec4 uAlbedoColor;
uniform float uAlphaCutoff;
uniform float uLodFade;

layout(location=0) out vec4 outViewNormal; // xyz = normalized view-space normal, w = 1.0

void main() {
    ZealApplyLodDither(vLodFade);
    if (uAlphaCutoff > 0.0) {
        float alpha = texture(uAlbedoMap, vUV).a * vTint.a;
        if (alpha < uAlphaCutoff) discard;
    }
    vec3 n = normalize(vViewNormal);
    if (!gl_FrontFacing) n = -n;
    outViewNormal = vec4(n, 1.0);
}