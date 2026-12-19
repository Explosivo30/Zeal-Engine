#version 460 core

in vec2 vUV;

uniform sampler2D uHdrInput;
uniform float uThreshold;

layout(location=0) out vec4 outBright;

void main() {
    vec3 hdr = texture(uHdrInput, vUV).rgb;
    float luma = dot(hdr, vec3(0.2126, 0.7152, 0.0722));
    float soft = clamp((luma - uThreshold) / max(luma, 0.0001), 0.0, 1.0);
    outBright = vec4(hdr * soft, 1.0);
}