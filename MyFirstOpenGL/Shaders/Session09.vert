#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec2 textureCoordinates;
layout(location=2) in vec3 vertexNormal;
out vec2 geometryUV;
out vec3 geometryNormal;
void main() {
    geometryUV=textureCoordinates;
    geometryNormal=vertexNormal;
    gl_Position=vec4(position,1.0);
}
