#version 460 core

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;

uniform mat4 uLightVP;
uniform mat4 uModel;

out vec2 vUV;

void main() {
    vUV = vec2(aUV.x, 1.0 - aUV.y);
    gl_Position = uLightVP * uModel * vec4(aPosition, 1.0);
}