#include "AnimationStudio.h"
#include "Assets.h"
#include "Scene.h"

#include <json.hpp>

#include <cmath>
#include <fstream>
#include <stdexcept>

namespace
{

void Check(bool ok, const char* message)
{
    if (!ok)
    {
        throw std::runtime_error(message);
    }
}

void TestIk(const std::filesystem::path& dir)
{
    SkinnedModelAsset model;
    model.skeleton.bones.resize(3);

    for (int i = 0; i < 3; ++i)
    {
        Bone& bone = model.skeleton.bones[i];
        bone.name = (i == 0) ? "Arm.L" : (i == 1) ? "Forearm.L" : "Hand.L";
        bone.parentIndex = i - 1;

        if (i > 0)
        {
            bone.bindPosition.x = 1.0f;
        }
    }

    AnimationDocument clip;
    clip.rig = DetectAnimationRig(model);
    clip.clip.tracks["IK Hand.L.X"].Set(0.0f, 1.0f);
    clip.clip.tracks["IK Hand.L.Y"].Set(0.0f, 1.0f);
    clip.clip.tracks["IK Hand.L.Pole.Z"].Set(0.0f, 1.0f);
    clip.clip.tracks["IK Hand.L.Y"].Set(1.0f, 0.5f);
    BakeAnimation(clip, model);
    Check(clip.clip.baked.size() == 2, "Bake only the two driven joints");

    const auto file = dir / "Reach.zealanim";
    clip.Save(file);

    AnimationDocument saved = AnimationDocument::Load(file);
    AnimationPose edited;
    AnimationPose baked;

    for (float time : { 0.0f, 0.375f, 1.0f })
    {
        EvaluateAnimation(clip, model, time, edited, true);
        EvaluateAnimation(saved, model, time, baked);
        const glm::vec3 expected(1.0f, 1.0f - 0.5f * time, 0.0f);
        Check(glm::distance(ControlPosition(model, edited, "Hand.L"), expected) < 0.001f,
              "Hand must reach the keyed target");
        Check(glm::distance(ControlPosition(model, baked, "Hand.L"), expected) < 0.001f,
              "Baked hand drift exceeds 1 mm");
    }

    clip.clip.tracks["IK Hand.L.X"].Set(0.0f, 8.0f);
    EvaluateAnimation(clip, model, 0.0f, edited, true);
    Check(std::abs(glm::length(ControlPosition(model, edited, "Hand.L")) - 2.0f) < 0.001f,
          "Target cannot stretch a limb");

    clip.Save(dir / "Copy.zealanim");
    Check(AnimationDocument::Load(file).clip.tracks.at("IK Hand.L.X").Sample(0.0f) == 1.0f,
          "Saving a copy preserves source");
}

void TestGraph(const std::filesystem::path& dir)
{
    SkinnedModelAsset model;

    Bone root;
    root.name = "Hips";
    Bone arm;
    arm.name = "Arm";
    arm.parentIndex = 0;
    Bone brow;
    brow.name = "Brow.L";
    brow.parentIndex = 0;

    model.skeleton.bones = { root, arm, brow };
    model.shapeNames = { "Smile", "JawOpen" };
    model.defaultWeights = { 0.0f, 0.0f };

    AnimationClipAsset run;
    run.name = "Run";
    run.duration = 1.0f;

    BoneChannel motion;
    motion.boneIndex = 0;
    motion.positions = { { 0.0f, { 0.0f, 0.0f, 0.0f } }, { 1.0f, { 1.0f, 0.0f, 0.0f } } };
    run.channels.push_back(motion);
    model.clips.push_back(run);

    AnimationDocument greeting;
    greeting.rig = DetectAnimationRig(model);
    greeting.clip.tracks["FK Arm"].Set(0.0f, 1.0f);
    greeting.clip.tracks["FK Brow.L"].Set(0.0f, 1.0f);
    greeting.clip.tracks["Expression/Joy"].Set(0.0f, 1.0f);
    greeting.clip.analysis.Set(0.0f, 0.8f);
    greeting.clip.analysis.Set(1.0f, 0.0f);
    greeting.clip.corrections.Set(0.0f, -0.2f);
    greeting.clip.events.push_back({ 0.2f, "Hello" });
    greeting.Save(dir / "Wave.zealanim");

    AssetManager assets(dir);
    GameObject actor;
    actor.skinnedMesh.emplace();
    actor.animator.emplace();
    actor.animator->animationAsset = "Wave.zealanim";

    AnimatorInstance preview;
    SkinnedModelAsset withoutClips = model;
    withoutClips.clips.clear();
    Check(Animator::PreviewAtTime(actor, preview, assets, withoutClips) &&
              preview.morphWeights[0] == 1.0f &&
              preview.GetSkinMatrices().size() == model.skeleton.bones.size(),
          "Preview a native clip on a character with no embedded animation");

    AnimationDocument graph;
    graph.parameters.push_back({ "Wave", 2 });

    GraphLayer base;
    base.states.push_back({ "Run", "Run" });

    GraphLayer gesture;
    gesture.name = "Gesture";
    gesture.mask = { "Arm" };
    gesture.faceOnly = true;
    gesture.states = { { "Idle", "" }, { "Hello", "Wave.zealanim" } };
    gesture.transitions.push_back({ 0, 1, "Wave", 0, 0.5f, 0.0f });

    graph.layers = { base, gesture };
    graph.Save(dir / "Run.zealgraph");

    AnimationPlayback first;
    AnimationPlayback second;
    first.Initialize(AnimationDocument::Load(dir / "Run.zealgraph"), model, &assets);
    second.Initialize(graph, model, &assets);

    first.values["Wave"] = 1.0f;
    std::vector<GraphEvent> events;
    first.actorId = 42;
    first.Advance(model, 0.25f, &events);
    second.Advance(model, 0.25f);

    Check(first.result.shapes[0] == 1.0f && second.result.shapes[0] == 0.0f, "Independent smiles");
    Check(std::abs(first.result.shapes[1] - 0.4f) < 0.001f, "Voice corrections survive reload");
    Check(first.result.bones[0].position.x == second.result.bones[0].position.x &&
              first.result.bones[0].position.x == 0.25f,
          "Greeting overwrote locomotion");
    Check(std::abs(first.result.bones[1].rotation.x) > 0.6f && second.result.bones[1].rotation.x == 0.0f,
          "Arm mask");
    Check(first.values.at("Wave") == 0.0f && events.size() == 1, "Consume trigger and emit one event");
    Check(events[0].actorId == 42 && events[0].clip == "Wave.zealanim" &&
              events[0].event.time == 0.2f && events[0].event.name == "Hello",
          "Graph event lost its source or key time");

    first.Advance(model, 0.0f, &events);
    Check(events.size() == 1, "Paused graph repeated event");

    first.Advance(model, 2.0f, &events);
    Check(events.size() == 3, "Count events across loops");

    graph.layers.back().mask.clear();
    first.Initialize(graph, model, &assets);
    first.values["Wave"] = 1.0f;
    first.Advance(model, 0.25f);
    Check(std::abs(first.result.bones[2].rotation.x) > 0.1f &&
              first.result.bones[1].rotation.x == 0.0f &&
              first.result.shapes[0] == 1.0f,
          "Face layer must mix facial bones and shapes without moving the arm");

    graph.layers.back().transitions[0].to = 99;
    bool rejected = false;

    try
    {
        first.Initialize(graph, model, &assets);
    }
    catch (const std::exception&)
    {
        rejected = true;
    }

    Check(rejected, "Invalid transition accepted");
}

void TestOrbit(const std::filesystem::path& dir)
{
    const auto source = std::filesystem::path(__FILE__).parent_path().parent_path() / "Projects/Orbit/Assets";
    const auto project = dir / "Orbit";
    std::filesystem::create_directories(project / "Assets");

    for (const auto& entry : std::filesystem::directory_iterator(source))
    {
        if (entry.is_regular_file())
        {
            std::filesystem::copy_file(
                entry.path(),
                project / "Assets" / entry.path().filename(),
                std::filesystem::copy_options::overwrite_existing
            );
        }
    }

    AssetManager assets(project);
    const auto model = LoadGltfSkinnedAsset(assets.Path("Assets/Orbit.gltf"));
    const auto reach = AnimationDocument::Load(assets.Path("Assets/Press.zealanim"));
    AnimationPose direct;
    AnimationPose baked;

    for (int step = 0; step <= 408; ++step)
    {
        const float time = step / 120.0f;
        EvaluateAnimation(reach, model, time, direct, true);
        EvaluateAnimation(reach, model, time, baked);
        const glm::vec3 hand = ControlPosition(model, baked, "Hand.L");
        Check(glm::distance(hand, ControlPosition(model, direct, "Hand.L")) < 0.002f,
              "Orbit hand drift exceeds 2 mm at a sample or midpoint");

        if (step == 72 || step == 228)
        {
            Check(glm::distance(hand, glm::vec3(0.935f, step == 72 ? 1.81f : 1.39f, 0.20f)) < 0.001f,
                  "Missed the upper or lower switch");
        }
    }

    AnimationPlayback access;
    access.Initialize(AnimationDocument::Load(assets.Path("Assets/Access.zealgraph")), model, &assets);
    std::vector<GraphEvent> events;
    access.Advance(model, 0.66f, &events);

    const int jaw = model.skeleton.FindBoneIndex("Jaw");
    Check(jaw >= 0 &&
              access.result.bones[jaw].position.y < model.skeleton.bones[jaw].bindPosition.y - 0.005f &&
              access.result.shapes.at(0) > 0.6f &&
              access.result.shapes.at(1) > 0.75f,
          "Orbit should speak and blend two expressions at the same time");

    access.Advance(model, 0.9f, &events);
    Check(std::abs(access.result.bones[jaw].position.y - model.skeleton.bones[jaw].bindPosition.y) < 0.003f,
          "Mouth should close during the pause");

    access.Advance(model, 0.5f, &events);
    Check(events.size() == 2 &&
              events[0].event.name == "UpperSwitch" &&
              events[1].event.name == "LowerSwitch",
          "Switch event order");

    const auto graph = AnimationDocument::Load(assets.Path("Assets/Orbit.zealgraph"));
    Scene scene;
    GameObject actor;
    actor.skinnedMesh.emplace();
    actor.skinnedMesh->modelAsset = "Assets/Orbit.gltf";
    actor.animator.emplace();
    actor.animator->animationAsset = "Assets/Access.zealgraph";
    actor.animator->currentTime = 0.66f;

    const uint32_t id = scene.Add(std::move(actor));
    std::unordered_map<uint32_t, AnimatorInstance> animators;
    std::unordered_map<uint32_t, std::vector<glm::mat4>> palettes;
    Animator::PrepareScene(scene, assets, animators, palettes);

    Check(palettes.at(id).size() == model.skeleton.bones.size() &&
              animators.at(id).playback->actorId == id &&
              scene.Find(id)->skinnedMesh->morphWeights.at(0) > 0.6f,
          "Start with the configured graph pose");

    AnimationPlayback greeter;
    AnimationPlayback runner;
    greeter.Initialize(graph, model, &assets);
    runner.Initialize(graph, model, &assets);
    greeter.values["Wave"] = greeter.values["Happy"] = 1.0f;

    const int thigh = model.skeleton.FindBoneIndex("Thigh.L");
    Check(thigh >= 0, "Missing leg for phase comparison");

    for (int frame = 0; frame < 210; ++frame)
    {
        greeter.Advance(model, 1.0f / 60.0f);
        runner.Advance(model, 1.0f / 60.0f);
        Check(std::abs(glm::dot(greeter.result.bones[thigh].rotation, runner.result.bones[thigh].rotation)) > 0.99999f,
              "Greeting changed the phase of the run");
    }

    Check(greeter.layers.at(1).state == 0 && greeter.layers.at(2).state == 0, "Gesture did not finish");

    greeter.values["Speed"] = 0.0f;
    greeter.Advance(model, 0.25f);
    Check(greeter.layers.front().state == 1, "Speed did not select Idle");

    greeter.values["Speed"] = 1.0f;
    greeter.Advance(model, 0.25f);
    Check(greeter.layers.front().state == 0, "Speed did not restore Run");
}

void TestNegativeSampleTime()
{
    StudioClip clip;
    clip.duration = 2.0f;

    Check(std::abs(SampleStudioClipTime(-0.5f, clip, true) - 1.5f) < 0.0001f,
          "Negative looping time must wrap into [0, duration)");
    Check(std::abs(SampleStudioClipTime(-2.25f, clip, true) - 1.75f) < 0.0001f,
          "Multi-cycle negative looping time must wrap cleanly");
    Check(SampleStudioClipTime(-0.5f, clip, false) == 0.0f,
          "Negative non-looping time must clamp to 0");
}

void TestPerKeyTangents(const std::filesystem::path& dir)
{
    AnimationCurve curve;

    CurveKey k0;
    k0.time = 0.0f;
    k0.value = 0.0f;
    k0.tangentMode = KeyTangent::Free;
    k0.outTangent = 4.0f;
    k0.hasCustomTangent = true;

    CurveKey k1;
    k1.time = 1.0f;
    k1.value = 1.0f;
    k1.tangentMode = KeyTangent::Flat;
    k1.hasCustomTangent = true;

    CurveKey k2;
    k2.time = 2.0f;
    k2.value = 3.0f;
    k2.tangentMode = KeyTangent::Step;
    k2.hasCustomTangent = true;

    CurveKey k3;
    k3.time = 3.0f;
    k3.value = 5.0f;
    k3.tangentMode = KeyTangent::Linear;
    k3.hasCustomTangent = true;

    curve.SetKey(k0);
    curve.SetKey(k1);
    curve.SetKey(k2);
    curve.SetKey(k3);

    // Hermite at t=0.5 between (0, slope=4) and (1, slope=0): 0.5 + 0.125*4 = 1.0
    Check(std::abs(curve.Sample(0.5f) - 1.0f) < 0.001f, "Free/Flat Hermite midpoint mismatch");
    // Step key at k2 holds 3.0 until t=3.0
    Check(std::abs(curve.Sample(2.5f) - 3.0f) < 0.001f, "Per-key Step tangent must hold start value");

    AnimationDocument doc;
    doc.clip.duration = 3.0f;
    doc.clip.tracks["TestTrack"] = curve;

    const auto path = dir / "Tangents.zealanim";
    doc.Save(path);

    const AnimationDocument reloaded = AnimationDocument::Load(path);
    const AnimationCurve& loadedCurve = reloaded.clip.tracks.at("TestTrack");
    Check(loadedCurve.keys.size() == 4 && loadedCurve.keys[0].hasCustomTangent &&
              loadedCurve.keys[0].tangentMode == KeyTangent::Free &&
              std::abs(loadedCurve.keys[0].outTangent - 4.0f) < 0.0001f,
          "Per-key tangents failed JSON round-trip");
    Check(std::abs(loadedCurve.Sample(0.5f) - 1.0f) < 0.001f, "Reloaded Hermite sample mismatch");
}

void TestBlendSpacesAndTransitions(const std::filesystem::path& dir)
{
    SkinnedModelAsset model;
    Bone root;
    root.name = "Root";
    model.skeleton.bones = { root };

    auto makeClip = [](const std::string& name, float xPos, float yPos)
    {
        AnimationClipAsset clip;
        clip.name = name;
        clip.duration = 1.0f;

        BoneChannel ch;
        ch.boneIndex = 0;
        ch.positions = { { 0.0f, { xPos, yPos, 0.0f } }, { 1.0f, { xPos, yPos, 0.0f } } };
        clip.channels.push_back(ch);
        return clip;
    };

    model.clips.push_back(makeClip("Idle", 0.0f, 0.0f));
    model.clips.push_back(makeClip("Run", 2.0f, 0.0f));
    model.clips.push_back(makeClip("Strafe", 0.0f, 2.0f));
    model.clips.push_back(makeClip("Hit", 5.0f, 5.0f));

    // 1D Blend Space test
    AnimationDocument graph1D;
    graph1D.parameters = {
        { "Speed", 0, 0.5f },
        { "Grounded", 1, 0.0f },
        { "Alert", 1, 0.0f },
        { "HitTrigger", 2, 0.0f }
    };

    GraphLayer layer;
    layer.name = "Base";

    GraphState loco;
    loco.name = "Locomotion";
    loco.sourceMode = StateSourceMode::BlendSpace1D;
    loco.blendSpace1D.parameter = "Speed";
    loco.blendSpace1D.samples = {
        { "Idle", 0.0f, 0.0f },
        { "Run", 1.0f, 0.0f }
    };

    GraphState strafe2D;
    strafe2D.name = "Strafe2D";
    strafe2D.sourceMode = StateSourceMode::BlendSpace2D;
    strafe2D.blendSpace2D.parameterX = "MoveX";
    strafe2D.blendSpace2D.parameterY = "MoveY";
    strafe2D.blendSpace2D.samples = {
        { "Idle", 0.0f, 0.0f },
        { "Run", 1.0f, 0.0f },
        { "Strafe", 0.0f, 1.0f }
    };

    GraphState hitState;
    hitState.name = "Hit";
    hitState.clip = "Hit";
    hitState.loop = false;

    graph1D.parameters.push_back({ "MoveX", 0, 0.5f });
    graph1D.parameters.push_back({ "MoveY", 0, 0.5f });

    layer.states = { loco, strafe2D, hitState };

    // Multi-condition AND + Exit Time transition: Locomotion -> Strafe2D
    GraphTransition toStrafe;
    toStrafe.from = 0;
    toStrafe.to = 1;
    toStrafe.seconds = 0.0f;
    toStrafe.hasExitTime = true;
    toStrafe.exitTime = 0.5f;
    toStrafe.conditions = {
        { "Grounded", 0, 0.5f },
        { "Alert", 0, 0.5f }
    };
    layer.transitions.push_back(toStrafe);

    // Any State transition: * -> Hit
    GraphTransition anyToHit;
    anyToHit.from = -1;
    anyToHit.fromState = "*";
    anyToHit.to = 2;
    anyToHit.seconds = 0.0f;
    anyToHit.conditions = { { "HitTrigger", 0, 0.5f } };
    layer.transitions.push_back(anyToHit);

    graph1D.layers = { layer };

    const auto graphPath = dir / "BlendSpace.zealgraph";
    graph1D.Save(graphPath);

    AnimationPlayback playback;
    playback.Initialize(AnimationDocument::Load(graphPath), model);
    playback.Advance(model, 0.25f);
    Check(std::abs(playback.result.bones[0].position.x - 1.0f) < 0.01f,
          "BlendSpace1D at Speed=0.5 must blend Idle(0) and Run(2) to 1.0");

    // Only one condition true -> must NOT transition
    playback.values["Grounded"] = 1.0f;
    playback.Advance(model, 0.35f);
    Check(playback.CurrentStateName() == "Locomotion",
          "Multi-condition AND must not fire when only one condition is true");

    // Both conditions true + exit time (0.6 >= 0.5) -> must transition to Strafe2D
    playback.values["Alert"] = 1.0f;
    playback.Advance(model, 0.1f);
    Check(playback.CurrentStateName() == "Strafe2D",
          "Multi-condition AND + ExitTime failed to transition");
    Check(playback.result.bones[0].position.x > 0.3f && playback.result.bones[0].position.y > 0.3f,
          "BlendSpace2D at (0.5, 0.5) must blend X and Y clips");

    // Any State trigger from Strafe2D -> Hit
    playback.values["HitTrigger"] = 1.0f;
    playback.Advance(model, 0.1f);
    Check(playback.CurrentStateName() == "Hit" && playback.values["HitTrigger"] == 0.0f,
          "Any State transition failed or did not consume trigger");

    // PlayMontage test on top of active graph
    Check(playback.PlayMontage("Run", model, nullptr, "", 0.0f, 0.0f), "PlayMontage failed to start");
    playback.Advance(model, 0.2f);
    Check(std::abs(playback.result.bones[0].position.x - 2.0f) < 0.01f &&
              std::abs(playback.result.bones[0].position.y) < 0.01f,
          "Active montage must override underlying state pose");

    playback.Advance(model, 0.9f);
    Check(!playback.montage.active, "Montage should finish after its duration");
}

void TestPoseMirrorIkFkSnapAndTrajectory(const std::filesystem::path& dir)
{
    SkinnedModelAsset model;
    model.skeleton.bones.resize(3);

    for (int i = 0; i < 3; ++i)
    {
        Bone& bone = model.skeleton.bones[i];
        bone.name = (i == 0) ? "Arm.L" : (i == 1) ? "Forearm.L" : "Hand.L";
        bone.parentIndex = i - 1;

        if (i > 0)
        {
            bone.bindPosition.x = 1.0f;
        }
    }

    AnimationDocument doc;
    doc.rig = DetectAnimationRig(model);

    // Bind Arm.L and Forearm.L FK controls to Z rotation so they bend cleanly in the XY plane
    for (RigControl& control : doc.rig.controls)
    {
        if (control.name == "FK Arm.L" || control.name == "FK Forearm.L")
        {
            control.bindings[0].axis = 2;
            control.bindings[0].gain = 90.0f;
            control.minimum = -2.0f;
            control.maximum = 2.0f;
        }
    }

    // Pose in FK, then SnapIkToFk and verify IK reaches the exact FK hand position
    doc.clip.tracks["FK Arm.L"].Set(0.0f, 0.5f);
    doc.clip.tracks["FK Forearm.L"].Set(0.0f, 0.5f);

    AnimationPose fkPose;
    EvaluateAnimation(doc, model, 0.0f, fkPose, false);
    const glm::vec3 fkHandPos = ControlPosition(model, fkPose, "Hand.L");

    Check(SnapIkToFk(doc, model, "IK Hand.L", 0.0f), "SnapIkToFk failed");

    // Clear FK tracks and evaluate IK
    doc.clip.tracks.erase("FK Arm.L");
    doc.clip.tracks.erase("FK Forearm.L");

    AnimationPose ikPose;
    EvaluateAnimation(doc, model, 0.0f, ikPose, true);
    const glm::vec3 ikHandPos = ControlPosition(model, ikPose, "Hand.L");
    Check(glm::distance(fkHandPos, ikHandPos) < 0.001f, "SnapIkToFk hand drift exceeds 1 mm");

    // Now SnapFkToIk from the IK pose, clear IK tracks, and verify FK reaches the exact IK hand position
    Check(SnapFkToIk(doc, model, "IK Hand.L", 0.0f), "SnapFkToIk failed");

    doc.clip.tracks.erase("IK Hand.L.X");
    doc.clip.tracks.erase("IK Hand.L.Y");
    doc.clip.tracks.erase("IK Hand.L.Z");
    doc.clip.tracks.erase("IK Hand.L.Pole.X");
    doc.clip.tracks.erase("IK Hand.L.Pole.Y");
    doc.clip.tracks.erase("IK Hand.L.Pole.Z");

    AnimationPose roundTripFkPose;
    EvaluateAnimation(doc, model, 0.0f, roundTripFkPose, false);
    const glm::vec3 roundTripHandPos = ControlPosition(model, roundTripFkPose, "Hand.L");
    Check(glm::distance(roundTripHandPos, ikHandPos) < 0.001f, "SnapFkToIk round-trip drift exceeds 1 mm");

    // Pose capture, save/load, and L<->R mirror test
    AnimationRig mirrorRig;
    RigControl leftFk;
    leftFk.name = "FK Arm.L";
    RigControl rightFk;
    rightFk.name = "FK Arm.R";
    RigControl leftIk;
    leftIk.name = "IK Hand.L";
    leftIk.effector = "Hand.L";
    RigControl rightIk;
    rightIk.name = "IK Hand.R";
    rightIk.effector = "Hand.R";
    mirrorRig.controls = { leftFk, rightFk, leftIk, rightIk };

    RigPose pose;
    pose.name = "WavePose";
    pose.values["FK Arm.L"] = 0.75f;
    pose.values["IK Hand.L.X"] = 0.4f;
    pose.values["IK Hand.L.Y"] = 1.2f;

    const auto posePath = dir / "Wave.zealpose";
    pose.Save(posePath);
    const RigPose loadedPose = RigPose::Load(posePath);
    Check(loadedPose.name == "WavePose" && std::abs(loadedPose.values.at("FK Arm.L") - 0.75f) < 0.0001f,
          "RigPose save/load mismatch");

    const RigPose mirrored = MirrorPose(mirrorRig, loadedPose);
    Check(std::abs(mirrored.values.at("FK Arm.R") - 0.75f) < 0.0001f, "MirrorPose failed L->R control swap");
    Check(std::abs(mirrored.values.at("IK Hand.R.X") + 0.4f) < 0.0001f &&
              std::abs(mirrored.values.at("IK Hand.R.Y") - 1.2f) < 0.0001f,
          "MirrorPose must flip X and preserve Y on IK effectors");

    // SampleTrajectory & EvaluateClipPoseAtTime test
    doc.clip.tracks["FK Arm.L"].Set(1.0f, 0.0f);
    const std::vector<glm::vec3> trail = SampleTrajectory(doc, model, "Hand.L", 11, false);
    Check(trail.size() == 11 && glm::distance(trail.front(), roundTripHandPos) < 0.001f,
          "SampleTrajectory returned wrong sample count or start point");

    std::vector<glm::mat4> skinMatrices;
    EvaluateClipPoseAtTime(doc, model, 0.5f, skinMatrices, false);
    Check(skinMatrices.size() == model.skeleton.bones.size(), "EvaluateClipPoseAtTime matrix count mismatch");
}

} // namespace

void TestAnimationStudio(const std::filesystem::path& dir)
{
    std::filesystem::create_directories(dir);
    TestIk(dir);
    TestGraph(dir);
    TestOrbit(dir);
    TestNegativeSampleTime();
    TestPerKeyTangents(dir);
    TestBlendSpacesAndTransitions(dir);
    TestPoseMirrorIkFkSnapAndTrajectory(dir);
}
