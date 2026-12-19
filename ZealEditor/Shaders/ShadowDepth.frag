#version 460 core

in vec2 vUV;

uniform sampler2D uAlbedoMap;
uniform vec4 uAlbedoColor;
uniform float uAlphaCutoff;

void main() {
    if (uAlphaCutoff > 0.0) {
        float alpha = texture(uAlbedoMap, vUV).a * uAlbedoColor.a;
        if (alpha < uAlphaCutoff) discard;
    }
}