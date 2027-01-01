#include "Csg.h"
#include "Assets.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <unordered_map>

namespace
{
constexpr float kPlaneEps = 1e-4f;
constexpr float kVertexMergeEps = 1e-5f;
constexpr float kMinPolyArea = 1e-7f;
constexpr float kCutEps = 0.004f;
constexpr float kMinBrushDim = 0.02f;
constexpr float kPi = 3.14159265358979323846f;

enum PlaneClassification : int
{
    kCoplanar = 0,
    kFront = 1,
    kBack = 2,
    kSpanning = 3
};

struct CsgPlane
{
    glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
    float w = 0.0f;

    void Flip()
    {
        normal = -normal;
        w = -w;
    }

    static bool FromPoints(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, CsgPlane& outPlane)
    {
        const glm::vec3 crossVec = glm::cross(b - a, c - a);
        const float len = glm::length(crossVec);
        if (len <= 1e-7f)
            return false;
        outPlane.normal = crossVec / len;
        outPlane.w = glm::dot(outPlane.normal, a);
        return true;
    }
};

struct CsgPolygon
{
    std::vector<glm::vec3> vertices;
    CsgPlane plane;
    CsgTriangleOrigin origin;
    std::string materialKey;
    glm::vec2 uvScale{ 1.0f, 1.0f };
    glm::vec2 uvOffset{ 0.0f, 0.0f };
    float uvRotationDeg = 0.0f;

    void Flip()
    {
        std::reverse(vertices.begin(), vertices.end());
        plane.Flip();
    }
};

float ComputePolygonArea(const std::vector<glm::vec3>& verts)
{
    if (verts.size() < 3)
        return 0.0f;
    float area = 0.0f;
    const glm::vec3& v0 = verts[0];
    for (std::size_t i = 1; i + 1 < verts.size(); ++i)
    {
        area += 0.5f * glm::length(glm::cross(verts[i] - v0, verts[i + 1] - v0));
    }
    return area;
}

void AppendUniqueVertex(std::vector<glm::vec3>& out, const glm::vec3& v)
{
    if (!out.empty())
    {
        const glm::vec3 d = out.back() - v;
        if (glm::dot(d, d) <= kVertexMergeEps * kVertexMergeEps)
            return;
    }
    out.push_back(v);
}

void FinalizePolygonVertices(std::vector<glm::vec3>& verts)
{
    while (verts.size() >= 2)
    {
        const glm::vec3 d = verts.front() - verts.back();
        if (glm::dot(d, d) <= kVertexMergeEps * kVertexMergeEps)
            verts.pop_back();
        else
            break;
    }
}

void SplitPolygon(
    const CsgPlane& plane,
    const CsgPolygon& polygon,
    std::vector<CsgPolygon>& coplanarFront,
    std::vector<CsgPolygon>& coplanarBack,
    std::vector<CsgPolygon>& front,
    std::vector<CsgPolygon>& back)
{
    const std::size_t count = polygon.vertices.size();
    if (count < 3)
        return;

    int polygonType = kCoplanar;
    std::vector<int> types(count, kCoplanar);

    for (std::size_t i = 0; i < count; ++i)
    {
        const float t = glm::dot(plane.normal, polygon.vertices[i]) - plane.w;
        int type = kCoplanar;
        if (t < -kPlaneEps)
            type = kBack;
        else if (t > kPlaneEps)
            type = kFront;
        polygonType |= type;
        types[i] = type;
    }

    switch (polygonType)
    {
    case kCoplanar:
        if (glm::dot(plane.normal, polygon.plane.normal) > 0.0f)
            coplanarFront.push_back(polygon);
        else
            coplanarBack.push_back(polygon);
        break;

    case kFront:
        front.push_back(polygon);
        break;

    case kBack:
        back.push_back(polygon);
        break;

    case kSpanning:
    {
        std::vector<glm::vec3> f;
        std::vector<glm::vec3> b;
        f.reserve(count + 2);
        b.reserve(count + 2);

        for (std::size_t i = 0; i < count; ++i)
        {
            const std::size_t j = (i + 1) % count;
            const int ti = types[i];
            const int tj = types[j];
            const glm::vec3& vi = polygon.vertices[i];
            const glm::vec3& vj = polygon.vertices[j];

            if (ti != kBack)
                AppendUniqueVertex(f, vi);
            if (ti != kFront)
                AppendUniqueVertex(b, vi);

            if ((ti | tj) == kSpanning)
            {
                const float denom = glm::dot(plane.normal, vj - vi);
                float frac = 0.5f;
                if (std::fabs(denom) > 1e-8f)
                {
                    frac = std::clamp((plane.w - glm::dot(plane.normal, vi)) / denom, 0.0f, 1.0f);
                }
                const glm::vec3 mid = vi + (vj - vi) * frac;
                AppendUniqueVertex(f, mid);
                AppendUniqueVertex(b, mid);
            }
        }

        FinalizePolygonVertices(f);
        FinalizePolygonVertices(b);

        if (f.size() >= 3 && ComputePolygonArea(f) >= kMinPolyArea)
        {
            front.push_back(CsgPolygon{
                std::move(f), polygon.plane, polygon.origin,
                polygon.materialKey, polygon.uvScale, polygon.uvOffset, polygon.uvRotationDeg
            });
        }
        if (b.size() >= 3 && ComputePolygonArea(b) >= kMinPolyArea)
        {
            back.push_back(CsgPolygon{
                std::move(b), polygon.plane, polygon.origin,
                polygon.materialKey, polygon.uvScale, polygon.uvOffset, polygon.uvRotationDeg
            });
        }
        break;
    }

    default:
        break;
    }
}

class CsgBspNode
{
public:
    CsgBspNode() = default;

    explicit CsgBspNode(const std::vector<CsgPolygon>& list)
    {
        Build(list);
    }

    void Invert()
    {
        for (CsgPolygon& p : polygons)
        {
            p.Flip();
        }
        if (hasPlane)
        {
            plane.Flip();
        }
        if (front)
            front->Invert();
        if (back)
            back->Invert();
        std::swap(front, back);
    }

    std::vector<CsgPolygon> ClipPolygons(const std::vector<CsgPolygon>& list) const
    {
        if (!hasPlane)
            return list;

        std::vector<CsgPolygon> frontList;
        std::vector<CsgPolygon> backList;
        frontList.reserve(list.size());
        backList.reserve(list.size());

        for (const CsgPolygon& p : list)
        {
            SplitPolygon(plane, p, frontList, backList, frontList, backList);
        }

        if (front)
            frontList = front->ClipPolygons(frontList);
        if (back)
            backList = back->ClipPolygons(backList);
        else
            backList.clear();

        frontList.insert(frontList.end(),
                         std::make_move_iterator(backList.begin()),
                         std::make_move_iterator(backList.end()));
        return frontList;
    }

    void ClipTo(const CsgBspNode& bsp)
    {
        polygons = bsp.ClipPolygons(polygons);
        if (front)
            front->ClipTo(bsp);
        if (back)
            back->ClipTo(bsp);
    }

    void AllPolygons(std::vector<CsgPolygon>& out) const
    {
        out.insert(out.end(), polygons.begin(), polygons.end());
        if (front)
            front->AllPolygons(out);
        if (back)
            back->AllPolygons(out);
    }

    void Build(const std::vector<CsgPolygon>& list)
    {
        if (list.empty())
            return;

        if (!hasPlane)
        {
            plane = list[0].plane;
            hasPlane = true;
        }

        std::vector<CsgPolygon> frontList;
        std::vector<CsgPolygon> backList;
        frontList.reserve(list.size());
        backList.reserve(list.size());

        for (const CsgPolygon& p : list)
        {
            SplitPolygon(plane, p, polygons, polygons, frontList, backList);
        }

        if (!frontList.empty())
        {
            if (!front)
                front = std::make_unique<CsgBspNode>();
            front->Build(frontList);
        }
        if (!backList.empty())
        {
            if (!back)
                back = std::make_unique<CsgBspNode>();
            back->Build(backList);
        }
    }

private:
    bool hasPlane = false;
    CsgPlane plane;
    std::unique_ptr<CsgBspNode> front;
    std::unique_ptr<CsgBspNode> back;
    std::vector<CsgPolygon> polygons;
};

void ApplyUnion(CsgBspNode& a, CsgBspNode& b)
{
    a.ClipTo(b);
    b.ClipTo(a);
    b.Invert();
    b.ClipTo(a);
    b.Invert();
    std::vector<CsgPolygon> bPolys;
    b.AllPolygons(bPolys);
    a.Build(bPolys);
}

void ApplySubtract(CsgBspNode& a, CsgBspNode& b)
{
    a.Invert();
    a.ClipTo(b);
    b.ClipTo(a);
    b.Invert();
    b.ClipTo(a);
    b.Invert();
    std::vector<CsgPolygon> bPolys;
    b.AllPolygons(bPolys);
    a.Build(bPolys);
    a.Invert();
}

void ApplyIntersect(CsgBspNode& a, CsgBspNode& b)
{
    a.Invert();
    b.ClipTo(a);
    b.Invert();
    a.ClipTo(b);
    b.ClipTo(a);
    std::vector<CsgPolygon> bPolys;
    b.AllPolygons(bPolys);
    a.Build(bPolys);
    a.Invert();
}

CsgFaceMaterial ResolveBrushFaceMaterial(const CsgBrush& brush, int faceIndex)
{
    CsgFaceMaterial resolved;
    resolved.material = brush.defaultMaterial;
    const std::unordered_map<int, CsgFaceMaterial>::const_iterator it = brush.faceMaterials.find(faceIndex);
    if (it != brush.faceMaterials.end())
    {
        resolved.uvScale = it->second.uvScale;
        resolved.uvOffset = it->second.uvOffset;
        resolved.uvRotationDeg = it->second.uvRotationDeg;
        if (!it->second.material.empty())
        {
            resolved.material = it->second.material;
        }
    }
    return resolved;
}

void AddTransformedPolygon(
    std::vector<CsgPolygon>& out,
    const std::vector<glm::vec3>& localVerts,
    const glm::mat4& mat,
    bool flipWinding,
    const CsgTriangleOrigin& origin,
    const CsgFaceMaterial& faceMat)
{
    if (localVerts.size() < 3)
        return;

    std::vector<glm::vec3> transformed;
    transformed.reserve(localVerts.size());
    for (const glm::vec3& v : localVerts)
    {
        transformed.push_back(glm::vec3(mat * glm::vec4(v, 1.0f)));
    }
    if (flipWinding)
    {
        std::reverse(transformed.begin(), transformed.end());
    }

    CsgPlane plane;
    if (!CsgPlane::FromPoints(transformed[0], transformed[1], transformed[2], plane))
        return;

    if (ComputePolygonArea(transformed) < kMinPolyArea)
        return;

    out.push_back(CsgPolygon{
        std::move(transformed), plane, origin,
        faceMat.material, faceMat.uvScale, faceMat.uvOffset, faceMat.uvRotationDeg
    });
}

std::vector<CsgPolygon> BuildBrushPolygons(const CsgBrush& brush, bool isCutCap)
{
    std::vector<CsgPolygon> polys;
    const glm::vec3 effSize = glm::max(brush.size, glm::vec3(kMinBrushDim));
    const float hx = effSize.x * 0.5f;
    const float hy = effSize.y * 0.5f;
    const float hz = effSize.z * 0.5f;

    const glm::mat4 mat = brush.localTransform.Matrix();
    const bool flipWinding = (glm::determinant(glm::mat3(mat)) < 0.0f);

    const auto addFace = [&](const std::vector<glm::vec3>& localVerts, int faceIndex) {
        const CsgTriangleOrigin origin{ brush.brushId, faceIndex, isCutCap };
        const CsgFaceMaterial faceMat = ResolveBrushFaceMaterial(brush, faceIndex);
        AddTransformedPolygon(polys, localVerts, mat, flipWinding, origin, faceMat);
    };

    switch (brush.shape)
    {
    case CsgShape::Box:
    {
        polys.reserve(6);
        // 0: +X
        addFace({
            { hx, -hy,  hz }, { hx, -hy, -hz }, { hx,  hy, -hz }, { hx,  hy,  hz }
        }, 0);
        // 1: -X
        addFace({
            { -hx, -hy, -hz }, { -hx, -hy,  hz }, { -hx,  hy,  hz }, { -hx,  hy, -hz }
        }, 1);
        // 2: +Y
        addFace({
            { -hx,  hy,  hz }, {  hx,  hy,  hz }, {  hx,  hy, -hz }, { -hx,  hy, -hz }
        }, 2);
        // 3: -Y
        addFace({
            { -hx, -hy, -hz }, {  hx, -hy, -hz }, {  hx, -hy,  hz }, { -hx, -hy,  hz }
        }, 3);
        // 4: +Z
        addFace({
            { -hx, -hy,  hz }, {  hx, -hy,  hz }, {  hx,  hy,  hz }, { -hx,  hy,  hz }
        }, 4);
        // 5: -Z
        addFace({
            {  hx, -hy, -hz }, { -hx, -hy, -hz }, { -hx,  hy, -hz }, {  hx,  hy, -hz }
        }, 5);
        break;
    }

    case CsgShape::Wedge:
    {
        // Ramp rising cleanly from -Z (y = -hy) to +Z (y = +hy)
        polys.reserve(5);
        const glm::vec3 A(-hx, -hy, -hz);
        const glm::vec3 B( hx, -hy, -hz);
        const glm::vec3 C( hx, -hy,  hz);
        const glm::vec3 D(-hx, -hy,  hz);
        const glm::vec3 E(-hx,  hy,  hz);
        const glm::vec3 F( hx,  hy,  hz);

        addFace({ C, B, F }, 0);       // 0: +X side
        addFace({ A, D, E }, 1);       // 1: -X side
        addFace({ B, A, E, F }, 2);    // 2: sloped top (+Y/-Z)
        addFace({ A, B, C, D }, 3);    // 3: -Y bottom
        addFace({ D, C, F, E }, 4);    // 4: +Z back
        break;
    }

    case CsgShape::Prism:
    {
        constexpr int kSides = 8;
        polys.reserve(kSides + 2);
        std::vector<glm::vec3> topRing;
        std::vector<glm::vec3> botRing;
        topRing.reserve(kSides);
        botRing.reserve(kSides);

        for (int i = 0; i < kSides; ++i)
        {
            const float angle = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kSides);
            const float x = hx * std::cos(angle);
            const float z = -hz * std::sin(angle);
            topRing.emplace_back(x, hy, z);
            botRing.emplace_back(x, -hy, z);
        }

        addFace(topRing, 2);

        std::vector<glm::vec3> botCap(botRing.rbegin(), botRing.rend());
        addFace(botCap, 3);

        for (int i = 0; i < kSides; ++i)
        {
            const int j = (i + 1) % kSides;
            addFace({
                botRing[static_cast<std::size_t>(i)],
                botRing[static_cast<std::size_t>(j)],
                topRing[static_cast<std::size_t>(j)],
                topRing[static_cast<std::size_t>(i)]
            }, 0);
        }
        break;
    }

    case CsgShape::Stairs:
    {
        // Stairs rising cleanly from -Z (bottom) to +Z (top) and -Y to +Y
        const int steps = std::clamp(brush.stairSteps, 2, 64);
        polys.reserve(static_cast<std::size_t>(steps * 4 + 2));

        // 3: -Y bottom
        addFace({
            { -hx, -hy, -hz }, {  hx, -hy, -hz }, {  hx, -hy,  hz }, { -hx, -hy,  hz }
        }, 3);

        // 4: +Z back
        addFace({
            { -hx, -hy,  hz }, {  hx, -hy,  hz }, {  hx,  hy,  hz }, { -hx,  hy,  hz }
        }, 4);

        const float invSteps = 1.0f / static_cast<float>(steps);
        for (int k = 0; k < steps; ++k)
        {
            const float f0 = static_cast<float>(k) * invSteps;
            const float f1 = static_cast<float>(k + 1) * invSteps;
            const float zFront = -hz + (2.0f * hz) * f0;
            const float zBack  = -hz + (2.0f * hz) * f1;
            const float yPrev  = -hy + (2.0f * hy) * f0;
            const float yTop   = -hy + (2.0f * hy) * f1;

            // 5: -Z riser
            addFace({
                {  hx, yPrev, zFront }, { -hx, yPrev, zFront }, { -hx, yTop, zFront }, {  hx, yTop, zFront }
            }, 5);

            // 2: +Y tread
            addFace({
                { -hx, yTop, zBack }, {  hx, yTop, zBack }, {  hx, yTop, zFront }, { -hx, yTop, zFront }
            }, 2);

            // 0: +X right side
            addFace({
                { hx, -hy, zBack }, { hx, -hy, zFront }, { hx, yTop, zFront }, { hx, yTop, zBack }
            }, 0);

            // 1: -X left side
            addFace({
                { -hx, -hy, zFront }, { -hx, -hy, zBack }, { -hx, yTop, zBack }, { -hx, yTop, zFront }
            }, 1);
        }
        break;
    }
    }

    return polys;
}

int ResolveFallbackFaceIndex(const CsgBrush& target)
{
    const glm::vec3 effSize = glm::max(target.size, glm::vec3(kMinBrushDim));
    const float sx = effSize.x * std::max(std::fabs(target.localTransform.scale.x), 1e-4f);
    const float sy = effSize.y * std::max(std::fabs(target.localTransform.scale.y), 1e-4f);
    const float sz = effSize.z * std::max(std::fabs(target.localTransform.scale.z), 1e-4f);

    if (sz <= sx && sz <= sy)
        return 4; // +Z
    if (sx <= sy && sx <= sz)
        return 0; // +X
    return 2; // +Y
}

glm::vec2 ComputeWorldMetricPlanarUV(const glm::vec3& pos, const glm::vec3& normal)
{
    const float ax = std::fabs(normal.x);
    const float ay = std::fabs(normal.y);
    const float az = std::fabs(normal.z);

    if (ay >= ax && ay >= az)
    {
        return glm::vec2(pos.x, normal.y >= 0.0f ? -pos.z : pos.z);
    }
    if (ax >= ay && ax >= az)
    {
        return glm::vec2(normal.x >= 0.0f ? -pos.z : pos.z, pos.y);
    }
    return glm::vec2(normal.z >= 0.0f ? pos.x : -pos.x, pos.y);
}

glm::vec2 ApplyFaceUvTransform(
    const glm::vec2& baseUv,
    const glm::vec2& uvScale,
    const glm::vec2& uvOffset,
    float uvRotationDeg)
{
    glm::vec2 uv = baseUv;
    if (std::fabs(uvRotationDeg) > 1e-5f)
    {
        const float rad = uvRotationDeg * (kPi / 180.0f);
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        uv = glm::vec2(uv.x * c - uv.y * s, uv.x * s + uv.y * c);
    }
    return uv * uvScale + uvOffset;
}
} // namespace

std::string CsgRuntimeMeshKey(uint32_t groupObjectId, bool playInstance)
{
    return (playInstance ? "runtime:csg_play/" : "runtime:csg/") + std::to_string(groupObjectId);
}

bool ComputeCsgBrushFaceFrame(
    const CsgBrush& brush,
    int faceIndex,
    glm::vec3& outCenterLocal,
    glm::vec3& outNormalLocal,
    glm::vec3& outTangentU,
    glm::vec3& outTangentV,
    float& outWidth,
    float& outHeight,
    float& outThickness)
{
    if (faceIndex < 0 || faceIndex > 5)
        return false;

    const glm::vec3 effSize = glm::max(brush.size, glm::vec3(kMinBrushDim));
    glm::vec3 localN(0.0f);
    glm::vec3 localU(0.0f);
    glm::vec3 localV(0.0f);
    float extU = effSize.x;
    float extV = effSize.y;
    float extN = effSize.z;

    switch (faceIndex)
    {
    case 0: // +X
        localN = { 1.0f, 0.0f, 0.0f };
        localU = { 0.0f, 0.0f, -1.0f };
        localV = { 0.0f, 1.0f, 0.0f };
        extU = effSize.z; extV = effSize.y; extN = effSize.x;
        break;
    case 1: // -X
        localN = { -1.0f, 0.0f, 0.0f };
        localU = { 0.0f, 0.0f, 1.0f };
        localV = { 0.0f, 1.0f, 0.0f };
        extU = effSize.z; extV = effSize.y; extN = effSize.x;
        break;
    case 2: // +Y
        localN = { 0.0f, 1.0f, 0.0f };
        localU = { 1.0f, 0.0f, 0.0f };
        localV = { 0.0f, 0.0f, -1.0f };
        extU = effSize.x; extV = effSize.z; extN = effSize.y;
        break;
    case 3: // -Y
        localN = { 0.0f, -1.0f, 0.0f };
        localU = { 1.0f, 0.0f, 0.0f };
        localV = { 0.0f, 0.0f, 1.0f };
        extU = effSize.x; extV = effSize.z; extN = effSize.y;
        break;
    case 4: // +Z
        localN = { 0.0f, 0.0f, 1.0f };
        localU = { 1.0f, 0.0f, 0.0f };
        localV = { 0.0f, 1.0f, 0.0f };
        extU = effSize.x; extV = effSize.y; extN = effSize.z;
        break;
    case 5: // -Z
        localN = { 0.0f, 0.0f, -1.0f };
        localU = { -1.0f, 0.0f, 0.0f };
        localV = { 0.0f, 1.0f, 0.0f };
        extU = effSize.x; extV = effSize.y; extN = effSize.z;
        break;
    default:
        return false;
    }

    const glm::mat4 mat = brush.localTransform.Matrix();
    const glm::vec3 faceCenterBrush = localN * (extN * 0.5f);
    outCenterLocal = glm::vec3(mat * glm::vec4(faceCenterBrush, 1.0f));

    const glm::vec3 uVec = glm::vec3(mat * glm::vec4(localU * extU, 0.0f));
    const glm::vec3 vVec = glm::vec3(mat * glm::vec4(localV * extV, 0.0f));
    const glm::vec3 nVec = glm::vec3(mat * glm::vec4(localN * extN, 0.0f));

    outWidth = glm::length(uVec);
    outHeight = glm::length(vVec);
    outThickness = glm::length(nVec);

    outTangentU = (outWidth > 1e-6f) ? (uVec / outWidth) : localU;
    outTangentV = (outHeight > 1e-6f) ? (vVec / outHeight) : localV;
    outNormalLocal = (outThickness > 1e-6f) ? (nVec / outThickness) : localN;

    return true;
}

CsgBuildResult EvaluateCsgGroup(const CsgGroupComponent& group)
{
    CsgBuildResult result;

    // Build index map for target brush lookup
    std::unordered_map<uint64_t, std::size_t> brushIndexById;
    brushIndexById.reserve(group.operations.size());
    for (std::size_t i = 0; i < group.operations.size(); ++i)
    {
        if (group.operations[i].brushId != 0)
        {
            brushIndexById[group.operations[i].brushId] = i;
        }
    }

    bool hasSolid = false;
    CsgBspNode solid;

    for (std::size_t i = 0; i < group.operations.size(); ++i)
    {
        const CsgBrush& brush = group.operations[i];
        CsgBrush effectiveBrush = brush;

        if (brush.op == CsgOperation::Subtract && brush.targetBrushId != 0)
        {
            const std::unordered_map<uint64_t, std::size_t>::const_iterator targetIt =
                brushIndexById.find(brush.targetBrushId);
            if (targetIt == brushIndexById.end())
            {
                result.warnings[brush.brushId] = CsgBrushWarning::MissingTarget;
                continue;
            }
            if (targetIt->second > i)
            {
                result.warnings[brush.brushId] = CsgBrushWarning::OrderedBeforeTarget;
                continue;
            }

            const CsgBrush& targetBrush = group.operations[targetIt->second];
            const int resolvedFace = (brush.targetFaceIndex >= 0 && brush.targetFaceIndex <= 5)
                ? brush.targetFaceIndex
                : ResolveFallbackFaceIndex(targetBrush);

            glm::vec3 faceCenter(0.0f);
            glm::vec3 faceNormal(0.0f, 0.0f, 1.0f);
            glm::vec3 faceU(1.0f, 0.0f, 0.0f);
            glm::vec3 faceV(0.0f, 1.0f, 0.0f);
            float faceW = 0.0f;
            float faceH = 0.0f;
            float wallThickness = 0.0f;

            if (ComputeCsgBrushFaceFrame(targetBrush, resolvedFace,
                                         faceCenter, faceNormal, faceU, faceV,
                                         faceW, faceH, wallThickness))
            {
                result.resolvedDepths[brush.brushId] = wallThickness;

                const float facePlaneD = glm::dot(faceNormal, faceCenter);
                const float brushDistFromFace = glm::dot(brush.localTransform.position, faceNormal) - facePlaneD;
                const glm::vec3 posOnEntryFace = brush.localTransform.position - faceNormal * brushDistFromFace;

                float newDepth = 0.0f;
                glm::vec3 newCenter = posOnEntryFace;

                if (brush.depthMode == CsgCutDepthMode::Through)
                {
                    newDepth = wallThickness + 2.0f * kCutEps;
                    newCenter = posOnEntryFace - faceNormal * (wallThickness * 0.5f);
                }
                else
                {
                    const float clampedManual = std::max(0.01f, brush.manualDepth);
                    newDepth = clampedManual + kCutEps;
                    newCenter = posOnEntryFace + faceNormal * (kCutEps - newDepth * 0.5f);
                }

                // Identify which local axis of effectiveBrush aligns best with faceNormal
                const glm::mat4 brushMat = effectiveBrush.localTransform.Matrix();
                int depthAxis = 2;
                float bestDot = -1.0f;
                for (int axis = 0; axis < 3; ++axis)
                {
                    glm::vec3 axisVec(brushMat[axis]);
                    const float len = glm::length(axisVec);
                    if (len > 1e-6f)
                    {
                        axisVec /= len;
                        const float d = std::fabs(glm::dot(axisVec, faceNormal));
                        if (d > bestDot)
                        {
                            bestDot = d;
                            depthAxis = axis;
                        }
                    }
                }

                const float axisScale = std::max(std::fabs(effectiveBrush.localTransform.scale[depthAxis]), 1e-4f);
                effectiveBrush.size[depthAxis] = newDepth / axisScale;
                effectiveBrush.localTransform.position = newCenter;
            }
        }

        const bool isCutCap = (brush.op == CsgOperation::Subtract);
        std::vector<CsgPolygon> brushPolys = BuildBrushPolygons(effectiveBrush, isCutCap);
        if (brushPolys.empty())
            continue;

        if (!hasSolid)
        {
            if (brush.op == CsgOperation::Add)
            {
                solid = CsgBspNode(brushPolys);
                hasSolid = true;
            }
            continue;
        }

        CsgBspNode operand(brushPolys);
        if (brush.op == CsgOperation::Add)
        {
            ApplyUnion(solid, operand);
        }
        else if (brush.op == CsgOperation::Subtract)
        {
            ApplySubtract(solid, operand);
        }
        else if (brush.op == CsgOperation::Intersect)
        {
            ApplyIntersect(solid, operand);
        }

        // Rebuild cleanly from surviving polygons to prune empty branches and tiny fragments
        std::vector<CsgPolygon> surviving;
        solid.AllPolygons(surviving);
        surviving.erase(
            std::remove_if(surviving.begin(), surviving.end(), [](const CsgPolygon& p) {
                return p.vertices.size() < 3 || ComputePolygonArea(p.vertices) < kMinPolyArea;
            }),
            surviving.end());

        if (surviving.empty())
        {
            hasSolid = false;
            solid = CsgBspNode();
        }
        else
        {
            solid = CsgBspNode(surviving);
        }
    }

    if (!hasSolid)
    {
        return result;
    }

    std::vector<CsgPolygon> finalPolys;
    solid.AllPolygons(finalPolys);

    struct MaterialBucket
    {
        std::vector<std::uint32_t> indices;
        std::vector<CsgTriangleOrigin> origins;
    };
    std::map<std::string, MaterialBucket> buckets;

    for (const CsgPolygon& poly : finalPolys)
    {
        if (poly.vertices.size() < 3)
            continue;

        const glm::vec3 normal = glm::length(poly.plane.normal) > 1e-6f
            ? glm::normalize(poly.plane.normal)
            : glm::vec3(0.0f, 1.0f, 0.0f);

        const std::uint32_t baseVertex = static_cast<std::uint32_t>(result.mesh.vertices.size());
        bool anyTriAdded = false;
        MaterialBucket* bucket = nullptr;

        for (std::size_t i = 1; i + 1 < poly.vertices.size(); ++i)
        {
            const glm::vec3& v0 = poly.vertices[0];
            const glm::vec3& v1 = poly.vertices[i];
            const glm::vec3& v2 = poly.vertices[i + 1];
            const float triArea = 0.5f * glm::length(glm::cross(v1 - v0, v2 - v0));
            if (triArea < kMinPolyArea)
                continue;

            if (!anyTriAdded)
            {
                for (const glm::vec3& pos : poly.vertices)
                {
                    MeshVertex mv;
                    mv.position = pos;
                    mv.normal = normal;
                    const glm::vec2 baseUv = ComputeWorldMetricPlanarUV(pos, normal);
                    mv.uv = ApplyFaceUvTransform(baseUv, poly.uvScale, poly.uvOffset, poly.uvRotationDeg);
                    result.mesh.vertices.push_back(mv);
                }
                bucket = &buckets[poly.materialKey];
                anyTriAdded = true;
            }

            bucket->indices.push_back(baseVertex);
            bucket->indices.push_back(baseVertex + static_cast<std::uint32_t>(i));
            bucket->indices.push_back(baseVertex + static_cast<std::uint32_t>(i + 1));
            bucket->origins.push_back(poly.origin);
        }
    }

    if (!buckets.empty())
    {
        // Slot 0 is always "" (the group's base material slot); slots 1..N-1 are sorted unique non-empty keys.
        result.materialSlots.push_back(std::string());
        for (const std::pair<const std::string, MaterialBucket>& entry : buckets)
        {
            if (!entry.first.empty() && !entry.second.indices.empty())
            {
                result.materialSlots.push_back(entry.first);
            }
        }

        result.mesh.materialNames = result.materialSlots;

        MeshLod lod0;
        lod0.screenSizeThreshold = 0.0f;

        for (std::size_t slotIdx = 0; slotIdx < result.materialSlots.size(); ++slotIdx)
        {
            const std::map<std::string, MaterialBucket>::const_iterator it =
                buckets.find(result.materialSlots[slotIdx]);
            if (it == buckets.end() || it->second.indices.empty())
                continue;

            SubMesh sub;
            sub.indexOffset = static_cast<std::uint32_t>(result.mesh.indices.size());
            sub.indexCount = static_cast<std::uint32_t>(it->second.indices.size());
            sub.baseVertex = 0;
            sub.materialSlot = static_cast<std::uint32_t>(slotIdx);
            sub.name = result.materialSlots[slotIdx].empty() ? "Default" : result.materialSlots[slotIdx];

            result.mesh.indices.insert(result.mesh.indices.end(),
                                       it->second.indices.begin(),
                                       it->second.indices.end());
            result.triangleOrigins.insert(result.triangleOrigins.end(),
                                          it->second.origins.begin(),
                                          it->second.origins.end());

            lod0.submeshes.push_back(std::move(sub));
        }

        if (!result.mesh.indices.empty())
        {
            result.mesh.lods.push_back(std::move(lod0));
            ComputeMeshTangents(result.mesh);
            ComputeMeshBounds(result.mesh);
        }
    }

    return result;
}

CsgBuildResult RebuildCsgGroupMesh(GameObject& groupObject, AssetManager& assets, bool playInstance)
{
    CsgBuildResult result;
    if (!groupObject.csgGroup.has_value())
        return result;

    result = EvaluateCsgGroup(*groupObject.csgGroup);
    const std::string key = CsgRuntimeMeshKey(groupObject.id, playInstance);

    if (!groupObject.collider.has_value())
    {
        groupObject.collider = ColliderComponent{};
    }
    groupObject.collider->type = ColliderType::Mesh;
    groupObject.collider->useMeshBounds = false;

    const std::string baseMaterial = groupObject.materials.empty() ? std::string() : groupObject.materials[0];
    if (result.materialSlots.size() <= 1)
    {
        if (baseMaterial.empty())
        {
            groupObject.materials.clear();
        }
        else
        {
            groupObject.materials.assign(1, baseMaterial);
        }
    }
    else
    {
        groupObject.materials.resize(result.materialSlots.size());
        groupObject.materials[0] = baseMaterial;
        for (std::size_t slot = 1; slot < result.materialSlots.size(); ++slot)
        {
            groupObject.materials[slot] = result.materialSlots[slot];
        }
    }

    if (!result.mesh.vertices.empty() && !result.mesh.indices.empty())
    {
        groupObject.mesh = key;
        assets.RegisterRuntimeMesh(key, result.mesh, false);
    }
    else
    {
        groupObject.mesh.clear();
        assets.UnregisterRuntimeMesh(key);
    }

    return result;
}

void RebuildSceneCsgMeshes(Scene& scene, AssetManager& assets, bool playInstance)
{
    for (GameObject& obj : scene.objects)
    {
        if (obj.csgGroup.has_value())
        {
            RebuildCsgGroupMesh(obj, assets, playInstance);
        }
    }
}

void UnregisterPlayCsgMeshes(const Scene& playScene, AssetManager& assets)
{
    for (const GameObject& obj : playScene.objects)
    {
        if (obj.csgGroup.has_value())
        {
            assets.UnregisterRuntimeMesh(CsgRuntimeMeshKey(obj.id, true));
        }
    }
}

bool RaycastCsgBuild(
    const CsgBuildResult& build,
    const glm::mat4& worldMatrix,
    const glm::vec3& rayOrigin,
    const glm::vec3& rayDir,
    float& outT,
    CsgTriangleOrigin& outOrigin,
    glm::vec3& outWorldNormal,
    glm::vec3& outWorldPoint)
{
    if (build.mesh.vertices.empty() || build.mesh.indices.size() < 3)
        return false;

    const glm::mat3 upper3(worldMatrix);
    const float matDet = glm::determinant(upper3);
    if (std::fabs(matDet) < 1e-10f)
        return false;

    const glm::mat4 invWorld = glm::inverse(worldMatrix);
    const glm::vec3 localOrigin = glm::vec3(invWorld * glm::vec4(rayOrigin, 1.0f));
    const glm::vec3 localDir = glm::vec3(invWorld * glm::vec4(rayDir, 0.0f));

    bool hit = false;
    float bestT = std::numeric_limits<float>::max();
    std::size_t bestTriIdx = 0;
    glm::vec3 bestLocalNormal(0.0f, 1.0f, 0.0f);

    const std::size_t triCount = build.mesh.indices.size() / 3;
    for (std::size_t tri = 0; tri < triCount; ++tri)
    {
        const std::uint32_t i0 = build.mesh.indices[tri * 3 + 0];
        const std::uint32_t i1 = build.mesh.indices[tri * 3 + 1];
        const std::uint32_t i2 = build.mesh.indices[tri * 3 + 2];
        if (i0 >= build.mesh.vertices.size() ||
            i1 >= build.mesh.vertices.size() ||
            i2 >= build.mesh.vertices.size())
        {
            continue;
        }

        const glm::vec3& v0 = build.mesh.vertices[i0].position;
        const glm::vec3& v1 = build.mesh.vertices[i1].position;
        const glm::vec3& v2 = build.mesh.vertices[i2].position;

        const glm::vec3 e1 = v1 - v0;
        const glm::vec3 e2 = v2 - v0;
        const glm::vec3 pvec = glm::cross(localDir, e2);
        const float det = glm::dot(e1, pvec);
        if (std::fabs(det) < 1e-8f)
            continue;

        const float invDet = 1.0f / det;
        const glm::vec3 tvec = localOrigin - v0;
        const float u = glm::dot(tvec, pvec) * invDet;
        if (u < -1e-6f || u > 1.0f + 1e-6f)
            continue;

        const glm::vec3 qvec = glm::cross(tvec, e1);
        const float v = glm::dot(localDir, qvec) * invDet;
        if (v < -1e-6f || u + v > 1.0f + 1e-6f)
            continue;

        const float t = glm::dot(e2, qvec) * invDet;
        if (t > 1e-5f && t < bestT)
        {
            bestT = t;
            bestTriIdx = tri;
            bestLocalNormal = glm::cross(e1, e2);
            hit = true;
        }
    }

    if (!hit)
        return false;

    outT = bestT;
    outWorldPoint = rayOrigin + rayDir * bestT;
    outOrigin = (bestTriIdx < build.triangleOrigins.size())
        ? build.triangleOrigins[bestTriIdx]
        : CsgTriangleOrigin{};

    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(upper3));
    const glm::vec3 worldN = normalMatrix * bestLocalNormal;
    const float nLen = glm::length(worldN);
    outWorldNormal = (nLen > 1e-6f) ? (worldN / nLen) : glm::vec3(0.0f, 1.0f, 0.0f);
    if (matDet < 0.0f)
    {
        outWorldNormal = -outWorldNormal;
    }

    return true;
}
