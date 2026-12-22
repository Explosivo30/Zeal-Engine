#include "Destruction.h"
#include "Debug.h"

#include <NvBlastExtAuthoringFractureToolImpl.h>
#include <NvBlastExtAuthoringMeshImpl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <random>
#include <set>

namespace {
namespace Blast = Nv::Blast;

struct Random final : Blast::RandomGeneratorBase
{
    std::mt19937 engine;
    void seed(std::int32_t s) override { engine.seed(s); }
    float getRandomValue() override { return float(engine() >> 8) / 16777216.0f; }
};

glm::vec3 Vec(const NvcVec3& v) { return { v.x, v.y, v.z }; }
bool Finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Integrate oriented tetrahedra about a nearby reference to avoid cancellation on offset meshes.
struct Integral
{
    double sixVolume = 0;
    glm::dvec3 moment{0};
    void Add(glm::dvec3 a, glm::dvec3 b, glm::dvec3 c)
    {
        const double v = glm::dot(a, glm::cross(b, c));
        sixVolume += v;
        moment += (a + b + c) * v;
    }
};

struct Source
{
    std::vector<NvcVec3> positions, normals;
    std::vector<NvcVec2> uv;
    std::vector<std::uint32_t> indices;
    std::vector<std::int32_t> materials;
    glm::vec3 lo{0}, hi{0};
    double volume = 0;
    std::uint32_t inside = 1;

    bool Read(const MeshAsset& mesh)
    {
        if (mesh.vertices.size() < 4 || mesh.vertices.size() > UINT32_MAX) return false;
        const std::size_t count = mesh.indices.empty() ? mesh.vertices.size() : mesh.indices.size();
        if (count > UINT32_MAX) return false;
        std::vector<SubMesh> parts;
        if (!mesh.lods.empty()) parts = mesh.lods.front().submeshes;
        if (parts.empty()) parts.push_back({0, static_cast<std::uint32_t>(count), 0, 0, "Outside"});
        for (const SubMesh& part : parts)
        {
            if (part.indexCount % 3 || std::size_t(part.indexOffset) + part.indexCount > count || part.materialSlot >= 4096)
                return false;
            inside = std::max(inside, part.materialSlot + 1);
            for (std::uint32_t j = 0; j < part.indexCount; ++j)
            {
                const std::uint32_t i = part.indexOffset + j;
                const std::int64_t idx = std::int64_t(mesh.indices.empty() ? i : mesh.indices[i]) + part.baseVertex;
                if (idx < 0 || std::size_t(idx) >= mesh.vertices.size()) return false;
                indices.push_back(static_cast<std::uint32_t>(idx));
                if (j % 3 == 0) materials.push_back(static_cast<std::int32_t>(part.materialSlot));
            }
        }
        if (indices.size() < 12 || indices.size() > UINT32_MAX) return false;
        lo = hi = mesh.vertices[indices.front()].position;
        for (const MeshVertex& v : mesh.vertices)
        {
            if (!Finite(v.position) || !Finite(v.normal) || !std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) return false;
            positions.push_back({v.position.x, v.position.y, v.position.z});
            normals.push_back({v.normal.x, v.normal.y, v.normal.z});
            uv.push_back({v.uv.x, v.uv.y});
        }
        for (std::uint32_t idx : indices)
        {
            lo = glm::min(lo, mesh.vertices[idx].position);
            hi = glm::max(hi, mesh.vertices[idx].position);
        }
        const float span = glm::length(hi - lo);
        if (!std::isfinite(span) || span <= 1e-6f) return false;
        // Weld positions only for topology checks. UV seams and hard normals stay intact in Blast.
        std::map<std::array<int,3>, std::uint32_t> welded;
        std::map<std::pair<std::uint32_t,std::uint32_t>, int> edges;
        Integral integral;
        for (std::size_t i = 0; i < indices.size(); i += 3)
        {
            std::uint32_t ids[3];
            glm::dvec3 p[3];
            for (int k = 0; k < 3; ++k)
            {
                p[k] = glm::dvec3(mesh.vertices[indices[i+k]].position) - glm::dvec3(lo);
                const glm::ivec3 q(glm::round(p[k] * (1e6 / span)));
                ids[k] = welded.emplace(std::array<int,3>{q.x,q.y,q.z}, static_cast<std::uint32_t>(welded.size())).first->second;
            }
            if (glm::length(glm::cross(p[1]-p[0],p[2]-p[0])) == 0) return false;
            for (int k = 0; k < 3; ++k)
            {
                const std::uint32_t a = ids[k], b = ids[(k+1)%3];
                if (a == b || ++edges[{a,b}] > 1) return false;
            }
            integral.Add(p[0],p[1],p[2]);
        }
        for (const auto& pair : edges)
            if (!edges.count({pair.first.second, pair.first.first})) return false;
        if (integral.sixVolume < 0)
            for (std::size_t i=0; i<indices.size(); i+=3) std::swap(indices[i+1],indices[i+2]);
        volume = std::abs(integral.sixVolume) / 6.0;
        return volume > 0;
    }
};

struct Face
{
    double area = 0;
    glm::dvec3 weightedCenter{0};
};
using Cuts = std::map<int, std::map<std::uint32_t, Face>>;

bool Extract(Blast::FractureTool& tool, int index, const Source& src, const VoronoiFractureSettings& settings,
             FractureChunkData& chunk, Cuts& cuts)
{
    Blast::Triangle* raw = nullptr;
    const std::uint32_t count = tool.getBaseMesh(index, raw);
    std::unique_ptr<Blast::Triangle[]> tris(raw);
    if (!raw || count < 4) return false;
    MeshAsset& mesh = chunk.mesh;
    std::map<std::uint32_t, std::vector<std::uint32_t>> byMaterial;
    Integral integral;
    const glm::dvec3 origin(Vec(raw[0].a.p));
    for (std::uint32_t i=0; i<count; ++i)
    {
        const Blast::Triangle& t = tris[i];
        const glm::dvec3 a(Vec(t.a.p)), b(Vec(t.b.p)), c(Vec(t.c.p));
        const glm::dvec3 cross = glm::cross(b-a,c-a);
        const double area = 0.5 * glm::length(cross);
        if (!std::isfinite(area)) return false;
        if (area == 0) continue;
        integral.Add(a-origin,b-origin,c-origin);
        if (t.userData)
        {
            // Blast tags opposite faces of a shared cut with opposite signed plane IDs.
            Face& f = cuts[std::abs(t.userData)][chunk.chunkIndex];
            f.area += area;
            f.weightedCenter += (a+b+c) * (area/3.0);
        }
        const std::uint32_t slot = t.userData ? src.inside : static_cast<std::uint32_t>(t.materialId);
        if (slot > src.inside) return false;
        std::vector<std::uint32_t>& dst = byMaterial[slot];
        for (const Blast::Vertex* v : {&t.a, &t.b, &t.c})
        {
            MeshVertex vertex;
            vertex.position = Vec(v->p);
            vertex.normal = Vec(v->n);
            if (!Finite(vertex.normal) || glm::length(vertex.normal) < 1e-6f)
                vertex.normal = glm::vec3(cross / (2.0 * area));
            else vertex.normal = glm::normalize(vertex.normal);
            vertex.uv = {v->uv[0].x, v->uv[0].y};
            if (!std::isfinite(vertex.uv.x) || !std::isfinite(vertex.uv.y)) return false;
            dst.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
            mesh.vertices.push_back(vertex);
        }
    }
    if (integral.sixVolume <= 0) return false;
    chunk.centroid = glm::vec3(origin + integral.moment / (4.0 * integral.sixVolume));
    chunk.volume = float(integral.sixVolume / 6.0);
    if (!Finite(chunk.centroid) || !std::isfinite(chunk.volume)) return false;
    chunk.mass = std::max(0.05f, chunk.volume * std::max(0.1f, settings.density));
    const float eps = glm::length(src.hi-src.lo) * 1e-5f;
    const std::uint32_t mask = settings.anchor;
    const float shrink = std::clamp(settings.colliderShrink,0.85f,1.0f);
    std::set<std::array<float,3>> unique;
    for (MeshVertex& v : mesh.vertices)
    {
        const glm::vec3 p = v.position;
        chunk.anchored |= ((mask & AnchorBottom) && p.y <= src.lo.y + eps) ||
                          ((mask & AnchorTop) && p.y >= src.hi.y - eps) ||
                          ((mask & AnchorLeft) && p.x <= src.lo.x + eps) ||
                          ((mask & AnchorRight) && p.x >= src.hi.x - eps) ||
                          ((mask & AnchorFront) && p.z >= src.hi.z - eps) ||
                          ((mask & AnchorBack) && p.z <= src.lo.z + eps);
        v.position -= chunk.centroid;
        if (unique.insert({p.x,p.y,p.z}).second) chunk.colliderPoints.push_back(v.position * shrink);
    }
    MeshLod& lod = mesh.lods.emplace_back();
    for (const auto& [slot, indices] : byMaterial)
    {
        lod.submeshes.push_back({static_cast<std::uint32_t>(mesh.indices.size()),
            static_cast<std::uint32_t>(indices.size()), 0, slot, slot == src.inside ? "Inside" : "Outside"});
        mesh.indices.insert(mesh.indices.end(), indices.begin(), indices.end());
    }
    ComputeMeshBounds(mesh);
    ComputeMeshTangents(mesh);
    return chunk.colliderPoints.size() >= 4;
}
} // namespace

std::uint64_t VoronoiFracturer::MeshSignature(const MeshAsset& mesh, const VoronoiFractureSettings& s)
{
    // FNV-1a cache key. Exclude padding, tangents and paths.
    std::uint64_t key = 14695981039346656037ull;
    const auto mix = [&key](const auto& value) {
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
        for (std::size_t i=0; i<sizeof(value); ++i) key = (key ^ bytes[i]) * 1099511628211ull;
    };
    mix(s.chunks); mix(s.seed); mix(s.anchor); mix(s.density); mix(s.internalStrength); mix(s.colliderShrink);
    for (const MeshVertex& v : mesh.vertices) { mix(v.position); mix(v.normal); mix(v.uv); }
    for (std::uint32_t i : mesh.indices) mix(i);
    if (!mesh.lods.empty())
        for (const SubMesh& part : mesh.lods[0].submeshes)
        { mix(part.indexOffset); mix(part.indexCount); mix(part.baseVertex); mix(part.materialSlot); }
    return key ? key : 1;
}

FractureAsset VoronoiFracturer::FractureMesh(const MeshAsset& mesh, const VoronoiFractureSettings& settings)
{
    Source src;
    if (!src.Read(mesh))
    {
        Debug::LogWarning("Blast requires a closed, consistently wound triangle mesh with nonzero volume.");
        return {};
    }
    Random rng;
    rng.seed(settings.seed);
    Blast::MeshImpl input(src.positions.data(),src.normals.data(),src.uv.data(),
        static_cast<std::uint32_t>(src.positions.size()),src.indices.data(),static_cast<std::uint32_t>(src.indices.size()));
    input.setMaterialId(src.materials.data());
    const Blast::Mesh* source = &input;
    Blast::FractureToolImpl tool;
    if (!tool.setSourceMeshes(&source, 1, nullptr)) return {};
    tool.setInteriorMaterialId(static_cast<std::int32_t>(src.inside));
    Blast::VoronoiSitesGeneratorImpl sites(source, &rng);
    const std::uint32_t requested = std::clamp(settings.chunks,2,512);
    sites.uniformlyGenerateSitesInMesh(requested);
    const NvcVec3* points = nullptr;
    const std::uint32_t n = sites.getVoronoiSites(points);
    if (n < 2 || tool.voronoiFracturing(0,n,points,false) != 0) return {};
    tool.finalizeFracturing();

    FractureAsset result;
    result.sourceBoundsMin = src.lo;
    result.sourceBoundsMax = src.hi;
    result.meshSignature = MeshSignature(mesh,settings);
    result.insideSlot = src.inside;
    Cuts cuts;
    double total = 0;
    for (std::uint32_t i=1; i<tool.getChunkCount(); ++i)
    {
        FractureChunkData& chunk = result.chunks.emplace_back();
        chunk.chunkIndex = i-1;
        if (!Extract(tool, i, src, settings, chunk, cuts)) return {};
        total += chunk.volume;
    }
    if (result.chunks.size() < 2 || std::abs(total-src.volume) > src.volume * 0.01) return {};
    for (const auto& [plane, faces] : cuts)
    {
        if (faces.size() != 2) continue;
        const auto& [a, face] = *faces.begin();
        const auto& [b, opposite] = *faces.rbegin();
        const float area = float(std::min(face.area, opposite.area));
        const glm::vec3 center(face.weightedCenter / face.area);
        result.supportEdges.push_back({a, b, area, center, std::max(0.0f,settings.internalStrength) * std::max(0.05f,area)});
    }
    return result;
}
