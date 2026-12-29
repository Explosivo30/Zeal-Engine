#include "AnimationStudio.h"
#include "Platform.h"

#include <json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>

using Json = nlohmann::json;

NLOHMANN_JSON_SERIALIZE_ENUM(KeyTangent, {
    { KeyTangent::Step, "Step" },
    { KeyTangent::Linear, "Linear" },
    { KeyTangent::Auto, "Auto" },
    { KeyTangent::Flat, "Flat" },
    { KeyTangent::Free, "Free" },
})

NLOHMANN_JSON_SERIALIZE_ENUM(StateSourceMode, {
    { StateSourceMode::Clip, "Clip" },
    { StateSourceMode::BlendSpace1D, "BlendSpace1D" },
    { StateSourceMode::BlendSpace2D, "BlendSpace2D" },
})

void to_json(Json& data, const CurveKey& key)
{
    data = Json{
        { "time", key.time },
        { "value", key.value }
    };

    if (key.hasCustomTangent)
    {
        data["tangentMode"] = key.tangentMode;
        data["inTangent"] = key.inTangent;
        data["outTangent"] = key.outTangent;
        data["hasCustomTangent"] = true;
    }
}

void from_json(const Json& data, CurveKey& key)
{
    key = CurveKey{};
    key.time = data.value("time", 0.0f);
    key.value = data.value("value", 0.0f);

    if (data.contains("hasCustomTangent"))
    {
        key.hasCustomTangent = data.value("hasCustomTangent", false);
    }
    else if (data.contains("tangentMode") || data.contains("inTangent") || data.contains("outTangent"))
    {
        key.hasCustomTangent = true;
    }

    if (data.contains("tangentMode"))
    {
        if (data["tangentMode"].is_number_integer())
        {
            const int mode = std::clamp(data["tangentMode"].get<int>(), 0, 4);
            key.tangentMode = static_cast<KeyTangent>(mode);
        }
        else
        {
            key.tangentMode = data["tangentMode"].get<KeyTangent>();
        }
    }

    key.inTangent = data.value("inTangent", 0.0f);
    key.outTangent = data.value("outTangent", 0.0f);
}

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AnimationCurve, keys, interpolation)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AnimationEvent, time, name)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RigBinding, bone, axis, gain)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RigControl, name, bindings, shape, effector, facial, minimum, maximum,
                                                handleShape, handleColor, handleRadius)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RigPose, name, values)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AnimationRig, controls, expressions, jaw, poses)

void to_json(Json& data, const QuatKey& key)
{
    data = { key.time, key.value.w, key.value.x, key.value.y, key.value.z };
}

void from_json(const Json& data, QuatKey& key)
{
    key.time = data.at(0);
    key.value = glm::quat(
        data.at(1).get<float>(),
        data.at(2).get<float>(),
        data.at(3).get<float>(),
        data.at(4).get<float>()
    );

    if (glm::length(key.value) < ZealConstants::Animation::ReachEpsilon)
    {
        throw std::runtime_error("Invalid rotation");
    }

    key.value = glm::normalize(key.value);
}

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(StudioClip, source, duration, fps, tracks, events, voice, analysis,
                                                corrections, baked)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(BlendSpaceSample, clip, x, y)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(BlendSpace1D, parameter, samples)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(BlendSpace2D, parameterX, parameterY, samples)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GraphState, name, clip, loop, x, y, sourceMode, blendSpace1D,
                                                blendSpace2D, speed, speedParameter)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GraphCondition, parameter, comparison, threshold)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GraphTransition, from, to, parameter, comparison, threshold, seconds,
                                                conditions, hasExitTime, exitTime, fromState)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GraphLayer, name, weight, additive, mask, states, transitions,
                                                faceOnly)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GraphParameter, name, type, initial)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AnimationDocument, version, model, clip, rig, parameters, layers)

namespace
{

void CheckCurve(const AnimationCurve& curve)
{
    float last = -1.0f;

    for (const CurveKey& key : curve.keys)
    {
        if (!std::isfinite(key.time) || !std::isfinite(key.value) ||
            !std::isfinite(key.inTangent) || !std::isfinite(key.outTangent) ||
            key.time < 0.0f || key.time <= last)
        {
            throw std::runtime_error("Invalid keyframe order or value");
        }

        last = key.time;
    }
}

float ComputeAutoSlope(const std::vector<CurveKey>& keys, std::size_t index)
{
    if (keys.size() < 2)
    {
        return 0.0f;
    }

    const float minSpan = ZealConstants::Animation::MinKeySpan;

    if (index == 0)
    {
        const float dt = std::max(keys[1].time - keys[0].time, minSpan);
        return (keys[1].value - keys[0].value) / dt;
    }

    if (index + 1 >= keys.size())
    {
        const float dt = std::max(keys[index].time - keys[index - 1].time, minSpan);
        return (keys[index].value - keys[index - 1].value) / dt;
    }

    const float dt = std::max(keys[index + 1].time - keys[index - 1].time, minSpan);
    return (keys[index + 1].value - keys[index - 1].value) / dt;
}

float ResolveOutgoingSlope(const std::vector<CurveKey>& keys, std::size_t startIdx, float span)
{
    const CurveKey& start = keys[startIdx];
    const CurveKey& next = keys[startIdx + 1];

    if (!start.hasCustomTangent)
    {
        return ComputeAutoSlope(keys, startIdx);
    }

    switch (start.tangentMode)
    {
        case KeyTangent::Free:
            return start.outTangent;
        case KeyTangent::Flat:
            return 0.0f;
        case KeyTangent::Linear:
            return (next.value - start.value) / std::max(span, ZealConstants::Animation::MinKeySpan);
        case KeyTangent::Auto:
        case KeyTangent::Step:
        default:
            return ComputeAutoSlope(keys, startIdx);
    }
}

float ResolveIncomingSlope(const std::vector<CurveKey>& keys, std::size_t nextIdx, float span)
{
    const CurveKey& start = keys[nextIdx - 1];
    const CurveKey& next = keys[nextIdx];

    if (!next.hasCustomTangent)
    {
        return ComputeAutoSlope(keys, nextIdx);
    }

    switch (next.tangentMode)
    {
        case KeyTangent::Free:
            return next.inTangent;
        case KeyTangent::Flat:
            return 0.0f;
        case KeyTangent::Linear:
            return (next.value - start.value) / std::max(span, ZealConstants::Animation::MinKeySpan);
        case KeyTangent::Auto:
        case KeyTangent::Step:
        default:
            return ComputeAutoSlope(keys, nextIdx);
    }
}

void CheckCondition(const GraphCondition& condition, const std::set<std::string>& parameters,
                    const std::string& layerName)
{
    if (condition.comparison < 0 || condition.comparison > 3)
    {
        throw std::runtime_error("Invalid transition condition: " + layerName);
    }

    if (condition.comparison != 3 && !parameters.count(condition.parameter))
    {
        throw std::runtime_error("Missing parameter: " + condition.parameter);
    }
}

void CheckDocument(const AnimationDocument& document)
{
    const StudioClip& clip = document.clip;

    if (document.version != ZealConstants::Animation::DocumentVersion ||
        clip.duration <= 0.0f ||
        clip.duration > ZealConstants::AnimationEvent::MaxTime ||
        !std::isfinite(clip.duration) ||
        clip.fps < 1 ||
        clip.fps > 240)
    {
        throw std::runtime_error("Unsupported animation version, duration or frame rate");
    }

    for (const auto& track : clip.tracks)
    {
        CheckCurve(track.second);
    }

    for (const auto& channel : clip.baked)
    {
        float previous = -1.0f;

        for (const QuatKey& key : channel.second)
        {
            if (!std::isfinite(key.time) || key.time < 0.0f || key.time <= previous)
            {
                throw std::runtime_error("Unordered baked keys: " + channel.first);
            }

            previous = key.time;
        }
    }

    CheckCurve(clip.analysis);
    CheckCurve(clip.corrections);

    std::set<std::string> names;

    for (const RigControl& control : document.rig.controls)
    {
        if (control.name.empty() || !names.insert(control.name).second || control.minimum >= control.maximum)
        {
            throw std::runtime_error("Invalid or repeated control: " + control.name);
        }

        if (control.handleShape < 0 || control.handleShape > 2 ||
            control.handleRadius < 2.0f || control.handleRadius > 30.0f)
        {
            throw std::runtime_error("Invalid handle: " + control.name);
        }

        for (const RigBinding& binding : control.bindings)
        {
            if (binding.axis < 0 || binding.axis >= 6)
            {
                throw std::runtime_error("Invalid control axis");
            }
        }
    }

    std::set<std::string> parameters;

    for (const GraphParameter& param : document.parameters)
    {
        if (param.name.empty() || !parameters.insert(param.name).second || param.type < 0 || param.type > 2)
        {
            throw std::runtime_error("Invalid parameter: " + param.name);
        }
    }

    std::set<std::string> layers;

    for (const GraphLayer& layer : document.layers)
    {
        if (layer.name.empty() || !layers.insert(layer.name).second || layer.states.empty())
        {
            throw std::runtime_error("Missing state or duplicate layer: " + layer.name);
        }

        std::set<std::string> states;

        for (const GraphState& state : layer.states)
        {
            if (state.name.empty() || !states.insert(state.name).second)
            {
                throw std::runtime_error("Invalid state in layer: " + layer.name);
            }
        }

        for (const GraphTransition& link : layer.transitions)
        {
            const bool anyState = (link.fromState == "*");

            if ((!anyState && (link.from < 0 || static_cast<std::size_t>(link.from) >= layer.states.size())) ||
                link.to < 0 ||
                static_cast<std::size_t>(link.to) >= layer.states.size() ||
                link.seconds < 0.0f)
            {
                throw std::runtime_error("Invalid transition: " + layer.name);
            }

            if (!link.conditions.empty())
            {
                for (const GraphCondition& condition : link.conditions)
                {
                    CheckCondition(condition, parameters, layer.name);
                }
            }
            else if (!link.hasExitTime || !link.parameter.empty() || link.comparison == 3)
            {
                if (link.comparison < 0 || link.comparison > 3)
                {
                    throw std::runtime_error("Invalid transition: " + layer.name);
                }

                if (link.comparison != 3 && !parameters.count(link.parameter))
                {
                    throw std::runtime_error("Missing parameter: " + link.parameter);
                }
            }
        }
    }
}

} // namespace

void RigPose::Save(const std::filesystem::path& path) const
{
    const Json data = *this;
    Zeal::Platform::WriteFileAtomic(path, data.dump(2) + "\n");
}

RigPose RigPose::Load(const std::filesystem::path& path)
{
    std::ifstream input(path);

    if (!input)
    {
        throw std::runtime_error("Missing pose: " + path.u8string());
    }

    const Json data = Json::parse(input);
    return data.get<RigPose>();
}

void AnimationDocument::Save(const std::filesystem::path& path) const
{
    CheckDocument(*this);
    const Json data = *this;
    Zeal::Platform::WriteFileAtomic(path, data.dump(2) + "\n");
}

AnimationDocument AnimationDocument::Load(const std::filesystem::path& path)
{
    std::ifstream input(path);

    if (!input)
    {
        throw std::runtime_error("Missing animation: " + path.u8string());
    }

    const Json data = Json::parse(input);

    if (!data.contains("version"))
    {
        throw std::runtime_error("Missing animation version");
    }

    AnimationDocument doc = data.get<AnimationDocument>();
    CheckDocument(doc);
    return doc;
}

void AnimationDocument::Validate(const SkinnedModelAsset& asset) const
{
    CheckDocument(*this);

    auto requireBone = [&](const std::string& name)
    {
        const int index = asset.skeleton.FindBoneIndex(name.c_str());

        if (index < 0)
        {
            throw std::runtime_error("Missing bone: " + name);
        }

        return index;
    };

    if (!clip.source.empty() && asset.FindClipIndex(clip.source.c_str()) < 0)
    {
        throw std::runtime_error("Missing clip: " + clip.source);
    }

    for (const RigControl& control : rig.controls)
    {
        if (!control.effector.empty())
        {
            const int end = requireBone(control.effector);
            const int mid = asset.skeleton.bones[end].parentIndex;

            if (mid < 0 || asset.skeleton.bones[mid].parentIndex < 0)
            {
                throw std::runtime_error("Expected a two-bone chain: " + control.effector);
            }
        }

        for (const RigBinding& binding : control.bindings)
        {
            requireBone(binding.bone);
        }

        if (!control.shape.empty() &&
            std::find(asset.shapeNames.begin(), asset.shapeNames.end(), control.shape) == asset.shapeNames.end())
        {
            throw std::runtime_error("Missing shape: " + control.shape);
        }
    }

    for (const GraphLayer& layer : layers)
    {
        for (const std::string& bone : layer.mask)
        {
            requireBone(bone);
        }
    }

    for (const auto& channel : clip.baked)
    {
        requireBone(channel.first);
    }
}

float AnimationCurve::Sample(float time, float fallback) const
{
    if (keys.empty())
    {
        return fallback;
    }

    const auto upper = std::upper_bound(
        keys.begin(),
        keys.end(),
        time,
        [](float t, const CurveKey& key)
        {
            return t < key.time;
        }
    );

    if (upper == keys.begin())
    {
        return upper->value;
    }

    const std::size_t startIdx = static_cast<std::size_t>(std::distance(keys.begin(), std::prev(upper)));
    const CurveKey& start = keys[startIdx];

    if (upper == keys.end())
    {
        return start.value;
    }

    const std::size_t nextIdx = startIdx + 1;
    const CurveKey& next = keys[nextIdx];
    const float span = next.time - start.time;

    if (span <= ZealConstants::Animation::MinKeySpan)
    {
        return start.value;
    }

    const float factor = std::clamp((time - start.time) / span, 0.0f, 1.0f);

    if (!start.hasCustomTangent && !next.hasCustomTangent)
    {
        if (interpolation == 0)
        {
            return start.value;
        }

        const float eased = (interpolation == 2) ? glm::smoothstep(0.0f, 1.0f, factor) : factor;
        return glm::mix(start.value, next.value, eased);
    }

    if (start.hasCustomTangent && start.tangentMode == KeyTangent::Step)
    {
        return start.value;
    }

    if (start.hasCustomTangent && start.tangentMode == KeyTangent::Linear &&
        (!next.hasCustomTangent || next.tangentMode == KeyTangent::Linear))
    {
        return glm::mix(start.value, next.value, factor);
    }

    const float outSlope = ResolveOutgoingSlope(keys, startIdx, span);
    const float inSlope = ResolveIncomingSlope(keys, nextIdx, span);
    return InterpolateCubic(start.value, outSlope, next.value, inSlope, factor, span);
}

void AnimationCurve::Set(float time, float value)
{
    time = std::max(time, 0.0f);

    const auto found = std::lower_bound(
        keys.begin(),
        keys.end(),
        time - ZealConstants::Animation::MinKeySpan,
        [](const CurveKey& key, float t)
        {
            return key.time < t;
        }
    );

    if (found != keys.end() && std::abs(found->time - time) <= ZealConstants::Animation::MinKeySpan)
    {
        found->value = value;
    }
    else
    {
        keys.insert(found, CurveKey{ time, value });
    }
}

void AnimationCurve::SetKey(const CurveKey& key)
{
    CurveKey sanitized = key;
    sanitized.time = std::max(sanitized.time, 0.0f);

    const auto found = std::lower_bound(
        keys.begin(),
        keys.end(),
        sanitized.time - ZealConstants::Animation::MinKeySpan,
        [](const CurveKey& existing, float t)
        {
            return existing.time < t;
        }
    );

    if (found != keys.end() && std::abs(found->time - sanitized.time) <= ZealConstants::Animation::MinKeySpan)
    {
        *found = sanitized;
    }
    else
    {
        keys.insert(found, sanitized);
    }
}

void SampleMorphWeights(const SkinnedModelAsset& asset, const AnimationClipAsset& clip, float time, bool loop,
                        std::vector<float>& values)
{
    values = asset.defaultWeights;

    if (loop && clip.duration > 0.0f)
    {
        time = std::fmod(time, clip.duration);

        if (time < 0.0f)
        {
            time += clip.duration;
        }
    }

    for (const MorphChannel& channel : clip.morphs)
    {
        if (channel.keys.empty() || channel.shape >= values.size())
        {
            continue;
        }

        const auto next = std::upper_bound(
            channel.keys.begin(),
            channel.keys.end(),
            time,
            [](float t, const WeightKey& key)
            {
                return t < key.time;
            }
        );

        if (next == channel.keys.begin())
        {
            values[channel.shape] = next->value;
            continue;
        }

        const WeightKey& start = *std::prev(next);

        if (next == channel.keys.end() || start.mode == TrackInterpolation::Step)
        {
            values[channel.shape] = start.value;
            continue;
        }

        const float span = next->time - start.time;
        const float t = (time - start.time) / span;

        values[channel.shape] = (start.mode == TrackInterpolation::Cubic)
            ? InterpolateCubic(start.value, start.outgoing, next->value, next->incoming, t, span)
            : glm::mix(start.value, next->value, t);
    }
}
