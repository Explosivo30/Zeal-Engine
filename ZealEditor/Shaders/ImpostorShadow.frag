#version 460 core
#include "ImpostorCommon.glsl"

in vec3 vLocalPos;
flat in ivec2 vCell0;
flat in ivec2 vCell1;
flat in ivec2 vCell2;
flat in vec3 vWeights;

uniform sampler2D uAlbedoAtlas;
uniform vec3 uBoundsCenter;
uniform float uBoundsRadius;
uniform int uGridSize;
uniform float uAtlasSize;
uniform int uHemiOctahedron;

float SampleShadowCellAlpha(ivec2 cell, bool hemi) {
    vec3 bakeDir = ZealOctahedronGridToDir(cell, uGridSize, hemi);
    vec3 right;
    vec3 up;
    ZealImpostorBasis(bakeDir, right, up);

    vec3 rel = vLocalPos - uBoundsCenter;
    vec2 uv = vec2(dot(rel, right), dot(rel, up)) / max(2.0 * uBoundsRadius, 0.0001) + 0.5;
    float inBounds = (uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0) ? 1.0 : 0.0;
    return texture(uAlbedoAtlas, ZealImpostorAtlasUv(cell, uv, uGridSize, uAtlasSize)).a * inBounds;
}

void main() {
    bool hemi = (uHemiOctahedron != 0);
    float a0 = SampleShadowCellAlpha(vCell0, hemi);
    float a1 = SampleShadowCellAlpha(vCell1, hemi);
    float a2 = SampleShadowCellAlpha(vCell2, hemi);
    float alpha = vWeights.x * a0 + vWeights.y * a1 + vWeights.z * a2;
    if (alpha < 0.5) discard;
}
