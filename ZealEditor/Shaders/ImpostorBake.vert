#version 460 core

layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
layout(location=3) in vec4 aTangent;

uniform mat4 uBakeVP;

out vec3 vLocalPos;
out vec2 vUV;
out vec3 vObjNormal;
out mat3 vObjTBN;

void main() {
    vLocalPos = aPosition;
    vUV = vec2(aUV.x, 1.0 - aUV.y);

    vec3 N = normalize(aNormal);
    vec3 T = normalize(aTangent.xyz - dot(aTangent.xyz, N) * N);
    vec3 B = cross(N, T) * aTangent.w;
    vObjNormal = N;
    vObjTBN = mat3(T, B, N);

    gl_Position = uBakeVP * vec4(aPosition, 1.0);
}
