#version 460 core
#include "ZealCamera.glsl"
#include "ImpostorCommon.glsl"
#include "GpuInstance.glsl"

uniform int uUseGpuInstancing;
uniform mat4 uModel;
uniform mat4 uInvModel;
uniform vec4 uTint;
uniform float uLodFade;
uniform uint uObjectId;
uniform vec3 uBoundsCenter;
uniform float uBoundsRadius;
uniform int uGridSize;
uniform int uHemiOctahedron;

out vec3 vLocalPos;
out vec3 vLocalCamPos;
out vec3 vLocalViewDir;
flat out ivec2 vCell0;
flat out ivec2 vCell1;
flat out ivec2 vCell2;
flat out vec3 vWeights;
flat out mat4 vModel;
flat out vec4 vTint;
flat out float vLodFade;
flat out uint vObjectId;

void main() {
    mat4 modelMat = uModel;
    mat4 invModelMat = uInvModel;
    vec4 tint = uTint;
    float lodFade = uLodFade;
    uint objId = uObjectId;

    if (uUseGpuInstancing != 0) {
        ZealGpuVisibleEntry vis = uVisibleImpostors[uint(gl_BaseInstance + gl_InstanceID)];
        ZealGpuInstance inst = uGpuInstances[vis.instanceIndex];
        modelMat = inst.model;
        invModelMat = inst.invModel;
        tint = inst.tint;
        lodFade = vis.lodFade;
        objId = inst.meta.x;
    }

    vec3 localCamPos = (invModelMat * vec4(uCamera.positionAndNear.xyz, 1.0)).xyz;
    vec3 delta = localCamPos - uBoundsCenter;
    vec3 localViewDir = length(delta) > 0.0001 ? normalize(delta) : vec3(0.0, 0.0, 1.0);

    vec3 right;
    vec3 up;
    ZealImpostorBasis(localViewDir, right, up);

    vec2 corner = ZealImpostorQuadCorner(gl_VertexID);
    vec3 localPos = uBoundsCenter + (right * corner.x + up * corner.y) * (uBoundsRadius * 1.04);

    vLocalPos = localPos;
    vLocalCamPos = localCamPos;
    vLocalViewDir = localViewDir;
    vModel = modelMat;
    vTint = tint;
    vLodFade = lodFade;
    vObjectId = objId;
    ZealEvaluateOctahedronBlend(localViewDir, uGridSize, uHemiOctahedron != 0, vCell0, vCell1, vCell2, vWeights);

    vec4 worldPos = modelMat * vec4(localPos, 1.0);
    gl_Position = uCamera.viewProjection * worldPos;
}
