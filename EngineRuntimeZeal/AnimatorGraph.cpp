#include "AnimationStudio.h"
#include "Assets.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace
{

AnimationDocument ResolveClip(const std::string& reference, const SkinnedModelAsset& asset,
                              const AssetManager* assets)
{
    AnimationDocument document;

    if (reference.empty())
    {
        return document;
    }

    const int index = asset.FindClipIndex(reference.c_str());

    if (index >= 0)
    {
        document.clip.source = reference;
        document.clip.duration = std::max(asset.clips[index].duration, ZealConstants::Animation::MinKeySpan);
        document.clip.events = asset.clips[index].events;
        return document;
    }

    if (!assets)
    {
        throw std::runtime_error("Missing animation: " + reference);
    }

    document = AnimationDocument::Load(assets->Path(reference));

    if (!document.layers.empty())
    {
        throw std::runtime_error("Expected a clip: " + reference);
    }

    document.Validate(asset);
    return document;
}

bool ConditionReached(const GraphCondition& condition, const AnimationValues& parameters, bool ended)
{
    if (condition.comparison == 3)
    {
        return ended;
    }

    const auto it = parameters.find(condition.parameter);

    if (it == parameters.end())
    {
        return false;
    }

    const float value = it->second;

    if (condition.comparison == 0)
    {
        return value > condition.threshold;
    }

    if (condition.comparison == 1)
    {
        return value < condition.threshold;
    }

    return std::abs(value - condition.threshold) < ZealConstants::Animation::MinKeySpan;
}

bool TransitionReached(const GraphTransition& link, int currentState, const AnimationValues& parameters,
                       float normalizedTime, bool ended)
{
    const bool anyState = (link.fromState == "*");

    if (anyState)
    {
        if (link.to == currentState)
        {
            return false;
        }
    }
    else if (link.from != currentState)
    {
        return false;
    }

    if (link.hasExitTime && normalizedTime < link.exitTime)
    {
        return false;
    }

    if (!link.conditions.empty())
    {
        for (const GraphCondition& condition : link.conditions)
        {
            if (!ConditionReached(condition, parameters, ended))
            {
                return false;
            }
        }

        return true;
    }

    if (!link.parameter.empty() || link.comparison == 3)
    {
        GraphCondition legacy;
        legacy.parameter = link.parameter;
        legacy.comparison = link.comparison;
        legacy.threshold = link.threshold;
        return ConditionReached(legacy, parameters, ended);
    }

    return link.hasExitTime;
}

void ConsumeTriggers(const GraphTransition& link, const std::vector<GraphParameter>& parameters,
                     AnimationValues& values)
{
    auto consumeName = [&](const std::string& name)
    {
        for (const GraphParameter& parameter : parameters)
        {
            if (parameter.type == 2 && parameter.name == name)
            {
                values[parameter.name] = 0.0f;
            }
        }
    };

    if (!link.conditions.empty())
    {
        for (const GraphCondition& condition : link.conditions)
        {
            consumeName(condition.parameter);
        }
    }
    else
    {
        consumeName(link.parameter);
    }
}

float StateDuration(const GraphLayer& layer, const LayerPlayback& player, int stateIdx)
{
    if (stateIdx < 0 || static_cast<std::size_t>(stateIdx) >= layer.states.size())
    {
        return 1.0f;
    }

    const GraphState& state = layer.states[stateIdx];

    if (state.sourceMode == StateSourceMode::Clip)
    {
        return std::max(player.clips[stateIdx].clip.duration, ZealConstants::Animation::MinKeySpan);
    }

    if (static_cast<std::size_t>(stateIdx) < player.blendClips.size() && !player.blendClips[stateIdx].empty())
    {
        float maxDuration = ZealConstants::Animation::MinKeySpan;

        for (const AnimationDocument& doc : player.blendClips[stateIdx])
        {
            maxDuration = std::max(maxDuration, doc.clip.duration);
        }

        return maxDuration;
    }

    return 1.0f;
}

float StateSpeed(const GraphState& state, const AnimationValues& values)
{
    float rate = state.speed;

    if (!state.speedParameter.empty())
    {
        const auto it = values.find(state.speedParameter);

        if (it != values.end())
        {
            rate *= it->second;
        }
    }

    return rate;
}

void BlendAnimationPoses(const AnimationPose& poseA, const AnimationPose& poseB, float alpha, AnimationPose& out)
{
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    BlendPoses(poseA.bones, poseB.bones, t, out.bones);

    const std::size_t shapeCount = std::min(poseA.shapes.size(), poseB.shapes.size());
    out.shapes.resize(shapeCount);

    for (std::size_t i = 0; i < shapeCount; ++i)
    {
        out.shapes[i] = glm::mix(poseA.shapes[i], poseB.shapes[i], t);
    }

    const std::size_t boneMaskCount = std::min(poseA.written.size(), poseB.written.size());
    out.written.resize(boneMaskCount);

    for (std::size_t i = 0; i < boneMaskCount; ++i)
    {
        out.written[i] = static_cast<unsigned char>(poseA.written[i] | poseB.written[i]);
    }

    const std::size_t shapeMaskCount = std::min(poseA.shapeWritten.size(), poseB.shapeWritten.size());
    out.shapeWritten.resize(shapeMaskCount);

    for (std::size_t i = 0; i < shapeMaskCount; ++i)
    {
        out.shapeWritten[i] = static_cast<unsigned char>(poseA.shapeWritten[i] | poseB.shapeWritten[i]);
    }
}

void EvaluateBlendSpace1D(const GraphState& state, const std::vector<AnimationDocument>& sampleDocs,
                          const SkinnedModelAsset& asset, const AnimationValues& values,
                          float stateTime, AnimationPose& outPose)
{
    const std::vector<BlendSpaceSample>& samples = state.blendSpace1D.samples;

    if (samples.empty() || sampleDocs.empty())
    {
        static const AnimationDocument emptyDoc;
        EvaluateAnimation(emptyDoc, asset, 0.0f, outPose);
        return;
    }

    const std::size_t count = std::min(samples.size(), sampleDocs.size());
    std::vector<std::size_t> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
    {
        return samples[a].x < samples[b].x;
    });

    const auto paramIt = values.find(state.blendSpace1D.parameter);
    const float paramValue = (paramIt != values.end()) ? paramIt->second : 0.0f;

    if (count == 1 || paramValue <= samples[order.front()].x)
    {
        const AnimationDocument& doc = sampleDocs[order.front()];
        const float localT = SampleStudioClipTime(stateTime, doc.clip, state.loop);
        EvaluateAnimation(doc, asset, localT, outPose);
        return;
    }

    if (paramValue >= samples[order.back()].x)
    {
        const AnimationDocument& doc = sampleDocs[order.back()];
        const float localT = SampleStudioClipTime(stateTime, doc.clip, state.loop);
        EvaluateAnimation(doc, asset, localT, outPose);
        return;
    }

    std::size_t loIdx = order.front();
    std::size_t hiIdx = order.back();

    for (std::size_t i = 0; i + 1 < count; ++i)
    {
        const std::size_t a = order[i];
        const std::size_t b = order[i + 1];

        if (paramValue >= samples[a].x && paramValue <= samples[b].x)
        {
            loIdx = a;
            hiIdx = b;
            break;
        }
    }

    const float span = samples[hiIdx].x - samples[loIdx].x;
    const float alpha = (span > ZealConstants::Animation::MinKeySpan)
        ? std::clamp((paramValue - samples[loIdx].x) / span, 0.0f, 1.0f)
        : 0.0f;

    const AnimationDocument& docA = sampleDocs[loIdx];
    const AnimationDocument& docB = sampleDocs[hiIdx];

    const float blendedDuration = std::max(
        glm::mix(docA.clip.duration, docB.clip.duration, alpha),
        ZealConstants::Animation::MinKeySpan
    );
    const float phase = state.loop
        ? (SampleStudioClipTime(stateTime, StudioClip{ "", blendedDuration }, true) / blendedDuration)
        : std::clamp(stateTime / blendedDuration, 0.0f, 1.0f);

    AnimationPose poseA;
    AnimationPose poseB;
    EvaluateAnimation(docA, asset, phase * docA.clip.duration, poseA);
    EvaluateAnimation(docB, asset, phase * docB.clip.duration, poseB);
    BlendAnimationPoses(poseA, poseB, alpha, outPose);
}

void EvaluateBlendSpace2D(const GraphState& state, const std::vector<AnimationDocument>& sampleDocs,
                          const SkinnedModelAsset& asset, const AnimationValues& values,
                          float stateTime, AnimationPose& outPose)
{
    const std::vector<BlendSpaceSample>& samples = state.blendSpace2D.samples;

    if (samples.empty() || sampleDocs.empty())
    {
        static const AnimationDocument emptyDoc;
        EvaluateAnimation(emptyDoc, asset, 0.0f, outPose);
        return;
    }

    const std::size_t count = std::min(samples.size(), sampleDocs.size());
    const auto itX = values.find(state.blendSpace2D.parameterX);
    const auto itY = values.find(state.blendSpace2D.parameterY);
    const float px = (itX != values.end()) ? itX->second : 0.0f;
    const float py = (itY != values.end()) ? itY->second : 0.0f;

    std::vector<float> weights(count, 0.0f);
    int exactHit = -1;

    for (std::size_t i = 0; i < count; ++i)
    {
        const float dx = px - samples[i].x;
        const float dy = py - samples[i].y;
        const float distSq = dx * dx + dy * dy;

        if (distSq < 1e-10f)
        {
            exactHit = static_cast<int>(i);
            break;
        }

        weights[i] = 1.0f / distSq;
    }

    if (exactHit >= 0)
    {
        const AnimationDocument& doc = sampleDocs[static_cast<std::size_t>(exactHit)];
        const float localT = SampleStudioClipTime(stateTime, doc.clip, state.loop);
        EvaluateAnimation(doc, asset, localT, outPose);
        return;
    }

    float weightSum = 0.0f;

    for (float w : weights)
    {
        weightSum += w;
    }

    if (weightSum <= ZealConstants::Animation::MinWeightSum)
    {
        const AnimationDocument& doc = sampleDocs.front();
        EvaluateAnimation(doc, asset, SampleStudioClipTime(stateTime, doc.clip, state.loop), outPose);
        return;
    }

    float blendedDuration = 0.0f;

    for (std::size_t i = 0; i < count; ++i)
    {
        weights[i] /= weightSum;
        blendedDuration += weights[i] * sampleDocs[i].clip.duration;
    }

    blendedDuration = std::max(blendedDuration, ZealConstants::Animation::MinKeySpan);
    const float phase = state.loop
        ? (SampleStudioClipTime(stateTime, StudioClip{ "", blendedDuration }, true) / blendedDuration)
        : std::clamp(stateTime / blendedDuration, 0.0f, 1.0f);

    float accumWeight = 0.0f;
    AnimationPose samplePose;
    AnimationPose accumPose;

    for (std::size_t i = 0; i < count; ++i)
    {
        if (weights[i] <= 1e-4f)
        {
            continue;
        }

        const AnimationDocument& doc = sampleDocs[i];
        EvaluateAnimation(doc, asset, phase * doc.clip.duration, samplePose);

        if (accumWeight <= 0.0f)
        {
            accumPose = samplePose;
            accumWeight = weights[i];
        }
        else
        {
            accumWeight += weights[i];
            const float stepAlpha = weights[i] / accumWeight;
            BlendAnimationPoses(accumPose, samplePose, stepAlpha, accumPose);
        }
    }

    outPose = std::move(accumPose);
}

void EvaluateState(const GraphLayer& layer, const LayerPlayback& player, int stateIdx, float stateTime,
                   const SkinnedModelAsset& asset, const AnimationValues& values, AnimationPose& outPose,
                   float voiceTime = -1.0f)
{
    const GraphState& state = layer.states[stateIdx];

    if (state.sourceMode == StateSourceMode::BlendSpace1D)
    {
        EvaluateBlendSpace1D(state, player.blendClips[stateIdx], asset, values, stateTime, outPose);
        return;
    }

    if (state.sourceMode == StateSourceMode::BlendSpace2D)
    {
        EvaluateBlendSpace2D(state, player.blendClips[stateIdx], asset, values, stateTime, outPose);
        return;
    }

    const AnimationDocument& document = player.clips[stateIdx];
    const float localTime = SampleStudioClipTime(stateTime, document.clip, state.loop);
    EvaluateAnimation(document, asset, localTime, outPose, false, voiceTime >= 0.0f ? voiceTime : localTime);
}

void MixLayerPose(AnimationPose& output, const AnimationPose& pose, const SkinnedModelAsset& asset,
                  const std::vector<unsigned char>& mask, bool additive, bool mixShapes, float weight)
{
    if (weight <= 0.0f)
    {
        return;
    }

    for (std::size_t i = 0; i < pose.bones.size(); ++i)
    {
        if (i >= mask.size() || !mask[i] || i >= pose.written.size() || !pose.written[i])
        {
            continue;
        }

        BonePose& dest = output.bones[i];
        const BonePose& src = pose.bones[i];
        const Bone& rest = asset.skeleton.bones[i];

        if (pose.written[i] & 1)
        {
            const glm::vec3 target = additive ? (dest.position + src.position - rest.bindPosition) : src.position;
            dest.position = glm::mix(dest.position, target, weight);
        }

        if (pose.written[i] & 2)
        {
            const glm::quat target = additive
                ? (dest.rotation * glm::inverse(rest.bindRotation) * src.rotation)
                : src.rotation;
            dest.rotation = glm::normalize(glm::slerp(dest.rotation, target, weight));
        }

        if (pose.written[i] & 4)
        {
            const glm::vec3 target = additive ? (dest.scale + src.scale - rest.bindScale) : src.scale;
            dest.scale = glm::mix(dest.scale, target, weight);
        }
    }

    if (mixShapes)
    {
        for (std::size_t i = 0; i < pose.shapes.size(); ++i)
        {
            if (i >= pose.shapeWritten.size() || !pose.shapeWritten[i])
            {
                continue;
            }

            const float target = additive
                ? (output.shapes[i] + pose.shapes[i] - asset.defaultWeights[i])
                : pose.shapes[i];
            output.shapes[i] = glm::mix(output.shapes[i], target, weight);
        }
    }
}

void MixLayer(AnimationPose& output, const AnimationPose& pose, const SkinnedModelAsset& asset,
              const GraphLayer& layer, const LayerPlayback& player, float weight)
{
    MixLayerPose(output, pose, asset, player.mask, layer.additive, layer.mask.empty() || layer.faceOnly, weight);
}

void DispatchClipEvents(const StudioClip& clip, bool repeatState, float before, float after, uint32_t actorId,
                        const std::string& sourceClip, std::vector<GraphEvent>* events)
{
    if (!events || after <= before)
    {
        return;
    }

    for (const AnimationEvent& event : clip.events)
    {
        if (event.time < 0.0f || event.time > clip.duration)
        {
            continue;
        }

        float at = event.time;

        if (repeatState)
        {
            at += std::floor(before / clip.duration) * clip.duration;
        }

        if (at <= before && before > 0.0f)
        {
            if (!repeatState)
            {
                continue;
            }

            at += clip.duration;
        }

        while (at <= after)
        {
            events->push_back({ actorId, sourceClip, event });

            if (!repeatState || at + clip.duration <= at)
            {
                break;
            }

            at += clip.duration;
        }
    }
}

} // namespace

float SampleStudioClipTime(float time, const StudioClip& clip, bool loop)
{
    if (clip.duration <= 0.0f)
    {
        return 0.0f;
    }

    if (!loop)
    {
        return std::clamp(time, 0.0f, clip.duration);
    }

    float wrapped = std::fmod(time, clip.duration);

    if (wrapped < 0.0f)
    {
        wrapped += clip.duration;
    }

    return wrapped;
}

void AnimationPlayback::Initialize(const AnimationDocument& document, const SkinnedModelAsset& asset,
                                   const AssetManager* assets, const AnimatorComponent* component)
{
    document.Validate(asset);

    if (assets && component && !document.model.empty() &&
        !std::filesystem::is_regular_file(assets->Path(document.model)))
    {
        throw std::runtime_error("Missing animation model: " + document.model);
    }

    graph = document;
    layers.clear();
    weights.clear();
    values.clear();
    error.clear();
    activeVoice.clear();
    voiceSample = -1.0f;
    montage = MontagePlayback{};

    for (const GraphParameter& param : graph.parameters)
    {
        values[param.name] = param.initial;
    }

    const bool direct = graph.layers.empty();

    if (direct)
    {
        GraphLayer layer;
        layer.states.push_back({ "Clip", "", !component || component->loop });
        graph.layers.push_back(layer);
    }

    for (const GraphLayer& layer : graph.layers)
    {
        weights[layer.name] = layer.weight;
        LayerPlayback& player = layers.emplace_back();
        player.mask.assign(asset.skeleton.bones.size(), layer.mask.empty() && !layer.faceOnly ? 1 : 0);

        for (const std::string& bone : layer.mask)
        {
            const int boneIdx = asset.skeleton.FindBoneIndex(bone.c_str());

            if (boneIdx >= 0 && static_cast<std::size_t>(boneIdx) < player.mask.size())
            {
                player.mask[boneIdx] = 1;
            }
        }

        for (const GraphState& state : layer.states)
        {
            std::string clip = state.clip;

            if (component)
            {
                const auto replacement = component->clipOverrides.find(layer.name + "/" + state.name);

                if (replacement != component->clipOverrides.end())
                {
                    clip = replacement->second;
                }
            }

            if (state.sourceMode == StateSourceMode::Clip)
            {
                player.clips.push_back(direct ? document : ResolveClip(clip, asset, assets));
                player.blendClips.emplace_back();
            }
            else
            {
                player.clips.emplace_back();
                std::vector<AnimationDocument>& sampleDocs = player.blendClips.emplace_back();
                const auto& samples = (state.sourceMode == StateSourceMode::BlendSpace1D)
                    ? state.blendSpace1D.samples
                    : state.blendSpace2D.samples;

                for (const BlendSpaceSample& sample : samples)
                {
                    sampleDocs.push_back(ResolveClip(sample.clip, asset, assets));
                }
            }

            const AnimationDocument& stateClip = player.clips.back();

            if (layer.faceOnly && layer.mask.empty())
            {
                for (const RigControl& control : stateClip.rig.controls)
                {
                    if (!control.facial && control.name != stateClip.rig.jaw)
                    {
                        continue;
                    }

                    for (const RigBinding& binding : control.bindings)
                    {
                        const int bone = asset.skeleton.FindBoneIndex(binding.bone.c_str());

                        if (bone >= 0 && static_cast<std::size_t>(bone) < player.mask.size())
                        {
                            player.mask[bone] = 1;
                        }
                    }
                }
            }

            if (assets && !stateClip.clip.voice.empty())
            {
                assets->Path(stateClip.clip.voice);
            }

            if (assets && !stateClip.model.empty() && !document.model.empty() &&
                assets->ResolveKey(document.model) != assets->ResolveKey(stateClip.model))
            {
                throw std::runtime_error("Incompatible model in state: " + state.name);
            }
        }

        if (component)
        {
            player.time = component->currentTime;
        }
    }
}

bool AnimationPlayback::PlayMontage(const std::string& clipRef, const SkinnedModelAsset& asset,
                                    const AssetManager* assets, const std::string& layerName,
                                    float fadeIn, float fadeOut)
{
    if (clipRef.empty())
    {
        return false;
    }

    try
    {
        AnimationDocument doc = ResolveClip(clipRef, asset, assets);
        montage.active = true;
        montage.clipKey = clipRef;
        montage.layerName = layerName;
        montage.time = 0.0f;
        montage.fadeIn = std::max(0.0f, fadeIn);
        montage.fadeOut = std::max(0.0f, fadeOut);
        montage.document = std::move(doc);
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

void AnimationPlayback::StopMontage()
{
    montage.active = false;
    montage.time = 0.0f;
}

std::string AnimationPlayback::CurrentStateName(const std::string& layerName) const
{
    for (std::size_t i = 0; i < layers.size() && i < graph.layers.size(); ++i)
    {
        if (layerName.empty() || graph.layers[i].name == layerName)
        {
            const int stateIdx = layers[i].state;

            if (stateIdx >= 0 && static_cast<std::size_t>(stateIdx) < graph.layers[i].states.size())
            {
                return graph.layers[i].states[stateIdx].name;
            }

            return {};
        }
    }

    return {};
}

float AnimationPlayback::StateNormalizedTime(const std::string& layerName) const
{
    for (std::size_t i = 0; i < layers.size() && i < graph.layers.size(); ++i)
    {
        if (layerName.empty() || graph.layers[i].name == layerName)
        {
            const GraphLayer& layer = graph.layers[i];
            const LayerPlayback& player = layers[i];
            const float duration = StateDuration(layer, player, player.state);

            if (duration <= 0.0f)
            {
                return 0.0f;
            }

            const bool loopState = layer.states[player.state].loop;

            if (loopState)
            {
                StudioClip temp;
                temp.duration = duration;
                return SampleStudioClipTime(player.time, temp, true) / duration;
            }

            return std::clamp(player.time / duration, 0.0f, 1.0f);
        }
    }

    return 0.0f;
}

void AnimationPlayback::Advance(const SkinnedModelAsset& asset, float delta, std::vector<GraphEvent>* events)
{
    static const AnimationClipAsset rest;
    SampleClipPose(asset.skeleton, rest, 0.0f, false, result.bones);
    result.shapes = asset.defaultWeights;
    delta = std::max(delta, 0.0f);

    bool voiceSelected = false;

    for (std::size_t i = 0; i < layers.size(); ++i)
    {
        LayerPlayback& player = layers[i];
        const GraphLayer& layer = graph.layers[i];

        if (delta > 0.0f)
        {
            const float currentDuration = StateDuration(layer, player, player.state);
            const float normalizedTime = (currentDuration > 0.0f) ? (player.time / currentDuration) : 1.0f;
            const bool ended = player.time >= currentDuration;

            for (const GraphTransition& link : layer.transitions)
            {
                if (!TransitionReached(link, player.state, values, normalizedTime, ended))
                {
                    continue;
                }

                player.previous = player.state;
                player.previousTime = player.time;
                player.state = link.to;
                player.time = 0.0f;
                player.elapsed = 0.0f;
                player.fade = link.seconds;
                ConsumeTriggers(link, graph.parameters, values);
                break;
            }
        }

        const GraphState& activeState = layer.states[player.state];
        const float stateRate = StateSpeed(activeState, values);
        const float scaledDelta = delta * stateRate;
        const float before = player.time;

        player.time += scaledDelta;
        player.elapsed += delta;

        if (activeState.sourceMode == StateSourceMode::Clip)
        {
            const AnimationDocument& document = player.clips[player.state];
            const StudioClip& clip = document.clip;
            const bool repeatState = activeState.loop;

            if (events && scaledDelta > 0.0f)
            {
                const std::string& stateClip = activeState.clip;
                const auto replacement = overrides.find(layer.name + "/" + activeState.name);
                const std::string& source = (replacement == overrides.end()) ? stateClip : replacement->second;
                DispatchClipEvents(clip, repeatState, before, player.time, actorId, source.empty() ? key : source, events);
            }

            const float localTime = SampleStudioClipTime(player.time, clip, repeatState);
            float audioTime = localTime;

            if (!voiceSelected && !clip.voice.empty() && weights.at(layer.name) > 0.0f)
            {
                voiceSelected = true;
                const bool restart = activeVoice != clip.voice || localTime < voiceSample;
                activeVoice = clip.voice;
                voiceSample = localTime;

                if (actorId)
                {
                    audioTime = Audio::SyncAnimationVoice(actorId, clip.voice, localTime, restart, delta > 0.0f);
                }
            }

            EvaluateAnimation(document, asset, localTime, player.current, false, audioTime);
        }
        else
        {
            EvaluateState(layer, player, player.state, player.time, asset, values, player.current);
        }

        const float weight = std::clamp(weights.at(layer.name), 0.0f, 1.0f);

        if (player.previous >= 0 && player.elapsed < player.fade)
        {
            const GraphState& prevState = layer.states[player.previous];
            player.previousTime += delta * StateSpeed(prevState, values);
            EvaluateState(layer, player, player.previous, player.previousTime, asset, values, player.source);

            AnimationPose destination = result;
            MixLayer(destination, player.current, asset, layer, player, weight);
            MixLayer(result, player.source, asset, layer, player, weight);

            const float alpha = player.elapsed / player.fade;
            BlendPoses(result.bones, destination.bones, alpha, result.bones);

            for (std::size_t j = 0; j < result.shapes.size(); ++j)
            {
                result.shapes[j] = glm::mix(result.shapes[j], destination.shapes[j], alpha);
            }
        }
        else
        {
            player.previous = -1;
            MixLayer(result, player.current, asset, layer, player, weight);
        }
    }

    if (montage.active)
    {
        const float before = montage.time;
        montage.time += delta;

        if (events && delta > 0.0f)
        {
            DispatchClipEvents(montage.document.clip, false, before, montage.time, actorId, montage.clipKey, events);
        }

        const float duration = std::max(montage.document.clip.duration, ZealConstants::Animation::MinKeySpan);

        if (montage.time >= duration)
        {
            montage.active = false;
        }
        else
        {
            const float inWeight = (montage.fadeIn > 0.0f) ? std::clamp(montage.time / montage.fadeIn, 0.0f, 1.0f) : 1.0f;
            const float remaining = duration - montage.time;
            const float outWeight = (montage.fadeOut > 0.0f) ? std::clamp(remaining / montage.fadeOut, 0.0f, 1.0f) : 1.0f;
            const float montageWeight = std::min(inWeight, outWeight);

            EvaluateAnimation(montage.document, asset, montage.time, montage.pose, false);

            const LayerPlayback* slotLayer = nullptr;
            const GraphLayer* slotGraphLayer = nullptr;

            if (!montage.layerName.empty())
            {
                for (std::size_t i = 0; i < graph.layers.size() && i < layers.size(); ++i)
                {
                    if (graph.layers[i].name == montage.layerName)
                    {
                        slotGraphLayer = &graph.layers[i];
                        slotLayer = &layers[i];
                        break;
                    }
                }
            }

            if (slotLayer && slotGraphLayer)
            {
                MixLayerPose(result, montage.pose, asset, slotLayer->mask, slotGraphLayer->additive,
                             slotGraphLayer->mask.empty() || slotGraphLayer->faceOnly, montageWeight);
            }
            else
            {
                const std::vector<unsigned char> fullMask(asset.skeleton.bones.size(), 1);
                MixLayerPose(result, montage.pose, asset, fullMask, false, true, montageWeight);
            }
        }
    }

    if (!voiceSelected && !activeVoice.empty())
    {
        if (actorId)
        {
            Audio::SyncAnimationVoice(actorId, {}, 0.0f, false, false);
        }

        activeVoice.clear();
        voiceSample = -1.0f;
    }
}
