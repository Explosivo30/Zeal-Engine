// SSBO bindings match ZealConstants::Animation. Indices in the EBO are absolute.
struct MorphDelta { vec4 position; vec4 normal; vec4 tangent; };
struct ActiveShape { uint firstDelta; float weight; };
layout(std430, binding = 0) readonly buffer ZealSkinMatrices { mat4 skinMatrices[]; };
layout(std430, binding = 2) readonly buffer ZealMorphDeltas { MorphDelta deltas[]; };
layout(std430, binding = 3) readonly buffer ZealShapeWeights { ActiveShape activeShapes[]; };
uniform int uSkinMatrixOffset;
uniform int uShapeOffset;
uniform int uShapeCount;
uniform int uFirstVertex;

void ApplySkin(inout vec4 position, inout vec3 normal, inout vec3 tangent) {
    for (int i = 0; i < uShapeCount; ++i) {
        ActiveShape shape = activeShapes[uShapeOffset + i];
        MorphDelta delta = deltas[shape.firstDelta + uint(gl_VertexID - uFirstVertex)];
        position.xyz += shape.weight * delta.position.xyz;
        normal += shape.weight * delta.normal.xyz;
        tangent += shape.weight * delta.tangent.xyz;
    }
    uvec4 joints = aJoints + uint(uSkinMatrixOffset);
    mat4 skin = aWeights.x * skinMatrices[joints.x]
              + aWeights.y * skinMatrices[joints.y]
              + aWeights.z * skinMatrices[joints.z]
              + aWeights.w * skinMatrices[joints.w];
    position = skin * position;
    normal = mat3(skin) * normal;
    tangent = mat3(skin) * tangent;
}
