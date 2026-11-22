#version 330 core
in vec2 uv;
in vec3 normal;
in vec3 primitivePosition;
uniform sampler2D albedo;
uniform vec4 tint;
uniform float emission;
uniform vec3 sourceLight;
uniform uint objectId;
uniform bool unlit;
layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;
void main() {
    vec4 base=texture(albedo,vec2(uv.x,1.0-uv.y));
    vec3 direction=sourceLight-primitivePosition;
    float angle=length(direction)>0.000001 ? max(dot(normalize(normal),normalize(direction)),0.0) : 0.0;
    // Session 09: point light, normalized interpolated normal, no ambient or gamma adjustment.
    color=unlit ? vec4(tint.rgb,1.0) : vec4(base.rgb*tint.rgb*(angle+emission),1.0);
    pickingId=objectId;
}
