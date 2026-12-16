#version 460 core
layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
layout(location=3) in uvec4 aJoints;
layout(location=4) in vec4 aWeights;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform int uSkinned;
uniform mat4 uJoints[128];
out vec2 uv;
out vec3 normal;
out vec3 worldPosition;
void main() {
    vec4 localPos = vec4(aPosition, 1.0);
    vec3 localNormal = aNormal;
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
    normal = transpose(inverse(mat3(model))) * localNormal;
    uv = vec2(aUV.x, 1.0 - aUV.y);
    gl_Position = projection * view * world;
}
