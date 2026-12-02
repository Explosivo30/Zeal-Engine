#version 460 core
layout(location=0) in vec3 inPosition;
layout(location=1) in vec2 inTexCoord;
layout(location=2) in vec3 inNormal;
layout(location=3) in vec4 boneIds;
layout(location=4) in vec4 boneWeights;
uniform bool skinned;
uniform samplerBuffer bonePalette;
mat4 Bone(int i){return mat4(texelFetch(bonePalette,i*4),texelFetch(bonePalette,i*4+1),texelFetch(bonePalette,i*4+2),texelFetch(bonePalette,i*4+3));}
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
out vec2 TexCoord;
out vec3 FragNormal;
out vec3 FragPos;
void main() {
    mat4 skin=mat4(1);
    if(skinned)skin=Bone(int(boneIds.x))*boneWeights.x+Bone(int(boneIds.y))*boneWeights.y+Bone(int(boneIds.z))*boneWeights.z+Bone(int(boneIds.w))*boneWeights.w;
    vec4 worldPos=model*skin*vec4(inPosition,1.0);
    FragPos=worldPos.xyz;
    FragNormal=normalize(transpose(inverse(mat3(model)))*mat3(skin)*inNormal);
    TexCoord=vec2(inTexCoord.x,1.0-inTexCoord.y);
    gl_Position=projection*view*worldPos;
}
