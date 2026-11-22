#version 330 core
layout(triangles) in;
layout(triangle_strip,max_vertices=3) out;
in vec2 geometryUV[];
in vec3 geometryNormal[];
out vec2 uv;
out vec3 normal;
out vec3 primitivePosition;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
void main() {
    // Keep the original Session 09 lighting position calculation.
    vec3 center=(model*((gl_in[0].gl_Position+gl_in[1].gl_Position+gl_in[2].gl_Position)*0.33)).xyz;
    for(int i=0;i<3;i++) {
        gl_Position=projection*view*model*gl_in[i].gl_Position;
        uv=geometryUV[i];
        // Use the complete world transform, including parent transforms and non-uniform scale.
        normal=transpose(inverse(mat3(model)))*geometryNormal[i];
        // All outputs must be assigned for every EmitVertex.
        primitivePosition=center;
        EmitVertex();
    }
    EndPrimitive();
}
