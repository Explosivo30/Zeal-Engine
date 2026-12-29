#include "../EngineRuntimeZeal/VirtualCamera.h"
#include "../EngineRuntimeZeal/CameraView.h"
#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(std::string("CameraRigTest failed: ") + message);
    }
}

void TestSerializationAndReflection(const std::filesystem::path& tempRoot)
{
    std::filesystem::create_directories(tempRoot);
    Scene scene;

    GameObject mainCam;
    mainCam.name = "MainCamera";
    mainCam.camera = CameraComponent{};
    mainCam.cameraBrain = CameraBrainComponent{};
    mainCam.cameraBrain->defaultBlend = { CameraBlendStyle::EaseOut, 0.85f };
    mainCam.cameraBrain->ignoreTimeScale = true;
    mainCam.cameraBrain->customBlends.push_back({ "OrbitalCam", "BossCam", { CameraBlendStyle::HardIn, 1.4f } });
    const uint32_t brainId = scene.Add(mainCam);

    GameObject group;
    group.name = "CombatGroup";
    group.cameraTargetGroup = CameraTargetGroupComponent{};
    group.cameraTargetGroup->members.push_back({ 101u, 2.5f, 1.2f });
    group.cameraTargetGroup->members.push_back({ 102u, 1.0f, 0.8f });
    const uint32_t groupId = scene.Add(group);

    GameObject track;
    track.name = "IntroTrack";
    track.cameraDollyTrack = CameraDollyTrackComponent{};
    track.cameraDollyTrack->looped = true;
    track.cameraDollyTrack->waypoints = { {0, 1, 0}, {4, 2, 3}, {8, 1, 0}, {4, 2, -3} };
    const uint32_t trackId = scene.Add(track);

    GameObject vcam;
    vcam.name = "OrbitalCam";
    vcam.virtualCamera = VirtualCameraComponent{};
    vcam.virtualCamera->priority = 25;
    vcam.virtualCamera->followTargetId = groupId;
    vcam.virtualCamera->lookAtTargetId = groupId;
    vcam.virtualCamera->dollyTrackId = trackId;
    vcam.virtualCamera->dutchRoll = -12.5f;
    vcam.virtualCamera->bodyMode = CameraBodyMode::Orbital;
    vcam.virtualCamera->aimMode = CameraAimMode::Composer;
    vcam.virtualCamera->orbitalRadius = 6.2f;
    vcam.virtualCamera->dynamicFovEnabled = true;
    vcam.virtualCamera->dynamicFovMaxAdd = 20.0f;
    vcam.virtualCamera->noisePreset = CameraNoisePreset::Handheld;
    const uint32_t vcamId = scene.Add(vcam);

    const std::filesystem::path path = tempRoot / "camera_rig.zealscene";
    scene.Save(path);
    const Scene loaded = Scene::Load(path);

    const GameObject* lBrain = loaded.Find(brainId);
    Require(lBrain && lBrain->cameraBrain && lBrain->cameraBrain->customBlends.size() == 1u &&
            lBrain->cameraBrain->customBlends[0].fromName == "OrbitalCam" &&
            std::fabs(lBrain->cameraBrain->defaultBlend.duration - 0.85f) < 1e-4f,
            "CameraBrain JSON roundtrip");

    const GameObject* lGroup = loaded.Find(groupId);
    Require(lGroup && lGroup->cameraTargetGroup && lGroup->cameraTargetGroup->members.size() == 2u &&
            std::fabs(lGroup->cameraTargetGroup->members[0].weight - 2.5f) < 1e-4f,
            "CameraTargetGroup JSON roundtrip");

    const GameObject* lTrack = loaded.Find(trackId);
    Require(lTrack && lTrack->cameraDollyTrack && lTrack->cameraDollyTrack->looped &&
            lTrack->cameraDollyTrack->waypoints.size() == 4u,
            "CameraDollyTrack JSON roundtrip");

    const GameObject* lVcam = loaded.Find(vcamId);
    Require(lVcam && lVcam->virtualCamera &&
            lVcam->virtualCamera->priority == 25 &&
            lVcam->virtualCamera->bodyMode == CameraBodyMode::Orbital &&
            std::fabs(lVcam->virtualCamera->dutchRoll + 12.5f) < 1e-4f &&
            lVcam->virtualCamera->dynamicFovEnabled &&
            lVcam->virtualCamera->noisePreset == CameraNoisePreset::Handheld,
            "VirtualCamera JSON roundtrip");

    // Reflection capture sanity check
    VirtualCameraComponent vcCopy = *lVcam->virtualCamera;
    FieldCaptureVisitor cap;
    ReflectComponent(cap, vcCopy);
    Require(cap.captured.count("priority") == 1 && cap.captured.count("dutchRoll") == 1,
            "VirtualCameraComponent reflection captures core fields");
}

void TestPriorityBlendingAndMidBlendInterruption()
{
    Time::Reset();
    Scene scene;

    GameObject brainObj;
    brainObj.name = "MainCamera";
    brainObj.camera = CameraComponent{};
    brainObj.cameraBrain = CameraBrainComponent{};
    brainObj.cameraBrain->defaultBlend = { CameraBlendStyle::Linear, 1.0f };
    scene.Add(brainObj);

    GameObject camA;
    camA.name = "CamA";
    camA.transform.position = { 0.0f, 2.0f, 0.0f };
    camA.virtualCamera = VirtualCameraComponent{};
    camA.virtualCamera->priority = 10;
    camA.virtualCamera->bodyMode = CameraBodyMode::None;
    camA.virtualCamera->aimMode = CameraAimMode::None;
    camA.virtualCamera->fov = 50.0f;
    camA.virtualCamera->dutchRoll = 0.0f;
    const uint32_t idA = scene.Add(camA);

    GameObject camB;
    camB.name = "CamB";
    camB.transform.position = { 10.0f, 2.0f, 0.0f };
    camB.virtualCamera = VirtualCameraComponent{};
    camB.virtualCamera->priority = 5;
    camB.virtualCamera->bodyMode = CameraBodyMode::None;
    camB.virtualCamera->aimMode = CameraAimMode::None;
    camB.virtualCamera->fov = 90.0f;
    camB.virtualCamera->dutchRoll = 20.0f;
    const uint32_t idB = scene.Add(camB);

    GameObject camC;
    camC.name = "CamC";
    camC.transform.position = { 5.0f, 12.0f, 0.0f };
    camC.virtualCamera = VirtualCameraComponent{};
    camC.virtualCamera->priority = 5;
    camC.virtualCamera->bodyMode = CameraBodyMode::None;
    camC.virtualCamera->aimMode = CameraAimMode::None;
    camC.virtualCamera->fov = 70.0f;
    const uint32_t idC = scene.Add(camC);

    CameraRigWorld rig;
    rig.PrepareScene(scene);
    CameraRig::Bind(&rig);
    Require(CameraRig::GetActiveVirtualCamera() == idA, "CamA initially active by priority");

    // Trigger blend A -> B
    CameraRig::SetPriority(idB, 20);
    for (int i = 0; i < 10; ++i) rig.Step(scene, nullptr, 0.05f); // 0.5s = 50%
    Require(CameraRig::IsBlending(), "Blend A->B is active at 0.5s");
    const glm::vec3 midPos = rig.OutputPose().position;
    Require(std::fabs(midPos.x - 5.0f) < 0.15f && std::fabs(rig.OutputPose().fov - 70.0f) < 1.0f,
            "Linear blend at 50% interpolates position and FOV accurately");

    // Interrupt mid-blend by activating CamC -> must start continuously from midPos with 0 pop!
    CameraRig::SetPriority(idC, 30);
    rig.Step(scene, nullptr, 0.01f);
    const float jumpDist = glm::length(rig.OutputPose().position - midPos);
    Require(jumpDist < 0.35f, "Mid-blend interruption to CamC has zero camera pop");

    // Finish blend to CamC
    for (int i = 0; i < 25; ++i) rig.Step(scene, nullptr, 0.05f);
    Require(!CameraRig::IsBlending() && glm::length(rig.OutputPose().position - glm::vec3(5.0f, 12.0f, 0.0f)) < 0.05f,
            "Blend finishes cleanly on CamC");

    // Verify Zeal Director override + instant CutTo
    CameraRig::SetDirectorShot(idA, 0.0f);
    rig.Step(scene, nullptr, 0.016f);
    Require(CameraRig::GetActiveVirtualCamera() == idA && glm::length(rig.OutputPose().position - glm::vec3(0, 2, 0)) < 0.05f,
            "Zeal Director shot override cuts cleanly to CamA");
    CameraRig::ClearDirectorShot();
    CameraRig::Unbind();
}

void TestDampingTeleportOrbitalAndCollision(const std::filesystem::path& tempRoot)
{
    Time::Reset();
    Scene scene;

    // Player with Capsule collider (must be ignored by camera obstacle SphereCast!)
    GameObject player;
    player.name = "Player";
    player.transform.position = { 0.0f, 1.0f, 0.0f };
    player.collider = ColliderComponent{};
    player.collider->type = ColliderType::Capsule;
    player.collider->radius = 0.4f;
    player.collider->height = 1.8f;
    const uint32_t playerId = scene.Add(player);

    // Solid wall directly behind the player at Z = +2.2 (orbital camera wants Z = +5.0)
    GameObject wall;
    wall.name = "BackWall";
    wall.transform.position = { 0.0f, 2.0f, 2.2f };
    wall.transform.scale = { 8.0f, 5.0f, 0.4f };
    wall.collider = ColliderComponent{};
    wall.collider->type = ColliderType::Box;
    wall.collider->size = { 1.0f, 1.0f, 1.0f };
    const uint32_t wallId = scene.Add(wall);

    GameObject vcam;
    vcam.name = "ParkourOrbital";
    vcam.virtualCamera = VirtualCameraComponent{};
    vcam.virtualCamera->bodyMode = CameraBodyMode::Orbital;
    vcam.virtualCamera->aimMode = CameraAimMode::Composer;
    vcam.virtualCamera->followTargetId = playerId;
    vcam.virtualCamera->lookAtTargetId = playerId;
    vcam.virtualCamera->orbitalRadius = 5.0f;
    vcam.virtualCamera->orbitalYaw = 0.0f;
    vcam.virtualCamera->orbitalPitch = 0.0f;
    vcam.virtualCamera->minPitch = -30.0f;
    vcam.virtualCamera->maxPitch = 60.0f;
    vcam.virtualCamera->followDamping = { 0.0f, 0.0f, 0.0f };
    vcam.virtualCamera->trackedObjectOffset = { 0.0f, 1.0f, 0.0f };
    vcam.virtualCamera->avoidObstacles = true;
    vcam.virtualCamera->collisionRadius = 0.25f;
    vcam.virtualCamera->collisionBuffer = 0.1f;
    vcam.virtualCamera->collisionDampingIn = 0.0f;
    vcam.virtualCamera->collisionDampingOut = 0.15f;
    const uint32_t vcamId = scene.Add(vcam);

    PhysicsWorld physics;
    physics.BuildFromScene(scene, tempRoot);

    CameraRigWorld rig;
    rig.PrepareScene(scene);
    CameraRig::Bind(&rig);

    // 1) Obstacle avoidance pulls camera in front of wall (Z < 2.0) while ignoring Player's own Capsule!
    for (int i = 0; i < 10; ++i) rig.Step(scene, &physics, 1.0f / 60.0f);
    const float blockedZ = rig.OutputPose().position.z;
    Require(blockedZ > 0.6f && blockedZ < 2.0f,
            "SphereCast pulls orbital camera in front of wall without colliding with player capsule");

    // 2) Orbital input + pitch clamp
    CameraRigInput lookIn;
    lookIn.inputActive = true;
    lookIn.lookDelta = { 100.0f, 2000.0f }; // huge pitch input -> must clamp at maxPitch = 60
    rig.Step(scene, &physics, 1.0f / 60.0f, lookIn);
    const Vector2 angles = CameraRig::GetOrbitalAngles(vcamId);
    Require(std::fabs(angles.y - 60.0f) < 0.01f && std::fabs(angles.x) > 5.0f,
            "Orbital camera responds to look delta and clamps pitch");

    // 3) Reset yaw/pitch, disable wall & verify smooth recovery + Teleport notification
    scene.Find(wallId)->visible = false;
    physics.BuildFromScene(scene, tempRoot);
    CameraRig::SetOrbitalAngles(vcamId, 0.0f, 0.0f);
    for (int i = 0; i < 45; ++i) rig.Step(scene, &physics, 1.0f / 60.0f);
    Require(rig.OutputPose().position.z > 4.2f, "Orbital camera smoothly recovers full radius after wall clears");

    // Teleport player by +100 X and notify rig -> camera jumps immediately without lag
    scene.Find(vcamId)->virtualCamera->followDamping = { 0.4f, 0.4f, 0.4f };
    scene.Find(playerId)->transform.position.x += 100.0f;
    CameraRig::NotifyTargetTeleport(playerId, Vector3(100.0f, 0.0f, 0.0f));
    rig.Step(scene, &physics, 1.0f / 60.0f);
    Require(std::fabs(rig.OutputPose().position.x - 100.0f) < 0.5f,
            "NotifyTargetTeleport snaps camera instantaneously with zero lag");

    // 4) Frame-rate independence of exponential damping (60 Hz vs 240 Hz)
    auto runDamp = [](int subSteps) {
        Scene s;
        GameObject tgt; tgt.transform.position = { 0, 0, 0 };
        const uint32_t tid = s.Add(tgt);
        GameObject c; c.virtualCamera = VirtualCameraComponent{};
        c.virtualCamera->bodyMode = CameraBodyMode::Transposer;
        c.virtualCamera->bindingMode = CameraBindingMode::WorldSpace;
        c.virtualCamera->followTargetId = tid;
        c.virtualCamera->followOffset = { 0, 0, 0 };
        c.virtualCamera->followDamping = { 0.3f, 0.3f, 0.3f };
        c.virtualCamera->avoidObstacles = false;
        s.Add(c);
        CameraRigWorld rw;
        rw.PrepareScene(s);
        s.Find(tid)->transform.position.x = 10.0f;
        const float dt = 0.5f / static_cast<float>(subSteps);
        for (int i = 0; i < subSteps; ++i) rw.Step(s, nullptr, dt);
        return rw.OutputPose().position.x;
    };
    const float x60 = runDamp(30);
    const float x240 = runDamp(120);
    Require(std::fabs(x60 - x240) < 0.05f, "Exponential per-axis damping is frame-rate independent (60Hz vs 240Hz)");

    CameraRig::Unbind();
}

void TestTargetGroupLockOnImpulsesFovDollyAndSelectiveTime()
{
    Time::Reset();
    Scene scene;

    GameObject hero;
    hero.name = "Hero";
    hero.transform.position = { 0.0f, 0.0f, 0.0f };
    const uint32_t heroId = scene.Add(hero);

    GameObject enemy;
    enemy.name = "Boss";
    enemy.tag = "Enemy";
    enemy.transform.position = { 0.0f, 0.0f, -10.0f };
    const uint32_t enemyId = scene.Add(enemy);

    GameObject sidekick;
    sidekick.name = "Ally";
    sidekick.transform.position = { 6.0f, 0.0f, -4.0f };
    const uint32_t allyId = scene.Add(sidekick);

    // 1) Target Group weighted centroid & auto-framing
    GameObject grpObj;
    grpObj.name = "PartyGroup";
    grpObj.cameraTargetGroup = CameraTargetGroupComponent{};
    grpObj.cameraTargetGroup->members = { { heroId, 2.0f, 1.0f }, { enemyId, 1.0f, 2.0f }, { allyId, 1.0f, 1.0f } };
    const uint32_t grpId = scene.Add(grpObj);

    const CameraTargetGroupBounds gb = CameraRigWorld::EvaluateTargetGroup(scene, grpId);
    Require(gb.valid && gb.validMemberCount == 3 &&
            std::fabs(gb.center.x - 1.5f) < 0.05f && std::fabs(gb.center.z + 3.5f) < 0.05f &&
            gb.radius > 7.0f,
            "TargetGroup computes exact weighted centroid and bounding radius");

    // 2) Dolly Track uniform arc-length + Auto-Dolly
    GameObject trackObj;
    trackObj.name = "Rail";
    trackObj.cameraDollyTrack = CameraDollyTrackComponent{};
    trackObj.cameraDollyTrack->waypoints = { { 0, 2, 0 }, { 5, 2, 0 }, { 10, 2, 0 } };
    const uint32_t trackId = scene.Add(trackObj);
    const glm::vec3 midRail = CameraRigWorld::EvaluateDollyTrack(scene, trackId, 0.5f);
    Require(glm::length(midRail - glm::vec3(5.0f, 2.0f, 0.0f)) < 0.1f, "DollyTrack Catmull-Rom midpoint accurate");
    const float closestT = CameraRigWorld::FindClosestDollyPosition(scene, trackId, { 7.5f, 0.0f, 3.0f });
    Require(std::fabs(closestT - 0.75f) < 0.05f, "Auto-Dolly projects world target to closest arc-length parameter");

    // 3) Lock-On + auto-unlock on distance + Dynamic FOV + 3D Impulses + Selective Time
    GameObject vcam;
    vcam.name = "ActionCam";
    vcam.virtualCamera = VirtualCameraComponent{};
    vcam.virtualCamera->followTargetId = heroId;
    vcam.virtualCamera->lookAtTargetId = heroId;
    vcam.virtualCamera->bodyMode = CameraBodyMode::Transposer;
    vcam.virtualCamera->aimMode = CameraAimMode::LockOn;
    vcam.virtualCamera->lockOnTargetId = enemyId;
    vcam.virtualCamera->lockOnMaxDistance = 20.0f;
    vcam.virtualCamera->avoidObstacles = false;
    vcam.virtualCamera->dynamicFovEnabled = true;
    vcam.virtualCamera->dynamicFovMaxAdd = 20.0f;
    vcam.virtualCamera->dynamicFovReferenceSpeed = 10.0f;
    vcam.virtualCamera->dynamicFovDamping = 0.05f;
    vcam.virtualCamera->timeChannel = TimeChannels::UI; // Keeps working during Hitstop!
    const uint32_t vcamId = scene.Add(vcam);

    CameraRigWorld rig;
    rig.PrepareScene(scene);
    CameraRig::Bind(&rig);
    for (int i = 0; i < 20; ++i) rig.Step(scene, nullptr, 1.0f / 60.0f);
    Require(rig.OutputPose().Forward().z < -0.7f && CameraRig::GetLockOnTarget(vcamId) == enemyId,
            "Lock-On frames hero and enemy cleanly");

    // Move enemy beyond lockOnMaxDistance -> auto-unlocks
    scene.Find(enemyId)->transform.position = { 0.0f, 0.0f, -50.0f };
    rig.Step(scene, nullptr, 1.0f / 60.0f);
    Require(CameraRig::GetLockOnTarget(vcamId) == 0u, "Lock-On auto-clears when enemy leaves max range");

    // Speed-reactive Dynamic FOV: accelerate hero at 10 m/s
    const float baseFov = rig.OutputPose().fov;
    for (int i = 0; i < 20; ++i)
    {
        scene.Find(heroId)->transform.position.z -= 10.0f / 60.0f;
        rig.Step(scene, nullptr, 1.0f / 60.0f);
    }
    Require(rig.OutputPose().fov > baseFov + 10.0f, "Dynamic FOV ramps up cleanly with horizontal speed");

    // 3D Positional Impulse attenuation + Selective Time freeze (World = 0, Camera = Unscaled)
    Time::SetChannelScale(TimeChannels::World, 0.0f);
    const glm::vec3 posBeforeShake = rig.OutputPose().position;
    CameraImpulseDesc boom{};
    boom.velocity = Vector3(0.0f, 1.0f, 0.0f);
    boom.angularKick = Vector3(6.0f, 0.0f, 4.0f);
    boom.duration = 0.25f;
    boom.dissipationDistance = 15.0f;
    CameraRig::GenerateImpulseAt(Vector3(posBeforeShake.x, posBeforeShake.y, posBeforeShake.z), boom);
    rig.Step(scene, nullptr, 0.02f);
    const float nearKick = std::fabs(rig.OutputPose().position.y - posBeforeShake.y);
    Require(nearKick > 0.1f, "3D impulse shakes camera even while TimeChannels::World is frozen (Unscaled VCam)");

    // Let impulse decay completely
    for (int i = 0; i < 25; ++i) rig.Step(scene, nullptr, 0.02f);
    const float afterDecay = std::fabs(rig.OutputPose().position.y - posBeforeShake.y);
    Require(afterDecay < 0.05f, "Impulse decays cleanly back to zero");

    // Dutch roll pose check in CameraView
    CameraRig::SetDutchOverride(vcamId, 25.0f);
    rig.Step(scene, nullptr, 0.016f);
    const CameraView cv = rig.OutputPose().ToCameraView(16.0f / 9.0f, { 1280.0f, 720.0f });
    Require(std::fabs(cv.up.x) > 0.3f, "CameraView::FromPose preserves Dutch roll up-vector tilt");

    Time::Reset();
    CameraRig::Unbind();
}

} // namespace

void RunCameraRigTests(const std::filesystem::path& tempRoot)
{
    TestSerializationAndReflection(tempRoot / "serial");
    TestPriorityBlendingAndMidBlendInterruption();
    TestDampingTeleportOrbitalAndCollision(tempRoot / "orbital");
    TestTargetGroupLockOnImpulsesFovDollyAndSelectiveTime();
}
