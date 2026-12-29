#include "ZealConstants.h"
#include "Animation.h"
#include "Assets.h"
#include "Material.h"
#include "Scene.h"
#include "ScriptRunner.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <gtc/matrix_transform.hpp>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include "AnimationImport.inl"
#include "AnimationStudio.h"

namespace {

float WrapOrClampTime(float timeSeconds, float duration, bool loop)
{
    if (duration <= 0.0f)
    {
        return 0.0f;
    }
    if (!loop)
    {
        return std::clamp(timeSeconds, 0.0f, duration);
    }
    float wrapped = std::fmod(timeSeconds, duration);
    if (wrapped < 0.0f)
    {
        wrapped += duration;
    }
    return wrapped;
}

glm::vec3 SampleVec3Track(const std::vector<Vec3Key>& keys, float t, const glm::vec3& fallback)
{
    if (keys.empty()) return fallback;
    if (keys.size() == 1 || t <= keys.front().time) return keys.front().value;
    if (t >= keys.back().time) return keys.back().value;

    // Binary search for the keyframe segment containing timestamp t.
    std::size_t low = 0;
    std::size_t high = keys.size() - 1;
    while (low + 1 < high)
    {
        const std::size_t mid = (low + high) / 2;
        if (keys[mid].time <= t) low = mid;
        else high = mid;
    }

    const float span = keys[high].time - keys[low].time;
    const float factor = (span > ZealConstants::Animation::MinKeySpan) ? std::clamp((t - keys[low].time) / span, 0.0f, 1.0f) : 0.0f;
    if (keys[low].mode == TrackInterpolation::Step) return keys[low].value;
    if (keys[low].mode == TrackInterpolation::Cubic)
        return InterpolateCubic(keys[low].value, keys[low].outgoing, keys[high].value, keys[high].incoming, factor, span);
    return glm::mix(keys[low].value, keys[high].value, factor);
}

glm::quat SampleQuatTrack(const std::vector<QuatKey>& keys, float t, const glm::quat& fallback)
{
    if (keys.empty()) return fallback;
    if (keys.size() == 1 || t <= keys.front().time) return glm::normalize(keys.front().value);
    if (t >= keys.back().time) return glm::normalize(keys.back().value);

    std::size_t low = 0;
    std::size_t high = keys.size() - 1;
    while (low + 1 < high)
    {
        const std::size_t mid = (low + high) / 2;
        if (keys[mid].time <= t) low = mid;
        else high = mid;
    }

    const float span = keys[high].time - keys[low].time;
    const float factor = (span > ZealConstants::Animation::MinKeySpan) ? std::clamp((t - keys[low].time) / span, 0.0f, 1.0f) : 0.0f;
    if (keys[low].mode == TrackInterpolation::Step) return keys[low].value;
    if (keys[low].mode == TrackInterpolation::Cubic)
        return glm::normalize(InterpolateCubic(keys[low].value, keys[low].outgoing, keys[high].value,
                                               keys[high].incoming, factor, span));
    return glm::normalize(glm::slerp(keys[low].value, keys[high].value, factor));
}

glm::mat4 ComposeTRS(const BonePose& pose)
{
    return glm::translate(glm::mat4(1.0f), pose.position)
         * glm::mat4_cast(glm::normalize(pose.rotation))
         * glm::scale(glm::mat4(1.0f), pose.scale);
}

void ResolveGlobalTransform(std::size_t index,
                            const SkeletonAsset& skeleton,
                            const std::vector<BonePose>& localPoses,
                            std::vector<glm::mat4>& globals,
                            std::vector<bool>& resolved)
{
    if (resolved[index])
    {
        return;
    }

    const glm::mat4 local = skeleton.bones[index].parentSpace * ComposeTRS(localPoses[index]);
    const int parent = skeleton.bones[index].parentIndex;
    if (parent >= 0 && static_cast<std::size_t>(parent) < skeleton.bones.size() && static_cast<std::size_t>(parent) != index)
    {
        ResolveGlobalTransform(static_cast<std::size_t>(parent), skeleton, localPoses, globals, resolved);
        globals[index] = globals[static_cast<std::size_t>(parent)] * local;
    }
    else
    {
        globals[index] = local;
    }
    resolved[index] = true;
}

std::string SanitizeFileStem(const std::string& raw, const std::string& fallback)
{
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw)
    {
        if (std::isalnum(c) || c == '_' || c == '-')
        {
            out.push_back(static_cast<char>(c));
        }
        else if (c == ' ' || c == '.')
        {
            out.push_back('_');
        }
    }
    return out.empty() ? fallback : out;
}

std::string NormalizeAssetKey(const std::filesystem::path& filePath, const std::filesystem::path& assetRoot)
{
    std::error_code ec;
    if (!assetRoot.empty())
    {
        const std::filesystem::path rel = std::filesystem::relative(filePath, assetRoot, ec);
        if (!ec && !rel.empty())
        {
            const std::string relStr = rel.generic_u8string();
            if (relStr.rfind("..", 0) != 0)
            {
                return relStr;
            }
        }
    }
    return filePath.generic_u8string();
}

std::string ResolveExternalTextureUri(const cgltf_texture_view& view, const std::filesystem::path& gltfDir)
{
    if (view.texture == nullptr || view.texture->image == nullptr)
    {
        return {};
    }
    const cgltf_image* img = view.texture->image;
    if (img->uri == nullptr || img->uri[0] == '\0')
    {
        return {};
    }
    const std::string uri(img->uri);
    if (uri.rfind("data:", 0) == 0)
    {
        return {};
    }
    const std::filesystem::path resolved = (gltfDir / std::filesystem::u8path(uri)).lexically_normal();
    return resolved.generic_u8string();
}

std::string DetectImageExtension(const cgltf_image* image, const std::uint8_t* bytes, std::size_t size)
{
    if (image != nullptr && image->mime_type != nullptr)
    {
        const std::string mime(image->mime_type);
        if (mime.find("png") != std::string::npos) return ".png";
        if (mime.find("jpeg") != std::string::npos || mime.find("jpg") != std::string::npos) return ".jpg";
        if (mime.find("webp") != std::string::npos) return ".webp";
        if (mime.find("ktx2") != std::string::npos) return ".ktx2";
    }
    if (bytes != nullptr && size >= 4)
    {
        if (bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') return ".png";
        if (bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF) return ".jpg";
        if (size >= 12 && bytes[0] == 0xAB && bytes[1] == 'K' && bytes[2] == 'T' && bytes[3] == 'X') return ".ktx2";
    }
    if (image != nullptr && image->uri != nullptr)
    {
        const std::string uri(image->uri);
        if (uri.rfind("data:", 0) != 0)
        {
            const std::string ext = std::filesystem::u8path(uri).extension().u8string();
            if (!ext.empty()) return ext;
        }
    }
    return ".png";
}

bool DecodeBase64DataUri(const std::string& uri, std::vector<std::uint8_t>& outBytes, std::string& outExt)
{
    const std::size_t comma = uri.find(',');
    if (comma == std::string::npos) return false;
    const std::string header = uri.substr(0, comma);
    if (header.find(";base64") == std::string::npos) return false;
    if (header.find("image/jpeg") != std::string::npos || header.find("image/jpg") != std::string::npos) outExt = ".jpg";
    else if (header.find("image/webp") != std::string::npos) outExt = ".webp";
    else if (header.find("image/ktx2") != std::string::npos) outExt = ".ktx2";
    else outExt = ".png";

    static const std::string kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::uint8_t table[256];
    std::fill(std::begin(table), std::end(table), static_cast<std::uint8_t>(255));
    for (std::size_t i = 0; i < kAlphabet.size(); ++i)
    {
        table[static_cast<unsigned char>(kAlphabet[i])] = static_cast<std::uint8_t>(i);
    }

    outBytes.clear();
    outBytes.reserve((uri.size() - comma) * 3 / 4);
    int val = 0;
    int valb = -8;
    for (std::size_t i = comma + 1; i < uri.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(uri[i]);
        if (c == '=') break;
        const std::uint8_t d = table[c];
        if (d == 255) continue;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0)
        {
            outBytes.push_back(static_cast<std::uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return !outBytes.empty();
}

SkinnedEmbeddedMaterial ParseEmbeddedMaterial(const cgltf_material* mat,
                                              std::uint32_t slot,
                                              const std::filesystem::path& gltfDir)
{
    SkinnedEmbeddedMaterial out;
    out.name = (mat != nullptr && mat->name != nullptr && mat->name[0] != '\0')
        ? std::string(mat->name)
        : ("Material_" + std::to_string(slot));
    if (mat == nullptr)
    {
        return out;
    }

    out.doubleSided = (mat->double_sided != 0);
    out.alphaCutoff = std::clamp(mat->alpha_cutoff, 0.0f, 1.0f);
    out.alphaCutout = (mat->alpha_mode == cgltf_alpha_mode_mask);
    out.transparent = (mat->alpha_mode == cgltf_alpha_mode_blend);

    if (mat->has_pbr_metallic_roughness)
    {
        const cgltf_pbr_metallic_roughness& pbr = mat->pbr_metallic_roughness;
        out.albedoColor = glm::vec4(
            pbr.base_color_factor[0],
            pbr.base_color_factor[1],
            pbr.base_color_factor[2],
            pbr.base_color_factor[3]);
        out.metallic = std::clamp(pbr.metallic_factor, 0.0f, 1.0f);
        out.roughness = std::clamp(pbr.roughness_factor, 0.04f, 1.0f);
        out.albedoTextureUri = ResolveExternalTextureUri(pbr.base_color_texture, gltfDir);
        out.metallicRoughnessTextureUri = ResolveExternalTextureUri(pbr.metallic_roughness_texture, gltfDir);
    }

    out.normalTextureUri = ResolveExternalTextureUri(mat->normal_texture, gltfDir);
    out.occlusionTextureUri = ResolveExternalTextureUri(mat->occlusion_texture, gltfDir);
    out.emissiveTextureUri = ResolveExternalTextureUri(mat->emissive_texture, gltfDir);

    out.emissiveColor = glm::vec3(mat->emissive_factor[0], mat->emissive_factor[1], mat->emissive_factor[2]);
    const float maxEmissive = std::max({ out.emissiveColor.r, out.emissiveColor.g, out.emissiveColor.b });
    if (maxEmissive > 1e-4f || !out.emissiveTextureUri.empty())
    {
        out.emissiveIntensity = mat->has_emissive_strength
            ? std::max(0.0f, mat->emissive_strength.emissive_strength)
            : 1.0f;
        if (maxEmissive <= 1e-4f)
        {
            out.emissiveColor = glm::vec3(1.0f);
        }
    }
    return out;
}

void ComputeSkinnedTangents(std::vector<SkinnedVertex>& vertices,
                            const std::vector<std::uint32_t>& indices,
                            const std::vector<bool>& hasExplicitTangent)
{
    if (vertices.empty() || indices.size() < 3) return;
    std::vector<glm::vec3> tan1(vertices.size(), glm::vec3(0.0f));
    std::vector<glm::vec3> tan2(vertices.size(), glm::vec3(0.0f));

    for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const std::uint32_t i0 = indices[i];
        const std::uint32_t i1 = indices[i + 1];
        const std::uint32_t i2 = indices[i + 2];
        if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size()) continue;

        const glm::vec3& p0 = vertices[i0].position;
        const glm::vec3& p1 = vertices[i1].position;
        const glm::vec3& p2 = vertices[i2].position;
        const glm::vec2& w0 = vertices[i0].uv;
        const glm::vec2& w1 = vertices[i1].uv;
        const glm::vec2& w2 = vertices[i2].uv;

        const glm::vec3 e1 = p1 - p0;
        const glm::vec3 e2 = p2 - p0;
        const float du1 = w1.x - w0.x;
        const float dv1 = w1.y - w0.y;
        const float du2 = w2.x - w0.x;
        const float dv2 = w2.y - w0.y;

        const float det = du1 * dv2 - du2 * dv1;
        if (std::fabs(det) < 1e-8f) continue;
        const float invDet = 1.0f / det;

        const glm::vec3 sdir = (e1 * dv2 - e2 * dv1) * invDet;
        const glm::vec3 tdir = (e2 * du1 - e1 * du2) * invDet;
        tan1[i0] += sdir; tan1[i1] += sdir; tan1[i2] += sdir;
        tan2[i0] += tdir; tan2[i1] += tdir; tan2[i2] += tdir;
    }

    for (std::size_t i = 0; i < vertices.size(); ++i)
    {
        if (i < hasExplicitTangent.size() && hasExplicitTangent[i]) continue;
        const glm::vec3 n = (glm::dot(vertices[i].normal, vertices[i].normal) > 1e-8f)
            ? glm::normalize(vertices[i].normal)
            : glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 t = tan1[i] - n * glm::dot(n, tan1[i]);
        if (glm::dot(t, t) > 1e-8f)
        {
            const glm::vec3 ortho = glm::normalize(t);
            const float w = (glm::dot(glm::cross(n, ortho), tan2[i]) < 0.0f) ? -1.0f : 1.0f;
            vertices[i].tangent = glm::vec4(ortho, w);
        }
        else
        {
            const glm::vec3 fallbackAxis = (std::fabs(n.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            vertices[i].tangent = glm::vec4(glm::normalize(glm::cross(fallbackAxis, n)), 1.0f);
        }
    }
}

} // namespace

int SkeletonAsset::FindBoneIndex(const char* name) const
{
    if (name == nullptr) return -1;
    for (std::size_t i = 0; i < bones.size(); i++)
    {
        if (bones[i].name == name)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int SkinnedModelAsset::FindClipIndex(const char* name) const
{
    if (name == nullptr) return -1;
    for (std::size_t i = 0; i < clips.size(); i++)
    {
        if (clips[i].name == name)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

SkinnedModelAsset LoadGltfSkinnedAsset(const std::filesystem::path& path)
{
    const std::string pathStr = path.string();
    cgltf_options options{};
    cgltf_data* data = nullptr;

    if (cgltf_parse_file(&options, pathStr.c_str(), &data) != cgltf_result_success || data == nullptr)
    {
        throw std::runtime_error("Failed to parse glTF file: " + pathStr);
    }

    struct CgltfGuard
    {
        cgltf_data* ptr = nullptr;
        ~CgltfGuard() { if (ptr != nullptr) cgltf_free(ptr); }
    } guard{ data };

    if (cgltf_load_buffers(&options, data, pathStr.c_str()) != cgltf_result_success)
    {
        throw std::runtime_error("Failed to load glTF buffers: " + pathStr);
    }

    if (cgltf_validate(data) != cgltf_result_success) throw std::runtime_error("Invalid glTF: " + pathStr);
    if (data->skins_count > 1) throw std::runtime_error("Expected one skeleton per character: " + pathStr);
    SkinnedModelAsset asset;
    std::vector<size_t> firstShapes(data->meshes_count);

    // 1. Load skeleton from the first skin (if present).
    std::unordered_map<const cgltf_node*, int> nodeToBoneIndex;
    if (data->skins_count > 0)
    {
        const cgltf_skin& skin = data->skins[0];
        const std::size_t jointCount = skin.joints_count;
        asset.skeleton.bones.resize(jointCount);

        for (std::size_t i = 0; i < jointCount; i++)
        {
            const cgltf_node* jointNode = skin.joints[i];
            nodeToBoneIndex[jointNode] = static_cast<int>(i);

            Bone& bone = asset.skeleton.bones[i];
            bone.name = (jointNode->name != nullptr) ? jointNode->name : ("Bone_" + std::to_string(i));

            if (jointNode->has_translation)
            {
                bone.bindPosition = glm::vec3(jointNode->translation[0], jointNode->translation[1], jointNode->translation[2]);
            }
            if (jointNode->has_rotation)
            {
                // glTF stores quaternions as (x, y, z, w); glm::quat constructor takes (w, x, y, z).
                bone.bindRotation = glm::normalize(glm::quat(
                    jointNode->rotation[3], jointNode->rotation[0], jointNode->rotation[1], jointNode->rotation[2]));
            }
            if (jointNode->has_scale)
            {
                bone.bindScale = glm::vec3(jointNode->scale[0], jointNode->scale[1], jointNode->scale[2]);
            }

            if (skin.inverse_bind_matrices != nullptr && i < skin.inverse_bind_matrices->count)
            {
                cgltf_float mat[16]{};
                if (cgltf_accessor_read_float(skin.inverse_bind_matrices, i, mat, 16))
                {
                    bone.inverseBindMatrix = glm::make_mat4(mat);
                }
            }
        }

        // Resolve parent bone indices within the skeleton.
        for (std::size_t i = 0; i < jointCount; i++)
        {
            const cgltf_node* parentNode = skin.joints[i]->parent;
            while (parentNode != nullptr)
            {
                const auto it = nodeToBoneIndex.find(parentNode);
                if (it != nodeToBoneIndex.end())
                {
                    asset.skeleton.bones[i].parentIndex = it->second;
                    break;
                }
                float local[16];
                cgltf_node_transform_local(parentNode, local);
                Bone& bone = asset.skeleton.bones[i];
                bone.parentSpace = glm::make_mat4(local) * bone.parentSpace;
                parentNode = parentNode->parent;
            }
        }
    }

    // 2. Load mesh vertices, indices, submeshes & material slots (supports integer JOINTS_0 + WEIGHTS_0 + TANGENT).
    glm::vec3 minB(std::numeric_limits<float>::max());
    glm::vec3 maxB(std::numeric_limits<float>::lowest());

    const std::filesystem::path gltfDir = path.parent_path();
    std::unordered_map<const cgltf_material*, std::uint32_t> materialSlots;
    auto resolveMaterialSlot = [&](const cgltf_material* mat) -> std::uint32_t {
        const auto it = materialSlots.find(mat);
        if (it != materialSlots.end())
        {
            return it->second;
        }
        const std::uint32_t slot = static_cast<std::uint32_t>(asset.materialNames.size());
        SkinnedEmbeddedMaterial embedded = ParseEmbeddedMaterial(mat, slot, gltfDir);
        asset.materialNames.push_back(embedded.name);
        asset.embeddedMaterials.push_back(std::move(embedded));
        materialSlots.emplace(mat, slot);
        return slot;
    };

    std::vector<bool> hasExplicitTangent;

    for (std::size_t m = 0; m < data->meshes_count; m++)
    {
        const cgltf_mesh& mesh = data->meshes[m];
        firstShapes[m] = asset.shapeNames.size();
        const cgltf_node* meshNode = nullptr;
        for (size_t n = 0; n < data->nodes_count; ++n)
            if (data->nodes[n].mesh == &mesh) { meshNode = &data->nodes[n]; break; }
        ReadShapes(asset, mesh, meshNode);
        for (std::size_t p = 0; p < mesh.primitives_count; p++)
        {
            const cgltf_primitive& prim = mesh.primitives[p];
            if (prim.type != cgltf_primitive_type_triangles) continue;

            const cgltf_accessor* posAcc = nullptr;
            const cgltf_accessor* normAcc = nullptr;
            const cgltf_accessor* uvAcc = nullptr;
            const cgltf_accessor* tanAcc = nullptr;
            const cgltf_accessor* jointsAcc = nullptr;
            const cgltf_accessor* tangentAcc = nullptr;
            const cgltf_accessor* weightsAcc = nullptr;

            for (std::size_t a = 0; a < prim.attributes_count; a++)
            {
                const cgltf_attribute& attr = prim.attributes[a];
                if (attr.type == cgltf_attribute_type_joints && attr.index != 0)
                    throw std::runtime_error("Maximum four skin influences per vertex: " + pathStr);
                if (attr.type == cgltf_attribute_type_tangent) tangentAcc = attr.data;
                if (attr.type == cgltf_attribute_type_position) posAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_normal) normAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) uvAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_tangent) tanAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_joints && attr.index == 0) jointsAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_weights && attr.index == 0) weightsAcc = attr.data;
            }

            if (posAcc == nullptr || posAcc->count == 0) continue;

            const std::uint32_t baseVertex = static_cast<std::uint32_t>(asset.vertices.size());
            asset.vertices.resize(baseVertex + posAcc->count);
            hasExplicitTangent.resize(asset.vertices.size(), false);

            for (std::size_t v = 0; v < posAcc->count; v++)
            {
                SkinnedVertex& vert = asset.vertices[baseVertex + v];

                if (tangentAcc) cgltf_accessor_read_float(tangentAcc, v, glm::value_ptr(vert.tangent), 4);
                cgltf_float pos[3]{ 0.0f, 0.0f, 0.0f };
                cgltf_accessor_read_float(posAcc, v, pos, 3);
                vert.position = glm::vec3(pos[0], pos[1], pos[2]);
                minB = glm::min(minB, vert.position);
                maxB = glm::max(maxB, vert.position);

                if (normAcc != nullptr && v < normAcc->count)
                {
                    cgltf_float nrm[3]{ 0.0f, 1.0f, 0.0f };
                    cgltf_accessor_read_float(normAcc, v, nrm, 3);
                    vert.normal = glm::vec3(nrm[0], nrm[1], nrm[2]);
                }

                if (uvAcc != nullptr && v < uvAcc->count)
                {
                    cgltf_float uv[2]{ 0.0f, 0.0f };
                    cgltf_accessor_read_float(uvAcc, v, uv, 2);
                    vert.uv = glm::vec2(uv[0], uv[1]);
                }

                if (tanAcc != nullptr && v < tanAcc->count)
                {
                    cgltf_float tan[4]{ 1.0f, 0.0f, 0.0f, 1.0f };
                    cgltf_accessor_read_float(tanAcc, v, tan, 4);
                    vert.tangent = glm::vec4(tan[0], tan[1], tan[2], tan[3] < 0.0f ? -1.0f : 1.0f);
                    hasExplicitTangent[baseVertex + v] = true;
                }

                if (jointsAcc != nullptr && v < jointsAcc->count)
                {
                    cgltf_uint j[4]{ 0, 0, 0, 0 };
                    cgltf_accessor_read_uint(jointsAcc, v, j, 4);
                    for (cgltf_uint index : j)
                        if (index >= asset.skeleton.bones.size()) throw std::runtime_error("Invalid joint index: " + pathStr);
                    vert.joints = glm::uvec4(j[0], j[1], j[2], j[3]);
                }

                if (weightsAcc != nullptr && v < weightsAcc->count)
                {
                    cgltf_float w[4]{ 1.0f, 0.0f, 0.0f, 0.0f };
                    cgltf_accessor_read_float(weightsAcc, v, w, 4);
                    const float sum = w[0] + w[1] + w[2] + w[3];
                    if (sum > ZealConstants::Animation::MinWeightSum)
                    {
                        vert.weights = glm::vec4(w[0] / sum, w[1] / sum, w[2] / sum, w[3] / sum);
                    }
                    else
                    {
                        vert.weights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
                    }
                }
            }

            SkinPrimitive part;
            part.firstVertex = baseVertex;
            part.vertexCount = static_cast<uint32_t>(posAcc->count);
            part.firstIndex = static_cast<uint32_t>(asset.indices.size());
            part.firstShape = static_cast<uint32_t>(firstShapes[m]);
            if (prim.material) part.materialSlot = static_cast<uint32_t>(prim.material - data->materials);
            ReadDeltas(asset, part, prim);
            if (prim.indices != nullptr)
            {
                asset.indices.reserve(asset.indices.size() + prim.indices->count);
                for (std::size_t idx = 0; idx < prim.indices->count; idx++)
                {
                    asset.indices.push_back(baseVertex + static_cast<std::uint32_t>(cgltf_accessor_read_index(prim.indices, idx)));
                }
            }
            else
            {
                asset.indices.reserve(asset.indices.size() + posAcc->count);
                for (std::size_t idx = 0; idx < posAcc->count; idx++)
                {
                    asset.indices.push_back(baseVertex + static_cast<std::uint32_t>(idx));
                }
            }
            const std::uint32_t matSlot = resolveMaterialSlot(prim.material);
            part.materialSlot = matSlot;
            part.indexCount = static_cast<std::uint32_t>(asset.indices.size()) - part.firstIndex;
            if (!tangentAcc) GenerateSkinTangents(asset, part);
            asset.primitives.push_back(part);

            if (part.indexCount > 0)
            {
                SkinnedSubMesh sub;
                sub.indexOffset = part.firstIndex;
                sub.indexCount = part.indexCount;
                sub.materialSlot = matSlot;
                sub.name = (mesh.name != nullptr && mesh.name[0] != '\0')
                    ? std::string(mesh.name)
                    : asset.materialNames[matSlot];
                asset.submeshes.push_back(std::move(sub));
            }
        }
    }

    if (!asset.vertices.empty())
    {
        asset.boundsMin = minB;
        asset.boundsMax = maxB;
        ComputeSkinnedTangents(asset.vertices, asset.indices, hasExplicitTangent);
    }

    // 3. Load all animation clips.
    for (std::size_t a = 0; a < data->animations_count; a++)
    {
        const cgltf_animation& anim = data->animations[a];
        AnimationClipAsset clip;
        clip.name = (anim.name != nullptr && anim.name[0] != '\0')
            ? anim.name
            : ("Clip_" + std::to_string(a));

        std::unordered_map<int, std::size_t> boneToChannel;

        for (std::size_t ch = 0; ch < anim.channels_count; ch++)
        {
            const cgltf_animation_channel& channel = anim.channels[ch];
            if (channel.target_node == nullptr || channel.sampler == nullptr) continue;

            if (channel.target_path == cgltf_animation_path_type_weights && channel.target_node->mesh)
            {
                const cgltf_mesh& mesh = *channel.target_node->mesh;
                ReadMorphTracks(clip, *channel.sampler, firstShapes[&mesh - data->meshes], mesh.primitives[0].targets_count);
                continue;
            }
            const auto boneIt = nodeToBoneIndex.find(channel.target_node);
            if (boneIt == nodeToBoneIndex.end()) continue;

            const int boneIndex = boneIt->second;
            std::size_t channelIdx = 0;
            const auto existing = boneToChannel.find(boneIndex);
            if (existing != boneToChannel.end())
            {
                channelIdx = existing->second;
            }
            else
            {
                channelIdx = clip.channels.size();
                BoneChannel bc;
                bc.boneIndex = boneIndex;
                clip.channels.push_back(bc);
                boneToChannel[boneIndex] = channelIdx;
            }

            ReadBoneTrack(clip, clip.channels[channelIdx], channel);
        }

        asset.clips.push_back(std::move(clip));
    }

    std::vector<BonePose> rest;
    std::vector<glm::mat4> globals;
    SampleClipPose(asset.skeleton, {}, 0, false, rest);
    ComputeSkinMatrices(asset.skeleton, rest, globals, asset.restMatrices);
    return asset;
}

std::vector<std::string> ExtractGltfMaterials(const std::filesystem::path& gltfPath,
                                              const std::filesystem::path& outputMaterialDir,
                                              const std::filesystem::path& assetRoot,
                                              bool overwrite)
{
    const std::string pathStr = gltfPath.string();
    cgltf_options options{};
    cgltf_data* data = nullptr;

    if (cgltf_parse_file(&options, pathStr.c_str(), &data) != cgltf_result_success || data == nullptr)
    {
        throw std::runtime_error("Failed to parse glTF file for material extraction: " + pathStr);
    }

    struct CgltfGuard
    {
        cgltf_data* ptr = nullptr;
        ~CgltfGuard() { if (ptr != nullptr) cgltf_free(ptr); }
    } guard{ data };

    if (cgltf_load_buffers(&options, data, pathStr.c_str()) != cgltf_result_success)
    {
        throw std::runtime_error("Failed to load glTF buffers for material extraction: " + pathStr);
    }

    const std::filesystem::path gltfDir = gltfPath.parent_path();
    const std::string modelStem = SanitizeFileStem(gltfPath.stem().u8string(), "Model");
    const std::filesystem::path textureDir = outputMaterialDir / "Textures";

    std::error_code ec;
    std::filesystem::create_directories(outputMaterialDir, ec);

    // Collect materials in exact submesh encounter order (matches LoadGltfSkinnedAsset slot order).
    std::vector<const cgltf_material*> orderedMaterials;
    std::unordered_map<const cgltf_material*, std::uint32_t> materialSlots;
    for (std::size_t m = 0; m < data->meshes_count; ++m)
    {
        const cgltf_mesh& mesh = data->meshes[m];
        for (std::size_t p = 0; p < mesh.primitives_count; ++p)
        {
            const cgltf_primitive& prim = mesh.primitives[p];
            if (prim.type != cgltf_primitive_type_triangles) continue;
            if (materialSlots.find(prim.material) == materialSlots.end())
            {
                const std::uint32_t slot = static_cast<std::uint32_t>(orderedMaterials.size());
                materialSlots.emplace(prim.material, slot);
                orderedMaterials.push_back(prim.material);
            }
        }
    }

    if (orderedMaterials.empty())
    {
        for (std::size_t i = 0; i < data->materials_count; ++i)
        {
            orderedMaterials.push_back(&data->materials[i]);
        }
    }

    std::unordered_map<const cgltf_image*, std::string> extractedImages;
    std::size_t imageCounter = 0;

    auto extractTextureView = [&](const cgltf_texture_view& view, const std::string& roleSuffix) -> std::string {
        if (view.texture == nullptr || view.texture->image == nullptr)
        {
            return {};
        }
        const cgltf_image* img = view.texture->image;
        const auto cached = extractedImages.find(img);
        if (cached != extractedImages.end())
        {
            return cached->second;
        }

        const std::string baseImgName = (img->name != nullptr && img->name[0] != '\0')
            ? SanitizeFileStem(img->name, modelStem + "_" + roleSuffix)
            : (modelStem + "_" + roleSuffix + "_" + std::to_string(imageCounter));
        ++imageCounter;

        // 1) Embedded GLB buffer_view image
        if (img->buffer_view != nullptr && img->buffer_view->buffer != nullptr && img->buffer_view->buffer->data != nullptr)
        {
            const std::uint8_t* bytes = static_cast<const std::uint8_t*>(img->buffer_view->buffer->data) + img->buffer_view->offset;
            const std::size_t byteSize = img->buffer_view->size;
            const std::string ext = DetectImageExtension(img, bytes, byteSize);
            std::filesystem::create_directories(textureDir, ec);
            const std::filesystem::path outTexPath = textureDir / (baseImgName + ext);
            if (overwrite || !std::filesystem::exists(outTexPath, ec))
            {
                std::ofstream out(outTexPath, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(bytes), static_cast<std::streamsize>(byteSize));
            }
            const std::string key = NormalizeAssetKey(outTexPath, assetRoot);
            extractedImages.emplace(img, key);
            return key;
        }

        // 2) Data URI or external relative URI
        if (img->uri != nullptr && img->uri[0] != '\0')
        {
            const std::string uri(img->uri);
            if (uri.rfind("data:", 0) == 0)
            {
                std::vector<std::uint8_t> decoded;
                std::string ext;
                if (DecodeBase64DataUri(uri, decoded, ext))
                {
                    std::filesystem::create_directories(textureDir, ec);
                    const std::filesystem::path outTexPath = textureDir / (baseImgName + ext);
                    if (overwrite || !std::filesystem::exists(outTexPath, ec))
                    {
                        std::ofstream out(outTexPath, std::ios::binary | std::ios::trunc);
                        out.write(reinterpret_cast<const char*>(decoded.data()), static_cast<std::streamsize>(decoded.size()));
                    }
                    const std::string key = NormalizeAssetKey(outTexPath, assetRoot);
                    extractedImages.emplace(img, key);
                    return key;
                }
                return {};
            }

            const std::filesystem::path externalPath = (gltfDir / std::filesystem::u8path(uri)).lexically_normal();
            if (std::filesystem::is_regular_file(externalPath, ec))
            {
                std::string key = NormalizeAssetKey(externalPath, assetRoot);
                // If external texture lies outside assetRoot, copy it into textureDir so the project stays self-contained.
                if (!assetRoot.empty())
                {
                    const std::filesystem::path relCheck = std::filesystem::relative(externalPath, assetRoot, ec);
                    if (ec || relCheck.empty() || relCheck.generic_u8string().rfind("..", 0) == 0)
                    {
                        std::filesystem::create_directories(textureDir, ec);
                        const std::filesystem::path copied = textureDir / externalPath.filename();
                        if (overwrite || !std::filesystem::exists(copied, ec))
                        {
                            std::filesystem::copy_file(externalPath, copied, std::filesystem::copy_options::overwrite_existing, ec);
                        }
                        key = NormalizeAssetKey(copied, assetRoot);
                    }
                }
                extractedImages.emplace(img, key);
                return key;
            }
        }
        return {};
    };

    std::vector<std::string> resultKeys;
    resultKeys.reserve(orderedMaterials.size());

    for (std::uint32_t slot = 0; slot < static_cast<std::uint32_t>(orderedMaterials.size()); ++slot)
    {
        const cgltf_material* mat = orderedMaterials[slot];
        const SkinnedEmbeddedMaterial parsed = ParseEmbeddedMaterial(mat, slot, gltfDir);

        MaterialAsset zealMat;
        zealMat.name = parsed.name;
        zealMat.shader = MaterialShader::StandardPBR;
        zealMat.albedoColor = parsed.albedoColor;
        zealMat.metallic = parsed.metallic;
        zealMat.roughness = parsed.roughness;
        zealMat.emissiveColor = parsed.emissiveColor;
        zealMat.emissiveIntensity = parsed.emissiveIntensity;
        zealMat.alphaCutoff = parsed.alphaCutoff;
        zealMat.doubleSided = parsed.doubleSided;
        if (parsed.transparent)
        {
            zealMat.queue = RenderQueue::Transparent;
        }
        else if (parsed.alphaCutout)
        {
            zealMat.queue = RenderQueue::AlphaCutout;
        }
        else
        {
            zealMat.queue = RenderQueue::Opaque;
        }

        if (mat != nullptr)
        {
            if (mat->has_pbr_metallic_roughness)
            {
                zealMat.albedoMap = extractTextureView(mat->pbr_metallic_roughness.base_color_texture, "Albedo");
                zealMat.metallicRoughnessMap = extractTextureView(mat->pbr_metallic_roughness.metallic_roughness_texture, "MR");
            }
            zealMat.normalMap = extractTextureView(mat->normal_texture, "Normal");
            zealMat.aoMap = extractTextureView(mat->occlusion_texture, "AO");
            zealMat.emissiveMap = extractTextureView(mat->emissive_texture, "Emissive");
        }

        const std::string safeMatName = SanitizeFileStem(parsed.name, "Slot" + std::to_string(slot));
        const std::filesystem::path matFile = outputMaterialDir / (modelStem + "_" + std::to_string(slot) + "_" + safeMatName + ".zealmat");
        if (overwrite || !std::filesystem::exists(matFile, ec))
        {
            zealMat.Save(matFile);
        }
        resultKeys.push_back(NormalizeAssetKey(matFile, assetRoot));
    }

    return resultKeys;
}

void SampleClipPose(const SkeletonAsset& skeleton,
                    const AnimationClipAsset& clip,
                    float timeSeconds,
                    bool loop,
                    std::vector<BonePose>& outLocalPoses)
{
    const std::size_t boneCount = skeleton.bones.size();
    outLocalPoses.resize(boneCount);

    // Initialize to bind pose so un-animated bones stay cleanly at rest.
    for (std::size_t i = 0; i < boneCount; i++)
    {
        outLocalPoses[i].position = skeleton.bones[i].bindPosition;
        outLocalPoses[i].rotation = skeleton.bones[i].bindRotation;
        outLocalPoses[i].scale = skeleton.bones[i].bindScale;
    }

    const float t = WrapOrClampTime(timeSeconds, clip.duration, loop);

    for (std::size_t c = 0; c < clip.channels.size(); c++)
    {
        const BoneChannel& ch = clip.channels[c];
        if (ch.boneIndex < 0 || static_cast<std::size_t>(ch.boneIndex) >= boneCount)
        {
            continue;
        }
        BonePose& pose = outLocalPoses[static_cast<std::size_t>(ch.boneIndex)];
        if (!ch.positions.empty())
        {
            pose.position = SampleVec3Track(ch.positions, t, pose.position);
        }
        if (!ch.rotations.empty())
        {
            pose.rotation = SampleQuatTrack(ch.rotations, t, pose.rotation);
        }
        if (!ch.scales.empty())
        {
            pose.scale = SampleVec3Track(ch.scales, t, pose.scale);
        }
    }
}

void BlendPoses(const std::vector<BonePose>& poseA,
                const std::vector<BonePose>& poseB,
                float alpha,
                std::vector<BonePose>& outBlended)
{
    const std::size_t count = std::min(poseA.size(), poseB.size());
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    outBlended.resize(count);

    for (std::size_t i = 0; i < count; i++)
    {
        outBlended[i].position = glm::mix(poseA[i].position, poseB[i].position, t);
        outBlended[i].rotation = glm::normalize(glm::slerp(poseA[i].rotation, poseB[i].rotation, t));
        outBlended[i].scale = glm::mix(poseA[i].scale, poseB[i].scale, t);
    }
}

void ComputeSkinMatrices(const SkeletonAsset& skeleton,
                         const std::vector<BonePose>& localPoses,
                         std::vector<glm::mat4>& outGlobalTransforms,
                         std::vector<glm::mat4>& outSkinMatrices)
{
    const std::size_t boneCount = std::min(skeleton.bones.size(), localPoses.size());
    outGlobalTransforms.assign(boneCount, glm::mat4(1.0f));
    outSkinMatrices.assign(boneCount, glm::mat4(1.0f));

    std::vector<bool> resolved(boneCount, false);
    for (std::size_t i = 0; i < boneCount; i++)
    {
        ResolveGlobalTransform(i, skeleton, localPoses, outGlobalTransforms, resolved);
        outSkinMatrices[i] = outGlobalTransforms[i] * skeleton.bones[i].inverseBindMatrix;
    }
}

void AnimatorInstance::ApplyPose(const SkeletonAsset& skeleton, const std::vector<BonePose>& pose)
{
    ComputeSkinMatrices(skeleton, pose, globalTransforms, skinMatrices);
}

void AnimatorInstance::Play(const char* clipName, bool shouldLoop, float playbackSpeed)
{
    currentClip = (clipName != nullptr) ? clipName : "";
    currentTime = 0.0f;
    loop = shouldLoop;
    speed = playbackSpeed;
    playing = !currentClip.empty();
    prevClip.clear();
    fadeElapsed = 0.0f;
    fadeDuration = 0.0f;
}

void AnimatorInstance::CrossFade(const char* clipName, float duration, bool shouldLoop)
{
    if (clipName == nullptr || clipName[0] == '\0')
    {
        return;
    }
    if (duration <= 0.0f || currentClip.empty() || currentClip == clipName)
    {
        Play(clipName, shouldLoop, speed);
        return;
    }

    prevClip = currentClip;
    prevTime = currentTime;
    prevLoop = loop;
    fadeElapsed = 0.0f;
    fadeDuration = duration;

    currentClip = clipName;
    currentTime = 0.0f;
    loop = shouldLoop;
    playing = true;
}

void AnimatorInstance::Stop()
{
    playing = false;
    currentTime = 0.0f;
    prevClip.clear();
    fadeElapsed = 0.0f;
    fadeDuration = 0.0f;
}

bool AnimatorInstance::EvaluateAtTime(const SkinnedModelAsset& model,
    const char* clipName,
    float timeSeconds,
    bool shouldLoop)
{
    const int clipIdx = (clipName != nullptr && clipName[0] != '\0')
        ? model.FindClipIndex(clipName)
        : (model.clips.empty() ? -1 : 0);
    if (clipIdx < 0)
    {
        return false;
    }

    SampleMorphWeights(model, model.clips[clipIdx], timeSeconds, shouldLoop, morphWeights);
    currentClip = model.clips[static_cast<std::size_t>(clipIdx)].name;
    currentTime = timeSeconds;
    loop = shouldLoop;
    prevClip.clear();
    fadeDuration = 0.0f;

    SampleClipPose(model.skeleton, model.clips[static_cast<std::size_t>(clipIdx)], timeSeconds, shouldLoop, finalPose);
    ComputeSkinMatrices(model.skeleton, finalPose, globalTransforms, skinMatrices);
    return true;
}

void AnimatorInstance::Update(const SkinnedModelAsset& model,
    TimeChannelId timeChannel,
    float objectTimeScale,
    AnimationEventCallback onEvent,
    void* userData,
    const AnimationEvent* extraEvents,
    std::size_t extraEventCount)
{
    if (!playing || model.clips.empty())
    {
        return;
    }

    const int clipIdx = currentClip.empty() ? 0 : model.FindClipIndex(currentClip.c_str());
    if (clipIdx < 0)
    {
        return;
    }

    const AnimationClipAsset& clip = model.clips[static_cast<std::size_t>(clipIdx)];
    const float logicalDt = Time::DeltaTimeFor(timeChannel, objectTimeScale);
    const float prevSampleTime = currentTime;
    currentTime += logicalDt * speed;

    // Fire any AnimationEvents crossed during this step (both clip-embedded and component-defined events).
    if (onEvent != nullptr && clip.duration > 0.0f && speed > 0.0f)
    {
        const float t0 = WrapOrClampTime(prevSampleTime, clip.duration, loop);
        const float t1 = WrapOrClampTime(currentTime, clip.duration, loop);
        const bool wrapped = loop && (t1 < t0);

        auto fireList = [&](const AnimationEvent* list, std::size_t count) {
            if (!list) return;
            for (std::size_t i = 0; i < count; i++)
            {
                const float et = list[i].time;
                const bool crossed = wrapped
                    ? (et > t0 || et <= t1)
                    : (et > t0 && et <= t1);
                if (crossed && !list[i].name.empty())
                {
                    onEvent(list[i].name.c_str(), userData);
                }
            }
        };
        if (!clip.events.empty())
        {
            fireList(clip.events.data(), clip.events.size());
        }
        if (extraEvents != nullptr && extraEventCount > 0)
        {
            fireList(extraEvents, extraEventCount);
        }
    }

    SampleMorphWeights(model, clip, currentTime, loop, morphWeights);
    SampleClipPose(model.skeleton, clip, currentTime, loop, poseB);

    // Handle active CrossFade transition between prevClip and currentClip.
    if (fadeDuration > 0.0f && !prevClip.empty())
    {
        fadeElapsed += std::max(0.0f, logicalDt);
        const int prevIdx = model.FindClipIndex(prevClip.c_str());
        if (prevIdx >= 0 && fadeElapsed < fadeDuration)
        {
            prevTime += logicalDt * speed;
            SampleClipPose(model.skeleton, model.clips[static_cast<std::size_t>(prevIdx)], prevTime, prevLoop, poseA);
            const float alpha = std::clamp(fadeElapsed / fadeDuration, 0.0f, 1.0f);
            std::vector<float> previousWeights;
            SampleMorphWeights(model, model.clips[prevIdx], prevTime, prevLoop, previousWeights);
            for (size_t i = 0; i < morphWeights.size(); ++i)
                morphWeights[i] = glm::mix(previousWeights[i], morphWeights[i], alpha);
            BlendPoses(poseA, poseB, alpha, finalPose);
        }
        else
        {
            prevClip.clear();
            fadeDuration = 0.0f;
            finalPose = poseB;
        }
    }
    else
    {
        finalPose = poseB;
    }

    ComputeSkinMatrices(model.skeleton, finalPose, globalTransforms, skinMatrices);
}

glm::mat4 AnimatorInstance::GetBoneWorldMatrix(const SkinnedModelAsset& model,
    const char* boneName,
    const glm::mat4& ownerWorldMatrix) const
{
    const int idx = model.skeleton.FindBoneIndex(boneName);
    if (idx < 0 || static_cast<std::size_t>(idx) >= globalTransforms.size())
    {
        return ownerWorldMatrix;
    }
    return ownerWorldMatrix * globalTransforms[static_cast<std::size_t>(idx)];
}

namespace Animator
{
namespace
{
    Scene* gAnimScene = nullptr;
    AssetManager* gAnimAssets = nullptr;
    std::unordered_map<std::uint32_t, AnimatorInstance>* gAnimInstances = nullptr;

    struct EventDispatchContext
    {
        std::uint32_t objectId = 0;
        const char* clipName = "";
        float time = 0.0f;
        ScriptRunner* runner = nullptr;
    };

    void DispatchEventToScripts(const char* eventName, void* userData)
    {
        if (!eventName || !userData) return;
        const auto* ctx = static_cast<const EventDispatchContext*>(userData);
        ScriptRunner* runner = ctx->runner ? ctx->runner : ScriptRunner::Active();
        if (!runner) return;

        AnimationEventPayload payload{};
        payload.objectId = ctx->objectId;
        payload.clipName = ctx->clipName;
        payload.eventName = eventName;
        payload.time = ctx->time;

        const std::vector<Component*> comps = runner->GetComponents(ctx->objectId);
        for (Component* comp : comps)
        {
            if (comp && comp->IsEnabled())
            {
                comp->OnEvent(eventName, &payload);
            }
        }
    }
} // namespace

void Bind(Scene* scene,
          AssetManager* assets,
          std::unordered_map<std::uint32_t, AnimatorInstance>* instances)
{
    gAnimScene = scene;
    gAnimAssets = assets;
    gAnimInstances = instances;
}

void Unbind()
{
    gAnimScene = nullptr;
    gAnimAssets = nullptr;
    gAnimInstances = nullptr;
}

static AnimationPlayback* ResolvePlayback(GameObject& object, AnimatorInstance& instance,
                                          AssetManager& assets, const SkinnedModelAsset& asset)
{
    AnimatorComponent& component = *object.animator;
    if (!instance.playback || instance.playback->key != component.animationAsset ||
        instance.playback->modelKey != object.skinnedMesh->modelAsset ||
        instance.playback->overrides != component.clipOverrides || instance.playback->loop != component.loop)
    {
        instance.playback = std::make_shared<AnimationPlayback>();
        AnimationPlayback& player = *instance.playback;
        player.key = component.animationAsset;
        player.modelKey = object.skinnedMesh->modelAsset;
        player.overrides = component.clipOverrides;
        player.loop = component.loop;
        player.actorId = object.id;
        try
        {
            const AnimationDocument document = AnimationDocument::Load(assets.Path(player.key));
            if (!document.model.empty() && assets.ResolveKey(object.skinnedMesh->modelAsset) != assets.ResolveKey(document.model))
                throw std::runtime_error("Animation belongs to a different model");
            player.Initialize(document, asset, &assets, &component);
        }
        catch (const std::exception& error)
        {
            player.error = error.what();
            assets.messages.push_back(player.key + ": " + player.error);
        }
    }
    return instance.playback->error.empty() ? instance.playback.get() : nullptr;
}

bool PreviewAtTime(GameObject& object, AnimatorInstance& instance, AssetManager& assets,
                   const SkinnedModelAsset& asset)
{
    if (!object.animator || !object.skinnedMesh)
        return false;
    const AnimatorComponent& component = *object.animator;
    if (component.animationAsset.empty())
    {
        instance.playback.reset();
        if (asset.clips.empty())
            return false;
        const std::string& clip = component.clipName.empty() ? asset.clips.front().name : component.clipName;
        return instance.EvaluateAtTime(asset, clip.c_str(), component.currentTime, component.loop);
    }

    AnimationPlayback* player = ResolvePlayback(object, instance, assets, asset);
    if (!player)
        return false;
    // Scrubbing never starts dialogue or dispatches gameplay events.
    player->actorId = 0;
    for (LayerPlayback& layer : player->layers)
        layer.time = component.currentTime;
    player->Advance(asset, 0);
    instance.ApplyPose(asset.skeleton, player->result.bones);
    instance.morphWeights = player->result.shapes;
    return true;
}

void PrepareScene(Scene& scene, AssetManager& assets,
                  std::unordered_map<std::uint32_t, AnimatorInstance>& instances,
                  std::unordered_map<std::uint32_t, std::vector<glm::mat4>>& skinPalettes)
{
    for (GameObject& object : scene.objects)
    {
        if (!object.skinnedMesh || !object.skinnedMesh->enabled || object.skinnedMesh->modelAsset.empty() ||
            !object.animator || !object.animator->enabled)
            continue;
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
        if (!asset)
            continue;
        AnimatorInstance& instance = instances[object.id];
        if (!PreviewAtTime(object, instance, assets, *asset))
            continue;
        const AnimatorComponent& component = *object.animator;
        if (instance.playback)
        {
            instance.playback->actorId = object.id;
            instance.playback->activeVoice.clear();
        }
        else if (component.playing)
        {
            const std::string clip = instance.CurrentClip();
            instance.Play(clip.c_str(), component.loop, component.speed);
        }
        instance.SetCurrentTime(component.currentTime);
        object.skinnedMesh->morphWeights = instance.morphWeights;
        skinPalettes[object.id] = instance.GetSkinMatrices();
    }
}

static bool SetParameter(uint32_t id, const char* name, int type, float value)
{
    if (!name || !gAnimScene || !gAnimInstances || !gAnimAssets || !std::isfinite(value)) return false;
    GameObject* object = gAnimScene->Find(id);
    if (!object || !object->animator || !object->skinnedMesh || object->animator->animationAsset.empty()) return false;
    const SkinnedModelAsset* asset = gAnimAssets->GetSkinnedAsset(object->skinnedMesh->modelAsset);
    if (!asset) return false;
    AnimationPlayback* player = ResolvePlayback(*object, (*gAnimInstances)[id], *gAnimAssets, *asset);
    if (!player) return false;
    if (type == 3 && player->weights.count(name))
    {
        player->weights[name] = std::clamp(value, 0.f, 1.f);
        return true;
    }
    for (const GraphParameter& parameter : player->graph.parameters)
        if (parameter.type == type && parameter.name == name)
        {
            player->values[name] = value;
            return true;
        }
    return false;
}

bool SetFloat(uint32_t id, const char* name, float value)
{
    return SetParameter(id, name, 0, value);
}

bool SetBool(uint32_t id, const char* name, bool value)
{
    return SetParameter(id, name, 1, value ? 1.0f : 0.0f);
}

bool SetTrigger(uint32_t id, const char* name)
{
    return SetParameter(id, name, 2, 1.0f);
}

bool SetLayerWeight(uint32_t id, const char* name, float value)
{
    return SetParameter(id, name, 3, value);
}

float GetFloat(std::uint32_t objectId, const char* name, float fallback)
{
    if (!name || !gAnimInstances)
    {
        return fallback;
    }

    const auto it = gAnimInstances->find(objectId);

    if (it == gAnimInstances->end() || !it->second.playback)
    {
        return fallback;
    }

    const auto found = it->second.playback->values.find(name);
    return (found != it->second.playback->values.end()) ? found->second : fallback;
}

bool GetBool(std::uint32_t objectId, const char* name, bool fallback)
{
    if (!name || !gAnimInstances)
    {
        return fallback;
    }

    const auto it = gAnimInstances->find(objectId);

    if (it == gAnimInstances->end() || !it->second.playback)
    {
        return fallback;
    }

    const auto found = it->second.playback->values.find(name);
    return (found != it->second.playback->values.end()) ? (found->second >= 0.5f) : fallback;
}

float GetLayerWeight(std::uint32_t objectId, const char* name, float fallback)
{
    if (!name || !gAnimInstances)
    {
        return fallback;
    }

    const auto it = gAnimInstances->find(objectId);

    if (it == gAnimInstances->end() || !it->second.playback)
    {
        return fallback;
    }

    const auto found = it->second.playback->weights.find(name);
    return (found != it->second.playback->weights.end()) ? found->second : fallback;
}

std::string CurrentState(std::uint32_t objectId, const char* layerName)
{
    if (!gAnimInstances)
    {
        return {};
    }

    const auto it = gAnimInstances->find(objectId);

    if (it == gAnimInstances->end() || !it->second.playback)
    {
        return {};
    }

    return it->second.playback->CurrentStateName(layerName ? layerName : "");
}

float NormalizedTime(std::uint32_t objectId, const char* layerName)
{
    if (!gAnimInstances)
    {
        return 0.0f;
    }

    const auto it = gAnimInstances->find(objectId);

    if (it == gAnimInstances->end() || !it->second.playback)
    {
        return 0.0f;
    }

    return it->second.playback->StateNormalizedTime(layerName ? layerName : "");
}

bool PlayMontage(std::uint32_t objectId, const char* clipPath, const char* slotOrLayer,
                 float fadeIn, float fadeOut)
{
    if (!clipPath || clipPath[0] == '\0' || !gAnimScene || !gAnimAssets || !gAnimInstances)
    {
        return false;
    }

    GameObject* object = gAnimScene->Find(objectId);

    if (!object || !object->animator || !object->skinnedMesh || object->animator->animationAsset.empty())
    {
        return false;
    }

    const SkinnedModelAsset* asset = gAnimAssets->GetSkinnedAsset(object->skinnedMesh->modelAsset);

    if (!asset)
    {
        return false;
    }

    AnimationPlayback* player = ResolvePlayback(*object, (*gAnimInstances)[objectId], *gAnimAssets, *asset);

    if (!player)
    {
        return false;
    }

    return player->PlayMontage(clipPath, *asset, gAnimAssets, slotOrLayer ? slotOrLayer : "", fadeIn, fadeOut);
}

bool Play(std::uint32_t objectId, const char* clipName, bool loop, float speed)
{
    if (!gAnimScene || !gAnimInstances || !clipName || clipName[0] == '\0') return false;
    GameObject* obj = gAnimScene->Find(objectId);
    if (!obj || !obj->animator || !obj->animator->animationAsset.empty()) return false;
    obj->animator->clipName = clipName;
    obj->animator->loop = loop;
    obj->animator->speed = speed;
    obj->animator->playing = true;
    (*gAnimInstances)[objectId].Play(clipName, loop, speed);
    return true;
}

bool CrossFade(std::uint32_t objectId, const char* clipName, float fadeDuration, bool loop)
{
    if (!gAnimScene || !gAnimInstances || !clipName || clipName[0] == '\0') return false;
    GameObject* obj = gAnimScene->Find(objectId);
    if (!obj || !obj->animator || !obj->animator->animationAsset.empty()) return false;
    obj->animator->clipName = clipName;
    obj->animator->loop = loop;
    obj->animator->playing = true;
    AnimatorInstance& inst = (*gAnimInstances)[objectId];
    inst.SetSpeed(obj->animator->speed);
    inst.CrossFade(clipName, fadeDuration, loop);
    return true;
}

void Stop(std::uint32_t objectId)
{
    if (gAnimScene)
    {
        if (GameObject* obj = gAnimScene->Find(objectId); obj && obj->animator)
        {
            obj->animator->playing = false;
            obj->animator->currentTime = 0.0f;
        }
    }
    if (gAnimInstances)
    {
        const auto it = gAnimInstances->find(objectId);
        if (it != gAnimInstances->end()) {
            it->second.Stop();
            it->second.playback.reset();
        }
    }
}

void SetSpeed(std::uint32_t objectId, float speed)
{
    if (gAnimScene)
    {
        if (GameObject* obj = gAnimScene->Find(objectId); obj && obj->animator)
        {
            obj->animator->speed = speed;
        }
    }
    if (gAnimInstances)
    {
        const auto it = gAnimInstances->find(objectId);
        if (it != gAnimInstances->end()) it->second.SetSpeed(speed);
    }
}

bool IsPlaying(std::uint32_t objectId)
{
    if (!gAnimInstances) return false;
    const auto it = gAnimInstances->find(objectId);
    if (it != gAnimInstances->end() && it->second.playback && gAnimScene) {
        const GameObject* object = gAnimScene->Find(objectId);
        return object && object->animator && object->animator->playing && it->second.playback->error.empty();
    }
    return (it != gAnimInstances->end()) && it->second.IsPlaying();
}

std::string CurrentClip(std::uint32_t objectId)
{
    if (!gAnimInstances) return {};
    const auto it = gAnimInstances->find(objectId);
    if (it != gAnimInstances->end() && it->second.playback && !it->second.playback->layers.empty()) {
        const AnimationPlayback& player = *it->second.playback;
        const LayerPlayback& layer = player.layers.front();
        return player.graph.layers.front().states[layer.state].clip.empty() ? player.key :
            player.graph.layers.front().states[layer.state].clip;
    }
    return (it != gAnimInstances->end()) ? it->second.CurrentClip() : std::string{};
}

float CurrentTime(std::uint32_t objectId)
{
    if (!gAnimInstances) return 0.0f;
    const auto it = gAnimInstances->find(objectId);
    return (it != gAnimInstances->end()) ? it->second.CurrentTime() : 0.0f;
}

bool GetBoneWorldMatrix(std::uint32_t objectId, const char* boneName, glm::mat4& outMatrix)
{
    if (!gAnimScene || !gAnimAssets || !gAnimInstances || !boneName || boneName[0] == '\0') return false;
    const GameObject* obj = gAnimScene->Find(objectId);
    if (!obj || !obj->skinnedMesh || obj->skinnedMesh->modelAsset.empty()) return false;
    const SkinnedModelAsset* asset = gAnimAssets->GetSkinnedAsset(obj->skinnedMesh->modelAsset);
    if (!asset) return false;
    const auto it = gAnimInstances->find(objectId);
    if (it == gAnimInstances->end()) return false;
    outMatrix = it->second.GetBoneWorldMatrix(*asset, boneName, gAnimScene->WorldMatrix(objectId));
    return true;
}

bool GetBoneWorldPosition(std::uint32_t objectId, const char* boneName, Vector3& outPosition)
{
    glm::mat4 world(1.0f);

    if (!GetBoneWorldMatrix(objectId, boneName, world))
    {
        return false;
    }

    outPosition = Vector3(world[3].x, world[3].y, world[3].z);
    return true;
}

bool GetBoneWorldRotation(std::uint32_t objectId, const char* boneName, Quaternion& outRotation)
{
    glm::mat4 world(1.0f);

    if (!GetBoneWorldMatrix(objectId, boneName, world))
    {
        return false;
    }

    glm::vec3 col0(world[0]);
    glm::vec3 col1(world[1]);
    glm::vec3 col2(world[2]);

    const float len0 = glm::length(col0);
    const float len1 = glm::length(col1);
    const float len2 = glm::length(col2);

    if (len0 > ZealConstants::Animation::ReachEpsilon)
    {
        col0 /= len0;
    }

    if (len1 > ZealConstants::Animation::ReachEpsilon)
    {
        col1 /= len1;
    }

    if (len2 > ZealConstants::Animation::ReachEpsilon)
    {
        col2 /= len2;
    }

    outRotation = Quaternion(glm::normalize(glm::quat_cast(glm::mat3(col0, col1, col2))));
    return true;
}

void StepScene(Scene& scene,
               AssetManager& assets,
               std::unordered_map<std::uint32_t, AnimatorInstance>& instances,
               std::unordered_map<std::uint32_t, std::vector<glm::mat4>>& skinPalettes,
               ScriptRunner* scriptRunner)
{
    std::vector<AnimationEvent> extraEvents;
    std::vector<GraphEvent> graphEvents;
    for (GameObject& object : scene.objects)
    {
        if (!object.skinnedMesh || !object.skinnedMesh->enabled || object.skinnedMesh->modelAsset.empty())
            continue;
        if (!object.animator || !object.animator->enabled)
            continue;
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
        if (!asset)
            continue;

        AnimatorInstance& inst = instances[object.id];
        if (!object.animator->animationAsset.empty())
        {
            AnimationPlayback* player = ResolvePlayback(object, inst, assets, *asset);
            if (!player) continue;
            AnimatorComponent& component = *object.animator;
            const float dt = component.playing ? Time::DeltaTimeFor(component.timeChannel, object.timeScale) * component.speed : 0;
            player->Advance(*asset, dt, &graphEvents);
            component.currentTime = player->layers.front().time;
            inst.SetCurrentTime(component.currentTime);
            inst.ApplyPose(asset->skeleton, player->result.bones);
            object.skinnedMesh->morphWeights = player->result.shapes;
            skinPalettes[object.id] = inst.GetSkinMatrices();
            continue;
        }
        if (!object.animator->clipName.empty() && inst.CurrentClip() != object.animator->clipName &&
            object.animator->playing)
        {
            if (!inst.CurrentClip().empty() && object.animator->defaultCrossFade > 0.0f)
            {
                inst.SetSpeed(object.animator->speed);
                inst.CrossFade(object.animator->clipName.c_str(), object.animator->defaultCrossFade, object.animator->loop);
            }
            else
            {
                inst.Play(object.animator->clipName.c_str(), object.animator->loop, object.animator->speed);
            }
        }
        else
        {
            inst.SetSpeed(object.animator->speed);
        }

        if (object.animator->playing)
        {
            extraEvents.clear();
            const std::string& activeClip = inst.CurrentClip();
            for (const AnimatorClipEvent& ev : object.animator->events)
            {
                if (!ev.name.empty() && (ev.clipName.empty() || ev.clipName == activeClip))
                {
                    extraEvents.push_back({ ev.time, ev.name });
                }
            }

            EventDispatchContext ctx{};
            ctx.objectId = object.id;
            ctx.clipName = activeClip.c_str();
            ctx.time = inst.CurrentTime();
            ctx.runner = scriptRunner;

            inst.Update(*asset, object.animator->timeChannel, object.timeScale,
                        &DispatchEventToScripts, &ctx,
                        extraEvents.empty() ? nullptr : extraEvents.data(), extraEvents.size());
            object.animator->currentTime = inst.CurrentTime();
        }
        else if (!object.animator->clipName.empty())
        {
            inst.EvaluateAtTime(*asset, object.animator->clipName.c_str(), object.animator->currentTime,
                                object.animator->loop);
        }
        object.skinnedMesh->morphWeights = inst.morphWeights;
        skinPalettes[object.id] = inst.GetSkinMatrices();
    }
    // A script can stop the current graph or change the scene from inside OnEvent.
    for (const GraphEvent& item : graphEvents)
    {
        EventDispatchContext context{item.actorId, item.clip.c_str(), item.event.time, scriptRunner};
        DispatchEventToScripts(item.event.name.c_str(), &context);
    }
}

} // namespace Animator
