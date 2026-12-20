// Shared GPU-driven instance and visible index SSBO layouts (matches GpuCulling.h)

struct ZealGpuInstance {
    mat4 model;
    mat4 invModel;
    vec4 boundsSphere;  // xyz = worldCenter, w = worldRadius
    vec4 tint;          // per-instance rgba color multiplier
    uvec4 meta;         // x = objectId, y = firstCmdIndex, z = lodCount, w = impostorBatchIndex
    vec4 lodThresholds; // x = lod1, y = lod2, z = impostorThreshold, w = hasImpostor (> 0.5)
};

struct ZealGpuVisibleEntry {
    uint instanceIndex;
    float lodFade;
};

layout(std430, binding = 4) readonly buffer ZealGpuInstanceBuffer {
    ZealGpuInstance uGpuInstances[];
};

layout(std430, binding = 6) readonly buffer ZealVisibleGeometryBuffer {
    ZealGpuVisibleEntry uVisibleGeometry[];
};

layout(std430, binding = 8) readonly buffer ZealVisibleImpostorBuffer {
    ZealGpuVisibleEntry uVisibleImpostors[];
};
