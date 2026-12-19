// Shared indirect lighting library (Spherical Harmonics L2 Light Probes at binding = 3)
layout(std140, binding = 3) uniform ZealProbeSH {
    vec4 sh[9];       // xyz = SH L2 RGB coefficient
    vec4 skyParams;   // xyz = sunDir, w = useSH (> 0.5 active)
} uProbe;

vec3 ZealSampleShL2(vec3 N) {
    vec3 res = uProbe.sh[0].rgb * 0.282095;
    res += uProbe.sh[1].rgb * (0.488603 * N.y);
    res += uProbe.sh[2].rgb * (0.488603 * N.z);
    res += uProbe.sh[3].rgb * (0.488603 * N.x);
    res += uProbe.sh[4].rgb * (1.092548 * N.x * N.y);
    res += uProbe.sh[5].rgb * (1.092548 * N.y * N.z);
    res += uProbe.sh[6].rgb * (0.315392 * (3.0 * N.z * N.z - 1.0));
    res += uProbe.sh[7].rgb * (1.092548 * N.x * N.z);
    res += uProbe.sh[8].rgb * (0.546274 * (N.x * N.x - N.y * N.y));
    return max(res, vec3(0.0));
}

vec3 ZealEvaluationAmbient(vec3 N, vec3 albedo, float ao, vec3 skyColor, vec3 groundColor) {
    if (uProbe.skyParams.w > 0.5) {
        return albedo * ZealSampleShL2(N) * ao;
    }
    float upFactor = N.y * 0.5 + 0.5;
    vec3 hemi = mix(groundColor, skyColor, upFactor);
    return albedo * hemi * ao;
}

// 4x4 ordered Bayer matrix for screen-space LOD cross-fade (0 = solid, >0 = out, <0 = in)
void ZealApplyLodDither(float lodFade) {
    if (lodFade == 0.0) return;
    const float m[16] = float[16](
         0.0/16.0,  8.0/16.0,  2.0/16.0, 10.0/16.0,
        12.0/16.0,  4.0/16.0, 14.0/16.0,  6.0/16.0,
         3.0/16.0, 11.0/16.0,  1.0/16.0,  9.0/16.0,
        15.0/16.0,  7.0/16.0, 13.0/16.0,  5.0/16.0
    );
    ivec2 p = ivec2(gl_FragCoord.xy);
    float threshold = m[(p.y & 3) * 4 + (p.x & 3)];
    if (lodFade > 0.0 && threshold < lodFade) discard;
    if (lodFade < 0.0 && threshold >= -lodFade) discard;
}