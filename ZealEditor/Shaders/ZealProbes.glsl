// Shared indirect lighting library hemispheric ambient now IBL ando Light Probes 

vec3 ZealEvaluationAmbient(vec3 N, vec3 albedo, float ao, vec3 skyColor, vec3 groundColor)
{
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