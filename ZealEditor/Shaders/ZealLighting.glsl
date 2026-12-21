// Shared direct lighting library for SSBO binding = 1, Cook-Torrance GGX PBR + Toon

 const float ZEAL_PI = 3.14159265359;
 
 struct ZealLight 
 {
	vec4 positionAndType; // xyz = world position, w = light type
	vec4 directionAndRange;// xyz = normalized forward dir, w = max range
	vec4 colorAndIntensity; // xyz = linear RGB color, w = intensity
	vec4 spotParams; // x = cos(innerAngle), y = cos(outerAngle), zw = reserved
 };

layout(std430, binding = 1) readonly buffer ZealLightsBuffer {
    int uLightCount;
    int _lightPad0;
    int _lightPad1;
    int _lightPad2;
    ZealLight uLights[];
};

layout(std430, binding = 11) readonly buffer ZealClusterGridBuffer {
    uvec2 uClusterGrid[];
};

layout(std430, binding = 12) readonly buffer ZealClusterIndicesBuffer {
    uint uClusterLightIndices[];
};

uniform int uClusteredEnabled;
uniform int uClusterHeatmap;
uniform uvec3 uClusterDims;
uniform vec2 uClusterZParams;

uint ZealComputeClusterIndex(vec2 fragCoord, vec2 viewportSize, float viewDepth, float nearPlane) {
    uvec2 tile = clamp(uvec2(floor((fragCoord / max(viewportSize, vec2(1.0))) * vec2(uClusterDims.xy))),
                       uvec2(0u), max(uClusterDims.xy, uvec2(1u)) - uvec2(1u));
    float zNear = max(nearPlane, 0.001);
    float rawSlice = floor(log(max(viewDepth, zNear)) * uClusterZParams.x + uClusterZParams.y);
    uint slice = clamp(uint(max(rawSlice, 0.0)), 0u, max(uClusterDims.z, 1u) - 1u);
    return tile.x + tile.y * uClusterDims.x + slice * (uClusterDims.x * uClusterDims.y);
}

vec3 ZealClusterHeatmapColor(uint lightCount) {
    float t = clamp(float(lightCount) / 16.0, 0.0, 1.0);
    vec3 cold = vec3(0.05, 0.25, 0.85);
    vec3 mid = vec3(0.10, 0.85, 0.25);
    vec3 hot = vec3(1.0, 0.20, 0.05);
    return (t < 0.5) ? mix(cold, mid, t * 2.0) : mix(mid, hot, (t - 0.5) * 2.0);
}

// Reconstructs tangent-space normal from either RGB8/BC7 or two-channel BC5 (RG -> Z)
vec3 ZealDecodeNormal(sampler2D normalMap, vec2 uv, int isBC5, float normalScale) {
    if (isBC5 != 0) {
        vec2 xy = texture(normalMap, uv).rg * 2.0 - 1.0;
        xy *= normalScale;
        float z = sqrt(max(1.0 - dot(xy, xy), 0.0));
        return normalize(vec3(xy, z));
    }
    vec3 mapN = texture(normalMap, uv).xyz * 2.0 - 1.0;
    mapN.xy *= normalScale;
    return normalize(mapN);
}

layout(std140, binding = 2) uniform ZealShadows {
    mat4 csmLightVP[3];
    mat4 spotLightVP;
    vec4 csmSplits;   // x = split0, y = split1, z = split2, w = shadowBias
    vec4 shadowFlags; // x = hasCsm (0/1), y = hasSpotShadow (0/1), z = spotLightIndex, w = reserved
} uShadows;

uniform sampler2D uCsmMap0;
uniform sampler2D uCsmMap1;
uniform sampler2D uCsmMap2;
uniform sampler2D uSpotShadowMap;

float ZealSampleShadowPcf(sampler2D shadowMap, vec4 lightClipPos, float bias) {
    vec3 proj = lightClipPos.xyz / max(lightClipPos.w, 0.0001);
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0)
        return 1.0;

    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
    float shadow = 0.0;
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            float closest = texture(shadowMap, proj.xy + vec2(x, y) * texelSize).r;
            shadow += (proj.z - bias <= closest) ? 1.0 : 0.0;
        }
    }
    return shadow / 25.0;
}

float ZealEvalShadowFactor(int lightIndex, int lightType, vec3 worldPos, vec3 N, vec3 L, float viewDepth) {
    float bias = max(uShadows.csmSplits.w * (1.0 - max(dot(N, L), 0.0)), uShadows.csmSplits.w * 0.25);
    vec3 offsetPos = worldPos + N * 0.025;

    if (lightType == 0 && uShadows.shadowFlags.x > 0.5 && lightIndex == int(uShadows.shadowFlags.w + 0.5)) {
        if (viewDepth < uShadows.csmSplits.x)
            return ZealSampleShadowPcf(uCsmMap0, uShadows.csmLightVP[0] * vec4(offsetPos, 1.0), bias);
        if (viewDepth < uShadows.csmSplits.y)
            return ZealSampleShadowPcf(uCsmMap1, uShadows.csmLightVP[1] * vec4(offsetPos, 1.0), bias * 1.4);
        if (viewDepth < uShadows.csmSplits.z)
            return ZealSampleShadowPcf(uCsmMap2, uShadows.csmLightVP[2] * vec4(offsetPos, 1.0), bias * 2.2);
        return 1.0;
    }

    if (lightType == 2 && uShadows.shadowFlags.y > 0.5 && lightIndex == int(uShadows.shadowFlags.z + 0.5)) {
        return ZealSampleShadowPcf(uSpotShadowMap, uShadows.spotLightVP * vec4(offsetPos, 1.0), bias * 1.2);
    }

    return 1.0;
}

 // Evaluates incoming light direction L and attenuated radiance for any light type
void ZealComputeLightVector(ZealLight light, vec3 worldPos, out vec3 L, out vec3 radiance) {
    int type = int(light.positionAndType.w + 0.5);
    float attenuation = 1.0;

    if (type == 0) {
        L = normalize(-light.directionAndRange.xyz);
    } else {
        vec3 toLight = light.positionAndType.xyz - worldPos;
        float dist = length(toLight);
        L = toLight / max(dist, 0.0001);
        float range = max(light.directionAndRange.w, 0.001);
        float ratio = clamp(1.0 - pow(dist / range, 4.0), 0.0, 1.0);
        attenuation = (ratio * ratio) / (dist * dist + 1.0);

        if (type == 2) {
            float theta = dot(L, normalize(-light.directionAndRange.xyz));
            float epsilon = max(light.spotParams.x - light.spotParams.y, 0.0001);
            attenuation *= clamp((theta - light.spotParams.y) / epsilon, 0.0, 1.0);
        }
    }

    radiance = light.colorAndIntensity.rgb * light.colorAndIntensity.w * attenuation;
}

float ZealDistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    return a2 / max(ZEAL_PI * denom * denom, 0.0001);
}

float ZealGeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float ZealGeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return ZealGeometrySchlickGGX(max(dot(N, V), 0.0), roughness)
         * ZealGeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 ZealFresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 ZealEvalPbrLight(ZealLight light, vec3 worldPos, vec3 N, vec3 V, vec3 albedo, float metallic, float roughness) {
    vec3 L;
    vec3 radiance;
    ZealComputeLightVector(light, worldPos, L, radiance);

    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) return vec3(0.0);

    vec3 H = normalize(V + L);
    vec3 F0 = mix(vec3(0.04), albedo, metallic);

    float D = ZealDistributionGGX(N, H, roughness);
    float G = ZealGeometrySmith(N, V, L, roughness);
    vec3 F = ZealFresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 specular = (D * G * F) / max(4.0 * max(dot(N, V), 0.0) * NdotL, 0.0001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    return (kD * albedo / ZEAL_PI + specular) * radiance * NdotL;
}

vec3 ZealEvalToonLight(ZealLight light, vec3 worldPos, vec3 N, vec3 albedo, int steps, float smoothness) {
    vec3 L;
    vec3 radiance;
    ZealComputeLightVector(light, worldPos, L, radiance);

    float NdotL = max(dot(N, L), 0.0);
    float fSteps = float(max(steps, 1));
    float scaled = NdotL * fSteps;
    float band = floor(scaled) + smoothstep(0.5 - smoothness, 0.5 + smoothness, fract(scaled));
    float toonFactor = clamp(band / fSteps, 0.0, 1.0);
    return albedo * radiance * toonFactor;
}