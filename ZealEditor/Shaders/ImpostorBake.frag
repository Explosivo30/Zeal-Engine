#version 460 core
#include "Color.glsl"

in vec3 vLocalPos;
in vec2 vUV;
in vec3 vObjNormal;
in mat3 vObjTBN;

uniform sampler2D uAlbedoMap;
uniform sampler2D uNormalMap;
uniform vec4 uAlbedoColor;
uniform float uAlphaCutoff;
uniform float uNormalScale;
uniform int uHasNormalMap;
uniform int uNormalMapIsBC5;
uniform vec3 uBoundsCenter;
uniform float uBoundsRadius;
uniform vec3 uBakeDir;

layout(location=0) out vec4 outAlbedoAlpha;
layout(location=1) out vec4 outNormalDepth;

void main() {
    vec4 tex = texture(uAlbedoMap, vUV);
    float alpha = tex.a * uAlbedoColor.a;
    if (uAlphaCutoff > 0.0 && alpha < uAlphaCutoff) discard;

    vec3 linearAlbedo = tex.rgb * SRGBToLinear(uAlbedoColor.rgb);
    outAlbedoAlpha = vec4(LinearToSRGB(linearAlbedo), alpha);

    vec3 N = normalize(vObjNormal);
    if (uHasNormalMap != 0) {
        vec3 mapN;
        if (uNormalMapIsBC5 != 0) {
            vec2 xy = texture(uNormalMap, vUV).rg * 2.0 - 1.0;
            xy *= uNormalScale;
            mapN = normalize(vec3(xy, sqrt(max(1.0 - dot(xy, xy), 0.0))));
        } else {
            mapN = texture(uNormalMap, vUV).xyz * 2.0 - 1.0;
            mapN.xy *= uNormalScale;
        }
        N = normalize(vObjTBN * mapN);
    }
    if (!gl_FrontFacing) N = -N;

    float depth01 = clamp(0.5 - dot(vLocalPos - uBoundsCenter, uBakeDir) / max(2.0 * uBoundsRadius, 0.0001), 0.0, 1.0);
    outNormalDepth = vec4(N * 0.5 + 0.5, depth01);
}
