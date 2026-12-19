#version 460 core
#include "ZealCamera.glsl"

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;

uniform mat4 uModel;

out vec2 vUV;
out vec3 vViewNormal;

void main() {
    mat4 modelView = uCamera.view * uModel;
    vViewNormal = normalize(transpose(inverse(mat3(modelView))) * aNormal);
    vUV = vec2(aUV.x, 1.0 - aUV.y);
    gl_Position = uCamera.projection * modelView * vec4(aPosition, 1.0);
}