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

bool IsOrthographic(mat4 p) {
    return abs(p[3].w) > 0.5;
}

// Reconstructs view-space position directly from screen UV and hardware depth [0, 1]
// using only the projection matrix (stays in eye space to avoid catastrophic cancellation
// from world-space invViewProjection round-trips at large world coordinates).
// Supports both Perspective (including off-axis / TAA jitter / reversed-Z) and Orthographic projections.
vec3 ReconstructViewPos(vec2 uv, float depth) {
    vec3 ndc = vec3(uv, depth) * 2.0 - 1.0;
    mat4 p = uCamera.projection;
    float p00 = (abs(p[0].x) > 1e-8) ? p[0].x : 1.0;
    float p11 = (abs(p[1].y) > 1e-8) ? p[1].y : 1.0;

    if (IsOrthographic(p)) {
        float p22 = (abs(p[2].z) > 1e-8) ? p[2].z : -1.0;
        return vec3(
            (ndc.x - p[3].x) / p00,
            (ndc.y - p[3].y) / p11,
            (ndc.z - p[3].z) / p22
        );
    }

    float rawDenom = p[2].w * ndc.z - p[2].z;
    float denom = (abs(rawDenom) > 1e-8) ? rawDenom : (rawDenom < 0.0 ? -1e-8 : 1e-8);
    float z = p[3].z / denom;
    float x = ((ndc.x * p[2].w - p[2].x) * z) / p00;
    float y = ((ndc.y * p[2].w - p[2].y) * z) / p11;
    return vec3(x, y, z);
}

void main() {
    vec2 dims = max(vec2(textureSize(uDepthTex, 0)), vec2(1.0));
    vec2 centerUV = (floor(vUV * dims) + 0.5) / dims;

    float depth = texture(uDepthTex, centerUV).r;
    if (depth >= 0.9999) {
        outAO = 1.0; // Sky / background receives no occlusion
        return;
    }

    vec3 rawNormal = texture(uNormalTex, centerUV).xyz;
    float normalLenSq = dot(rawNormal, rawNormal);
    if (normalLenSq < 1e-6) {
        outAO = 1.0;
        return;
    }
    vec3 normal = rawNormal * inversesqrt(normalLenSq);

    vec3 fragPos = ReconstructViewPos(centerUV, depth);
    mat4 proj = uCamera.projection;
    bool isOrtho = IsOrthographic(proj);

    // Fade AO smoothly as the projected sampling hemisphere shrinks to a few pixels,
    // eliminating sub-pixel depth aliasing and speckled darkening at far distances.
    float pixelRadius = 0.5 * dims.y * abs(proj[1].y) * uRadius;
    if (!isOrtho) {
        pixelRadius /= max(abs(fragPos.z), 0.001);
    }
    float visibility = smoothstep(2.5, 9.0, pixelRadius);
    if (visibility <= 0.0) {
        outAO = 1.0;
        return;
    }

    // Distance-aware bias suppresses depth-quantization self-occlusion on distant flat surfaces
    // while keeping tight uBias for crisp near-field contact shadows.
    float distBias = isOrtho ? 0.0 : (abs(fragPos.z) * 0.0012);
    float effectiveBias = max(uBias, distBias);

    vec2 noiseScale = dims / 4.0;
    vec3 randomVec = normalize(texture(uNoiseTex, centerUV * noiseScale).xyz * 2.0 - 1.0);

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
        vec4 offset = proj * vec4(samplePos, 1.0);
        if (!isOrtho && offset.w <= 1e-5)
            continue;
        offset.xyz /= offset.w;
        vec2 sampleUV = offset.xy * 0.5 + 0.5;
        if (sampleUV.x < 0.0 || sampleUV.x > 1.0 || sampleUV.y < 0.0 || sampleUV.y > 1.0)
            continue;

        // Snap to texel center so depth fetch and ray reconstruction use the exact same pixel center
        sampleUV = (floor(sampleUV * dims) + 0.5) / dims;
        float sampleDepth = texture(uDepthTex, sampleUV).r;
        if (sampleDepth >= 0.99999)
            continue;

        vec3 geom = ReconstructViewPos(sampleUV, sampleDepth);
        vec3 delta = geom - fragPos;

        // Normal-plane check: occluder must rise above the tangent plane by more than effectiveBias
        if (dot(normal, delta) <= effectiveBias)
            continue;

        if (geom.z >= samplePos.z + effectiveBias) {
            float dist = length(delta);
            float zRange = smoothstep(0.0, 1.0, uRadius / max(abs(delta.z), 0.0001));
            float distFade = 1.0 - smoothstep(uRadius, uRadius * 1.8, dist);
            occlusion += zRange * distFade;
        }
    }

    float ao = 1.0 - (occlusion / 16.0);
    outAO = mix(1.0, pow(clamp(ao, 0.0, 1.0), uPower), visibility);
}
