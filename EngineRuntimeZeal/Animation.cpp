#include "ZealConstants.h"
#include "Animation.h"
#include "Assets.h"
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
#include <cmath>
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
    for (size_t i = 0; i < data->materials_count; ++i)
        asset.materialNames.emplace_back(data->materials[i].name ? data->materials[i].name : "Material " + std::to_string(i+1));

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

    // 2. Load mesh vertices & indices (supports integer JOINTS_0 + WEIGHTS_0).
    glm::vec3 minB(std::numeric_limits<float>::max());
    glm::vec3 maxB(std::numeric_limits<float>::lowest());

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
                else if (attr.type == cgltf_attribute_type_joints && attr.index == 0) jointsAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_weights && attr.index == 0) weightsAcc = attr.data;
            }

            if (posAcc == nullptr || posAcc->count == 0) continue;

            const std::uint32_t baseVertex = static_cast<std::uint32_t>(asset.vertices.size());
            asset.vertices.resize(baseVertex + posAcc->count);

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
            part.indexCount = static_cast<uint32_t>(asset.indices.size()) - part.firstIndex;
            if (!tangentAcc) GenerateSkinTangents(asset, part);
            asset.primitives.push_back(part);
        }
    }

    if (!asset.vertices.empty())
    {
        asset.boundsMin = minB;
        asset.boundsMax = maxB;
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
