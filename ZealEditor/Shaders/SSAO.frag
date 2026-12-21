#version 460 core
#include "ZealCamera.glsl"

in vec2 vUV;

uniform sampler2D uDepthTex;
uniform sampler2D uNormalTex;
uniform sampler2D uNoiseTex;

uniform vec3 uSamples[16];
uniform float uRadius;
uniform float uBias;
uniform float uPower;

layout(location=0) out float outAO;

// Reconstructs view-space position from screen UV and non-linear hardware depth [0, 1]
vec3 ReconstructViewPos(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 world = uCamera.invViewProjection * clip;
    world /= world.w;
    return (uCamera.view * world).xyz;
}

void main() {
    float depth = texture(uDepthTex, vUV).r;
    if (depth >= 0.9999) {
        outAO = 1.0; // Sky / background receives no occlusion
        return;
    }

    vec3 fragPos = ReconstructViewPos(vUV, depth);
    vec3 normal = normalize(texture(uNormalTex, vUV).xyz);
    vec2 noiseScale = uCamera.viewportAndJitter.xy / 4.0;
    vec3 randomVec = normalize(texture(uNoiseTex, vUV * noiseScale).xyz * 2.0 - 1.0);

    // Build oriented TBN hemisphere around the view-space normal (safe against collinear noise)
    vec3 rawT = randomVec - normal * dot(randomVec, normal);
    vec3 tangent;
    if (dot(rawT, rawT) > 1e-6) {
        tangent = normalize(rawT);
    } else {
        vec3 fallbackAxis = (abs(normal.z) < 0.99) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
        tangent = normalize(cross(fallbackAxis, normal));
    }
    vec3 bitangent = cross(normal, tangent);
    mat3 TBN = mat3(tangent, bitangent, normal);

    float occlusion = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec3 samplePos = fragPos + (TBN * uSamples[i]) * uRadius;
        vec4 offset = uCamera.projection * vec4(samplePos, 1.0);
        offset.xyz /= offset.w;
        vec2 sampleUV = offset.xy * 0.5 + 0.5;
        if (sampleUV.x < 0.0 || sampleUV.x > 1.0 || sampleUV.y < 0.0 || sampleUV.y > 1.0)
            continue;

        float sampleDepth = texture(uDepthTex, sampleUV).r;
        float geomZ = ReconstructViewPos(sampleUV, sampleDepth).z;
        float rangeCheck = smoothstep(0.0, 1.0, uRadius / max(abs(fragPos.z - geomZ), 0.0001));
        occlusion += (geomZ >= samplePos.z + uBias ? 1.0 : 0.0) * rangeCheck;
    }

    float ao = 1.0 - (occlusion / 16.0);
    outAO = pow(clamp(ao, 0.0, 1.0), uPower);
}