#version 460 core
#include "ZealCamera.glsl"
#include "GpuInstance.glsl"

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
layout(location=4) in uvec4 aJoints;
layout(location=5) in vec4 aWeights;

uniform int uUseGpuInstancing;
uniform int uSkinned;
uniform mat4 uJoints[128];
uniform mat4 uModel;
uniform vec4 uAlbedoColor;
uniform float uLodFade;

out vec2 vUV;
out vec3 vViewNormal;
flat out vec4 vTint;
flat out float vLodFade;

void main() {
    mat4 modelMat = uModel;
    vec4 tint = uAlbedoColor;
    float lodFade = uLodFade;

    if (uUseGpuInstancing != 0) {
        ZealGpuVisibleEntry vis = uVisibleGeometry[uint(gl_BaseInstance + gl_InstanceID)];
        ZealGpuInstance inst = uGpuInstances[vis.instanceIndex];
        modelMat = inst.model;
        tint = uAlbedoColor * inst.tint;
        lodFade = vis.lodFade;
    }

    vec4 localPos = vec4(aPosition, 1.0);
    vec3 localNormal = aNormal;
    if (uSkinned != 0) {
        float wSum = aWeights.x + aWeights.y + aWeights.z + aWeights.w;
        if (wSum > 1e-4) {
            mat4 skin = aWeights.x * uJoints[min(aJoints.x, 127u)]
                      + aWeights.y * uJoints[min(aJoints.y, 127u)]
                      + aWeights.z * uJoints[min(aJoints.z, 127u)]
                      + aWeights.w * uJoints[min(aJoints.w, 127u)];
            localPos = skin * localPos;
            localNormal = mat3(skin) * localNormal;
        }
    }

    mat4 modelView = uCamera.view * modelMat;
    vec3 rawVN = transpose(inverse(mat3(modelView))) * localNormal;
    vViewNormal = (dot(rawVN, rawVN) > 1e-8) ? normalize(rawVN) : vec3(0.0, 0.0, 1.0);
    vUV = vec2(aUV.x, 1.0 - aUV.y);
    vTint = tint;
    vLodFade = lodFade;
    gl_Position = uCamera.projection * modelView * localPos;
}
