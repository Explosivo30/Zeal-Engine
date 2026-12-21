#version 460 core
#include "ZealCamera.glsl"
#include "GpuInstance.glsl"

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
layout(location=3) in vec4 aTangent; // xyz = tangent and w = bitangent sign (+1/-1)
layout(location=4) in uvec4 aJoints; // Integer bone indices for skinned meshes
layout(location=5) in vec4 aWeights; // Blend weights for skinned meshes

uniform int uUseGpuInstancing;
uniform int uSkinned;
uniform mat4 uJoints[128];
uniform mat4 uModel;
uniform vec4 uAlbedoColor;
uniform float uLodFade;
uniform uint uObjectId;

out vec2 vUV;
out vec3 vNormal;
out vec3 vWorldPos;
out mat3 vTBN;
flat out vec4 vTint;
flat out float vLodFade;
flat out uint vObjectId;

void main()
{
	mat4 modelMat = uModel;
	vec4 tint = uAlbedoColor;
	float lodFade = uLodFade;
	uint objId = uObjectId;

	if (uUseGpuInstancing != 0) {
		ZealGpuVisibleEntry vis = uVisibleGeometry[uint(gl_BaseInstance + gl_InstanceID)];
		ZealGpuInstance inst = uGpuInstances[vis.instanceIndex];
		modelMat = inst.model;
		tint = uAlbedoColor * inst.tint;
		lodFade = vis.lodFade;
		objId = inst.meta.x;
	}

	vec4 localPos = vec4(aPosition, 1.0);
	vec3 localNormal = aNormal;
	vec3 localTangent = aTangent.xyz;

	if (uSkinned != 0) {
		float wSum = aWeights.x + aWeights.y + aWeights.z + aWeights.w;
		if (wSum > 1e-4) {
			mat4 skin = aWeights.x * uJoints[min(aJoints.x, 127u)]
					  + aWeights.y * uJoints[min(aJoints.y, 127u)]
					  + aWeights.z * uJoints[min(aJoints.z, 127u)]
					  + aWeights.w * uJoints[min(aJoints.w, 127u)];
			localPos = skin * localPos;
			localNormal = mat3(skin) * localNormal;
			localTangent = mat3(skin) * localTangent;
		}
	}

	vec4 world = modelMat * localPos;
	vWorldPos = world.xyz;
	vUV = vec2(aUV.x, 1.0 - aUV.y);

	mat3 normalMat = transpose(inverse(mat3(modelMat)));
	vec3 rawN = normalMat * localNormal;
	vec3 N = (dot(rawN, rawN) > 1e-8) ? normalize(rawN) : vec3(0.0, 1.0, 0.0);
	vec3 rawT = mat3(modelMat) * localTangent;
	vec3 orthoT = rawT - dot(rawT, N) * N;
	vec3 T;
	if (dot(orthoT, orthoT) > 1e-8) {
		T = normalize(orthoT);
	} else {
		vec3 fallbackAxis = (abs(N.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
		T = normalize(cross(fallbackAxis, N));
	}
	vec3 B = cross(N, T) * (aTangent.w < 0.0 ? -1.0 : 1.0);

	vNormal = N;
	vTBN = mat3(T, B, N);
	vTint = tint;
	vLodFade = lodFade;
	vObjectId = objId;
	gl_Position = uCamera.viewProjection * world;
}
