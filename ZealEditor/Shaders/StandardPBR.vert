#version 460 core
#include "ZealCamera.glsl"

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
layout(location=3) in vec4 aTangent; // xyz = tangent and  w = bitangent signing (+1/-1)

uniform mat4 uModel;

out vec2 vUV;
out vec3 vNormal;
out vec3 vWorldPos;
out mat3 vTBN;

void main() 
{
	vec4 world = uModel * vec4(aPosition, 1.0);
	vWorldPos = world.xyz;
	vUV = vec2(aUV.x, 1.0 - aUV.y);

	mat3 normalMat = transpose(inverse(mat3(uModel)));
	vec3 N = normalize(normalMat * aNormal);
	vec3 T = normalize(mat3(uModel) * aTangent.xyz);
	T = normalize(T - dot(T,N) * N); // To reorthogalize after a non uniform scale
	vec3 B = cross(N,T) * aTangent.w;

	vNormal = N;
	vTBN = mat3(T,B,N);
	gl_Position = uCamera.viewProjection * world;

}