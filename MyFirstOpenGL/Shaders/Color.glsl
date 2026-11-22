// Textures are decoded by GL_SRGB8_ALPHA8. UI colors are stored in sRGB.
// The RGBA8 viewport stores display-ready sRGB; ImGui presents it without another conversion.
vec3 SRGBToLinear(vec3 color) {
    color=max(color,vec3(0));
    return mix(color/12.92,pow((color+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),color));
}
vec3 LinearToSRGB(vec3 color) {
    color=max(color,vec3(0));
    return mix(color*12.92,1.055*pow(color,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),color));
}
// Highlight shoulder adapted from Khronos PBR Neutral, Apache-2.0.
// https://github.com/KhronosGroup/ToneMapping/blob/main/PBR_Neutral/pbrNeutral.glsl
// Modified: no black offset, and compression starts at 0.8, preserving dim night detail.
// License and original implementation are included in Dependencies/ToneMapping.
vec3 ToneMapHighlights(vec3 color) {
    const float startCompression=0.8;
    const float desaturation=0.15;
    color=max(color,vec3(0));
    float peak=max(color.r,max(color.g,color.b));
    if(peak<=startCompression)return color;
    const float d=1.0-startCompression;
    float newPeak=1.0-d*d/(peak+d-startCompression);
    color*=newPeak/peak;
    float amount=1.0-1.0/(desaturation*(peak-newPeak)+1.0);
    return mix(color,vec3(newPeak),amount);
}
vec3 DisplayColor(vec3 linearColor) {
    return LinearToSRGB(ToneMapHighlights(linearColor));
}
