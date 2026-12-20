#version 460 core
#include "ImpostorCommon.glsl"
#include "GpuInstance.glsl"

uniform int uUseGpuInstancing;
uniform mat4 uLightVP;
uniform mat4 uModel;
uniform mat4 uInvModel;
uniform vec4 uShadowLightDirOrPos; // w < 0.5: directional toward light; w >= 0.5: world light position
uniform vec3 uBoundsCenter;
uniform float uBoundsRadius;
uniform int uGridSize;
uniform int uHemiOctahedron;

out vec3 vLocalPos;
flat out ivec2 vCell0;
flat out ivec2 vCell1;
flat out ivec2 vCell2;
flat out vec3 vWeights;

void main() {
    mat4 modelMat = uModel;
    mat4 invModelMat = uInvModel;
    if (uUseGpuInstancing != 0) {
        ZealGpuVisibleEntry vis = uVisibleImpostors[uint(gl_BaseInstance + gl_InstanceID)];
        ZealGpuInstance inst = uGpuInstances[vis.instanceIndex];
        modelMat = inst.model;
        invModelMat = inst.invModel;
    }

    vec3 localLightDir;
    if (uShadowLightDirOrPos.w < 0.5) {
        vec3 d = mat3(invModelMat) * uShadowLightDirOrPos.xyz;
        localLightDir = length(d) > 0.0001 ? normalize(d) : vec3(0.0, 1.0, 0.0);
    } else {
        vec3 localLightPos = (invModelMat * vec4(uShadowLightDirOrPos.xyz, 1.0)).xyz;
        vec3 d = localLightPos - uBoundsCenter;
        localLightDir = length(d) > 0.0001 ? normalize(d) : vec3(0.0, 1.0, 0.0);
    }

    vec3 right;
    vec3 up;
    ZealImpostorBasis(localLightDir, right, up);

    vec2 corner = ZealImpostorQuadCorner(gl_VertexID);
    vec3 localPos = uBoundsCenter + (right * corner.x + up * corner.y) * uBoundsRadius;
    vLocalPos = localPos;

    ZealEvaluateOctahedronBlend(localLightDir, uGridSize, uHemiOctahedron != 0, vCell0, vCell1, vCell2, vWeights);
    gl_Position = uLightVP * modelMat * vec4(localPos, 1.0);
}
