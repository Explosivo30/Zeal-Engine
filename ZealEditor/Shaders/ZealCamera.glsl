// Shared camera uniform block (binding = 0, std140)
layout(std140, binding = 0) uniform ZealCamera {
    mat4 view;
    mat4 projection;
    mat4 viewProjection;
    mat4 invViewProjection;
    mat4 prevViewProjection;
    vec4 positionAndNear;   // xyz = world pos, w = nearPlane
    vec4 forwardAndFar;     // xyz = forward dir, w = farPlane
    vec4 viewportAndJitter; // xy = viewport size, zw = TAA jitter
    vec4 lensParams;        // x = fovDeg, y = focusDist, z = aperture, w = time
} uCamera;