#version 460 core
#include "Color.glsl"
#include "ZealCamera.glsl"

uniform sampler2D uDepthTex;
uniform sampler2D uNormalTex;
uniform sampler2D uDecalMap;

uniform mat4 uInvModel;
uniform vec3 uDecalUpView;    // Decal projection +Y axis in view space
uniform vec4 uColor;
uniform float uOpacity;
uniform float uNormalFade;    // Min dot product before fading out on steep surfaces
uniform uint uObjectId;

layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;

void main() {
    vec2 screenUV = gl_FragCoord.xy / max(uCamera.viewportAndJitter.xy, vec2(1.0));
    float depth = texture(uDepthTex, screenUV).r;
    if (depth >= 0.9999) discard;

    // Reconstruct world-space position from depth and transform into decal OBB local space
    vec4 clip = vec4(screenUV * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 world = uCamera.invViewProjection * clip;
    world /= world.w;

    vec3 localPos = (uInvModel * world).xyz;
    if (abs(localPos.x) > 0.5 || abs(localPos.y) > 0.5 || abs(localPos.z) > 0.5)
        discard;

    // Fade decal gently on steep grazing surfaces to prevent texture stretching
    vec3 surfViewNormal = normalize(texture(uNormalTex, screenUV).xyz);
    float alignment = dot(surfViewNormal, normalize(uDecalUpView));
    float angleFade = smoothstep(uNormalFade, uNormalFade + 0.25, alignment);
    if (angleFade <= 0.001) discard;

    vec2 decalUV = localPos.xz + 0.5;
    vec4 texSample = texture(uDecalMap, decalUV);
    float alpha = texSample.a * uColor.a * uOpacity * angleFade;
    if (alpha <= 0.001) discard;

    // Output linear HDR into hdrColorTex; PostProcess.frag performs the single tone-map + sRGB pass.
    vec3 finalRgb = texSample.rgb * SRGBToLinear(uColor.rgb);
    color = vec4(finalRgb, alpha);
    pickingId = uObjectId;
}