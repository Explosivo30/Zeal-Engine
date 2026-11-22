#version 330 core
// AA4 lights, linear color arithmetic and smooth shading.
#include "Color.glsl"
in vec2 TexCoord;
in vec3 FragNormal;
in vec3 FragPos;
uniform sampler2D albedo;
uniform vec4 tint;
uniform float emission;
uniform float alphaCutoff;
uniform uint objectId;
uniform bool unlit;
uniform vec3 ambientColor;
uniform float ambientIntensity;
#define MAX_LIGHTS 8
uniform int totalDirectionals;
uniform vec3 lightDirection[MAX_LIGHTS];
uniform vec3 lightColor[MAX_LIGHTS];
uniform float lightIntensity[MAX_LIGHTS];
uniform float lightIsVisible[MAX_LIGHTS];
uniform int totalFlashLights;
uniform vec3 flashLightPosition[MAX_LIGHTS];
uniform vec3 flashLightForward[MAX_LIGHTS];
uniform vec3 flashLightColor[MAX_LIGHTS];
uniform float flashLightIntensity[MAX_LIGHTS];
uniform float flashLightInCircle[MAX_LIGHTS];
uniform float flashLightOutCircle[MAX_LIGHTS];
uniform float flashLightRange[MAX_LIGHTS];
uniform int flashLightEnabled[MAX_LIGHTS];
uniform int totalPoints;
uniform vec3 pointPosition[MAX_LIGHTS];
uniform vec3 pointColor[MAX_LIGHTS];
uniform float pointIntensity[MAX_LIGHTS];
uniform float pointRange[MAX_LIGHTS];
layout(location=0) out vec4 color;
layout(location=1) out uint pickingId;
void main() {
    vec4 sampleColor=texture(albedo,TexCoord);
    if(sampleColor.a*tint.a<alphaCutoff)discard;
    vec4 texColor=vec4(sampleColor.rgb*SRGBToLinear(tint.rgb),sampleColor.a*tint.a);
    vec3 N=normalize(FragNormal);
    vec3 lighting=SRGBToLinear(ambientColor)*ambientIntensity;
    for(int i=0;i<min(totalDirectionals,MAX_LIGHTS);++i) {
        if(lightIsVisible[i]>0.0) {
            float amount=max(dot(N,normalize(-lightDirection[i])),0.0);
            lighting+=SRGBToLinear(lightColor[i])*lightIntensity[i]*amount;
        }
    }
    for(int i=0;i<min(totalFlashLights,MAX_LIGHTS);++i) {
        if(flashLightEnabled[i]==1) {
            vec3 ray=FragPos-flashLightPosition[i];float distance=length(ray);
            if(distance>0.000001&&distance<flashLightRange[i]) {
                vec3 direction=ray/distance;
                float angle=dot(direction,normalize(flashLightForward[i]));
                float inner=flashLightInCircle[i],outer=flashLightOutCircle[i];
                float cone=inner>outer?smoothstep(outer,inner,angle):step(inner,angle);
                float amount=max(dot(N,-direction),0.0);
                lighting+=SRGBToLinear(flashLightColor[i])*flashLightIntensity[i]*amount*cone;
            }
        }
    }
    for(int i=0;i<min(totalPoints,MAX_LIGHTS);++i) {
        vec3 delta=pointPosition[i]-FragPos;float distance=length(delta);
        if(distance>0.000001&&distance<pointRange[i]) {
            float attenuation=pow(1.0-distance/pointRange[i],2.0);
            lighting+=SRGBToLinear(pointColor[i])*pointIntensity[i]*max(dot(N,delta/distance),0.0)*attenuation;
        }
    }
    color=unlit?vec4(tint.rgb,1.0):vec4(DisplayColor(texColor.rgb*(lighting+vec3(emission))),alphaCutoff>0.0?1.0:texColor.a);
    pickingId=objectId;
}
