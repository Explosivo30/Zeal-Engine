#pragma once

#include "Animation.h"

#include <array>
#include <map>

using AnimationValues = std::map<std::string, float>;

enum class KeyTangent
{
    Step = 0,
    Linear = 1,
    Auto = 2,
    Flat = 3,
    Free = 4
};

enum class StateSourceMode
{
    Clip = 0,
    BlendSpace1D = 1,
    BlendSpace2D = 2
};

struct CurveKey
{
    float time = 0.0f;
    float value = 0.0f;
    KeyTangent tangentMode = KeyTangent::Auto;
    float inTangent = 0.0f;
    float outTangent = 0.0f;
    bool hasCustomTangent = false;
};

using AnimationKey = CurveKey;

struct AnimationCurve
{
    std::vector<CurveKey> keys;
    int interpolation = 1; // 0 = hold, 1 = linear, 2 = smooth

    ENGINE_API float Sample(float time, float fallback = 0.0f) const;
    ENGINE_API void Set(float time, float value);
    ENGINE_API void SetKey(const CurveKey& key);
};

struct RigBinding
{
    std::string bone;
    int axis = 0; // XYZ rotation in degrees, then XYZ translation
    float gain = 1.0f;
};

struct RigControl
{
    std::string name;
    std::vector<RigBinding> bindings;
    std::string shape;
    std::string effector;
    bool facial = false;
    float minimum = -1.0f;
    float maximum = 1.0f;
    int handleShape = 0;
    std::array<float, 3> handleColor{ 0.20f, 0.80f, 1.0f };
    float handleRadius = 6.0f;
};

struct RigPose
{
    std::string name;
    AnimationValues values;

    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static RigPose Load(const std::filesystem::path& path);
};

struct AnimationRig
{
    std::vector<RigControl> controls;
    std::map<std::string, AnimationValues> expressions;
    std::string jaw;
    std::vector<RigPose> poses;
};

struct StudioClip
{
    std::string source;
    float duration = 1.0f;
    int fps = ZealConstants::Animation::FramesPerSecond;
    std::map<std::string, AnimationCurve> tracks;
    std::vector<AnimationEvent> events;
    std::string voice;
    AnimationCurve analysis;
    AnimationCurve corrections;
    std::map<std::string, std::vector<QuatKey>> baked;
};

struct BlendSpaceSample
{
    std::string clip;
    float x = 0.0f;
    float y = 0.0f;
};

struct BlendSpace1D
{
    std::string parameter;
    std::vector<BlendSpaceSample> samples;
};

struct BlendSpace2D
{
    std::string parameterX;
    std::string parameterY;
    std::vector<BlendSpaceSample> samples;
};

struct GraphState
{
    std::string name;
    std::string clip;
    bool loop = true;
    float x = 20.0f;
    float y = 20.0f;
    StateSourceMode sourceMode = StateSourceMode::Clip;
    BlendSpace1D blendSpace1D;
    BlendSpace2D blendSpace2D;
    float speed = 1.0f;
    std::string speedParameter;
};

struct GraphCondition
{
    std::string parameter;
    int comparison = 0; // 0 = above, 1 = below, 2 = equal, 3 = end of clip
    float threshold = 0.5f;
};

struct GraphTransition
{
    int from = 0;
    int to = 0;
    std::string parameter;
    int comparison = 0; // 0 = above, 1 = below, 2 = equal, 3 = end of clip
    float threshold = 0.5f;
    float seconds = ZealConstants::Animation::CrossFadeSeconds;
    std::vector<GraphCondition> conditions;
    bool hasExitTime = false;
    float exitTime = 0.9f;
    std::string fromState; // "*" for Any State, or explicit state name
};

struct GraphLayer
{
    std::string name = "Base";
    float weight = 1.0f;
    bool additive = false;
    std::vector<std::string> mask;
    std::vector<GraphState> states;
    std::vector<GraphTransition> transitions;
    bool faceOnly = false;
};

struct GraphParameter
{
    std::string name;
    int type = 0; // 0 = float, 1 = bool, 2 = trigger
    float initial = 0.0f;
};

struct AnimationDocument
{
    int version = ZealConstants::Animation::DocumentVersion;
    std::string model;
    StudioClip clip;
    AnimationRig rig;
    std::vector<GraphParameter> parameters;
    std::vector<GraphLayer> layers;

    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static AnimationDocument Load(const std::filesystem::path& path);
    ENGINE_API void Validate(const SkinnedModelAsset& modelAsset) const;
};

struct AnimationPose
{
    std::vector<BonePose> bones;
    std::vector<float> shapes;
    std::vector<unsigned char> written;
    std::vector<unsigned char> shapeWritten;
};

struct LayerPlayback
{
    int state = 0;
    int previous = -1;
    float time = 0.0f;
    float previousTime = 0.0f;
    float elapsed = 0.0f;
    float fade = 0.0f;
    std::vector<AnimationDocument> clips;
    std::vector<std::vector<AnimationDocument>> blendClips;
    std::vector<unsigned char> mask;
    AnimationPose current;
    AnimationPose source;
};

struct MontagePlayback
{
    bool active = false;
    std::string clipKey;
    std::string layerName;
    float time = 0.0f;
    float fadeIn = 0.1f;
    float fadeOut = 0.15f;
    AnimationDocument document;
    AnimationPose pose;
};

struct GraphEvent
{
    uint32_t actorId = 0;
    std::string clip;
    AnimationEvent event;
};

struct AnimationPlayback
{
    std::string key;
    std::string error;
    std::string modelKey;
    std::map<std::string, std::string> overrides;
    bool loop = true;
    uint32_t actorId = 0;
    std::string activeVoice;
    float voiceSample = -1.0f;
    AnimationDocument graph;
    std::vector<LayerPlayback> layers;
    AnimationValues values;
    AnimationValues weights;
    AnimationPose result;
    MontagePlayback montage;

    ENGINE_API void Initialize(const AnimationDocument& document, const SkinnedModelAsset& asset,
                               const AssetManager* assets = nullptr, const AnimatorComponent* component = nullptr);

    ENGINE_API void Advance(const SkinnedModelAsset& asset, float delta, std::vector<GraphEvent>* events = nullptr);

    ENGINE_API bool PlayMontage(const std::string& clipRef, const SkinnedModelAsset& asset,
                                const AssetManager* assets = nullptr, const std::string& layerName = {},
                                float fadeIn = 0.1f, float fadeOut = 0.15f);

    ENGINE_API void StopMontage();

    ENGINE_API std::string CurrentStateName(const std::string& layerName = {}) const;

    ENGINE_API float StateNormalizedTime(const std::string& layerName = {}) const;
};

ENGINE_API float SampleStudioClipTime(float time, const StudioClip& clip, bool loop);

ENGINE_API void SampleMorphWeights(const SkinnedModelAsset& asset, const AnimationClipAsset& clip, float time,
                                   bool loop, std::vector<float>& values);

ENGINE_API void EvaluateAnimation(const AnimationDocument& document, const SkinnedModelAsset& asset, float time,
                                  AnimationPose& pose, bool editing = false, float voiceTime = -1.0f);

ENGINE_API AnimationRig DetectAnimationRig(const SkinnedModelAsset& asset);

ENGINE_API void BakeAnimation(AnimationDocument& document, const SkinnedModelAsset& asset);

ENGINE_API AnimationCurve AnalyzeDialogue(const std::filesystem::path& path);

ENGINE_API glm::vec3 ControlPosition(const SkinnedModelAsset& asset, const AnimationPose& pose,
                                     const std::string& name);

ENGINE_API RigPose CaptureRigPose(const AnimationDocument& document, float time, const std::string& name);

ENGINE_API void ApplyRigPose(AnimationDocument& document, const RigPose& pose, float time, float blend = 1.0f);

ENGINE_API RigPose MirrorPose(const AnimationRig& rig, const RigPose& pose);

ENGINE_API bool SnapIkToFk(AnimationDocument& document, const SkinnedModelAsset& asset,
                           const std::string& controlName, float time);

ENGINE_API bool SnapFkToIk(AnimationDocument& document, const SkinnedModelAsset& asset,
                           const std::string& controlName, float time);

ENGINE_API std::vector<glm::vec3> SampleTrajectory(const AnimationDocument& document, const SkinnedModelAsset& asset,
                                                   const std::string& targetName, int samples = 30,
                                                   bool editing = true);

ENGINE_API void EvaluateClipPoseAtTime(const AnimationDocument& document, const SkinnedModelAsset& asset, float time,
                                       std::vector<glm::mat4>& outSkinMatrices, bool editing = true);
