#version 460 core
#include "ZealCamera.glsl"
#include "GpuInstance.glsl"

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;

uniform int uUseGpuInstancing;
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

    mat4 modelView = uCamera.view * modelMat;
    vViewNormal = normalize(transpose(inverse(mat3(modelView))) * aNormal);
    vUV = vec2(aUV.x, 1.0 - aUV.y);
    vTint = tint;
    vLodFade = lodFade;
    gl_Position = uCamera.projection * modelView * vec4(aPosition, 1.0);
}
