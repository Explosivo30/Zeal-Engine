#version 460 core
#include "Color.glsl"

in vec2 vUV;

uniform sampler2D uHdrTex;
uniform sampler2D uBloomTex;
uniform float uExposure;
uniform float uBloomIntensity;
uniform int uFxaaEnabled;

layout(location=0) out vec4 outColor;

vec3 ToneMapAndGamma(vec2 uv) {
    vec3 hdr = texture(uHdrTex, uv).rgb + texture(uBloomTex, uv).rgb * uBloomIntensity;
    hdr *= uExposure;
    return DisplayColor(hdr); // ACES Filmic + LinearToSRGB (from Color.glsl)
}

float Luma(vec3 rgb) {
    return dot(rgb, vec3(0.299, 0.587, 0.114));
}

void main() {
    vec3 rgbM = ToneMapAndGamma(vUV);
    if (uFxaaEnabled == 0) {
        outColor = vec4(rgbM, 1.0);
        return;
    }

    vec2 rcpFrame = 1.0 / vec2(textureSize(uHdrTex, 0));
    vec3 rgbNW = ToneMapAndGamma(vUV + vec2(-1.0, -1.0) * rcpFrame);
    vec3 rgbNE = ToneMapAndGamma(vUV + vec2( 1.0, -1.0) * rcpFrame);
    vec3 rgbSW = ToneMapAndGamma(vUV + vec2(-1.0,  1.0) * rcpFrame);
    vec3 rgbSE = ToneMapAndGamma(vUV + vec2( 1.0,  1.0) * rcpFrame);

    float lumaM  = Luma(rgbM);
    float lumaNW = Luma(rgbNW);
    float lumaNE = Luma(rgbNE);
    float lumaSW = Luma(rgbSW);
    float lumaSE = Luma(rgbSE);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));

    vec2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125, 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * rcpFrame;

    vec3 rgbA = 0.5 * (ToneMapAndGamma(vUV + dir * (1.0 / 3.0 - 0.5)) + ToneMapAndGamma(vUV + dir * (2.0 / 3.0 - 0.5)));
    vec3 rgbB = rgbA * 0.5 + 0.25 * (ToneMapAndGamma(vUV + dir * -0.5) + ToneMapAndGamma(vUV + dir * 0.5));
    float lumaB = Luma(rgbB);

    vec3 finalRgb = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
    outColor = vec4(finalRgb, 1.0);
}