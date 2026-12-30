#version 460 core
#include "ZealCamera.glsl"

in vec2 vUV;

uniform sampler2D uSsaoInput;
uniform sampler2D uDepthTex;
uniform sampler2D uNormalTex;

layout(location=0) out float outAO;

bool IsOrthographic(mat4 p) {
    return abs(p[3].w) > 0.5;
}

float LinearViewDepth(float depth) {
    float ndcZ = depth * 2.0 - 1.0;
    mat4 p = uCamera.projection;
    if (IsOrthographic(p)) {
        float p22 = (abs(p[2].z) > 1e-8) ? p[2].z : -1.0;
        return abs((ndcZ - p[3].z) / p22);
    }
    float rawDenom = p[2].w * ndcZ - p[2].z;
    float denom = (abs(rawDenom) > 1e-8) ? rawDenom : (rawDenom < 0.0 ? -1e-8 : 1e-8);
    return abs(p[3].z / denom);
}

void main() {
    vec2 dims = max(vec2(textureSize(uDepthTex, 0)), vec2(1.0));
    vec2 texelSize = 1.0 / dims;
    vec2 centerUV = (floor(vUV * dims) + 0.5) / dims;

    float centerRawDepth = texture(uDepthTex, centerUV).r;
    if (centerRawDepth >= 0.9999) {
        outAO = 1.0;
        return;
    }

    float centerDepth = LinearViewDepth(centerRawDepth);
    vec3 centerRawN = texture(uNormalTex, centerUV).xyz;
    bool hasValidNormal = dot(centerRawN, centerRawN) > 1e-6;
    vec3 centerNormal = hasValidNormal ? normalize(centerRawN) : vec3(0.0, 0.0, 1.0);

    // Distance-relative depth tolerance: blurs across sloped surfaces at any distance
    // while preserving sharp depth discontinuities.
    float depthSigma = max(centerDepth * 0.025, 0.08);
    float invTwoDepthSigmaSq = 1.0 / (2.0 * depthSigma * depthSigma);

    float result = 0.0;
    float totalWeight = 0.0;

    // Symmetric 5x5 depth- and normal-aware bilateral filter (suppresses 4x4 noise with zero half-pixel shift)
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            vec2 sampleUV = clamp(centerUV + vec2(float(x), float(y)) * texelSize,
                                  vec2(0.5) * texelSize,
                                  vec2(1.0) - vec2(0.5) * texelSize);
            float sampleRawDepth = texture(uDepthTex, sampleUV).r;
            if (sampleRawDepth >= 0.9999)
                continue;

            float sampleDepth = LinearViewDepth(sampleRawDepth);
            float depthDiff = centerDepth - sampleDepth;
            float depthWeight = exp(-(depthDiff * depthDiff) * invTwoDepthSigmaSq);

            float normalWeight = 1.0;
            if (hasValidNormal) {
                vec3 sampleRawN = texture(uNormalTex, sampleUV).xyz;
                float nLenSq = dot(sampleRawN, sampleRawN);
                if (nLenSq > 1e-6) {
                    float ndot = max(dot(centerNormal, sampleRawN * inversesqrt(nLenSq)), 0.0);
                    normalWeight = pow(ndot, 8.0);
                }
            }

            float spatialDistSq = float(x * x + y * y);
            float spatialWeight = exp(-spatialDistSq * 0.18);

            float weight = spatialWeight * depthWeight * normalWeight;
            result += texture(uSsaoInput, sampleUV).r * weight;
            totalWeight += weight;
        }
    }

    outAO = (totalWeight > 1e-5) ? (result / totalWeight) : texture(uSsaoInput, centerUV).r;
}
