#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"
#include "Quaternion.h"
#include "ZealTime.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

class AssetManager;
class Scene;
class ScriptRunner;

#include <memory>
struct AnimationPlayback;
struct AnimatorComponent;
struct GameObject;

struct MorphDelta
{
    glm::vec4 position{}, normal{}, tangent{};
};

struct SkinPrimitive
{
    std::uint32_t firstIndex{}, indexCount{}, firstVertex{}, vertexCount{};
    std::uint32_t materialSlot{}, firstShape{}, shapeCount{}, deltaOffset{};
};

enum class TrackInterpolation { Linear, Step, Cubic };

template<class Value>
Value InterpolateCubic(const Value& a, const Value& outgoing, const Value& b, const Value& incoming,
                       float t, float seconds)
{
    const float t2 = t * t, t3 = t2 * t;
    return a * (2 * t3 - 3 * t2 + 1) + outgoing * ((t3 - 2 * t2 + t) * seconds)
         + b * (3 * t2 - 2 * t3) + incoming * ((t3 - t2) * seconds);
}

struct WeightKey
{
    float time{}, value{};
    TrackInterpolation mode = TrackInterpolation::Linear;
    float incoming{}, outgoing{};
};
struct MorphChannel
{
    std::size_t shape = 0;
    std::vector<WeightKey> keys;
};

// Single bone in a hierarchical skeleton
struct Bone
{
    std::string name;
    int parentIndex = -1;
    glm::vec3 bindPosition{ 0.0f };
    glm::quat bindRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 bindScale{ 1.0f };
    glm::mat4 parentSpace{ 1.0f };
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
    TrackInterpolation mode = TrackInterpolation::Linear;
    glm::vec3 incoming{}, outgoing{};
};

struct QuatKey
{
    float time = 0.0f;
    glm::quat value{ 1.0f, 0.0f, 0.0f, 0.0f };
    TrackInterpolation mode = TrackInterpolation::Linear;
    glm::quat incoming{}, outgoing{};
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
    std::vector<MorphChannel> morphs;
};

// Vertex with integer joint indices (uvec4, uploaded via glVertexAttribIPointer) and weights
struct SkinnedVertex
{
    glm::vec3 position{ 0.0f };
    glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
    glm::vec2 uv{ 0.0f };
    glm::vec4 tangent{ 1.0f, 0.0f, 0.0f, 1.0f }; // xyz = tangent, w = bitangent sign (+1/-1)
    glm::uvec4 joints{ 0u, 0u, 0u, 0u };
    glm::vec4 weights{ 1.0f, 0.0f, 0.0f, 0.0f };
};

// Single material slice inside a skinned model's shared VBO/EBO
struct SkinnedSubMesh
{
    std::uint32_t indexOffset = 0;
    std::uint32_t indexCount = 0;
    std::uint32_t materialSlot = 0;
    std::string name;
};

// Default PBR properties parsed from glTF/GLB material definitions (used as fallback & .zealmat extraction source)
struct SkinnedEmbeddedMaterial
{
    std::string name;
    glm::vec4 albedoColor{ 1.0f };
    float metallic = 0.0f;
    float roughness = 0.5f;
    glm::vec3 emissiveColor{ 0.0f };
    float emissiveIntensity = 0.0f;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    bool alphaCutout = false;
    bool transparent = false;
    std::string albedoTextureUri;
    std::string normalTextureUri;
    std::string metallicRoughnessTextureUri;
    std::string occlusionTextureUri;
    std::string emissiveTextureUri;
};

// Complete skinned asset imported from a .gltf / .glb file
struct SkinnedModelAsset
{
    std::vector<SkinnedVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<SkinnedSubMesh> submeshes;
    std::vector<SkinPrimitive> primitives;
    std::vector<std::string> materialNames;
    std::vector<std::string> shapeNames;
    std::vector<SkinnedEmbeddedMaterial> embeddedMaterials;
    std::vector<float> defaultWeights;
    std::vector<MorphDelta> deltas;
    std::vector<glm::mat4> restMatrices;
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

// Loads mesh, submeshes, material metadata, skeleton, and all animation clips from a .gltf or .glb file via cgltf
ENGINE_API SkinnedModelAsset LoadGltfSkinnedAsset(const std::filesystem::path& path);

// Extracts glTF/GLB materials and embedded/referenced textures into .zealmat files and returns asset-relative material keys ordered by slot
ENGINE_API std::vector<std::string> ExtractGltfMaterials(const std::filesystem::path& gltfPath,
                                                         const std::filesystem::path& outputMaterialDir,
                                                         const std::filesystem::path& assetRoot,
                                                         bool overwrite = false);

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

// Payload delivered to Component::OnEvent(eventName, &payload) when an AnimationEvent fires.
struct AnimationEventPayload
{
    std::uint32_t objectId = 0;
    const char* clipName = "";
    const char* eventName = "";
    float time = 0.0f;
};

// Runtime playback state for a single animated character (supports CrossFade, TimeChannels, events, sockets & Timeline scrubbing)
class AnimatorInstance
{
public:
    std::shared_ptr<AnimationPlayback> playback;
    std::vector<float> morphWeights;
    ENGINE_API void ApplyPose(const SkeletonAsset& skeleton, const std::vector<BonePose>& pose);
    ENGINE_API void Play(const char* clipName, bool loop = true, float speed = 1.0f);
    ENGINE_API void CrossFade(const char* clipName, float fadeDuration = ZealConstants::Animation::CrossFadeSeconds, bool loop = true);
    ENGINE_API void Stop();
    void SetSpeed(float playbackSpeed) { speed = playbackSpeed; }
    float Speed() const { return speed; }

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
        void* userData = nullptr,
        const AnimationEvent* extraEvents = nullptr,
        std::size_t extraEventCount = 0);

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

// Runtime script facade bound to the active Play scene (mirrors Audio, GameUI & NavMesh)
namespace Animator
{
    ENGINE_API void Bind(Scene* scene,
                         AssetManager* assets,
                         std::unordered_map<std::uint32_t, AnimatorInstance>* instances);
    ENGINE_API void Unbind();
    ENGINE_API bool SetFloat(std::uint32_t objectId, const char* name, float value);
    ENGINE_API bool SetBool(std::uint32_t objectId, const char* name, bool value);
    ENGINE_API bool SetTrigger(std::uint32_t objectId, const char* name);
    ENGINE_API bool SetLayerWeight(std::uint32_t objectId, const char* name, float value);

    ENGINE_API float GetFloat(std::uint32_t objectId, const char* name, float fallback = 0.0f);
    ENGINE_API bool GetBool(std::uint32_t objectId, const char* name, bool fallback = false);
    ENGINE_API float GetLayerWeight(std::uint32_t objectId, const char* name, float fallback = 0.0f);
    ENGINE_API std::string CurrentState(std::uint32_t objectId, const char* layerName = "");
    ENGINE_API float NormalizedTime(std::uint32_t objectId, const char* layerName = "");

    ENGINE_API bool PlayMontage(std::uint32_t objectId, const char* clipPath, const char* slotOrLayer = "",
                                float fadeIn = 0.1f, float fadeOut = 0.15f);

    ENGINE_API bool Play(std::uint32_t objectId, const char* clipName, bool loop = true, float speed = 1.0f);
    ENGINE_API bool CrossFade(std::uint32_t objectId, const char* clipName, float fadeDuration = ZealConstants::Animation::CrossFadeSeconds, bool loop = true);
    ENGINE_API void Stop(std::uint32_t objectId);
    ENGINE_API void SetSpeed(std::uint32_t objectId, float speed);
    ENGINE_API bool IsPlaying(std::uint32_t objectId);
    ENGINE_API std::string CurrentClip(std::uint32_t objectId);
    ENGINE_API float CurrentTime(std::uint32_t objectId);
    ENGINE_API bool GetBoneWorldMatrix(std::uint32_t objectId, const char* boneName, glm::mat4& outMatrix);
    ENGINE_API bool GetBoneWorldPosition(std::uint32_t objectId, const char* boneName, Vector3& outPosition);
    ENGINE_API bool GetBoneWorldRotation(std::uint32_t objectId, const char* boneName, Quaternion& outRotation);
    ENGINE_API bool PreviewAtTime(GameObject& object, AnimatorInstance& instance,
                                  AssetManager& assets, const SkinnedModelAsset& asset);

    ENGINE_API void PrepareScene(Scene& scene, AssetManager& assets,
                                 std::unordered_map<std::uint32_t, AnimatorInstance>& instances,
                                 std::unordered_map<std::uint32_t, std::vector<glm::mat4>>& skinPalettes);

    // Shared per-frame skeletal step + AnimationEvent -> Component::OnEvent dispatch for Editor Play and ZealPlayer.
    ENGINE_API void StepScene(Scene& scene,
                              AssetManager& assets,
                              std::unordered_map<std::uint32_t, AnimatorInstance>& instances,
                              std::unordered_map<std::uint32_t, std::vector<glm::mat4>>& skinPalettes,
                              ScriptRunner* scriptRunner = nullptr);
}
