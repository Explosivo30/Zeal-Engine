#version 460 core

in vec2 vUV;
flat in vec4 vTint;

uniform sampler2D uAlbedoMap;
uniform float uAlphaCutoff;

void main() {
    if (uAlphaCutoff > 0.0) {
        float alpha = texture(uAlbedoMap, vUV).a * vTint.a;
        if (alpha < uAlphaCutoff) discard;
    }
}
