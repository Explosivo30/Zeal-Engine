#version 460 core

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec4 aLocalRect;
layout(location = 4) in vec4 aParams;
layout(location = 5) in vec4 aBorderColor;

uniform vec2 uViewport;

out vec2 vUV;
out vec4 vColor;
out vec4 vLocalRect;
out vec4 vParams;
out vec4 vBorderColor;

void main() {
    vec2 ndc = vec2(
        (aPos.x / max(uViewport.x, 1.0)) * 2.0 - 1.0,
        1.0 - (aPos.y / max(uViewport.y, 1.0)) * 2.0
    );
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUV = aUV;
    vColor = aColor;
    vLocalRect = aLocalRect;
    vParams = aParams;
    vBorderColor = aBorderColor;
}
