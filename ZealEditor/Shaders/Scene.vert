#version 460 core
layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec3 aNormal;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
out vec2 uv;
out vec3 normal;
out vec3 worldPosition;
void main() {
    vec4 world=model*vec4(aPosition,1.0);
    worldPosition=world.xyz;
    normal=transpose(inverse(mat3(model)))*aNormal;
    uv=vec2(aUV.x,1.0-aUV.y);
    gl_Position=projection*view*world;
}
