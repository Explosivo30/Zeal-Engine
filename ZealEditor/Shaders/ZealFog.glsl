// Atmospheric distance + exponential height fog with Mie sun in-scattering (HDR, UBO binding = 4)
layout(std140, binding = 4) uniform ZealFog {
    vec4 colorAndDensity;  // rgb = linear fog color, w = density
    vec4 scatterAndPower;  // rgb = linear sun scatter color, w = sunScatterIntensity
    vec4 heightParams;     // x = startDistance, y = heightFalloff, z = baseHeight, w = maxOpacity
    vec4 sunDirAndEnabled; // xyz = normalized dir toward sun, w = enabled (> 0.5)
    vec4 skyParams;        // x = skyFogBlend, yzw = reserved
} uFog;

vec3 ZealApplyAtmosphericFog(vec3 hdrColor, vec3 worldPos, vec3 cameraPos) {
    if (uFog.sunDirAndEnabled.w < 0.5 || uFog.colorAndDensity.w <= 0.0)
        return hdrColor;

    vec3 toFrag = worldPos - cameraPos;
    float dist = length(toFrag);
    float effDist = max(dist - uFog.heightParams.x, 0.0);
    if (effDist <= 0.0)
        return hdrColor;

    vec3 rayDir = toFrag / max(dist, 0.0001);
    float density = uFog.colorAndDensity.w;
    float falloff = uFog.heightParams.y;
    float baseH = uFog.heightParams.z;

    float heightFactor = 1.0;
    if (falloff > 0.0001) {
        float startH = cameraPos.y - baseH;
        float endH = worldPos.y - baseH;
        float dh = (endH - startH) * falloff;
        float startExp = exp(-clamp(startH * falloff, -20.0, 20.0));
        heightFactor = (abs(dh) > 0.001)
            ? (startExp * (1.0 - exp(-clamp(dh, -20.0, 20.0))) / dh)
            : startExp;
    }

    float opticalDepth = effDist * density * max(heightFactor, 0.0);
    float fogAmount = clamp(1.0 - exp(-opticalDepth), 0.0, uFog.heightParams.w);

    float sunDot = max(dot(rayDir, normalize(uFog.sunDirAndEnabled.xyz)), 0.0);
    float scatter = pow(sunDot, 8.0) * uFog.scatterAndPower.w;
    vec3 fogCol = uFog.colorAndDensity.rgb + uFog.scatterAndPower.rgb * scatter;

    return mix(hdrColor, fogCol, fogAmount);
}

vec3 ZealApplySkyFog(vec3 skyHdr, vec3 rayDir) {
    if (uFog.sunDirAndEnabled.w < 0.5 || uFog.colorAndDensity.w <= 0.0 || uFog.skyParams.x <= 0.0)
        return skyHdr;

    vec3 dir = normalize(rayDir);
    float horizon = 1.0 - smoothstep(0.0, 0.35 + 0.45 * exp(-uFog.heightParams.y * 4.0), max(dir.y, 0.0));
    float densityFactor = clamp(1.0 - exp(-uFog.colorAndDensity.w * 45.0), 0.0, 1.0);
    float blend = clamp(horizon * densityFactor * uFog.skyParams.x * uFog.heightParams.w, 0.0, 1.0);

    float sunDot = max(dot(dir, normalize(uFog.sunDirAndEnabled.xyz)), 0.0);
    float scatter = pow(sunDot, 8.0) * uFog.scatterAndPower.w;
    vec3 fogCol = uFog.colorAndDensity.rgb + uFog.scatterAndPower.rgb * scatter;

    return mix(skyHdr, fogCol, blend);
}
