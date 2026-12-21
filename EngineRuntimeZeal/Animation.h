#pragma once

#include "EngineExport.h"
#include "ZealTime.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

constexpr std::size_t kMaxSkinJoints = 128;

// Single bone in a hierarchical skeleton
struct Bone
{
    std::string name;
    int parentIndex = -1;
    glm::vec3 bindPosition{ 0.0f };
    glm::quat bindRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 bindScale{ 1.0f };
    glm::mat4 inverseBindMatrix{ 1.0f };
};

// Reusable skeleton hierarchy loaded from glTF/GLB
struct SkeletonAsset
{
    std::vector<Bone> bones;

    ENGINE_API int FindBoneIndex(const char* name) const;
};

struct Vec3Key
{
    float time = 0.0f;
    glm::vec3 value{ 0.0f };
};

struct QuatKey
{
    float time = 0.0f;
    glm::quat value{ 1.0f, 0.0f, 0.0f, 0.0f };
};

// Keyframe tracks for a single bone inside an AnimationClipAsset
struct BoneChannel
{
    int boneIndex = -1;
    std::vector<Vec3Key> positions;
    std::vector<QuatKey> rotations;
    std::vector<Vec3Key> scales;
};

// Optional named event triggered when playback crosses a timestamp examp "Footstep"
struct AnimationEvent
{
    float time = 0.0f;
    std::string name;
};

// Single animation clip (e.g. "Idle", "Walk", "Jump").
struct AnimationClipAsset
{
    std::string name;
    float duration = 0.0f;
    std::vector<BoneChannel> channels;
    std::vector<AnimationEvent> events;
};

// Vertex with integer joint indices (uvec4, uploaded via glVertexAttribIPointer) and weights
struct SkinnedVertex
{
    glm::vec3 position{ 0.0f };
    glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
    glm::vec2 uv{ 0.0f };
    glm::uvec4 joints{ 0u, 0u, 0u, 0u };
    glm::vec4 weights{ 1.0f, 0.0f, 0.0f, 0.0f };
};

// Complete skinned asset imported from a .gltf / .glb file
struct SkinnedModelAsset
{
    std::vector<SkinnedVertex> vertices;
    std::vector<std::uint32_t> indices;
    SkeletonAsset skeleton;
    std::vector<AnimationClipAsset> clips;
    glm::vec3 boundsMin{ -0.5f };
    glm::vec3 boundsMax{ 0.5f };

    ENGINE_API int FindClipIndex(const char* name) const;
};

// Local TRS pose per bone stored before multiplying up the hierarchy so CrossFade / layers are clean
struct BonePose
{
    glm::vec3 position{ 0.0f };
    glm::quat rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 scale{ 1.0f };
};

// Loads mesh, skeleton, and all animation clips from a .gltf or .glb file via cgltf
ENGINE_API SkinnedModelAsset LoadGltfSkinnedAsset(const std::filesystem::path& path);

// Samples a clip at an exact timestamp (random-access: works for Timeline scrubbing too)
ENGINE_API void SampleClipPose(const SkeletonAsset& skeleton,
                               const AnimationClipAsset& clip,
                               float timeSeconds,
                               bool loop,
                               std::vector<BonePose>& outLocalPoses);

// Blends two local poses (alpha = 0 -> poseA, alpha = 1 -> poseB) using LERP + SLERP
ENGINE_API void BlendPoses(const std::vector<BonePose>& poseA,
                           const std::vector<BonePose>& poseB,
                           float alpha,
                           std::vector<BonePose>& outBlended);

// Converts local bone poses into global bone transforms and final GPU skinning matrices
ENGINE_API void ComputeSkinMatrices(const SkeletonAsset& skeleton,
                                    const std::vector<BonePose>& localPoses,
                                    std::vector<glm::mat4>& outGlobalTransforms,
                                    std::vector<glm::mat4>& outSkinMatrices);

using AnimationEventCallback = void (*)(const char* eventName, void* userData);

// Runtime playback state for a single animated character (supports CrossFade, TimeChannels, events, sockets & Timeline scrubbing)
class AnimatorInstance
{
public:
    ENGINE_API void Play(const char* clipName, bool loop = true, float speed = 1.0f);
    ENGINE_API void CrossFade(const char* clipName, float fadeDuration = 0.25f, bool loop = true);
    ENGINE_API void Stop();

    // Random-access evaluation at any exact timestamp (hook for future Zeal Director Timeline scrubbing)
    ENGINE_API bool EvaluateAtTime(const SkinnedModelAsset& model,
        const char* clipName,
        float timeSeconds,
        bool loop = false);

    // Advances playback using Time::DeltaTimeFor(timeChannel, objectTimeScale) (Selective Time S12)
    ENGINE_API void Update(const SkinnedModelAsset& model,
        TimeChannelId timeChannel = TimeChannels::World,
        float objectTimeScale = 1.0f,
        AnimationEventCallback onEvent = nullptr,
        void* userData = nullptr);

    ENGINE_API glm::mat4 GetBoneWorldMatrix(const SkinnedModelAsset& model,
        const char* boneName,
        const glm::mat4& ownerWorldMatrix) const;

    const std::vector<glm::mat4>& GetSkinMatrices() const { return skinMatrices; }
    const std::string& CurrentClip() const { return currentClip; }
    float CurrentTime() const { return currentTime; }
    void SetCurrentTime(float timeSeconds) { currentTime = (timeSeconds > 0.0f) ? timeSeconds : 0.0f; }
    bool IsPlaying() const { return playing; }
    bool IsCrossFading() const { return fadeDuration > 0.0f && fadeElapsed < fadeDuration; }

private:
    std::string currentClip;
    float currentTime = 0.0f;
    float speed = 1.0f;
    bool loop = true;
    bool playing = false;

    // CrossFade source clip state
    std::string prevClip;
    float prevTime = 0.0f;
    bool prevLoop = true;
    float fadeElapsed = 0.0f;
    float fadeDuration = 0.0f;

    std::vector<BonePose> poseA;
    std::vector<BonePose> poseB;
    std::vector<BonePose> finalPose;
    std::vector<glm::mat4> globalTransforms;
    std::vector<glm::mat4> skinMatrices;
};