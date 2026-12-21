#version 460 core
#include "ZealCamera.glsl"

// Per-instance attributes (divisor = 1, uploaded from ParticleInstanceGpu buffer)
layout(location=1) in vec4 aInstancePosSize; // xyz = world pos, w = billboard size
layout(location=2) in vec4 aInstanceColor;   // linear HDR rgba
layout(location=3) in vec4 aInstanceUvRect;  // xy = flipbook offset, zw = flipbook scale

out vec2 vUV;
out vec2 vLocalUV;
out vec4 vColor;
out vec3 vWorldPos;

void main() {
    // 4-vertex camera-facing quad generated via gl_VertexID (GL_TRIANGLE_STRIP)
    const vec2 corners[4] = vec2[4](
        vec2(-0.5, -0.5),
        vec2( 0.5, -0.5),
        vec2(-0.5,  0.5),
        vec2( 0.5,  0.5)
    );
    vec2 corner = corners[gl_VertexID & 3];
    vLocalUV = corner + 0.5;
    vUV = aInstanceUvRect.xy + vec2(vLocalUV.x, 1.0 - vLocalUV.y) * aInstanceUvRect.zw;
    vColor = aInstanceColor;

    // Extract camera right & up axes directly from the view matrix
    vec3 camRight = vec3(uCamera.view[0][0], uCamera.view[1][0], uCamera.view[2][0]);
    vec3 camUp    = vec3(uCamera.view[0][1], uCamera.view[1][1], uCamera.view[2][1]);
    vec3 worldPos = aInstancePosSize.xyz + (camRight * corner.x + camUp * corner.y) * aInstancePosSize.w;
    vWorldPos = worldPos;

    gl_Position = uCamera.viewProjection * vec4(worldPos, 1.0);
}
