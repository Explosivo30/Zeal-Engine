#version 460 core

in vec2 vUV;

uniform sampler2D uInputTex;
uniform vec2 uDirection; // (1, 0) horizontal, (0, 1) vertical

layout(location=0) out vec4 outColor;

void main() {
    const float weights[5] = float[5](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec2 texel = uDirection / vec2(textureSize(uInputTex, 0));
    vec3 result = texture(uInputTex, vUV).rgb * weights[0];
    for (int i = 1; i < 5; ++i) {
        result += texture(uInputTex, vUV + texel * float(i)).rgb * weights[i];
        result += texture(uInputTex, vUV - texel * float(i)).rgb * weights[i];
    }
    outColor = vec4(result, 1.0);
}