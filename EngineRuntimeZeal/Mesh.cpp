#include "Mesh.h"

#include <GL/glew.h>
#include <cgltf.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <meshoptimizer.h>

namespace
{
    glm::vec3 ReadVec3Attr(const cgltf_accessor* acc, cgltf_size idx, const glm::vec3& fallback)
    {
        if (!acc || idx >= acc->count)
            return fallback;
        float v[4] = { fallback.x, fallback.y, fallback.z, 0.0f };
        cgltf_accessor_read_float(acc, idx, v, 3);
        return glm::vec3(v[0], v[1], v[2]);
    }

    glm::vec2 ReadVec2Attr(const cgltf_accessor* acc, cgltf_size idx, const glm::vec2& fallback)
    {
        if (!acc || idx >= acc->count)
            return fallback;
        float v[4] = { fallback.x, fallback.y, 0.0f, 0.0f };
        cgltf_accessor_read_float(acc, idx, v, 2);
        return glm::vec2(v[0], v[1]);
    }

    glm::vec4 ReadVec4Attr(const cgltf_accessor* acc, cgltf_size idx, const glm::vec4& fallback)
    {
        if (!acc || idx >= acc->count)
            return fallback;
        float v[4] = { fallback.x, fallback.y, fallback.z, fallback.w };
        cgltf_accessor_read_float(acc, idx, v, 4);
        return glm::vec4(v[0], v[1], v[2], v[3]);
    }
}

void ComputeMeshBounds(MeshAsset& asset)
{
    if (asset.vertices.empty())
    {
        asset.boundsMin = glm::vec3(-0.5f);
        asset.boundsMax = glm::vec3(0.5f);
        asset.boundsCenter = glm::vec3(0.0f);
        asset.boundsRadius = 0.866f;
        return;
    }

    glm::vec3 bMin(std::numeric_limits<float>::max());
    glm::vec3 bMax(std::numeric_limits<float>::lowest());
    for (const MeshVertex& v : asset.vertices)
    {
        bMin = glm::min(bMin, v.position);
        bMax = glm::max(bMax, v.position);
    }

    asset.boundsMin = bMin;
    asset.boundsMax = bMax;
    asset.boundsCenter = (bMin + bMax) * 0.5f;

    float maxDistSq = 0.0f;
    for (const MeshVertex& v : asset.vertices)
    {
        const glm::vec3 d = v.position - asset.boundsCenter;
        maxDistSq = std::max(maxDistSq, glm::dot(d, d));
    }
    asset.boundsRadius = std::max(std::sqrt(maxDistSq), 0.001f);
}

void ComputeMeshTangents(MeshAsset& asset)
{
    if (asset.vertices.empty() || asset.indices.size() < 3)
        return;

    std::vector<glm::vec3> tan1(asset.vertices.size(), glm::vec3(0.0f));
    std::vector<glm::vec3> tan2(asset.vertices.size(), glm::vec3(0.0f));

    const std::function<void(std::uint32_t, std::uint32_t, std::uint32_t)> accumulateTriangle =
        [&](std::uint32_t i0, std::uint32_t i1, std::uint32_t i2)
        {
            if (i0 >= asset.vertices.size() || i1 >= asset.vertices.size() || i2 >= asset.vertices.size())
                return;

            const MeshVertex& v0 = asset.vertices[i0];
            const MeshVertex& v1 = asset.vertices[i1];
            const MeshVertex& v2 = asset.vertices[i2];

            const glm::vec3 e1 = v1.position - v0.position;
            const glm::vec3 e2 = v2.position - v0.position;
            const glm::vec2 d1 = v1.uv - v0.uv;
            const glm::vec2 d2 = v2.uv - v0.uv;

            const float det = d1.x * d2.y - d2.x * d1.y;
            if (std::fabs(det) < 1e-8f)
                return;

            const float invDet = 1.0f / det;
            const glm::vec3 sdir = (e1 * d2.y - e2 * d1.y) * invDet;
            const glm::vec3 tdir = (e2 * d1.x - e1 * d2.x) * invDet;

            tan1[i0] += sdir; tan1[i1] += sdir; tan1[i2] += sdir;
            tan2[i0] += tdir; tan2[i1] += tdir; tan2[i2] += tdir;
        };

    if (!asset.lods.empty())
    {
        for (const SubMesh& sub : asset.lods[0].submeshes)
        {
            for (std::uint32_t i = 0; i + 2 < sub.indexCount; i += 3)
            {
                const std::uint32_t i0 = asset.indices[sub.indexOffset + i] + static_cast<std::uint32_t>(sub.baseVertex);
                const std::uint32_t i1 = asset.indices[sub.indexOffset + i + 1] + static_cast<std::uint32_t>(sub.baseVertex);
                const std::uint32_t i2 = asset.indices[sub.indexOffset + i + 2] + static_cast<std::uint32_t>(sub.baseVertex);
                accumulateTriangle(i0, i1, i2);
            }
        }
    }
    else
    {
        for (std::size_t i = 0; i + 2 < asset.indices.size(); i += 3)
            accumulateTriangle(asset.indices[i], asset.indices[i + 1], asset.indices[i + 2]);
    }

    // Gram-Schmidt orthogonalization + bitangent handedness in tangent.w
    for (std::size_t i = 0; i < asset.vertices.size(); ++i)
    {
        const glm::vec3 n = glm::length(asset.vertices[i].normal) > 1e-6f
            ? glm::normalize(asset.vertices[i].normal)
            : glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 t = tan1[i];
        const glm::vec3 ortho = t - n * glm::dot(n, t);

        if (glm::length(ortho) > 1e-6f)
        {
            const glm::vec3 tangent = glm::normalize(ortho);
            const float handedness = (glm::dot(glm::cross(n, t), tan2[i]) < 0.0f) ? -1.0f : 1.0f;
            asset.vertices[i].tangent = glm::vec4(tangent, handedness);
        }
        else
        {
            const glm::vec3 up = std::fabs(n.y) < 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            asset.vertices[i].tangent = glm::vec4(glm::normalize(glm::cross(up, n)), 1.0f);
        }
    }
}

MeshAsset BuildMeshAssetFromVertices(const std::vector<Vertex>& objVertices, const std::string& name)
{
    MeshAsset asset;
    asset.vertices.reserve(objVertices.size());
    asset.indices.reserve(objVertices.size());

    for (std::size_t i = 0; i < objVertices.size(); ++i)
    {
        MeshVertex mv;
        mv.position = objVertices[i].position;
        mv.uv = objVertices[i].uv;
        mv.normal = objVertices[i].normal;
        asset.vertices.push_back(mv);
        asset.indices.push_back(static_cast<std::uint32_t>(i));
    }

    asset.materialNames.push_back(name.empty() ? "Default" : name);

    SubMesh sub;
    sub.indexOffset = 0;
    sub.indexCount = static_cast<std::uint32_t>(asset.indices.size());
    sub.baseVertex = 0;
    sub.materialSlot = 0;
    sub.name = asset.materialNames[0];

    MeshLod lod0;
    lod0.submeshes.push_back(std::move(sub));
    lod0.screenSizeThreshold = 0.0f;
    asset.lods.push_back(std::move(lod0));

    ComputeMeshTangents(asset);
    ComputeMeshBounds(asset);
    return asset;
}

MeshAsset LoadGltfMeshAsset(const std::filesystem::path& path)
{
    cgltf_options options{};
    cgltf_data* data = nullptr;
    const std::string pathStr = path.string();

    if (cgltf_parse_file(&options, pathStr.c_str(), &data) != cgltf_result_success)
        throw std::runtime_error("Failed to parse glTF mesh: " + pathStr);

    struct Guard { cgltf_data* ptr; ~Guard() { if (ptr) cgltf_free(ptr); } } guard{ data };

    if (cgltf_load_buffers(&options, data, pathStr.c_str()) != cgltf_result_success)
        throw std::runtime_error("Failed to load glTF buffers: " + pathStr);

    MeshAsset asset;
    MeshLod lod0;
    bool missingTangents = false;

    std::unordered_map<const cgltf_material*, std::uint32_t> materialSlots;
    const std::function<std::uint32_t(const cgltf_material*)> resolveMaterialSlot =
        [&](const cgltf_material* mat) -> std::uint32_t
        {
            const std::unordered_map<const cgltf_material*, std::uint32_t>::const_iterator it = materialSlots.find(mat);
            if (it != materialSlots.end())
                return it->second;
            const std::uint32_t slot = static_cast<std::uint32_t>(asset.materialNames.size());
            std::string matName = (mat && mat->name && mat->name[0] != '\0')
                ? std::string(mat->name)
                : ("Material_" + std::to_string(slot));
            asset.materialNames.push_back(std::move(matName));
            materialSlots.emplace(mat, slot);
            return slot;
        };

    const std::function<void(const cgltf_mesh*, const glm::mat4&)> appendMesh =
        [&](const cgltf_mesh* mesh, const glm::mat4& worldTransform)
        {
            if (!mesh)
                return;

            const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(worldTransform)));

            for (cgltf_size p = 0; p < mesh->primitives_count; ++p)
            {
                const cgltf_primitive& prim = mesh->primitives[p];
                if (prim.type != cgltf_primitive_type_triangles)
                    continue;

                const cgltf_accessor* posAcc = nullptr;
                const cgltf_accessor* normAcc = nullptr;
                const cgltf_accessor* uvAcc = nullptr;
                const cgltf_accessor* tanAcc = nullptr;

                for (cgltf_size a = 0; a < prim.attributes_count; ++a)
                {
                    const cgltf_attribute& attr = prim.attributes[a];
                    if (attr.type == cgltf_attribute_type_position) posAcc = attr.data;
                    else if (attr.type == cgltf_attribute_type_normal) normAcc = attr.data;
                    else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) uvAcc = attr.data;
                    else if (attr.type == cgltf_attribute_type_tangent) tanAcc = attr.data;
                }

                if (!posAcc || posAcc->count == 0)
                    continue;
                if (!tanAcc)
                    missingTangents = true;

                const std::int32_t baseVertex = static_cast<std::int32_t>(asset.vertices.size());
                const std::uint32_t indexOffset = static_cast<std::uint32_t>(asset.indices.size());

                for (cgltf_size i = 0; i < posAcc->count; ++i)
                {
                    MeshVertex v;
                    const glm::vec3 localPos = ReadVec3Attr(posAcc, i, glm::vec3(0.0f));
                    const glm::vec3 localNorm = ReadVec3Attr(normAcc, i, glm::vec3(0.0f, 1.0f, 0.0f));
                    const glm::vec4 localTan = ReadVec4Attr(tanAcc, i, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));

                    v.position = glm::vec3(worldTransform * glm::vec4(localPos, 1.0f));
                    v.normal = glm::normalize(normalMatrix * localNorm);
                    v.uv = ReadVec2Attr(uvAcc, i, glm::vec2(0.0f));
                    const glm::vec3 worldTan = glm::mat3(worldTransform) * glm::vec3(localTan);
                    v.tangent = glm::vec4(glm::length(worldTan) > 1e-6f ? glm::normalize(worldTan) : glm::vec3(1.0f, 0.0f, 0.0f), localTan.w);
                    asset.vertices.push_back(v);
                }

                if (prim.indices && prim.indices->count > 0)
                {
                    for (cgltf_size i = 0; i < prim.indices->count; ++i)
                        asset.indices.push_back(static_cast<std::uint32_t>(cgltf_accessor_read_index(prim.indices, i)));
                }
                else
                {
                    for (cgltf_size i = 0; i < posAcc->count; ++i)
                        asset.indices.push_back(static_cast<std::uint32_t>(i));
                }

                SubMesh sub;
                sub.indexOffset = indexOffset;
                sub.indexCount = static_cast<std::uint32_t>(asset.indices.size()) - indexOffset;
                sub.baseVertex = baseVertex;
                sub.materialSlot = resolveMaterialSlot(prim.material);
                sub.name = (mesh->name && mesh->name[0] != '\0') ? std::string(mesh->name) : asset.materialNames[sub.materialSlot];
                if (sub.indexCount > 0)
                    lod0.submeshes.push_back(std::move(sub));
            }
        };

    // Walk scene nodes first so static multi-part glTF models keep their hierarchy transforms
    bool foundMeshNodes = false;
    for (cgltf_size i = 0; i < data->nodes_count; ++i)
    {
        const cgltf_node* node = &data->nodes[i];
        if (!node->mesh)
            continue;
        foundMeshNodes = true;
        cgltf_float worldMat[16]{};
        cgltf_node_transform_world(node, worldMat);
        appendMesh(node->mesh, glm::make_mat4(worldMat));
    }

    if (!foundMeshNodes)
    {
        for (cgltf_size i = 0; i < data->meshes_count; ++i)
            appendMesh(&data->meshes[i], glm::mat4(1.0f));
    }

    if (asset.vertices.empty() || lod0.submeshes.empty())
        throw std::runtime_error("glTF file contains no valid triangles: " + pathStr);

    asset.lods.push_back(std::move(lod0));
    if (missingTangents)
        ComputeMeshTangents(asset);
    ComputeMeshBounds(asset);
    return asset;



}

void GenerateMeshLods(MeshAsset& asset, std::uint32_t minTrianglesForLod)
{
    if (asset.lods.empty() || asset.vertices.empty() || asset.indices.empty())
        return;

    const MeshLod& lod0 = asset.lods[0];
    std::uint32_t totalTris = 0;
    for (const SubMesh& sub : lod0.submeshes)
        totalTris += sub.indexCount / 3;

    // Optimize LOD0 index order for GPU post-transform vertex cache
    for (const SubMesh& sub : lod0.submeshes)
    {
        if (sub.indexCount < 3)
            continue;
        const std::size_t subVertCount = asset.vertices.size() - static_cast<std::size_t>(sub.baseVertex);
        meshopt_optimizeVertexCache(
            asset.indices.data() + sub.indexOffset,
            asset.indices.data() + sub.indexOffset,
            sub.indexCount,
            subVertCount);
    }

    if (totalTris < minTrianglesForLod)
        return;

    // Keep only LOD0 before regenerating lower LODs
    asset.lods.resize(1);
    asset.lods[0].screenSizeThreshold = 1.0f;

    struct LodSpec { float ratio; float maxError; float screenThreshold; };
    const LodSpec specs[2] = {
        { 0.50f, 0.02f, 0.35f }, // LOD1: ~50% triangles when object < 35% of screen height
        { 0.25f, 0.05f, 0.15f }  // LOD2: ~25% triangles when object < 15% of screen height
    };

    for (const LodSpec& spec : specs)
    {
        MeshLod newLod;
        newLod.screenSizeThreshold = spec.screenThreshold;
        bool reducedAny = false;

        for (const SubMesh& src : asset.lods[0].submeshes)
        {
            if (src.indexCount < 12)
            {
                newLod.submeshes.push_back(src);
                continue;
            }

            const std::size_t subVertCount = asset.vertices.size() - static_cast<std::size_t>(src.baseVertex);
            const std::size_t targetIndexCount = std::max<std::size_t>(
                12,
                (static_cast<std::size_t>(static_cast<float>(src.indexCount) * spec.ratio) / 3) * 3);

            std::vector<std::uint32_t> simplified(src.indexCount);
            float resultError = 0.0f;
            const std::size_t simplifiedCount = meshopt_simplify(
                simplified.data(),
                asset.indices.data() + src.indexOffset,
                src.indexCount,
                &asset.vertices[static_cast<std::size_t>(src.baseVertex)].position.x,
                subVertCount,
                sizeof(MeshVertex),
                targetIndexCount,
                spec.maxError,
                0,
                &resultError);

            if (simplifiedCount >= 3 && simplifiedCount < src.indexCount)
            {
                reducedAny = true;
                simplified.resize(simplifiedCount);
                meshopt_optimizeVertexCache(simplified.data(), simplified.data(), simplifiedCount, subVertCount);

                SubMesh dst = src;
                dst.indexOffset = static_cast<std::uint32_t>(asset.indices.size());
                dst.indexCount = static_cast<std::uint32_t>(simplifiedCount);
                asset.indices.insert(asset.indices.end(), simplified.begin(), simplified.end());
                newLod.submeshes.push_back(std::move(dst));
            }
            else
            {
                newLod.submeshes.push_back(src);
            }
        }

        if (reducedAny)
            asset.lods.push_back(std::move(newLod));
    }
}

LodSelection SelectLodForCamera(const std::vector<MeshLod>& lods,
    const glm::vec3& worldCenter,
    float worldRadius,
    const glm::vec3& cameraPos,
    float cameraFovDegrees)
{
    LodSelection result;
    if (lods.size() <= 1)
        return result;

    const float dist = std::max(glm::length(worldCenter - cameraPos), 0.001f);
    const float halfTan = std::tan(glm::radians(std::clamp(cameraFovDegrees, 1.0f, 175.0f)) * 0.5f);
    const float screenFraction = worldRadius / std::max(dist * halfTan, 0.0001f);

    // Pick lowest-detail LOD whose threshold is still >= screenFraction
    std::size_t chosen = 0;
    for (std::size_t i = 1; i < lods.size(); ++i)
    {
        if (screenFraction < lods[i].screenSizeThreshold)
            chosen = i;
    }

    result.primaryLod = chosen;
    result.secondaryLod = chosen;
    result.blend = 0.0f;

    // Smooth dither cross-fade band around the threshold to eliminate pop-in
    if (chosen + 1 < lods.size())
    {
        const float threshold = lods[chosen + 1].screenSizeThreshold;
        const float band = threshold * 0.18f;
        if (screenFraction < threshold + band && band > 1e-5f)
        {
            result.secondaryLod = chosen + 1;
            result.blend = std::clamp((threshold + band - screenFraction) / band, 0.0f, 1.0f);
        }
    }
    return result;
}



// GpuMesh (OpenGL 4.6 DSA)

GpuMesh::~GpuMesh()
{
    Reset();
}

GpuMesh::GpuMesh(GpuMesh&& other) noexcept
    : vao(std::exchange(other.vao, 0))
    , vbo(std::move(other.vbo))
    , ebo(std::move(other.ebo))
    , lods(std::move(other.lods))
    , materialNames(std::move(other.materialNames))
    , vertexCount(std::exchange(other.vertexCount, 0))
    , dynamic(std::exchange(other.dynamic, false))
    , boundsMin(other.boundsMin)
    , boundsMax(other.boundsMax)
    , boundsCenter(other.boundsCenter)
    , boundsRadius(other.boundsRadius)
{
}

GpuMesh& GpuMesh::operator=(GpuMesh&& other) noexcept
{
    if (this != &other)
    {
        Reset();
        vao = std::exchange(other.vao, 0);
        vbo = std::move(other.vbo);
        ebo = std::move(other.ebo);
        lods = std::move(other.lods);
        materialNames = std::move(other.materialNames);
        vertexCount = std::exchange(other.vertexCount, 0);
        dynamic = std::exchange(other.dynamic, false);
        boundsMin = other.boundsMin;
        boundsMax = other.boundsMax;
        boundsCenter = other.boundsCenter;
        boundsRadius = other.boundsRadius;
    }
    return *this;
}

void GpuMesh::Upload(const MeshAsset& asset, bool isDynamic)
{
    Reset();
    if (asset.vertices.empty() || asset.indices.empty() || asset.lods.empty())
        return;

    dynamic = isDynamic;
    vertexCount = asset.vertices.size();
    lods = asset.lods;
    materialNames = asset.materialNames;
    boundsMin = asset.boundsMin;
    boundsMax = asset.boundsMax;
    boundsCenter = asset.boundsCenter;
    boundsRadius = asset.boundsRadius;

    const Zeal::RHI::BufferUsage vboUsage = dynamic ? Zeal::RHI::BufferUsage::Dynamic : Zeal::RHI::BufferUsage::Static;
    vbo.Create(asset.vertices.size() * sizeof(MeshVertex), asset.vertices.data(), vboUsage);
    ebo.Create(asset.indices.size() * sizeof(std::uint32_t), asset.indices.data(), Zeal::RHI::BufferUsage::Static);

    glCreateVertexArrays(1, &vao);
    glVertexArrayVertexBuffer(vao, 0, vbo.Handle(), 0, sizeof(MeshVertex));
    glVertexArrayElementBuffer(vao, ebo.Handle());

    // location 0: position (vec3)
    glEnableVertexArrayAttrib(vao, 0);
    glVertexArrayAttribFormat(vao, 0, 3, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(MeshVertex, position)));
    glVertexArrayAttribBinding(vao, 0, 0);

    // location 1: uv (vec2)
    glEnableVertexArrayAttrib(vao, 1);
    glVertexArrayAttribFormat(vao, 1, 2, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(MeshVertex, uv)));
    glVertexArrayAttribBinding(vao, 1, 0);

    // location 2: normal (vec3)
    glEnableVertexArrayAttrib(vao, 2);
    glVertexArrayAttribFormat(vao, 2, 3, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(MeshVertex, normal)));
    glVertexArrayAttribBinding(vao, 2, 0);

    // location 3: tangent (vec4: xyz = tangent, w = bitangent sign)
    glEnableVertexArrayAttrib(vao, 3);
    glVertexArrayAttribFormat(vao, 3, 4, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(MeshVertex, tangent)));
    glVertexArrayAttribBinding(vao, 3, 0);
}

void GpuMesh::UpdateVertices(const MeshVertex* data, std::size_t count, std::size_t offsetVertices) const
{
    if (!Valid() || !dynamic || !data || count == 0 || offsetVertices + count > vertexCount)
        return;
    vbo.Update(offsetVertices * sizeof(MeshVertex), count * sizeof(MeshVertex), data);
}

void GpuMesh::DrawSubMesh(std::size_t lodIndex, std::size_t subMeshIndex) const
{
    if (!Valid() || lodIndex >= lods.size())
        return;
    const MeshLod& lod = lods[lodIndex];
    if (subMeshIndex >= lod.submeshes.size())
        return;

    const SubMesh& sub = lod.submeshes[subMeshIndex];
    if (sub.indexCount == 0)
        return;

    glBindVertexArray(vao);
    void* indexByteOffset = reinterpret_cast<void*>(static_cast<std::uintptr_t>(sub.indexOffset) * sizeof(std::uint32_t));
    glDrawElementsBaseVertex(GL_TRIANGLES, static_cast<GLsizei>(sub.indexCount), GL_UNSIGNED_INT, indexByteOffset, sub.baseVertex);
    glBindVertexArray(0);
}

void GpuMesh::DrawLod(std::size_t lodIndex) const
{
    if (!Valid() || lodIndex >= lods.size())
        return;
    const MeshLod& lod = lods[lodIndex];
    glBindVertexArray(vao);
    for (const SubMesh& sub : lod.submeshes)
    {
        if (sub.indexCount == 0)
            continue;
        void* indexByteOffset = reinterpret_cast<void*>(static_cast<std::uintptr_t>(sub.indexOffset) * sizeof(std::uint32_t));
        glDrawElementsBaseVertex(GL_TRIANGLES, static_cast<GLsizei>(sub.indexCount), GL_UNSIGNED_INT, indexByteOffset, sub.baseVertex);
    }
    glBindVertexArray(0);
}

void GpuMesh::Reset()
{
    if (vao != 0)
    {
        glDeleteVertexArrays(1, &vao);
        vao = 0;
    }
    vbo.Reset();
    ebo.Reset();
    lods.clear();
    materialNames.clear();
    vertexCount = 0;
    dynamic = false;
}