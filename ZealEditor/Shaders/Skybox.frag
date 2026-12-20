#version 460 core
#include "ZealFog.glsl"

in vec3 vRayDir;

uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uGroundColor;
uniform vec3 uSunDir;
uniform vec3 uSunColor;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void main() {
    vec3 dir = normalize(vRayDir);
    vec3 sky;
    if (dir.y >= 0.0) {
        sky = mix(uSkyHorizon, uSkyZenith, pow(dir.y, 0.55));
    } else {
        sky = mix(uSkyHorizon * 0.55, uGroundColor, clamp(-dir.y * 2.5, 0.0, 1.0));
    }

    float sunDot = max(dot(dir, normalize(uSunDir)), 0.0);
    float sunGlow = pow(sunDot, 24.0) * 0.45;
    float sunDisc = smoothstep(0.9985, 0.9995, sunDot) * 4.0;
    vec3 hdr = sky + uSunColor * (sunGlow + sunDisc);
    hdr = ZealApplySkyFog(hdr, dir);

    color = vec4(hdr, 1.0);
    pickingId = 0u;
}