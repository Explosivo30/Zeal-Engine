#version 460 core
#include "Color.glsl"

in vec2 uv;
in vec3 normal;
in vec3 worldPosition;

uniform sampler2D albedo;
uniform vec4 tint;
uniform float emission;
uniform float alphaCutoff;
uniform uint objectId;
uniform bool unlit;
uniform bool linearOutput;
uniform float uLodFade; // 0 = solid >0 = fade out outgoing LOD <0 = fade in incoming LOD

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

// 4x4 ordered Bayer matrix in 0, 1 for screen-space LOD cross-fade
float Bayer4x4(ivec2 p) {
    const float m[16] = float[16](
         0.0/16.0,  8.0/16.0,  2.0/16.0, 10.0/16.0,
        12.0/16.0,  4.0/16.0, 14.0/16.0,  6.0/16.0,
         3.0/16.0, 11.0/16.0,  1.0/16.0,  9.0/16.0,
        15.0/16.0,  7.0/16.0, 13.0/16.0,  5.0/16.0
    );
    int x = p.x & 3;
    int y = p.y & 3;
    return m[y * 4 + x];
}

void main() {
    if (uLodFade != 0.0) {
        float threshold = Bayer4x4(ivec2(gl_FragCoord.xy));
        if (uLodFade > 0.0 && threshold < uLodFade) discard;
        if (uLodFade < 0.0 && threshold >= -uLodFade) discard;
    }

    vec4 sampleColor = texture(albedo, uv);
    if (sampleColor.a * tint.a < alphaCutoff) discard;
    vec3 base = sampleColor.rgb * SRGBToLinear(tint.rgb);
    vec3 n = normalize(normal);
    float diffuse = max(dot(n, normalize(vec3(-0.5, 1.0, 0.35))), 0.0);
    vec3 lit = base * (0.34 + diffuse * 0.72 + emission);
    vec3 outColor = unlit ? (linearOutput ? SRGBToLinear(tint.rgb) : tint.rgb)
                          : (linearOutput ? lit : DisplayColor(lit));
    color = vec4(outColor, 1.0);
    pickingId = objectId;
}