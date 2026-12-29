#include "AnimationStudio.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

#define GLM_ENABLE_EXPERIMENTAL
#include <gtx/quaternion.hpp>

namespace
{

constexpr float kEpsilon = ZealConstants::Animation::ReachEpsilon;

std::string CanonicalName(std::string name)
{
    std::string result;

    for (unsigned char c : name)
    {
        if (std::isalnum(c))
        {
            result += static_cast<char>(std::tolower(c));
        }
    }

    return result;
}

bool Contains(const std::string& name, const char* part)
{
    return name.find(part) != std::string::npos;
}

float TrackValue(const StudioClip& clip, const std::string& name, float time, float fallback = 0.0f)
{
    const auto found = clip.tracks.find(name);
    return (found == clip.tracks.end()) ? fallback : found->second.Sample(time, fallback);
}

glm::vec3 UnitOr(glm::vec3 direction, glm::vec3 fallback)
{
    return (glm::length(direction) > kEpsilon) ? glm::normalize(direction) : fallback;
}

void RotateTowards(AnimationPose& pose, int index, const glm::mat4& world,
                   glm::vec3 current, glm::vec3 target)
{
    if (glm::length(current) < kEpsilon || glm::length(target) < kEpsilon)
    {
        return;
    }

    const glm::mat3 basis(world);
    const glm::quat orientation = glm::normalize(glm::quat_cast(glm::mat3(
        glm::normalize(basis[0]),
        glm::normalize(basis[1]),
        glm::normalize(basis[2])
    )));
    const glm::quat correction = glm::rotation(glm::normalize(current), glm::normalize(target));

    BonePose& bone = pose.bones[index];
    bone.rotation = glm::normalize(bone.rotation * glm::inverse(orientation) * correction * orientation);
    pose.written[index] |= 2;
}

void SolveLimb(const SkinnedModelAsset& asset, AnimationPose& pose, const RigControl& control, const StudioClip& clip,
               float time)
{
    const SkeletonAsset& skeleton = asset.skeleton;
    const int tip = skeleton.FindBoneIndex(control.effector.c_str());

    if (tip < 0)
    {
        return;
    }

    const int middle = skeleton.bones[tip].parentIndex;

    if (middle < 0)
    {
        return;
    }

    const int start = skeleton.bones[middle].parentIndex;

    if (start < 0)
    {
        return;
    }

    std::vector<glm::mat4> globals;
    std::vector<glm::mat4> skin;
    ComputeSkinMatrices(skeleton, pose.bones, globals, skin);

    const glm::vec3 root(globals[start][3]);
    const glm::vec3 joint(globals[middle][3]);
    const glm::vec3 end(globals[tip][3]);

    glm::vec3 target = end;
    glm::vec3 pole = joint;
    bool active = false;

    for (int axis = 0; axis < 3; ++axis)
    {
        const std::string suffix = std::string(".") + "XYZ"[axis];
        const std::string path = control.name + suffix;
        active |= clip.tracks.count(path) > 0;
        target[axis] = TrackValue(clip, path, time, target[axis]);
        pole[axis] = TrackValue(clip, control.name + ".Pole" + suffix, time, pole[axis]);
    }

    if (!active)
    {
        return;
    }

    const float upper = glm::length(joint - root);
    const float lower = glm::length(end - joint);

    if (std::min(upper, lower) <= kEpsilon)
    {
        return;
    }

    const glm::vec3 axis = UnitOr(target - root, UnitOr(end - root, { 1.0f, 0.0f, 0.0f }));
    const float reach = std::clamp(glm::length(target - root), std::abs(upper - lower) + kEpsilon, upper + lower);
    const float along = (reach * reach + upper * upper - lower * lower) / (2.0f * reach);
    const float height = std::sqrt(std::max(0.0f, upper * upper - along * along));
    const glm::vec3 reference = (std::abs(axis.y) < 0.95f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 bend = UnitOr(
        pole - root - axis * glm::dot(pole - root, axis),
        glm::normalize(glm::cross(axis, reference))
    );
    const glm::vec3 elbow = root + axis * along + bend * height;

    RotateTowards(pose, start, globals[start], joint - root, elbow - root);
    ComputeSkinMatrices(skeleton, pose.bones, globals, skin);
    RotateTowards(pose, middle, globals[middle], glm::vec3(globals[tip][3]) - elbow, root + axis * reach - elbow);
}

std::string MirrorSideToken(const std::string& name)
{
    auto replaceSuffix = [&](const std::string& from, const std::string& to) -> std::string
    {
        if (name.size() >= from.size() && name.compare(name.size() - from.size(), from.size(), from) == 0)
        {
            return name.substr(0, name.size() - from.size()) + to;
        }

        return {};
    };

    const std::pair<const char*, const char*> suffixPairs[] = {
        { ".L", ".R" },
        { ".R", ".L" },
        { "_L", "_R" },
        { "_R", "_L" },
        { ".l", ".r" },
        { ".r", ".l" },
        { "_l", "_r" },
        { "_r", "_l" }
    };

    for (const auto& pair : suffixPairs)
    {
        const std::string swapped = replaceSuffix(pair.first, pair.second);

        if (!swapped.empty())
        {
            return swapped;
        }
    }

    const std::pair<const char*, const char*> wordPairs[] = {
        { "Left", "Right" },
        { "Right", "Left" },
        { "left", "right" },
        { "right", "left" }
    };

    for (const auto& pair : wordPairs)
    {
        const std::size_t pos = name.find(pair.first);

        if (pos != std::string::npos)
        {
            std::string result = name;
            result.replace(pos, std::strlen(pair.first), pair.second);
            return result;
        }
    }

    return name;
}

std::string MirrorTrackKey(const std::string& key, bool& outFlipSign)
{
    outFlipSign = false;

    const std::string suffixes[] = { ".Pole.X", ".Pole.Y", ".Pole.Z", ".X", ".Y", ".Z" };

    for (const std::string& suffix : suffixes)
    {
        if (key.size() > suffix.size() && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0)
        {
            const std::string base = key.substr(0, key.size() - suffix.size());

            if (suffix == ".X" || suffix == ".Pole.X")
            {
                outFlipSign = true;
            }

            return MirrorSideToken(base) + suffix;
        }
    }

    return MirrorSideToken(key);
}

const RigControl* FindControlByName(const AnimationRig& rig, const std::string& name)
{
    for (const RigControl& control : rig.controls)
    {
        if (control.name == name)
        {
            return &control;
        }
    }

    return nullptr;
}

void EvaluateFkOnly(const AnimationDocument& document, const SkinnedModelAsset& asset, float time, AnimationPose& pose)
{
    AnimationDocument fkDoc = document;
    fkDoc.clip.baked.clear();
    EvaluateAnimation(fkDoc, asset, time, pose, false);
}

} // namespace

glm::vec3 ControlPosition(const SkinnedModelAsset& asset, const AnimationPose& pose, const std::string& name)
{
    const int bone = asset.skeleton.FindBoneIndex(name.c_str());

    if (bone < 0 || static_cast<std::size_t>(bone) >= pose.bones.size())
    {
        return {};
    }

    std::vector<glm::mat4> globals;
    std::vector<glm::mat4> skin;
    ComputeSkinMatrices(asset.skeleton, pose.bones, globals, skin);
    return glm::vec3(globals[bone][3]);
}

AnimationRig DetectAnimationRig(const SkinnedModelAsset& asset)
{
    AnimationRig rig;
    std::map<std::string, std::string> roles;

    auto identify = [&](const std::string& key, const std::string& name)
    {
        if (Contains(key, "jaw") || Contains(key, "mouthopen"))
        {
            if (rig.jaw.empty())
            {
                rig.jaw = name;
            }

            return;
        }

        if (Contains(key, "smile") || Contains(key, "happy"))
        {
            roles[name] = "Joy";
        }
        else if (Contains(key, "frown") || Contains(key, "innerup"))
        {
            roles[name] = "Worry";
        }
        else if (Contains(key, "angry") || Contains(key, "browdown"))
        {
            roles[name] = "Anger";
        }
        else if (Contains(key, "wide") || Contains(key, "browup"))
        {
            roles[name] = "Surprise";
        }
    };

    std::set<std::string> names;

    for (const std::string& shape : asset.shapeNames)
    {
        if (!names.insert(shape).second)
        {
            continue;
        }

        RigControl control;
        control.name = control.shape = shape;
        control.facial = true;
        control.minimum = 0.0f;
        rig.controls.push_back(control);
        identify(CanonicalName(shape), shape);
    }

    RigControl fists[2];
    fists[0].name = "Fist.L";
    fists[1].name = "Fist.R";

    for (const Bone& bone : asset.skeleton.bones)
    {
        const std::string key = CanonicalName(bone.name);

        if (key.empty())
        {
            continue;
        }

        if (Contains(key, "thumb") || Contains(key, "index") || Contains(key, "middle") ||
            Contains(key, "ring") || Contains(key, "pinky"))
        {
            const bool right = Contains(key, "right") || key.back() == 'r';
            fists[right ? 1 : 0].bindings.push_back({ bone.name, 0, 65.0f });
        }

        const bool limb = (Contains(key, "hand") || Contains(key, "foot") ||
                           Contains(key, "wrist") || Contains(key, "ankle")) &&
                          bone.parentIndex >= 0 &&
                          asset.skeleton.bones[bone.parentIndex].parentIndex >= 0;

        RigControl control;
        control.name = (limb ? "IK " : "FK ") + bone.name;

        if (!names.insert(control.name).second)
        {
            continue;
        }

        if (limb)
        {
            control.effector = bone.name;
            control.handleRadius = 10.0f;
            control.handleShape = 2;
            control.handleColor = { 1.0f, 0.72f, 0.15f };
        }
        else
        {
            control.handleRadius = 4.0f;
            const bool face = Contains(key, "jaw") || Contains(key, "brow") ||
                              Contains(key, "lip") || Contains(key, "eye");
            control.bindings.push_back({ bone.name, 0, face ? 20.0f : 90.0f });
            control.facial = face;

            if (face)
            {
                identify(key, control.name);
            }
        }

        rig.controls.push_back(control);
    }

    for (const RigControl& fist : fists)
    {
        if (!fist.bindings.empty() && names.insert(fist.name).second)
        {
            rig.controls.push_back(fist);
        }
    }

    for (const auto& role : roles)
    {
        rig.expressions[role.second][role.first] = 1.0f;
    }

    if (!rig.jaw.empty())
    {
        rig.expressions["Surprise"][rig.jaw] = 0.6f;
    }

    return rig;
}

void EvaluateAnimation(const AnimationDocument& document, const SkinnedModelAsset& asset, float time,
                       AnimationPose& pose, bool editing, float voiceTime)
{
    if (voiceTime < 0.0f)
    {
        voiceTime = time;
    }

    const StudioClip& clip = document.clip;
    const AnimationRig& rig = document.rig;
    const int source = asset.FindClipIndex(clip.source.c_str());
    static const AnimationClipAsset empty;
    const AnimationClipAsset& base = (source >= 0) ? asset.clips[source] : empty;

    SampleClipPose(asset.skeleton, base, time, false, pose.bones);
    SampleMorphWeights(asset, base, time, false, pose.shapes);
    pose.written.assign(pose.bones.size(), 0);
    pose.shapeWritten.assign(pose.shapes.size(), 0);

    for (const BoneChannel& channel : base.channels)
    {
        if (channel.boneIndex < 0 || static_cast<std::size_t>(channel.boneIndex) >= pose.written.size())
        {
            continue;
        }

        pose.written[channel.boneIndex] = (!channel.positions.empty() ? 1 : 0) |
                                          (!channel.rotations.empty() ? 2 : 0) |
                                          (!channel.scales.empty() ? 4 : 0);
    }

    for (const MorphChannel& channel : base.morphs)
    {
        if (channel.shape < pose.shapeWritten.size())
        {
            pose.shapeWritten[channel.shape] = 1;
        }
    }

    AnimationValues mixed;

    for (const auto& expression : rig.expressions)
    {
        const float intensity = TrackValue(clip, "Expression/" + expression.first, time);

        if (intensity != 0.0f)
        {
            for (const auto& value : expression.second)
            {
                mixed[value.first] += intensity * value.second;
            }
        }
    }

    for (const RigControl& control : rig.controls)
    {
        if (!control.effector.empty())
        {
            continue;
        }

        const auto track = clip.tracks.find(control.name);
        const bool talking = (rig.jaw == control.name) &&
                             !clip.analysis.keys.empty() &&
                             voiceTime <= clip.analysis.keys.back().time;

        if (track == clip.tracks.end() && !talking && !mixed.count(control.name))
        {
            continue;
        }

        float value = (track == clip.tracks.end()) ? mixed[control.name] : track->second.Sample(time);

        if (talking)
        {
            value = clip.analysis.Sample(voiceTime) + clip.corrections.Sample(voiceTime);
        }

        value = std::clamp(value, control.minimum, control.maximum);

        if (!control.shape.empty())
        {
            const auto shape = std::find(asset.shapeNames.begin(), asset.shapeNames.end(), control.shape);

            if (shape != asset.shapeNames.end())
            {
                const std::size_t index = static_cast<std::size_t>(shape - asset.shapeNames.begin());
                pose.shapes[index] = value;
                pose.shapeWritten[index] = 1;
            }
        }

        for (const RigBinding& binding : control.bindings)
        {
            const int index = asset.skeleton.FindBoneIndex(binding.bone.c_str());

            if (index < 0 || static_cast<std::size_t>(index) >= pose.bones.size() ||
                binding.axis < 0 || binding.axis >= 6)
            {
                continue;
            }

            BonePose& bone = pose.bones[index];

            if (binding.axis < 3)
            {
                glm::vec3 axis(0.0f);
                axis[binding.axis] = 1.0f;
                bone.rotation = glm::normalize(bone.rotation * glm::angleAxis(glm::radians(binding.gain * value), axis));
                pose.written[index] |= 2;
            }
            else
            {
                bone.position[binding.axis - 3] += binding.gain * value;
                pose.written[index] |= 1;
            }
        }
    }

    if (editing)
    {
        for (const RigControl& control : rig.controls)
        {
            if (!control.effector.empty())
            {
                SolveLimb(asset, pose, control, clip, time);
            }
        }
    }
    else
    {
        for (const auto& channel : clip.baked)
        {
            const int index = asset.skeleton.FindBoneIndex(channel.first.c_str());
            const std::vector<QuatKey>& keys = channel.second;

            if (index < 0 || static_cast<std::size_t>(index) >= pose.bones.size() || keys.empty())
            {
                continue;
            }

            const auto next = std::upper_bound(
                keys.begin(),
                keys.end(),
                time,
                [](float t, const QuatKey& key)
                {
                    return t < key.time;
                }
            );

            glm::quat rotation = keys.front().value;

            if (next == keys.end())
            {
                rotation = keys.back().value;
            }
            else if (next != keys.begin())
            {
                const QuatKey& prev = *std::prev(next);
                rotation = glm::slerp(prev.value, next->value, (time - prev.time) / (next->time - prev.time));
            }

            pose.bones[index].rotation = rotation;
            pose.written[index] |= 2;
        }
    }
}

void BakeAnimation(AnimationDocument& document, const SkinnedModelAsset& asset)
{
    StudioClip& clip = document.clip;
    clip.baked.clear();
    document.Validate(asset);

    for (const RigControl& control : document.rig.controls)
    {
        if (control.effector.empty() ||
            (!clip.tracks.count(control.name + ".X") &&
             !clip.tracks.count(control.name + ".Y") &&
             !clip.tracks.count(control.name + ".Z")))
        {
            continue;
        }

        const int end = asset.skeleton.FindBoneIndex(control.effector.c_str());
        const int mid = asset.skeleton.bones[end].parentIndex;
        const int start = asset.skeleton.bones[mid].parentIndex;

        clip.baked[asset.skeleton.bones[mid].name] = {};
        clip.baked[asset.skeleton.bones[start].name] = {};
    }

    if (clip.baked.empty())
    {
        return;
    }

    const int samples = static_cast<int>(std::ceil(clip.duration * clip.fps * 2));

    if (samples > 1000000)
    {
        throw std::runtime_error("Clip too long to bake");
    }

    std::set<float> times;

    for (int i = 0; i < samples; ++i)
    {
        times.insert(static_cast<float>(i) / (clip.fps * 2));
    }

    times.insert(clip.duration);

    for (const auto& track : clip.tracks)
    {
        for (const CurveKey& key : track.second.keys)
        {
            times.insert(key.time);

            const bool isStep = key.hasCustomTangent
                ? (key.tangentMode == KeyTangent::Step)
                : (track.second.interpolation == 0);

            if (isStep && key.time > 0.0f)
            {
                times.insert(std::nextafter(key.time, 0.0f));
            }
        }
    }

    AnimationPose pose;

    for (float time : times)
    {
        EvaluateAnimation(document, asset, time, pose, true);

        for (auto& channel : clip.baked)
        {
            channel.second.push_back({
                time,
                pose.bones[asset.skeleton.FindBoneIndex(channel.first.c_str())].rotation
            });
        }
    }
}

RigPose CaptureRigPose(const AnimationDocument& document, float time, const std::string& name)
{
    RigPose pose;
    pose.name = name;

    for (const auto& track : document.clip.tracks)
    {
        if (!track.second.keys.empty())
        {
            pose.values[track.first] = track.second.Sample(time);
        }
    }

    return pose;
}

void ApplyRigPose(AnimationDocument& document, const RigPose& pose, float time, float blend)
{
    const float alpha = std::clamp(blend, 0.0f, 1.0f);

    for (const auto& entry : pose.values)
    {
        AnimationCurve& curve = document.clip.tracks[entry.first];
        const float current = curve.Sample(time, 0.0f);
        curve.Set(time, glm::mix(current, entry.second, alpha));
    }
}

RigPose MirrorPose(const AnimationRig& rig, const RigPose& pose)
{
    RigPose mirrored;
    mirrored.name = pose.name;

    std::set<std::string> knownControls;

    for (const RigControl& control : rig.controls)
    {
        knownControls.insert(control.name);
    }

    for (const auto& entry : pose.values)
    {
        bool flipSign = false;
        std::string targetKey = MirrorTrackKey(entry.first, flipSign);

        // If the mirrored key doesn't correspond to a known control on this rig, keep the original key
        // (unless it is an IK axis channel whose base control exists on the rig).
        if (!knownControls.empty())
        {
            const std::size_t dotPos = targetKey.find('.');
            const std::string baseCandidate = (dotPos != std::string::npos && targetKey.rfind("IK ", 0) == 0)
                ? targetKey.substr(0, targetKey.find(".Pole") != std::string::npos
                    ? targetKey.find(".Pole")
                    : targetKey.rfind('.'))
                : targetKey;

            if (!knownControls.count(targetKey) && !knownControls.count(baseCandidate) &&
                knownControls.count(entry.first))
            {
                targetKey = entry.first;
            }
        }

        mirrored.values[targetKey] = flipSign ? -entry.second : entry.second;
    }

    return mirrored;
}

bool SnapIkToFk(AnimationDocument& document, const SkinnedModelAsset& asset,
                const std::string& controlName, float time)
{
    const RigControl* control = FindControlByName(document.rig, controlName);

    if (!control || control->effector.empty())
    {
        return false;
    }

    const int tip = asset.skeleton.FindBoneIndex(control->effector.c_str());

    if (tip < 0)
    {
        return false;
    }

    const int middle = asset.skeleton.bones[tip].parentIndex;

    if (middle < 0 || asset.skeleton.bones[middle].parentIndex < 0)
    {
        return false;
    }

    AnimationPose fkPose;
    EvaluateFkOnly(document, asset, time, fkPose);

    std::vector<glm::mat4> globals;
    std::vector<glm::mat4> skin;
    ComputeSkinMatrices(asset.skeleton, fkPose.bones, globals, skin);

    const glm::vec3 endPos(globals[tip][3]);
    const glm::vec3 midPos(globals[middle][3]);

    const char axes[3] = { 'X', 'Y', 'Z' };

    for (int axis = 0; axis < 3; ++axis)
    {
        const std::string suffix = std::string(".") + axes[axis];
        document.clip.tracks[control->name + suffix].Set(time, endPos[axis]);
        document.clip.tracks[control->name + ".Pole" + suffix].Set(time, midPos[axis]);
    }

    return true;
}

bool SnapFkToIk(AnimationDocument& document, const SkinnedModelAsset& asset,
                const std::string& controlName, float time)
{
    const RigControl* control = FindControlByName(document.rig, controlName);

    if (!control || control->effector.empty())
    {
        return false;
    }

    const int tip = asset.skeleton.FindBoneIndex(control->effector.c_str());

    if (tip < 0)
    {
        return false;
    }

    const int middle = asset.skeleton.bones[tip].parentIndex;

    if (middle < 0)
    {
        return false;
    }

    const int start = asset.skeleton.bones[middle].parentIndex;

    if (start < 0)
    {
        return false;
    }

    AnimationPose ikPose;
    EvaluateAnimation(document, asset, time, ikPose, true);

    const int sourceIdx = asset.FindClipIndex(document.clip.source.c_str());
    static const AnimationClipAsset empty;
    const AnimationClipAsset& baseClip = (sourceIdx >= 0) ? asset.clips[sourceIdx] : empty;

    std::vector<BonePose> basePoses;
    SampleClipPose(asset.skeleton, baseClip, time, false, basePoses);

    const int limbBones[2] = { start, middle };
    bool snappedAny = false;

    for (int boneIdx : limbBones)
    {
        const std::string& boneName = asset.skeleton.bones[boneIdx].name;
        glm::quat remaining = glm::normalize(glm::inverse(basePoses[boneIdx].rotation) * ikPose.bones[boneIdx].rotation);

        for (const RigControl& fkControl : document.rig.controls)
        {
            if (!fkControl.effector.empty() || fkControl.bindings.size() != 1)
            {
                continue;
            }

            const RigBinding& binding = fkControl.bindings.front();

            if (binding.bone != boneName || binding.axis < 0 || binding.axis >= 3 || std::abs(binding.gain) <= kEpsilon)
            {
                continue;
            }

            glm::vec3 axisVec(0.0f);
            axisVec[binding.axis] = 1.0f;

            const glm::vec3 imag(remaining.x, remaining.y, remaining.z);
            const float sinHalf = glm::dot(imag, axisVec);
            const float cosHalf = remaining.w;
            float angleDeg = glm::degrees(2.0f * std::atan2(sinHalf, cosHalf));

            while (angleDeg > 180.0f)
            {
                angleDeg -= 360.0f;
            }

            while (angleDeg < -180.0f)
            {
                angleDeg += 360.0f;
            }

            const float value = std::clamp(angleDeg / binding.gain, fkControl.minimum, fkControl.maximum);
            document.clip.tracks[fkControl.name].Set(time, value);

            const glm::quat applied = glm::angleAxis(glm::radians(binding.gain * value), axisVec);
            remaining = glm::normalize(glm::inverse(applied) * remaining);
            snappedAny = true;
        }
    }

    return snappedAny;
}

std::vector<glm::vec3> SampleTrajectory(const AnimationDocument& document, const SkinnedModelAsset& asset,
                                        const std::string& targetName, int samples, bool editing)
{
    std::vector<glm::vec3> points;

    if (samples < 1)
    {
        return points;
    }

    std::string boneName = targetName;

    if (const RigControl* control = FindControlByName(document.rig, targetName))
    {
        if (!control->effector.empty())
        {
            boneName = control->effector;
        }
        else if (!control->bindings.empty())
        {
            boneName = control->bindings.front().bone;
        }
    }

    if (asset.skeleton.FindBoneIndex(boneName.c_str()) < 0)
    {
        return points;
    }

    const float duration = std::max(document.clip.duration, 0.0f);
    points.reserve(static_cast<std::size_t>(samples));

    AnimationPose pose;

    for (int i = 0; i < samples; ++i)
    {
        const float t = (samples > 1) ? (duration * static_cast<float>(i) / static_cast<float>(samples - 1)) : 0.0f;
        EvaluateAnimation(document, asset, t, pose, editing);
        points.push_back(ControlPosition(asset, pose, boneName));
    }

    return points;
}

void EvaluateClipPoseAtTime(const AnimationDocument& document, const SkinnedModelAsset& asset, float time,
                            std::vector<glm::mat4>& outSkinMatrices, bool editing)
{
    AnimationPose pose;
    EvaluateAnimation(document, asset, time, pose, editing);

    std::vector<glm::mat4> globals;
    ComputeSkinMatrices(asset.skeleton, pose.bones, globals, outSkinMatrices);
}
