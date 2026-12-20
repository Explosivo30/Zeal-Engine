#version 460 core
#include "GpuInstance.glsl"

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;

uniform int uUseGpuInstancing;
uniform mat4 uLightVP;
uniform mat4 uModel;
uniform vec4 uAlbedoColor;

out vec2 vUV;
flat out vec4 vTint;

void main() {
    mat4 modelMat = uModel;
    vec4 tint = uAlbedoColor;
    if (uUseGpuInstancing != 0) {
        ZealGpuVisibleEntry vis = uVisibleGeometry[uint(gl_BaseInstance + gl_InstanceID)];
        ZealGpuInstance inst = uGpuInstances[vis.instanceIndex];
        modelMat = inst.model;
        tint = uAlbedoColor * inst.tint;
    }

    vUV = vec2(aUV.x, 1.0 - aUV.y);
    vTint = tint;
    gl_Position = uLightVP * modelMat * vec4(aPosition, 1.0);
}
