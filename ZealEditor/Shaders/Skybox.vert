#version 460 core
#include "ZealCamera.glsl"

out vec3 vRayDir;

void main() {
    vec2 pos = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vec4 clip = vec4(pos * 2.0 - 1.0, 1.0, 1.0);
    vec4 world = uCamera.invViewProjection * clip;
    vRayDir = normalize(world.xyz / world.w - uCamera.positionAndNear.xyz);
    gl_Position = vec4(pos * 2.0 - 1.0, 1.0, 1.0); // Depth = 1.0 (far plane)
}