#version 460 core
#include "ZealCamera.glsl"

// Per-vertex attributes uploaded by Model VAO
layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
layout(location=4) in uvec4 aJoints;  // Integer bone indices (glVertexAttribIPointer)
layout(location=5) in vec4 aWeights;  // Blend weights for up to 4 bones (sum = 1.0)

// Per-object uniforms
uniform mat4 model;       // Object local space -> world space
uniform int uSkinned;     // 0 = static mesh, 1 = apply skeletal skinning
uniform mat4 uJoints[128];// Final bone skinning palette (globalPose * inverseBindMatrix)

// Outputs interpolated to Scene.frag
out vec2 uv;
out vec3 normal;
out vec3 worldPosition;

void main() {
    vec4 localPos = vec4(aPosition, 1.0);
    vec3 localNormal = aNormal;

    // Linear blend skinning when rendering a glTF skeletal mesh
    if (uSkinned != 0) {
        mat4 skin = aWeights.x * uJoints[aJoints.x]
                  + aWeights.y * uJoints[aJoints.y]
                  + aWeights.z * uJoints[aJoints.z]
                  + aWeights.w * uJoints[aJoints.w];
        localPos = skin * localPos;
        localNormal = mat3(skin) * localNormal;
    }

    vec4 world = model * localPos;
    worldPosition = world.xyz;
    normal = transpose(inverse(mat3(model))) * localNormal; // Correct normals under non-uniform scale
    uv = vec2(aUV.x, 1.0 - aUV.y);                          // Flip V for OpenGL texture origin
    gl_Position = uCamera.viewProjection * world;           // Project using shared ZealCamera UBO
}