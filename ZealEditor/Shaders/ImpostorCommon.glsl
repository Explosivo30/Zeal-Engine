// Shared octahedral impostor projection, 3-view barycentric blend, and basis helpers

float ZealSignNotZero(float v) {
    return v >= 0.0 ? 1.0 : -1.0;
}

vec3 ZealOctahedronUvToDir(vec2 uv, bool hemiOctahedron) {
    vec2 oct = clamp(uv, vec2(0.0), vec2(1.0)) * 2.0 - 1.0;
    if (hemiOctahedron) {
        vec3 d;
        d.x = 0.5 * (oct.x + oct.y);
        d.z = 0.5 * (oct.x - oct.y);
        d.y = max(0.0, 1.0 - abs(d.x) - abs(d.z));
        return normalize(d);
    }

    vec3 d = vec3(oct.x, 1.0 - abs(oct.x) - abs(oct.y), oct.y);
    if (d.y < 0.0) {
        float oldX = d.x;
        float oldZ = d.z;
        d.x = (1.0 - abs(oldZ)) * ZealSignNotZero(oldX);
        d.z = (1.0 - abs(oldX)) * ZealSignNotZero(oldZ);
    }
    return normalize(d);
}

vec3 ZealOctahedronGridToDir(ivec2 cell, int gridSize, bool hemiOctahedron) {
    int n = max(gridSize, 2);
    vec2 uv = vec2(clamp(cell, ivec2(0), ivec2(n - 1))) / float(n - 1);
    return ZealOctahedronUvToDir(uv, hemiOctahedron);
}

vec2 ZealDirToOctahedronUv(vec3 dir, bool hemiOctahedron) {
    vec3 n = normalize(dir);
    if (hemiOctahedron) {
        n.y = max(n.y, 0.0);
        float l1 = max(abs(n.x) + abs(n.y) + abs(n.z), 0.0001);
        float px = n.x / l1;
        float pz = n.z / l1;
        vec2 oct = vec2(px + pz, px - pz);
        return clamp(oct * 0.5 + 0.5, vec2(0.0), vec2(1.0));
    }

    float l1 = max(abs(n.x) + abs(n.y) + abs(n.z), 0.0001);
    vec2 oct = vec2(n.x / l1, n.z / l1);
    if (n.y < 0.0) {
        float oldX = oct.x;
        float oldY = oct.y;
        oct.x = (1.0 - abs(oldY)) * ZealSignNotZero(oldX);
        oct.y = (1.0 - abs(oldX)) * ZealSignNotZero(oldY);
    }
    return clamp(oct * 0.5 + 0.5, vec2(0.0), vec2(1.0));
}

void ZealEvaluateOctahedronBlend(vec3 dir, int gridSize, bool hemiOctahedron,
                                 out ivec2 c0, out ivec2 c1, out ivec2 c2, out vec3 weights) {
    int n = max(gridSize, 2);
    vec2 uv = ZealDirToOctahedronUv(dir, hemiOctahedron);
    vec2 scaled = uv * float(n - 1);
    ivec2 base = clamp(ivec2(floor(scaled)), ivec2(0), ivec2(n - 2));
    vec2 f = clamp(scaled - vec2(base), vec2(0.0), vec2(1.0));

    c0 = base;
    c2 = base + ivec2(1, 1);
    if (f.x >= f.y) {
        c1 = base + ivec2(1, 0);
        weights = vec3(1.0 - f.x, f.x - f.y, f.y);
    } else {
        c1 = base + ivec2(0, 1);
        weights = vec3(1.0 - f.y, f.y - f.x, f.x);
    }
}

void ZealImpostorBasis(vec3 dir, out vec3 right, out vec3 up) {
    vec3 n = normalize(dir);
    vec3 worldUp = abs(n.y) > 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    right = normalize(cross(worldUp, n));
    up = cross(n, right);
}

vec2 ZealImpostorAtlasUv(ivec2 cell, vec2 localUv, int gridSize, float atlasSize) {
    float cellPixels = max(atlasSize / float(max(gridSize, 1)), 1.0);
    float pad = 0.5 / cellPixels;
    vec2 clamped = clamp(localUv, vec2(pad), vec2(1.0 - pad));
    vec2 fboUv = (vec2(cell) + clamped) / float(max(gridSize, 1));
    return vec2(fboUv.x, 1.0 - fboUv.y);
}

vec2 ZealImpostorQuadCorner(int vertexId) {
    const vec2 corners[6] = vec2[6](
        vec2(-1.0, -1.0),
        vec2( 1.0, -1.0),
        vec2( 1.0,  1.0),
        vec2(-1.0, -1.0),
        vec2( 1.0,  1.0),
        vec2(-1.0,  1.0)
    );
    return corners[clamp(vertexId, 0, 5)];
}
