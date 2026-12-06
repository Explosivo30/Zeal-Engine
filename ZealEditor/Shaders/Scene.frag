#version 460 core
#include "Color.glsl"
in vec2 uv;
in vec3 normal;
in vec3 worldPosition;
uniform sampler2D albedo;
uniform vec4 tint;
uniform float emission;
uniform float alphaCutoff;
uniform uint objectId;
uniform bool unlit;
layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;
void main() {
    vec4 sampleColor=texture(albedo,uv);
    if(sampleColor.a*tint.a<alphaCutoff)discard;
    vec3 base=sampleColor.rgb*SRGBToLinear(tint.rgb);
    vec3 n=normalize(normal);
    float diffuse=max(dot(n,normalize(vec3(-0.5,1.0,0.35))),0.0);
    vec3 lit=base*(0.34+diffuse*0.72+emission);
    color=vec4(unlit ? tint.rgb : DisplayColor(lit),1.0);
    pickingId=objectId;
}
