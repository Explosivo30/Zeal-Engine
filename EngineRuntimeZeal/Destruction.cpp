#include "Destruction.h"
#include "Assets.h"
#include "Debug.h"
#include "JobSystem.h"
#include "PhysicsWorld.h"
#include "Platform.h"
#include "ScriptRunner.h"
#include "ZealTime.h"

#include <json.hpp>

#include <algorithm>
#include <cmath>
#include <deque>
#include <fstream>
#include <numeric>
#include <random>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace {

using Json = nlohmann::json;

constexpr float kPlaneEps = 1e-5f;
constexpr std::uint32_t kDebrisNoSelfCollisionLayer = 30u;
constexpr std::uint32_t kDebrisNoSelfCollisionMask = ~(1u << kDebrisNoSelfCollisionLayer);

// Deterministic staggered lifetime in [0.55 * maxLifetime, maxLifetime] so debris fades organically
// instead of vanishing all on the same frame. Short lifetimes (< 1.5s, e.g. unit tests) stay exact.
float ComputeStaggeredDebrisLifetime(float maxLifetime, std::uint32_t objectId) noexcept
{
    if (maxLifetime <= 0.0f || maxLifetime < 1.5f)
    {
        return maxLifetime;
    }
    std::uint32_t h = objectId * 2654435761u;
    h ^= (h >> 16);
    h *= 2246822519u;
    h ^= (h >> 13);
    const float u = static_cast<float>(h & 0xFFFFu) / 65535.0f;
    return maxLifetime * (0.55f + 0.45f * u);
}

// Packs all chunks of a FractureAsset into a single shared Mega-VAO MeshAsset (1 VAO/VBO/EBO per destructible)
// and outputs per-chunk RuntimeSubMeshSlice descriptors so GpuCuller can batch them via MultiDrawIndirect.
MeshAsset BuildSharedFractureAtlas(const FractureAsset& asset,
                                   const std::string& atlasKey,
                                   std::vector<RuntimeSubMeshSlice>& outSlices)
{
    MeshAsset combined;
    combined.materialNames = { "Outside", "Inside" };
    MeshLod lod0;
    lod0.screenSizeThreshold = 0.0f;

    std::size_t totalVerts = 0;
    std::size_t totalIndices = 0;
    for (const FractureChunkData& ch : asset.chunks)
    {
        totalVerts += ch.mesh.vertices.size();
        totalIndices += ch.mesh.indices.size();
    }
    combined.vertices.reserve(totalVerts);
    combined.indices.reserve(totalIndices);
    outSlices.clear();
    outSlices.reserve(asset.chunks.size());

    for (const FractureChunkData& ch : asset.chunks)
    {
        RuntimeSubMeshSlice slice;
        slice.atlasKey = atlasKey;
        slice.boundsMin = ch.mesh.boundsMin;
        slice.boundsMax = ch.mesh.boundsMax;

        const std::int32_t vertexOffset = static_cast<std::int32_t>(combined.vertices.size());
        const std::uint32_t indexBase = static_cast<std::uint32_t>(combined.indices.size());
        combined.vertices.insert(combined.vertices.end(), ch.mesh.vertices.begin(), ch.mesh.vertices.end());
        combined.indices.insert(combined.indices.end(), ch.mesh.indices.begin(), ch.mesh.indices.end());

        if (!ch.mesh.lods.empty())
        {
            for (const SubMesh& srcSub : ch.mesh.lods[0].submeshes)
            {
                SubMesh dstSub = srcSub;
                dstSub.indexOffset = indexBase + srcSub.indexOffset;
                dstSub.baseVertex = vertexOffset + srcSub.baseVertex;
                slice.subMeshIndices.push_back(lod0.submeshes.size());
                lod0.submeshes.push_back(std::move(dstSub));
            }
        }
        outSlices.push_back(std::move(slice));
    }

    combined.lods.push_back(std::move(lod0));
    ComputeMeshBounds(combined);
    return combined;
}

glm::vec3 SafeNorm(const glm::vec3& v, const glm::vec3& fallback = glm::vec3(0.0f, 1.0f, 0.0f)) noexcept
{
    const float lenSq = glm::dot(v, v);
    if (!std::isfinite(lenSq) || lenSq <= 1e-10f) return fallback;
    return v / std::sqrt(lenSq);
}

void BuildTangentBasis(const glm::vec3& n, glm::vec3& outU, glm::vec3& outV) noexcept
{
    const glm::vec3 ref = (std::fabs(n.x) < 0.9f) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    outU = SafeNorm(glm::cross(ref, n), glm::vec3(1.0f, 0.0f, 0.0f));
    outV = glm::cross(n, outU);
}

struct PolyFace
{
    glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
    float d = 0.0f; // Plane: dot(normal, p) == d; inside is dot(normal, p) <= d
    int neighborSite = -1; // -1 = original exterior face; >= 0 = Voronoi cut plane shared with site j
    std::vector<glm::vec3> verts;
};

struct ConvexCell
{
    std::vector<PolyFace> faces;
};

ConvexCell MakeBoxCell(const glm::vec3& bMin, const glm::vec3& bMax)
{
    const glm::vec3 p000(bMin.x, bMin.y, bMin.z);
    const glm::vec3 p100(bMax.x, bMin.y, bMin.z);
    const glm::vec3 p110(bMax.x, bMax.y, bMin.z);
    const glm::vec3 p010(bMin.x, bMax.y, bMin.z);
    const glm::vec3 p001(bMin.x, bMin.y, bMax.z);
    const glm::vec3 p101(bMax.x, bMin.y, bMax.z);
    const glm::vec3 p111(bMax.x, bMax.y, bMax.z);
    const glm::vec3 p011(bMin.x, bMax.y, bMax.z);

    ConvexCell cell;
    cell.faces.reserve(6);
    // CCW winding when viewed from outside (+normal)
    cell.faces.push_back({ { -1, 0, 0 }, -bMin.x, -1, { p000, p001, p011, p010 } });
    cell.faces.push_back({ {  1, 0, 0 },  bMax.x, -1, { p101, p100, p110, p111 } });
    cell.faces.push_back({ { 0, -1, 0 }, -bMin.y, -1, { p000, p100, p101, p001 } });
    cell.faces.push_back({ { 0,  1, 0 },  bMax.y, -1, { p011, p111, p110, p010 } });
    cell.faces.push_back({ { 0, 0, -1 }, -bMin.z, -1, { p100, p000, p010, p110 } });
    cell.faces.push_back({ { 0, 0,  1 },  bMax.z, -1, { p001, p101, p111, p011 } });
    return cell;
}

float CellMaxDistSqFrom(const ConvexCell& cell, const glm::vec3& site) noexcept
{
    float maxSq = 0.0f;
    for (const PolyFace& f : cell.faces)
    {
        for (const glm::vec3& v : f.verts)
        {
            const glm::vec3 diff = v - site;
            maxSq = std::max(maxSq, glm::dot(diff, diff));
        }
    }
    return maxSq;
}

void ClipCellByPlane(ConvexCell& cell, const glm::vec3& planeN, float planeD, int neighborSite)
{
    bool hasOutside = false;
    for (const PolyFace& face : cell.faces)
    {
        for (const glm::vec3& v : face.verts)
        {
            if (glm::dot(planeN, v) - planeD > kPlaneEps)
            {
                hasOutside = true;
                break;
            }
        }
        if (hasOutside) break;
    }
    if (!hasOutside)
    {
        return;
    }

    std::vector<glm::vec3> cutPoints;
    std::vector<PolyFace> keptFaces;
    keptFaces.reserve(cell.faces.size() + 1);

    for (PolyFace& face : cell.faces)
    {
        if (face.verts.size() < 3) continue;

        std::vector<glm::vec3> outPoly;
        outPoly.reserve(face.verts.size() + 2);

        const std::size_t n = face.verts.size();
        for (std::size_t i = 0; i < n; ++i)
        {
            const glm::vec3& a = face.verts[i];
            const glm::vec3& b = face.verts[(i + 1) % n];
            const float da = glm::dot(planeN, a) - planeD;
            const float db = glm::dot(planeN, b) - planeD;
            const bool aIn = (da <= kPlaneEps);
            const bool bIn = (db <= kPlaneEps);

            if (aIn)
            {
                outPoly.push_back(a);
                if (std::fabs(da) <= kPlaneEps)
                {
                    cutPoints.push_back(a);
                }
            }

            if (aIn != bIn)
            {
                const float denom = da - db;
                const float t = (std::fabs(denom) > 1e-10f) ? std::clamp(da / denom, 0.0f, 1.0f) : 0.5f;
                const glm::vec3 inter = a + (b - a) * t;
                outPoly.push_back(inter);
                cutPoints.push_back(inter);
            }
        }

        // Remove consecutive near-duplicate vertices
        if (outPoly.size() >= 3)
        {
            std::vector<glm::vec3> dedup;
            dedup.reserve(outPoly.size());
            for (const glm::vec3& p : outPoly)
            {
                if (dedup.empty() || glm::dot(p - dedup.back(), p - dedup.back()) > 1e-10f)
                {
                    dedup.push_back(p);
                }
            }
            if (dedup.size() >= 3 && glm::dot(dedup.front() - dedup.back(), dedup.front() - dedup.back()) <= 1e-10f)
            {
                dedup.pop_back();
            }
            if (dedup.size() >= 3)
            {
                face.verts = std::move(dedup);
                keptFaces.push_back(std::move(face));
            }
        }
    }

    // Deduplicate cutPoints and order CCW on the new cap face
    std::vector<glm::vec3> uniqueCut;
    uniqueCut.reserve(cutPoints.size());
    for (const glm::vec3& p : cutPoints)
    {
        bool dup = false;
        for (const glm::vec3& q : uniqueCut)
        {
            if (glm::dot(p - q, p - q) <= 1e-8f)
            {
                dup = true;
                break;
            }
        }
        if (!dup) uniqueCut.push_back(p);
    }

    if (uniqueCut.size() >= 3)
    {
        glm::vec3 center(0.0f);
        for (const glm::vec3& p : uniqueCut) center += p;
        center /= static_cast<float>(uniqueCut.size());

        glm::vec3 u, v;
        BuildTangentBasis(planeN, u, v);
        std::sort(uniqueCut.begin(), uniqueCut.end(), [&](const glm::vec3& a, const glm::vec3& b) {
            const float angA = std::atan2(glm::dot(a - center, v), glm::dot(a - center, u));
            const float angB = std::atan2(glm::dot(b - center, v), glm::dot(b - center, u));
            return angA < angB;
        });

        PolyFace cap;
        cap.normal = planeN;
        cap.d = planeD;
        cap.neighborSite = neighborSite;
        cap.verts = std::move(uniqueCut);
        keptFaces.push_back(std::move(cap));
    }

    cell.faces = std::move(keptFaces);
}

float PolygonAreaAndCenter(const std::vector<glm::vec3>& verts, const glm::vec3& normal, glm::vec3& outCenter) noexcept
{
    outCenter = glm::vec3(0.0f);
    if (verts.size() < 3) return 0.0f;
    float totalArea = 0.0f;
    const glm::vec3& v0 = verts[0];
    for (std::size_t i = 1; i + 1 < verts.size(); ++i)
    {
        const glm::vec3 c = glm::cross(verts[i] - v0, verts[i + 1] - v0);
        const float triArea = 0.5f * std::max(0.0f, glm::dot(c, normal));
        totalArea += triArea;
        outCenter += ((v0 + verts[i] + verts[i + 1]) / 3.0f) * triArea;
    }
    if (totalArea > 1e-8f)
    {
        outCenter /= totalArea;
    }
    else
    {
        for (const glm::vec3& v : verts) outCenter += v;
        outCenter /= static_cast<float>(verts.size());
    }
    return totalArea;
}

bool ComputeCellVolumeAndCentroid(const ConvexCell& cell, float& outVolume, glm::vec3& outCentroid) noexcept
{
    outVolume = 0.0f;
    outCentroid = glm::vec3(0.0f);
    if (cell.faces.empty()) return false;

    // Pick a reference point inside the cell (average of all face vertices) for numerical stability
    glm::vec3 ref(0.0f);
    std::size_t refCount = 0;
    for (const PolyFace& f : cell.faces)
    {
        for (const glm::vec3& v : f.verts)
        {
            ref += v;
            ++refCount;
        }
    }
    if (refCount < 4) return false;
    ref /= static_cast<float>(refCount);

    double volSum = 0.0;
    glm::dvec3 centroidSum(0.0);
    for (const PolyFace& f : cell.faces)
    {
        if (f.verts.size() < 3) continue;
        const glm::dvec3 v0(f.verts[0] - ref);
        for (std::size_t i = 1; i + 1 < f.verts.size(); ++i)
        {
            const glm::dvec3 v1(f.verts[i] - ref);
            const glm::dvec3 v2(f.verts[i + 1] - ref);
            const double signedTetVol = glm::dot(v0, glm::cross(v1, v2)) / 6.0;
            const double tetVol = std::fabs(signedTetVol);
            volSum += tetVol;
            centroidSum += ((v0 + v1 + v2) * 0.25) * tetVol;
        }
    }
    if (volSum <= 1e-8) return false;
    outVolume = static_cast<float>(volSum);
    outCentroid = ref + glm::vec3(centroidSum / volSum);
    return true;
}

MeshAsset BuildChunkMeshFromCell(const ConvexCell& cell,
                                 const glm::vec3& centroid,
                                 const glm::vec3& boundsMin,
                                 const glm::vec3& boundsMax)
{
    MeshAsset mesh;
    mesh.materialNames = { "Outside", "Inside" };
    const glm::vec3 boxExtent = glm::max(boundsMax - boundsMin, glm::vec3(0.001f));

    std::vector<MeshVertex> outVerts;
    std::vector<std::uint32_t> outIndices;
    std::vector<MeshVertex> inVerts;
    std::vector<std::uint32_t> inIndices;

    auto appendFace = [&](const PolyFace& f, std::vector<MeshVertex>& dstV, std::vector<std::uint32_t>& dstI, bool isOutside) {
        if (f.verts.size() < 3) return;
        glm::vec3 u, v;
        BuildTangentBasis(f.normal, u, v);

        const std::uint32_t baseIdx = static_cast<std::uint32_t>(dstV.size());
        for (const glm::vec3& p : f.verts)
        {
            MeshVertex mv{};
            mv.position = p - centroid;
            mv.normal = f.normal;
            if (isOutside)
            {
                const glm::vec3 normP = (p - boundsMin) / boxExtent;
                mv.uv = glm::vec2(glm::dot(normP, u), glm::dot(normP, v));
            }
            else
            {
                mv.uv = glm::vec2(glm::dot(p - boundsMin, u), glm::dot(p - boundsMin, v));
            }
            dstV.push_back(mv);
        }
        for (std::size_t i = 1; i + 1 < f.verts.size(); ++i)
        {
            dstI.push_back(baseIdx);
            dstI.push_back(baseIdx + static_cast<std::uint32_t>(i));
            dstI.push_back(baseIdx + static_cast<std::uint32_t>(i + 1));
        }
    };

    for (const PolyFace& f : cell.faces)
    {
        if (f.neighborSite < 0)
            appendFace(f, outVerts, outIndices, true);
        else
            appendFace(f, inVerts, inIndices, false);
    }

    MeshLod lod0;
    lod0.screenSizeThreshold = 0.0f;

    if (!outIndices.empty())
    {
        SubMesh sm;
        sm.name = "Outside";
        sm.materialSlot = 0;
        sm.indexOffset = 0;
        sm.indexCount = static_cast<std::uint32_t>(outIndices.size());
        sm.baseVertex = 0;
        mesh.vertices.insert(mesh.vertices.end(), outVerts.begin(), outVerts.end());
        mesh.indices.insert(mesh.indices.end(), outIndices.begin(), outIndices.end());
        lod0.submeshes.push_back(std::move(sm));
    }

    if (!inIndices.empty())
    {
        const std::uint32_t vertOffset = static_cast<std::uint32_t>(mesh.vertices.size());
        SubMesh sm;
        sm.name = "Inside";
        sm.materialSlot = 1;
        sm.indexOffset = static_cast<std::uint32_t>(mesh.indices.size());
        sm.indexCount = static_cast<std::uint32_t>(inIndices.size());
        sm.baseVertex = 0;
        mesh.vertices.insert(mesh.vertices.end(), inVerts.begin(), inVerts.end());
        for (std::uint32_t idx : inIndices)
        {
            mesh.indices.push_back(vertOffset + idx);
        }
        lod0.submeshes.push_back(std::move(sm));
    }

    if (!lod0.submeshes.empty())
    {
        mesh.lods.push_back(std::move(lod0));
        ComputeMeshTangents(mesh);
        ComputeMeshBounds(mesh);
    }
    return mesh;
}

} // namespace

void FractureAsset::Save(const std::filesystem::path& path) const
{
    Json j;
    j["format"] = "zeal-fracture";
    j["version"] = 2;
    j["meshSignature"] = meshSignature;
    j["insideSlot"] = insideSlot;
    j["sourceBoundsMin"] = { sourceBoundsMin.x, sourceBoundsMin.y, sourceBoundsMin.z };
    j["sourceBoundsMax"] = { sourceBoundsMax.x, sourceBoundsMax.y, sourceBoundsMax.z };

    Json chunksJson = Json::array();
    for (const FractureChunkData& c : chunks)
    {
        Json cj;
        cj["chunkIndex"] = c.chunkIndex;
        cj["centroid"] = { c.centroid.x, c.centroid.y, c.centroid.z };
        cj["volume"] = c.volume;
        cj["mass"] = c.mass;
        cj["anchored"] = c.anchored;

        Json verts = Json::array();
        for (const MeshVertex& mv : c.mesh.vertices)
        {
            verts.push_back({ mv.position.x, mv.position.y, mv.position.z,
                              mv.uv.x, mv.uv.y,
                              mv.normal.x, mv.normal.y, mv.normal.z });
        }
        cj["vertices"] = std::move(verts);
        cj["indices"] = c.mesh.indices;

        Json subs = Json::array();
        if (!c.mesh.lods.empty())
        {
            for (const SubMesh& sm : c.mesh.lods[0].submeshes)
            {
                subs.push_back({
                    { "name", sm.name },
                    { "slot", sm.materialSlot },
                    { "indexOffset", sm.indexOffset },
                    { "indexCount", sm.indexCount }
                });
            }
        }
        cj["submeshes"] = std::move(subs);

        Json colPts = Json::array();
        for (const glm::vec3& p : c.colliderPoints)
        {
            colPts.push_back({ p.x, p.y, p.z });
        }
        cj["colliderPoints"] = std::move(colPts);
        chunksJson.push_back(std::move(cj));
    }
    j["chunks"] = std::move(chunksJson);

    Json edgesJson = Json::array();
    for (const FractureSupportEdge& e : supportEdges)
    {
        edgesJson.push_back({
            { "a", e.chunkA },
            { "b", e.chunkB },
            { "area", e.sharedArea },
            { "center", { e.contactCenter.x, e.contactCenter.y, e.contactCenter.z } },
            { "strength", e.strength }
        });
    }
    j["supportEdges"] = std::move(edgesJson);

    Zeal::Platform::WriteFileAtomic(path, j.dump(2) + "\n");
}

FractureAsset FractureAsset::Load(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Could not open FractureAsset: " + path.u8string());
    const Json j = Json::parse(in);

    FractureAsset asset;
    asset.meshSignature = j.value("meshSignature", std::uint64_t{0});
    asset.insideSlot = j.value("insideSlot", 1u);
    if (asset.insideSlot == 0 || asset.insideSlot > 4096) throw std::runtime_error("Invalid fracture material slot");
    auto readV3 = [](const Json& arr, const glm::vec3& def) -> glm::vec3 {
        if (!arr.is_array() || arr.size() < 3) return def;
        return glm::vec3(arr[0].get<float>(), arr[1].get<float>(), arr[2].get<float>());
    };
    if (j.contains("sourceBoundsMin")) asset.sourceBoundsMin = readV3(j["sourceBoundsMin"], asset.sourceBoundsMin);
    if (j.contains("sourceBoundsMax")) asset.sourceBoundsMax = readV3(j["sourceBoundsMax"], asset.sourceBoundsMax);

    if (j.contains("chunks") && j["chunks"].is_array())
    {
        for (const Json& cj : j["chunks"])
        {
            FractureChunkData c;
            c.chunkIndex = cj.value("chunkIndex", 0u);
            if (cj.contains("centroid")) c.centroid = readV3(cj["centroid"], glm::vec3(0.0f));
            c.volume = cj.value("volume", 0.0f);
            c.mass = cj.value("mass", 1.0f);
            c.anchored = cj.value("anchored", false);

            c.mesh.materialNames = { "Outside", "Inside" };
            if (cj.contains("vertices") && cj["vertices"].is_array())
            {
                for (const Json& v : cj["vertices"])
                {
                    if (!v.is_array() || v.size() < 8) continue;
                    MeshVertex mv{};
                    mv.position = { v[0].get<float>(), v[1].get<float>(), v[2].get<float>() };
                    mv.uv = { v[3].get<float>(), v[4].get<float>() };
                    mv.normal = { v[5].get<float>(), v[6].get<float>(), v[7].get<float>() };
                    c.mesh.vertices.push_back(mv);
                }
            }
            if (cj.contains("indices") && cj["indices"].is_array())
            {
                c.mesh.indices = cj["indices"].get<std::vector<std::uint32_t>>();
            }
            if (cj.contains("submeshes") && cj["submeshes"].is_array())
            {
                MeshLod lod0;
                for (const Json& smj : cj["submeshes"])
                {
                    SubMesh sm;
                    sm.name = smj.value("name", std::string("Outside"));
                    sm.materialSlot = smj.value("slot", 0u);
                    sm.indexOffset = smj.value("indexOffset", 0u);
                    sm.indexCount = smj.value("indexCount", 0u);
                    lod0.submeshes.push_back(std::move(sm));
                }
                if (!lod0.submeshes.empty())
                {
                    c.mesh.lods.push_back(std::move(lod0));
                    ComputeMeshTangents(c.mesh);
                    ComputeMeshBounds(c.mesh);
                }
            }
            if (cj.contains("colliderPoints") && cj["colliderPoints"].is_array())
            {
                for (const Json& p : cj["colliderPoints"])
                {
                    c.colliderPoints.push_back(readV3(p, glm::vec3(0.0f)));
                }
            }
            if (c.chunkIndex != asset.chunks.size() || c.mesh.lods.empty() || c.mesh.vertices.empty())
                throw std::runtime_error("Invalid fracture chunk");
            for (std::uint32_t idx : c.mesh.indices)
                if (idx >= c.mesh.vertices.size()) throw std::runtime_error("Invalid fracture index");
            for (const SubMesh& sm : c.mesh.lods[0].submeshes)
                if (sm.materialSlot > asset.insideSlot || std::size_t(sm.indexOffset) + sm.indexCount > c.mesh.indices.size())
                    throw std::runtime_error("Invalid fracture submesh");
            asset.chunks.push_back(std::move(c));
        }
    }

    if (j.contains("supportEdges") && j["supportEdges"].is_array())
    {
        for (const Json& ej : j["supportEdges"])
        {
            FractureSupportEdge e;
            e.chunkA = ej.value("a", 0u);
            e.chunkB = ej.value("b", 0u);
            e.sharedArea = ej.value("area", 0.0f);
            if (ej.contains("center")) e.contactCenter = readV3(ej["center"], glm::vec3(0.0f));
            e.strength = ej.value("strength", 100.0f);
            if (e.chunkA >= asset.chunks.size() || e.chunkB >= asset.chunks.size())
                throw std::runtime_error("Invalid fracture support edge");
            asset.supportEdges.push_back(e);
        }
    }
    return asset;
}

FractureAsset VoronoiFracturer::FractureBox(const glm::vec3& boundsMin,
                                            const glm::vec3& boundsMax,
                                            const VoronoiFractureSettings& settings)
{
    FractureAsset result;
    result.sourceBoundsMin = glm::min(boundsMin, boundsMax);
    result.sourceBoundsMax = glm::max(boundsMin, boundsMax);
    const glm::vec3 size = result.sourceBoundsMax - result.sourceBoundsMin;
    if (size.x < 1e-4f || size.y < 1e-4f || size.z < 1e-4f)
    {
        return result;
    }

    const int nSites = std::clamp(settings.chunks, 2, 512);
    std::mt19937 rng(static_cast<std::uint32_t>(settings.seed));
    std::uniform_real_distribution<float> u01(0.03f, 0.97f);

    std::vector<glm::vec3> sites(static_cast<std::size_t>(nSites));
    const int clusterCount = (settings.useImpactCluster && settings.impactClusterRadius > 1e-3f)
        ? std::max(1, nSites / 3)
        : 0;
    std::uniform_real_distribution<float> uNeg(-1.0f, 1.0f);

    for (int i = 0; i < nSites; ++i)
    {
        if (i < clusterCount)
        {
            glm::vec3 offset(uNeg(rng), uNeg(rng), uNeg(rng));
            const float len = glm::length(offset);
            if (len > 1.0f) offset /= len;
            const glm::vec3 p = settings.impactPointLocal + offset * (settings.impactClusterRadius * u01(rng));
            sites[static_cast<std::size_t>(i)] = glm::clamp(
                p, result.sourceBoundsMin + size * 0.02f, result.sourceBoundsMax - size * 0.02f);
        }
        else
        {
            sites[static_cast<std::size_t>(i)] = result.sourceBoundsMin + glm::vec3(
                u01(rng) * size.x, u01(rng) * size.y, u01(rng) * size.z);
        }
    }

    // Parallel 3D Voronoi half-space clipping across all sites using Zeal::JobSystem
    std::vector<ConvexCell> cells(static_cast<std::size_t>(nSites));
    Zeal::JobSystem::ParallelFor(static_cast<std::size_t>(nSites), 4, [&](std::size_t i, std::size_t) {
        ConvexCell cell = MakeBoxCell(result.sourceBoundsMin, result.sourceBoundsMax);
        const glm::vec3 si = sites[i];

        std::vector<std::pair<float, int>> neighbors;
        neighbors.reserve(static_cast<std::size_t>(nSites - 1));
        for (int j = 0; j < nSites; ++j)
        {
            if (static_cast<std::size_t>(j) == i) continue;
            const glm::vec3 diff = sites[static_cast<std::size_t>(j)] - si;
            const float dSq = glm::dot(diff, diff);
            if (dSq > 1e-10f) neighbors.push_back({ dSq, j });
        }
        std::sort(neighbors.begin(), neighbors.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });

        for (const auto& nb : neighbors)
        {
            const float maxVertDistSq = CellMaxDistSqFrom(cell, si);
            if (nb.first > 4.0f * maxVertDistSq + 1e-4f)
            {
                break; // Early-out: no further site can intersect this convex cell
            }
            const glm::vec3 sj = sites[static_cast<std::size_t>(nb.second)];
            const glm::vec3 mid = 0.5f * (si + sj);
            const glm::vec3 n = SafeNorm(sj - si);
            const float d = glm::dot(n, mid);
            ClipCellByPlane(cell, n, d, nb.second);
            if (cell.faces.size() < 4) break;
        }
        cells[i] = std::move(cell);
    });

    // Convert valid cells to FractureChunkData + exact face-sharing Support Graph
    std::vector<int> siteToChunk(static_cast<std::size_t>(nSites), -1);
    const float shrink = std::clamp(settings.colliderShrink, 0.85f, 1.0f);
    const float anchorEps = std::max(0.01f, std::min({ size.x, size.y, size.z }) * 0.02f);

    for (int i = 0; i < nSites; ++i)
    {
        const ConvexCell& cell = cells[static_cast<std::size_t>(i)];
        float vol = 0.0f;
        glm::vec3 centroid(0.0f);
        if (!ComputeCellVolumeAndCentroid(cell, vol, centroid)) continue;

        MeshAsset mesh = BuildChunkMeshFromCell(cell, centroid, result.sourceBoundsMin, result.sourceBoundsMax);
        if (mesh.vertices.size() < 4 || mesh.indices.size() < 12) continue;

        FractureChunkData chunk;
        chunk.chunkIndex = static_cast<std::uint32_t>(result.chunks.size());
        chunk.centroid = centroid;
        chunk.volume = vol;
        chunk.mass = std::max(0.05f, vol * std::max(0.1f, settings.density));
        chunk.mesh = std::move(mesh);

        // Build shrunken convex collider points & test AnchorFlags against source bounds
        glm::vec3 cellMin(1e9f), cellMax(-1e9f);
        for (const PolyFace& f : cell.faces)
        {
            for (const glm::vec3& p : f.verts)
            {
                cellMin = glm::min(cellMin, p);
                cellMax = glm::max(cellMax, p);
                const glm::vec3 shrunk = (p - centroid) * shrink;
                bool dup = false;
                for (const glm::vec3& q : chunk.colliderPoints)
                {
                    if (glm::dot(shrunk - q, shrunk - q) <= 1e-6f) { dup = true; break; }
                }
                if (!dup) chunk.colliderPoints.push_back(shrunk);
            }
        }

        const std::uint32_t af = settings.anchor;
        chunk.anchored =
            ((af & AnchorBottom) && cellMin.y <= result.sourceBoundsMin.y + anchorEps) ||
            ((af & AnchorTop)    && cellMax.y >= result.sourceBoundsMax.y - anchorEps) ||
            ((af & AnchorLeft)   && cellMin.x <= result.sourceBoundsMin.x + anchorEps) ||
            ((af & AnchorRight)  && cellMax.x >= result.sourceBoundsMax.x - anchorEps) ||
            ((af & AnchorFront)  && cellMax.z >= result.sourceBoundsMax.z - anchorEps) ||
            ((af & AnchorBack)   && cellMin.z <= result.sourceBoundsMin.z + anchorEps);

        siteToChunk[static_cast<std::size_t>(i)] = static_cast<int>(chunk.chunkIndex);
        result.chunks.push_back(std::move(chunk));
    }

    // Build undirected Support Graph directly from shared Voronoi cut faces (zero OverlapSphere queries!)
    std::unordered_set<std::uint64_t> emittedEdges;
    for (int i = 0; i < nSites; ++i)
    {
        const int chunkA = siteToChunk[static_cast<std::size_t>(i)];
        if (chunkA < 0) continue;
        for (const PolyFace& f : cells[static_cast<std::size_t>(i)].faces)
        {
            if (f.neighborSite < 0 || f.neighborSite >= nSites) continue;
            const int chunkB = siteToChunk[static_cast<std::size_t>(f.neighborSite)];
            if (chunkB < 0 || chunkB == chunkA) continue;
            const std::uint32_t lo = static_cast<std::uint32_t>(std::min(chunkA, chunkB));
            const std::uint32_t hi = static_cast<std::uint32_t>(std::max(chunkA, chunkB));
            const std::uint64_t edgeKey = (static_cast<std::uint64_t>(lo) << 32) | static_cast<std::uint64_t>(hi);
            if (!emittedEdges.insert(edgeKey).second) continue;

            glm::vec3 faceCenter(0.0f);
            const float area = PolygonAreaAndCenter(f.verts, f.normal, faceCenter);
            if (area <= 1e-5f) continue;

            FractureSupportEdge edge;
            edge.chunkA = lo;
            edge.chunkB = hi;
            edge.sharedArea = area;
            edge.contactCenter = faceCenter;
            edge.strength = std::max(0.0f, settings.internalStrength) * std::max(0.05f, area);
            result.supportEdges.push_back(edge);
        }
    }

    return result;
}

// -----------------------------------------------------------------------------
// DestructionWorld (Support Graph BFS + Atomic Swap + Debris Lifecycle)
// -----------------------------------------------------------------------------

namespace {
DestructionWorld* g_activeDestructionWorld = nullptr;
}

struct DestructionWorld::Impl
{
    struct PendingImpact
    {
        std::uint32_t targetId = 0;
        Vector3 worldPoint;
        Vector3 impulse;
        float radius = 0.75f;
        bool forceFracture = false;
    };

    struct PendingExplosion
    {
        Vector3 center;
        float radius = 3.0f;
        float impulse = 80.0f;
    };

    struct RuntimeSupportEdge
    {
        std::uint32_t chunkA = 0;
        std::uint32_t chunkB = 0;
        float strength = 100.0f;
        bool broken = false;
    };

    struct ActiveFracture
    {
        std::uint32_t sourceObjectId = 0;
        glm::mat4 sourceWorld{ 1.0f };
        std::string atlasMeshKey;
        std::vector<std::uint32_t> chunkObjectIds;
        std::vector<std::string> runtimeMeshKeys;
        std::vector<bool> anchored;
        std::vector<bool> detached;
        std::vector<RuntimeSupportEdge> edges;
        float maxTimerDestruction = 30.0f;
        bool debrisCollideWithDebris = false;
    };

    struct DebrisRecord
    {
        std::uint32_t chunkObjectId = 0;
        std::uint32_t sourceObjectId = 0;
        std::string runtimeMeshKey;
        glm::vec3 baseScale{ 1.0f };
        float ageSeconds = 0.0f;
        float maxLifetime = 30.0f;
        float settleTimer = 0.0f;
        bool settled = false;
        bool shrinking = false;
    };

    PhysicsWorld* physicsWorld = nullptr;
    int maxActiveDebris = 512;
    std::unordered_map<std::uint32_t, FractureAsset> preparedCache;
    std::unordered_map<std::uint32_t, float> accumulatedDamage;
    std::unordered_map<std::uint32_t, ActiveFracture> activeFractures;
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> chunkToSource; // chunkObjId -> (sourceId, chunkIdx)
    std::deque<DebrisRecord> activeDebris;

    std::vector<PendingImpact> pendingImpacts;
    std::vector<PendingExplosion> pendingExplosions;

    static void OnPhysicsContact(uint32_t objectA, uint32_t objectB,
                                 const CollisionContact& contactA, void* userData)
    {
        auto* self = static_cast<Impl*>(userData);
        if (!self || contactA.impulse <= 0.1f) return;
        const Vector3 impDir = (contactA.normal.Magnitude() > 1e-4f) ? (contactA.normal * -1.0f) : Vector3(0, -1, 0);
        // Queue impact for both colliding objects; Step() filters only DestructibleComponent / active chunks
        self->pendingImpacts.push_back({ objectA, contactA.point, impDir * contactA.impulse, 0.75f, false });
        self->pendingImpacts.push_back({ objectB, contactA.point, contactA.normal * contactA.impulse, 0.75f, false });
    }

    const FractureAsset* EnsurePreparedFracture(const GameObject& obj, AssetManager& assets)
    {
        const auto it = preparedCache.find(obj.id);
        if (it != preparedCache.end())
        {
            return &it->second;
        }
        if (!obj.destructible) return nullptr;
        const DestructibleComponent& ds = *obj.destructible;

        VoronoiFractureSettings settings;
        settings.chunks = ds.chunks;
        settings.seed = ds.seed;
        settings.anchor = ds.anchor;
        settings.density = ds.density;
        settings.internalStrength = ds.internalStrength;
        settings.colliderShrink = ds.colliderShrink;
        const bool box = obj.mesh.empty() || obj.mesh == "builtin:cube";
        const MeshAsset* mesh = box ? nullptr : assets.GetMeshAsset(obj.mesh);
        if (!box && !mesh)
        {
            Debug::LogWarning(("Missing fracture mesh: " + obj.mesh).c_str());
            return nullptr;
        }
        if (!ds.bakedAsset.empty())
        {
            try
            {
                const std::filesystem::path fullPath = assets.Path(ds.bakedAsset);
                if (std::filesystem::is_regular_file(fullPath))
                {
                    FractureAsset loaded = FractureAsset::Load(fullPath);
                    const std::uint64_t signature = mesh ? VoronoiFracturer::MeshSignature(*mesh,settings) : 0;
                    if (!loaded.chunks.empty() && loaded.meshSignature == signature)
                    {
                        auto [ins, _] = preparedCache.emplace(obj.id, std::move(loaded));
                        return &ins->second;
                    }
                    Debug::LogWarning(("Stale fracture bake, regenerating: " + obj.name).c_str());
                }
            }
            catch (const std::exception& e) { Debug::LogWarning(e.what()); }
        }

        FractureAsset generated = mesh ? VoronoiFracturer::FractureMesh(*mesh,settings)
            : VoronoiFracturer::FractureBox(glm::vec3(-0.5f), glm::vec3(0.5f), settings);
        if (generated.chunks.empty())
        {
            Debug::LogWarning(("Fracture failed, keeping intact: " + obj.name).c_str());
            return nullptr;
        }
        auto [ins, _] = preparedCache.emplace(obj.id, std::move(generated));
        return &ins->second;
    }

    // Iterative BFS from all anchored, non-detached chunks (zero recursion, O(V + E))
    void RecomputeSupportAndDetach(ActiveFracture& frac,
                                   Scene& scene,
                                   PhysicsWorld& phys,
                                   ScriptRunner* runner,
                                   const Vector3* impulseCenter = nullptr,
                                   const Vector3* impulseVec = nullptr,
                                   float impulseRadius = 0.0f)
    {
        const std::size_t n = frac.chunkObjectIds.size();
        std::vector<std::vector<std::uint32_t>> adj(n);
        for (const RuntimeSupportEdge& e : frac.edges)
        {
            if (e.broken) continue;
            if (e.chunkA < n && e.chunkB < n && !frac.detached[e.chunkA] && !frac.detached[e.chunkB])
            {
                adj[e.chunkA].push_back(e.chunkB);
                adj[e.chunkB].push_back(e.chunkA);
            }
        }

        std::vector<bool> supported(n, false);
        std::vector<std::uint32_t> queue;
        queue.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            if (frac.anchored[i] && !frac.detached[i])
            {
                supported[i] = true;
                queue.push_back(static_cast<std::uint32_t>(i));
            }
        }

        for (std::size_t head = 0; head < queue.size(); ++head)
        {
            const std::uint32_t u = queue[head];
            for (std::uint32_t v : adj[u])
            {
                if (!supported[v])
                {
                    supported[v] = true;
                    queue.push_back(v);
                }
            }
        }

        for (std::size_t i = 0; i < n; ++i)
        {
            if (supported[i] || frac.detached[i]) continue;
            frac.detached[i] = true;

            const std::uint32_t chunkObjId = frac.chunkObjectIds[i];
            if (GameObject* chunkObj = scene.Find(chunkObjId))
            {
                if (!frac.debrisCollideWithDebris && chunkObj->collider)
                {
                    chunkObj->collider->layer = kDebrisNoSelfCollisionLayer;
                    chunkObj->collider->layerMask = kDebrisNoSelfCollisionMask;
                }
                if (chunkObj->rigidBody)
                {
                    chunkObj->rigidBody->bodyType = BodyType::Dynamic;
                }
            }
            if (!frac.debrisCollideWithDebris)
            {
                phys.SetBodyCollisionFilter(chunkObjId, kDebrisNoSelfCollisionLayer, kDebrisNoSelfCollisionMask);
            }
            phys.SetBodyMotionType(chunkObjId, BodyType::Dynamic);

            if (impulseCenter && impulseVec && impulseRadius > 1e-3f)
            {
                if (const GameObject* chunkObj = scene.Find(chunkObjId))
                {
                    const glm::vec3 pos(scene.WorldMatrix(chunkObjId)[3]);
                    const glm::vec3 hitP(impulseCenter->x, impulseCenter->y, impulseCenter->z);
                    const float dist = glm::length(pos - hitP);
                    if (dist <= impulseRadius * 2.5f)
                    {
                        const float falloff = std::max(0.15f, 1.0f - dist / (impulseRadius * 2.5f));
                        phys.QueueAddImpulse(chunkObjId, (*impulseVec) * falloff);
                    }
                }
            }

            glm::vec3 chunkBaseScale(1.0f);
            if (const GameObject* chunkObj = scene.Find(chunkObjId))
            {
                chunkBaseScale = chunkObj->transform.scale;
            }
            activeDebris.push_back({
                chunkObjId,
                frac.sourceObjectId,
                frac.runtimeMeshKeys[i],
                chunkBaseScale,
                0.0f,
                ComputeStaggeredDebrisLifetime(frac.maxTimerDestruction, chunkObjId),
                0.0f,
                false,
                false
            });

            if (runner != nullptr)
            {
                DestructionChunkDetachedEvent ev{ frac.sourceObjectId, chunkObjId, static_cast<std::uint32_t>(i) };
                for (Component* c : runner->GetComponents(frac.sourceObjectId))
                {
                    if (c && c->IsEnabled()) c->OnEvent("Destruction.ChunkDetached", &ev);
                }
            }
        }
    }

    void ExecuteAtomicFracture(std::uint32_t sourceId,
                               const Vector3& hitWorldPoint,
                               const Vector3& impulseVec,
                               float radius,
                               Scene& scene,
                               PhysicsWorld& phys,
                               AssetManager& assets,
                               ScriptRunner* runner)
    {
        if (activeFractures.find(sourceId) != activeFractures.end()) return;
        GameObject* srcObj = scene.Find(sourceId);
        if (!srcObj || !srcObj->destructible || !srcObj->destructible->enabled) return;

        // Snapshot source properties BEFORE adding chunks to scene.objects (vector reallocation safety!)
        const DestructibleComponent ds = *srcObj->destructible;
        const std::string srcName = srcObj->name;
        const glm::mat4 srcWorld = scene.WorldMatrix(sourceId);
        const glm::vec4 srcColor = srcObj->color;
        const std::string srcTexture = srcObj->texture;
        const std::uint32_t inheritedChannel = ds.inheritTimeScale ? srcObj->timeChannel : TimeChannels::World;
        const float inheritedScale = ds.inheritTimeScale ? srcObj->timeScale : 1.0f;

        const FractureAsset* asset = EnsurePreparedFracture(*srcObj, assets);
        if (!asset || asset->chunks.empty()) return;
        std::vector<std::string> materials = srcObj->materials;
        materials.resize(asset->insideSlot);
        if (!ds.outsideMaterial.empty()) std::fill(materials.begin(), materials.end(), ds.outsideMaterial);
        materials.push_back(ds.insideMaterial);

        // Hide intact source object atomically
        scene.Find(sourceId)->visible = false;

        ActiveFracture frac;
        frac.sourceObjectId = sourceId;
        frac.sourceWorld = srcWorld;
        frac.atlasMeshKey = "runtime:fracture_atlas/" + std::to_string(sourceId);
        frac.maxTimerDestruction = ds.maxTimerDestruction;
        frac.debrisCollideWithDebris = ds.debrisCollideWithDebris;
        frac.chunkObjectIds.reserve(asset->chunks.size());
        frac.runtimeMeshKeys.reserve(asset->chunks.size());
        frac.anchored.reserve(asset->chunks.size());
        frac.detached.assign(asset->chunks.size(), false);

        // Pack all chunks of this destructible into one shared Mega-VAO so GpuCuller batches them in 1 MultiDrawIndirect per material
        std::vector<RuntimeSubMeshSlice> chunkSlices;
        MeshAsset atlasMesh = BuildSharedFractureAtlas(*asset, frac.atlasMeshKey, chunkSlices);
        assets.RegisterRuntimeMesh(frac.atlasMeshKey, std::move(atlasMesh));

        const glm::vec3 worldScale(
            std::max(0.001f, glm::length(glm::vec3(srcWorld[0]))),
            std::max(0.001f, glm::length(glm::vec3(srcWorld[1]))),
            std::max(0.001f, glm::length(glm::vec3(srcWorld[2])))
        );
        glm::mat3 rotMat(1.0f);
        rotMat[0] = glm::vec3(srcWorld[0]) / worldScale.x;
        rotMat[1] = glm::vec3(srcWorld[1]) / worldScale.y;
        rotMat[2] = glm::vec3(srcWorld[2]) / worldScale.z;
        if (glm::determinant(rotMat) < 0.0f) rotMat[0] = -rotMat[0];
        const glm::vec3 worldRotDeg = glm::degrees(glm::eulerAngles(glm::normalize(glm::quat_cast(rotMat))));
        const float volumeScale = worldScale.x * worldScale.y * worldScale.z;

        const glm::vec3 hitP(hitWorldPoint.x, hitWorldPoint.y, hitWorldPoint.z);
        const float impactMag = impulseVec.Magnitude() * ds.forceMultiplier;
        const float effectiveRadius = std::max(0.15f, radius);

        // Spawn all chunk GameObjects (anchored/supported start Static; hit/unsupported become Dynamic via BFS)
        for (std::size_t ci = 0; ci < asset->chunks.size(); ++ci)
        {
            const FractureChunkData& ch = asset->chunks[ci];
            const std::string meshKey = "runtime:fracture/" + std::to_string(sourceId) + "/" + std::to_string(ch.chunkIndex);
            assets.RegisterRuntimeChunkSlice(meshKey, std::move(chunkSlices[ci]), ch.colliderPoints);

            const glm::vec3 chunkWorldPos = glm::vec3(srcWorld * glm::vec4(ch.centroid, 1.0f));
            GameObject chunkObj;
            chunkObj.name = srcName + "_Chunk_" + std::to_string(ch.chunkIndex);
            chunkObj.mesh = meshKey;
            chunkObj.texture = srcTexture;
            chunkObj.color = srcColor;
            chunkObj.materials = materials;
            chunkObj.includeInNavMesh = false;
            chunkObj.timeChannel = inheritedChannel;
            chunkObj.timeScale = inheritedScale;
            chunkObj.transform.position = chunkWorldPos;
            chunkObj.transform.rotation = worldRotDeg;
            chunkObj.transform.scale = worldScale;

            ColliderComponent col;
            col.type = ColliderType::ConvexHull;
            col.useMeshBounds = true;
            chunkObj.collider = col;

            RigidBodyComponent rb;
            // Start all anchored or initially supported chunks Static; BFS immediately releases unsupported ones!
            rb.bodyType = BodyType::Static;
            rb.mass = std::max(0.05f, ch.mass * volumeScale);
            chunkObj.rigidBody = rb;

            const std::uint32_t newId = scene.Add(std::move(chunkObj));
            frac.chunkObjectIds.push_back(newId);
            frac.runtimeMeshKeys.push_back(meshKey);
            frac.anchored.push_back(ch.anchored);
            chunkToSource[newId] = { sourceId, ch.chunkIndex };
        }

        // Copy support edges and break any edges directly hit by the initial impact
        frac.edges.reserve(asset->supportEdges.size());
        for (const FractureSupportEdge& e : asset->supportEdges)
        {
            RuntimeSupportEdge re{ e.chunkA, e.chunkB, e.strength, false };
            const glm::vec3 edgeWorldPos = glm::vec3(srcWorld * glm::vec4(e.contactCenter, 1.0f));
            const float dist = glm::length(edgeWorldPos - hitP);
            if (dist <= effectiveRadius)
            {
                const float falloff = 1.0f - (dist / (effectiveRadius + 1e-4f));
                if (impactMag * falloff >= re.strength || ds.internalStrength <= 0.0f)
                {
                    re.broken = true;
                }
            }
            frac.edges.push_back(re);
        }

        // Also un-anchor any chunk directly blasted at the epicenter if impact exceeds strength
        for (std::size_t i = 0; i < frac.chunkObjectIds.size(); ++i)
        {
            const glm::vec3 pos(scene.WorldMatrix(frac.chunkObjectIds[i])[3]);
            const float dist = glm::length(pos - hitP);
            if (dist <= effectiveRadius * 0.65f && impactMag > ds.internalStrength * 0.5f)
            {
                frac.anchored[i] = false;
                for (RuntimeSupportEdge& e : frac.edges)
                {
                    if (e.chunkA == i || e.chunkB == i) e.broken = true;
                }
            }
        }

        // Insert all newly spawned bodies in Jolt in one batch (SyncSceneTopology via zero-cost check before BFS)
        // We step-sync by calling SetBodyMotionType after bodies exist; Force Jolt topology sync via tiny step?
        // Better: update chunkObj->rigidBody->bodyType BEFORE Jolt sees them on the next PhysicsWorld::Step!
        // Run BFS first to decide which chunks start Static vs Dynamic!
        auto [insIt, _] = activeFractures.emplace(sourceId, std::move(frac));
        ActiveFracture& stored = insIt->second;

        // Run BFS directly on stored fracture so Dynamic chunks enter Jolt already Dynamic on the very next Step!
        const Vector3 scaledImpulse = impulseVec * ds.forceMultiplier;
        RecomputeSupportAndDetach(stored, scene, phys, runner, &hitWorldPoint, &scaledImpulse, effectiveRadius);

        if (runner != nullptr)
        {
            std::uint32_t detachedNow = 0;
            for (bool d : stored.detached) if (d) ++detachedNow;
            DestructionFractureEvent ev{ sourceId, static_cast<std::uint32_t>(stored.chunkObjectIds.size()), detachedNow, hitWorldPoint };
            for (Component* c : runner->GetComponents(sourceId))
            {
                if (c && c->IsEnabled()) c->OnEvent("Destruction.Fractured", &ev);
            }
        }
    }

    void ApplySecondaryHitToChunk(std::uint32_t chunkObjId,
                                  const Vector3& hitWorldPoint,
                                  const Vector3& impulseVec,
                                  float radius,
                                  Scene& scene,
                                  PhysicsWorld& phys,
                                  ScriptRunner* runner)
    {
        const auto mapIt = chunkToSource.find(chunkObjId);
        if (mapIt == chunkToSource.end()) return;
        const auto fracIt = activeFractures.find(mapIt->second.first);
        if (fracIt == activeFractures.end()) return;

        ActiveFracture& frac = fracIt->second;
        const std::uint32_t hitIdx = mapIt->second.second;
        // Ignore collisions on chunks that are already detached debris (prevents O(E) graph scans per rubble bounce)
        if (hitIdx < frac.detached.size() && frac.detached[hitIdx]) return;
        const float impactMag = impulseVec.Magnitude();
        const float effRadius = std::max(0.15f, radius);
        const glm::vec3 hitP(hitWorldPoint.x, hitWorldPoint.y, hitWorldPoint.z);

        bool brokeAny = false;
        for (RuntimeSupportEdge& e : frac.edges)
        {
            if (e.broken) continue;
            const bool touchesHit = (e.chunkA == hitIdx || e.chunkB == hitIdx);
            const glm::vec3 posA(scene.WorldMatrix(frac.chunkObjectIds[e.chunkA])[3]);
            const glm::vec3 posB(scene.WorldMatrix(frac.chunkObjectIds[e.chunkB])[3]);
            const float dist = glm::length(0.5f * (posA + posB) - hitP);
            if (touchesHit || dist <= effRadius)
            {
                const float falloff = touchesHit ? 1.0f : std::max(0.1f, 1.0f - dist / effRadius);
                if (impactMag * falloff >= e.strength)
                {
                    e.broken = true;
                    brokeAny = true;
                }
            }
        }

        if (hitIdx < frac.anchored.size() && frac.anchored[hitIdx] && impactMag > 0.0f)
        {
            frac.anchored[hitIdx] = false;
            brokeAny = true;
        }

        if (brokeAny)
        {
            RecomputeSupportAndDetach(frac, scene, phys, runner, &hitWorldPoint, &impulseVec, effRadius);
        }
    }
};

DestructionWorld::DestructionWorld() : impl(std::make_unique<Impl>()) {}
DestructionWorld::~DestructionWorld()
{
    if (g_activeDestructionWorld == this) g_activeDestructionWorld = nullptr;
    if (impl && impl->physicsWorld)
    {
        impl->physicsWorld->SetContactHook(nullptr, nullptr);
    }
}

void DestructionWorld::BindPhysics(PhysicsWorld* physicsWorld)
{
    if (impl->physicsWorld && impl->physicsWorld != physicsWorld)
    {
        impl->physicsWorld->SetContactHook(nullptr, nullptr);
    }
    impl->physicsWorld = physicsWorld;
    if (physicsWorld)
    {
        physicsWorld->SetContactHook(&Impl::OnPhysicsContact, impl.get());
    }
}

void DestructionWorld::Clear(AssetManager* assets)
{
    if (assets != nullptr)
    {
        for (const auto& pair : impl->activeFractures)
        {
            if (!pair.second.atlasMeshKey.empty())
            {
                assets->UnregisterRuntimeMesh(pair.second.atlasMeshKey);
            }
            for (const std::string& key : pair.second.runtimeMeshKeys)
            {
                assets->UnregisterRuntimeMesh(key);
            }
        }
    }
    impl->preparedCache.clear();
    impl->accumulatedDamage.clear();
    impl->activeFractures.clear();
    impl->chunkToSource.clear();
    impl->activeDebris.clear();
    impl->pendingImpacts.clear();
    impl->pendingExplosions.clear();
}

void DestructionWorld::PrepareScene(const Scene& scene, AssetManager& assets)
{
    impl->maxActiveDebris = std::clamp(scene.maxActiveDebris, 1, 4096);
    for (const GameObject& obj : scene.objects)
    {
        if (obj.destructible && obj.destructible->enabled && scene.IsVisible(obj.id))
        {
            impl->EnsurePreparedFracture(obj, assets);
        }
    }
}

void DestructionWorld::QueueImpact(std::uint32_t objectId, const Vector3& worldPoint,
                                   const Vector3& impulse, float radius)
{
    impl->pendingImpacts.push_back({ objectId, worldPoint, impulse, radius, false });
}

void DestructionWorld::QueueExplosion(const Vector3& center, float radius, float impulse)
{
    impl->pendingExplosions.push_back({ center, radius, impulse });
}

void DestructionWorld::QueueFracture(std::uint32_t objectId)
{
    impl->pendingImpacts.push_back({ objectId, Vector3{}, Vector3(0.0f, 0.0f, 0.0f), 0.75f, true });
}

void DestructionWorld::Step(Scene& scene,
                            PhysicsWorld& physicsWorld,
                            AssetManager& assets,
                            float dt,
                            ScriptRunner* runner)
{
    // Expand queued explosions into per-object impacts
    if (!impl->pendingExplosions.empty())
    {
        std::vector<Impl::PendingExplosion> exps;
        exps.swap(impl->pendingExplosions);
        for (const auto& ex : exps)
        {
            const glm::vec3 c(ex.center.x, ex.center.y, ex.center.z);
            const std::size_t objCount = scene.objects.size();
            for (std::size_t i = 0; i < objCount; ++i)
            {
                const GameObject& obj = scene.objects[i];
                if (!scene.IsVisible(obj.id)) continue;
                const bool isDestructible = obj.destructible && obj.destructible->enabled;
                const bool isChunk = (impl->chunkToSource.find(obj.id) != impl->chunkToSource.end());
                if (!isDestructible && !isChunk) continue;

                const glm::vec3 pos(scene.WorldMatrix(obj.id)[3]);
                const glm::vec3 diff = pos - c;
                const float dist = glm::length(diff);
                if (dist <= ex.radius)
                {
                    const glm::vec3 dir = SafeNorm(diff, glm::vec3(0.0f, 1.0f, 0.0f));
                    const float falloff = std::max(0.15f, 1.0f - dist / std::max(0.01f, ex.radius));
                    const Vector3 imp(dir.x * ex.impulse * falloff, dir.y * ex.impulse * falloff, dir.z * ex.impulse * falloff);
                    impl->pendingImpacts.push_back({ obj.id, ex.center, imp, ex.radius, false });
                }
            }
        }
    }

    // Flush all queued impacts atomically on the physics boundary
    if (!impl->pendingImpacts.empty())
    {
        std::vector<Impl::PendingImpact> impacts;
        impacts.swap(impl->pendingImpacts);

        for (const Impl::PendingImpact& imp : impacts)
        {
            if (impl->chunkToSource.find(imp.targetId) != impl->chunkToSource.end())
            {
                impl->ApplySecondaryHitToChunk(imp.targetId, imp.worldPoint, imp.impulse, imp.radius,
                                               scene, physicsWorld, runner);
                continue;
            }

            const GameObject* obj = scene.Find(imp.targetId);
            if (!obj || !obj->destructible || !obj->destructible->enabled || !scene.IsVisible(obj->id))
            {
                continue;
            }
            const DestructibleComponent& ds = *obj->destructible;
            const float mag = imp.impulse.Magnitude();
            if (!imp.forceFracture && mag < ds.impactThreshold)
            {
                continue;
            }
            if (!imp.forceFracture && ds.fractureToughness > 0.0f)
            {
                float& dmg = impl->accumulatedDamage[obj->id];
                dmg += mag;
                if (dmg < ds.fractureToughness) continue;
            }

            const Vector3 hitPt = imp.forceFracture
                ? Vector3(scene.WorldMatrix(obj->id)[3].x, scene.WorldMatrix(obj->id)[3].y, scene.WorldMatrix(obj->id)[3].z)
                : imp.worldPoint;
            impl->ExecuteAtomicFracture(obj->id, hitPt, imp.impulse, imp.radius,
                                        scene, physicsWorld, assets, runner);
        }
    }

    // Update detached debris lifetime, auto-sleep settled rubble, and smooth shrink-out on expiry/budget
    if (dt > 0.0f && !impl->activeDebris.empty())
    {
        const int globalMaxDebris = std::clamp(impl->maxActiveDebris, 1, 4096);

        // Count non-shrinking debris; gracefully start shrinking the oldest excess pieces instead of harsh pop-out
        int nonShrinkingCount = 0;
        for (const auto& rec : impl->activeDebris)
        {
            if (!rec.shrinking) ++nonShrinkingCount;
        }
        if (nonShrinkingCount > globalMaxDebris)
        {
            int excess = nonShrinkingCount - globalMaxDebris;
            for (auto& rec : impl->activeDebris)
            {
                if (excess <= 0) break;
                if (rec.shrinking) continue;
                rec.shrinking = true;
                const float shrinkEnd = rec.ageSeconds + 0.55f;
                rec.maxLifetime = (rec.maxLifetime > 0.0f) ? std::min(rec.maxLifetime, shrinkEnd) : shrinkEnd;
                if (GameObject* obj = scene.Find(rec.chunkObjectId))
                {
                    // Disable physics while shrinking so fading debris never nudges active chunks
                    if (obj->collider) obj->collider->enabled = false;
                    if (obj->rigidBody) obj->rigidBody->enabled = false;
                }
                --excess;
            }
        }

        for (auto it = impl->activeDebris.begin(); it != impl->activeDebris.end();)
        {
            GameObject* obj = scene.Find(it->chunkObjectId);
            if (!obj)
            {
                assets.UnregisterRuntimeMesh(it->runtimeMeshKey);
                impl->chunkToSource.erase(it->chunkObjectId);
                it = impl->activeDebris.erase(it);
                continue;
            }
            const float effScale = std::max(0.0f, Time::EffectiveScale(obj->timeChannel, obj->timeScale));
            const float objDt = dt * effScale;
            it->ageSeconds += objDt;

            // Auto-freeze settled rubble on the ground: 0 Jolt CPU + automatic GPU-driven culling in Renderer
            if (!it->settled && !it->shrinking && it->ageSeconds > 0.8f && effScale > 0.02f &&
                !physicsWorld.IsTimeFrozen(it->chunkObjectId))
            {
                const Vector3 vel = physicsWorld.GetVelocity(it->chunkObjectId);
                if (vel.Magnitude() < 0.14f)
                {
                    it->settleTimer += objDt;
                    if (it->settleTimer >= 0.85f)
                    {
                        it->settled = true;
                        if (obj->rigidBody)
                        {
                            obj->rigidBody->bodyType = BodyType::Static;
                        }
                        physicsWorld.SetBodyMotionType(it->chunkObjectId, BodyType::Static);
                    }
                }
                else
                {
                    it->settleTimer = 0.0f;
                }
            }

            if (it->maxLifetime > 0.0f)
            {
                const float shrinkDur = std::min(0.65f, it->maxLifetime * 0.35f);
                const float shrinkStart = it->maxLifetime - shrinkDur;
                if (it->ageSeconds >= it->maxLifetime)
                {
                    scene.Remove(it->chunkObjectId);
                    assets.UnregisterRuntimeMesh(it->runtimeMeshKey);
                    impl->chunkToSource.erase(it->chunkObjectId);
                    it = impl->activeDebris.erase(it);
                    continue;
                }
                if (it->ageSeconds >= shrinkStart && shrinkDur > 1e-4f)
                {
                    if (!it->shrinking)
                    {
                        it->shrinking = true;
                        if (obj->collider) obj->collider->enabled = false;
                        if (obj->rigidBody) obj->rigidBody->enabled = false;
                    }
                    const float t = std::clamp((it->ageSeconds - shrinkStart) / shrinkDur, 0.0f, 1.0f);
                    const float factor = std::max(0.01f, (1.0f - t) * (1.0f - t));
                    obj->transform.scale = it->baseScale * factor;
                    scene.MarkTransformDirty(it->chunkObjectId);
                }
            }
            ++it;
        }

        // Hard emergency cap (2x budget) only if massive simultaneous blasts overwhelm the shrink queue
        const int hardCap = std::max(globalMaxDebris * 2, globalMaxDebris + 64);
        while (static_cast<int>(impl->activeDebris.size()) > hardCap)
        {
            const Impl::DebrisRecord oldest = impl->activeDebris.front();
            impl->activeDebris.pop_front();
            scene.Remove(oldest.chunkObjectId);
            assets.UnregisterRuntimeMesh(oldest.runtimeMeshKey);
            impl->chunkToSource.erase(oldest.chunkObjectId);
        }
    }
}

bool DestructionWorld::IsFractured(std::uint32_t objectId) const
{
    return impl->activeFractures.find(objectId) != impl->activeFractures.end();
}

std::size_t DestructionWorld::ActiveFractureCount() const
{
    return impl->activeFractures.size();
}

std::size_t DestructionWorld::ActiveDebrisCount() const
{
    return impl->activeDebris.size();
}

void DestructionWorld::SetMaxActiveDebris(int maxDebris)
{
    impl->maxActiveDebris = std::clamp(maxDebris, 1, 4096);
}

int DestructionWorld::GetMaxActiveDebris() const
{
    return impl->maxActiveDebris;
}

std::size_t DestructionWorld::SupportedChunkCount(std::uint32_t sourceObjectId) const
{
    const auto it = impl->activeFractures.find(sourceObjectId);
    if (it == impl->activeFractures.end()) return 0;
    std::size_t count = 0;
    for (bool d : it->second.detached) if (!d) ++count;
    return count;
}

std::size_t DestructionWorld::DetachedChunkCount(std::uint32_t sourceObjectId) const
{
    const auto it = impl->activeFractures.find(sourceObjectId);
    if (it == impl->activeFractures.end()) return 0;
    std::size_t count = 0;
    for (bool d : it->second.detached) if (d) ++count;
    return count;
}

namespace Destruction
{
void Bind(DestructionWorld* world) { g_activeDestructionWorld = world; }
void Unbind() { g_activeDestructionWorld = nullptr; }

void ApplyImpact(std::uint32_t objectId, const Vector3& worldPoint, const Vector3& impulse, float radius)
{
    if (g_activeDestructionWorld) g_activeDestructionWorld->QueueImpact(objectId, worldPoint, impulse, radius);
}

void ApplyExplosion(const Vector3& center, float radius, float impulse)
{
    if (g_activeDestructionWorld) g_activeDestructionWorld->QueueExplosion(center, radius, impulse);
}

void FractureObject(std::uint32_t objectId)
{
    if (g_activeDestructionWorld) g_activeDestructionWorld->QueueFracture(objectId);
}

bool IsFractured(std::uint32_t objectId)
{
    return g_activeDestructionWorld && g_activeDestructionWorld->IsFractured(objectId);
}

std::size_t ActiveDebrisCount()
{
    return g_activeDestructionWorld ? g_activeDestructionWorld->ActiveDebrisCount() : 0u;
}

void SetMaxActiveDebris(int maxDebris)
{
    if (g_activeDestructionWorld) g_activeDestructionWorld->SetMaxActiveDebris(maxDebris);
}

int GetMaxActiveDebris()
{
    return g_activeDestructionWorld ? g_activeDestructionWorld->GetMaxActiveDebris() : 512;
}
} // namespace Destruction
