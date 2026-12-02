#version 460 core
in vec3 lineColor;
layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;
void main() { color=vec4(lineColor,1.0); pickingId=0u; }
