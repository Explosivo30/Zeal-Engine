#version 460 core
#include "ZealCamera.glsl"
#include "ZealFog.glsl"

in vec2 vUV;
in vec2 vLocalUV;
in vec4 vColor;
in vec3 vWorldPos;

uniform sampler2D uParticleTex;
uniform int uHasTexture;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void main() {
    vec4 tex;
    if (uHasTexture != 0) {
        tex = texture(uParticleTex, vUV);
    } else {
        // Soft procedural radial glow when no sprite texture is assigned
        float dist = length(vLocalUV * 2.0 - 1.0);
        float softCircle = smoothstep(1.0, 0.15, dist);
        tex = vec4(1.0, 1.0, 1.0, softCircle * softCircle);
    }

    float alpha = tex.a * vColor.a;
    if (alpha <= 0.002) discard;

    vec3 rgb = ZealApplyAtmosphericFog(tex.rgb * vColor.rgb, vWorldPos, uCamera.positionAndNear.xyz);
    color = vec4(rgb, alpha);
    pickingId = 0u;
}
