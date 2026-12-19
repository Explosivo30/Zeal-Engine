#version 460 core
#include "ZealCamera.glsl"

layout(location=0) in vec3 aPosition;

uniform mat4 uModel;

void main() {
    gl_Position = uCamera.viewProjection * uModel * vec4(aPosition, 1.0);
}