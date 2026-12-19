#version 460 core
#include "ZealCamera.glsl"

in vec2 vUV;

uniform sampler2D uSsaoInput;
uniform sampler2D uDepthTex;

layout(location=0) out float outAO;

float LinearizeDepth(float d) {
    float n = uCamera.positionAndNear.w;
    float f = uCamera.forwardAndFar.w;
    float z = d * 2.0 - 1.0;
    return (2.0 * n * f) / max(f + n - z * (f - n), 0.0001);
}

void main() {
    float centerDepth = LinearizeDepth(texture(uDepthTex, vUV).r);
    vec2 texelSize = 1.0 / max(uCamera.viewportAndJitter.xy, vec2(1.0));

    float result = 0.0;
    float totalWeight = 0.0;
    for (int x = -2; x <= 1; ++x) {
        for (int y = -2; y <= 1; ++y) {
            vec2 offset = vec2(float(x), float(y)) * texelSize;
            float sampleDepth = LinearizeDepth(texture(uDepthTex, vUV + offset).r);
            // Bilateral depth weight prevents dark occlusion from bleeding across edges
            float depthDiff = abs(centerDepth - sampleDepth);
            float weight = exp(-depthDiff * 4.0);
            result += texture(uSsaoInput, vUV + offset).r * weight;
            totalWeight += weight;
        }
    }
    outAO = result / max(totalWeight, 0.0001);
}