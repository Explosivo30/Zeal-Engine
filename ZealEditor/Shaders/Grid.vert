#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 vertexColor;
uniform mat4 viewProjection;
out vec3 lineColor;
void main() { lineColor=vertexColor; gl_Position=viewProjection*vec4(position,1.0); }
