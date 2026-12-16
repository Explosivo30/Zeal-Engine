#include "Physics.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/ScriptRunner.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool value, const char* name) {
    if (!value) throw std::runtime_error(std::string("Physics: ") + name);
}

Scene FloorScene(uint32_t& player) {
    Scene scene;
    GameObject floor;
    floor.name = "Floor";
    floor.transform.position = {0, -.5f, 0};
    floor.transform.scale = {100, 1, 100};
    floor.collider = ColliderComponent{};
    scene.Add(floor);

    GameObject actor;
    actor.name = "Player";
    actor.mesh.clear();
    actor.player = PlayerComponent{};
    actor.camera = CameraComponent{};
    actor.transform.position = {0, .06f, 2};
    player = scene.Add(actor);
    return scene;
}

void Simulate(PlayerController& player, float seconds, const PlayerInput& input = {}, int fps = 120) {
    for (int i = 0; i < static_cast<int>(std::round(seconds * fps)); ++i) {
        player.Update(1.f / fps, input);
    }
}

float Speed(const PlayerController& p) {
    const auto v = p.Velocity();
    return glm::length(glm::vec2(v.x, v.z));
}

void WriteProceduralRampObj(const std::filesystem::path& path) {
    // Unit wedge ramp in [-0.5, 0.5]^3 rising linearly from y = -0.5 at z = +0.5 to y = +0.5 at z = -0.5.
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << "v -0.5 -0.5  0.5\n"
        << "v  0.5 -0.5  0.5\n"
        << "v  0.5 -0.5 -0.5\n"
        << "v -0.5 -0.5 -0.5\n"
        << "v -0.5  0.5 -0.5\n"
        << "v  0.5  0.5 -0.5\n"
        << "f 1 2 6 5\n"
        << "f 1 4 3 2\n"
        << "f 4 5 6 3\n"
        << "f 1 5 4\n"
        << "f 2 3 6\n";
    if (!out) throw std::runtime_error("Could not write procedural ramp.obj");
}
} // namespace

void RunPhysicsTests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    WriteProceduralRampObj(tempRoot / "ramp.obj");

    uint32_t id = 0;
    auto base = FloorScene(id);

    PlayerController falling(base, tempRoot, id);
    Simulate(falling, .5f);
    Check(falling.Grounded() && std::abs(falling.Feet().y) < .05f, "gravity and ground support");

    PlayerInput forward;
    forward.move.y = 1;
    Simulate(falling, 1, forward);
    Check(std::abs(Speed(falling) - 6.35f) < .03f, "ground top speed");
    Simulate(falling, .7f);
    Check(Speed(falling) < .03f, "ground friction stops player");

    PlayerController diagonal(base, tempRoot, id);
    Simulate(diagonal, .5f);
    auto diagonalInput = forward;
    diagonalInput.move.x = 1;
    Simulate(diagonal, 1, diagonalInput);
    Check(std::abs(Speed(diagonal) - 6.35f) < .03f, "diagonal movement is not faster");

    PlayerController walking(base, tempRoot, id);
    Simulate(walking, .5f);
    auto slow = forward;
    slow.walk = true;
    Simulate(walking, 1, slow);
    Check(std::abs(Speed(walking) - 2.8f) < .04f, "Shift walks");

    PlayerController jump(base, tempRoot, id);
    Simulate(jump, .5f);
    const float initial = jump.Feet().y;
    PlayerInput pulse;
    pulse.jumpPressed = true;
    jump.Update(1.f / 120, pulse);
    float peak = jump.Feet().y;
    for (int i = 0; i < 180; ++i) {
        jump.Update(1.f / 120, {});
        peak = std::max(peak, jump.Feet().y);
    }
    Check(peak - initial > 1.04f && peak - initial < 1.22f, "jump height under gravity");
    Check(jump.Grounded(), "land after jump");

    auto duck = forward;
    duck.crouch = true;
    Simulate(jump, .5f, duck);
    Check(jump.Crouched() && std::abs(Speed(jump) - 1.9f) < .05f && jump.Eye().y - jump.Feet().y < 1.11f,
          "crouch changes shape and speed");
    Simulate(jump, .4f);
    Check(!jump.Crouched(), "standing clearance succeeds in open space");

    PlayerController air(base, tempRoot, id);
    Simulate(air, .5f);
    Simulate(air, .8f, forward);
    pulse.move = forward.move;
    air.Update(1.f / 120, pulse);
    const float takeoff = Speed(air);
    Simulate(air, .2f);
    Check(std::abs(Speed(air) - takeoff) < .04f, "air momentum retained without ground friction");

    PlayerController airFromRest(base, tempRoot, id);
    Simulate(airFromRest, .5f);
    pulse.move = {0, 0};
    airFromRest.Update(1.f / 120, pulse);
    Simulate(airFromRest, .15f, forward);
    Check(Speed(airFromRest) > .7f && Speed(airFromRest) < .8f, "air directional acceleration cap");

    Scene wallScene = base;
    GameObject wall;
    wall.name = "Thin wall";
    wall.collider = ColliderComponent{};
    wall.transform.position = {0, 1, -4};
    wall.transform.scale = {20, 2, .06f};
    wallScene.Add(wall);
    wallScene.objects.back().meshVisible = false;
    PlayerController wallPlayer(wallScene, tempRoot, id);
    Simulate(wallPlayer, .5f);
    Simulate(wallPlayer, 4, forward);
    Check(wallPlayer.Feet().z > -3.64f && wallPlayer.Feet().z < -3.45f, "thin wall prevents tunneling");
    auto slide = forward;
    slide.move.x = 1;
    Simulate(wallPlayer, 1, slide);
    Check(wallPlayer.Feet().x > 2 && wallPlayer.Feet().z > -3.64f, "slide along wall");
    wallPlayer.Respawn();
    Check(glm::length(wallPlayer.Feet() - base.Find(id)->transform.position) < .001f, "respawn returns to spawn");

    Scene fastScene = wallScene;
    fastScene.Find(id)->player->speed = 30;
    fastScene.Find(id)->player->groundAcceleration = 100;
    PlayerController fast(fastScene, tempRoot, id);
    Simulate(fast, .5f);
    Simulate(fast, 2, forward, 30);
    Check(fast.Feet().z > -3.64f, "high speed capsule cannot tunnel through thin wall");

    Scene cornerScene = wallScene;
    GameObject side = wall;
    side.transform.position = {4, 1, -4};
    side.transform.scale = {.06f, 2, 20};
    cornerScene.Add(side);
    PlayerController corner(cornerScene, tempRoot, id);
    Simulate(corner, .5f);
    Simulate(corner, 3, slide);
    Check(corner.Feet().x < 3.65f && corner.Feet().z > -3.64f && corner.Grounded(),
          "corner collision with two walls remains stable");

    Scene headScene = base;
    GameObject ceiling;
    ceiling.collider = ColliderComponent{};
    ceiling.transform.position = {0, 2.05f, 0};
    ceiling.transform.scale = {10, .1f, 10};
    headScene.Add(ceiling);
    PlayerController head(headScene, tempRoot, id);
    Simulate(head, .5f);
    head.Update(1.f / 120, pulse);
    float headPeak = head.Feet().y;
    for (int i = 0; i < 80; ++i) {
        head.Update(1.f / 120, {});
        headPeak = std::max(headPeak, head.Feet().y);
    }
    Check(headPeak < .23f && head.Grounded(), "head collision cancels upward velocity and lands");

    Scene stepScene = base;
    GameObject step;
    step.name = "Small step";
    step.collider = ColliderComponent{};
    step.transform.position = {0, .1f, -2};
    step.transform.scale = {5, .2f, 3};
    stepScene.Add(step);
    PlayerController stair(stepScene, tempRoot, id);
    Simulate(stair, .5f);
    Simulate(stair, 1, forward);
    Check(stair.Feet().y > .17f && stair.Feet().z < -.7f, "step-up without jumping");
    stepScene.Find(stepScene.objects.back().id)->transform.scale.y = .9f;
    stepScene.Find(stepScene.objects.back().id)->transform.position.y = .45f;
    PlayerController highStep(stepScene, tempRoot, id);
    Simulate(highStep, .5f);
    Simulate(highStep, 1, forward);
    Check(highStep.Feet().z > -.2f && highStep.Feet().y < .1f, "high ledge cannot be walked through");

    Scene rampScene = base;
    GameObject ramp;
    ramp.name = "Ramp";
    ramp.mesh = "ramp.obj";
    ramp.collider = ColliderComponent{};
    ramp.collider->type = ColliderType::Mesh;
    ramp.transform.position = {0, 1, -4};
    ramp.transform.scale = {6, 2, 8};
    rampScene.Add(ramp);
    PlayerController slope(rampScene, tempRoot, id);
    Simulate(slope, .5f);
    Simulate(slope, 1.15f, forward);
    Check(slope.Feet().y > .65f && slope.Feet().z < -2.4f, "walk up actual ramp mesh");
    auto reverse = forward;
    reverse.move.y = -1;
    Simulate(slope, .8f, reverse);
    Check(slope.Grounded(), "stick to floor descending ramp");
    rampScene.objects.back().transform.scale = {6, 6, 2};
    rampScene.objects.back().transform.position = {0, 3, -2};
    PlayerController steep(rampScene, tempRoot, id);
    Simulate(steep, .5f);
    Simulate(steep, 2, forward);
    Check(steep.Feet().y < .5f, "slope limit stops climbing steep ramp");

    Scene roofScene = base;
    GameObject roof;
    roof.name = "Low roof";
    roof.collider = ColliderComponent{};
    roof.transform.position = {0, 1.4f, -4};
    roof.transform.scale = {8, .2f, 7};
    roofScene.Add(roof);
    PlayerController underRoof(roofScene, tempRoot, id);
    Simulate(underRoof, .5f);
    auto crouchForward = forward;
    crouchForward.crouch = true;
    Simulate(underRoof, 2, crouchForward);
    Check(underRoof.Feet().z < -1 && underRoof.Crouched(), "crouch beneath low ceiling");
    Simulate(underRoof, .3f);
    Check(underRoof.Crouched(), "cannot stand up into ceiling");

    PlayerController thirty(base, tempRoot, id), highRate(base, tempRoot, id);
    Simulate(thirty, .5f, {}, 30);
    Simulate(highRate, .5f, {}, 240);
    Simulate(thirty, 2, forward, 30);
    Simulate(highRate, 2, forward, 240);
    Check(glm::length(thirty.Feet() - highRate.Feet()) < .02f, "fixed step movement independent of render FPS");

    Scene hidden = base;
    hidden.objects.front().visible = false;
    PlayerController noFloor(hidden, tempRoot, id);
    Simulate(noFloor, .5f);
    Check(noFloor.ColliderCount() == 0 && !noFloor.Grounded() && noFloor.Feet().y < -.5f,
          "hidden colliders are excluded");

    Scene parented = base;
    GameObject parent;
    parent.mesh.clear();
    parent.transform.position = {10, 2, 10};
    parent.transform.rotation.y = 37;
    parent.transform.scale = {2, 1.3f, .6f};
    const auto parentID = parented.Add(parent);
    for (auto& o : parented.objects) {
        if (o.id != parentID) o.parent = parentID;
    }
    PlayerController transformed(parented, tempRoot, id);
    Simulate(transformed, .5f);
    Check(transformed.Grounded() && std::abs(transformed.Feet().y - 2.f) < .05f,
          "colliders respect parent transforms and nonuniform scale");

    
    
    // PhysicsWorld & RigidBodyComponent tests

    {
        //JSON round-trip for RigidBodyComponent
        Scene rbScene;
        GameObject savedBox;
        savedBox.name = "SavedBox";
        RigidBodyComponent rb;
        rb.bodyType = BodyType::Dynamic;
        rb.mass = 4.5f;
        rb.friction = 0.75f;
        rb.restitution = 0.4f;
        rb.continuousCollision = true;
        rb.freezePosY = true;
        rb.freezeRotZ = true;
        savedBox.rigidBody = rb;
        rbScene.Add(savedBox);

        const Scene reloaded = Scene::FromJsonString(rbScene.ToJsonString());
        Check(reloaded.objects.size() == 1 && reloaded.objects[0].rigidBody.has_value(),
            "RigidBodyComponent survives JSON round-trip");
        const RigidBodyComponent& outRb = *reloaded.objects[0].rigidBody;
        Check(outRb.bodyType == BodyType::Dynamic && std::abs(outRb.mass - 4.5f) < 0.001f &&
            outRb.continuousCollision && outRb.freezePosY && outRb.freezeRotZ,
            "RigidBodyComponent fields preserved in JSON");

        // Dynamic box falls with gravity & lands on static floor
        Scene sim;
        GameObject ground;
        ground.name = "Ground";
        ground.collider = ColliderComponent{};
        ground.transform.position = { 0.0f, -0.5f, 0.0f };
        ground.transform.scale = { 20.0f, 1.0f, 20.0f }; // Top face at y = 0.0
        sim.Add(ground);

        GameObject box;
        box.name = "DynamicBox";
        box.collider = ColliderComponent{};
        box.rigidBody = RigidBodyComponent{};
        box.rigidBody->bodyType = BodyType::Dynamic;
        box.rigidBody->restitution = 0.0f;
        box.transform.position = { 0.0f, 4.0f, 0.0f }; // 1x1x1 cube -> rests at y = 0.5
        const uint32_t boxId = sim.Add(box);

        GameObject frozenBox;
        frozenBox.name = "FrozenYBox";
        frozenBox.collider = ColliderComponent{};
        frozenBox.rigidBody = RigidBodyComponent{};
        frozenBox.rigidBody->bodyType = BodyType::Dynamic;
        frozenBox.rigidBody->freezePosY = true;
        frozenBox.transform.position = { 4.0f, 3.0f, 0.0f };
        const uint32_t frozenId = sim.Add(frozenBox);

        GameObject kinPlatform;
        kinPlatform.name = "KinematicPlatform";
        kinPlatform.collider = ColliderComponent{};
        kinPlatform.rigidBody = RigidBodyComponent{};
        kinPlatform.rigidBody->bodyType = BodyType::Kinematic;
        kinPlatform.transform.position = { -4.0f, 1.0f, 0.0f };
        const uint32_t kinId = sim.Add(kinPlatform);

        PhysicsWorld world;
        world.BuildFromScene(sim);
        Physics::SetActiveWorld(&world);
        Check(world.BodyCount() == 4, "PhysicsWorld created all 4 bodies");

        // Simulate 1.5 seconds at 60 Hz
        for (int tick = 0; tick < 90; tick++)
        {
            world.Step(sim, 1.0f / 60.0f);
        }

        const float landedY = sim.Find(boxId)->transform.position.y;
        Check(landedY > 0.4f && landedY < 0.65f, "Dynamic box lands cleanly on static floor");

        const float frozenY = sim.Find(frozenId)->transform.position.y;
        Check(std::abs(frozenY - 3.0f) < 0.02f, "freezePosY prevents falling under gravity");

        // AddImpulse launches dynamic box upward
        Physics::AddImpulse(boxId, Vector3(0.0f, 10.0f, 0.0f));
        world.Step(sim, 1.0f / 60.0f);
        Check(Physics::GetVelocity(boxId).y > 5.0f, "Physics::AddImpulse applies upward velocity");

        // Kinematic MovePosition translates kinematic body smoothly
        Physics::MovePosition(kinId, Vector3(-4.0f, 2.5f, 0.0f));
        world.Step(sim, 1.0f / 60.0f);
        const float kinY = sim.Find(kinId)->transform.position.y;
        Check(std::abs(kinY - 2.5f) < 0.05f, "Kinematic MovePosition moves body to target");

        Physics::SetActiveWorld(nullptr);
    }

    // --- Colliders (Sphere/Capsule), Triggers, Raycast, LayerMasks & Main-Thread Callbacks ---
    {
        struct ContactProbe final : public Component
        {
            using Component::Component;
            int collisionEnters = 0;
            int triggerEnters = 0;
            int triggerExits = 0;
            uint32_t lastOtherId = 0;

            void OnCollisionEnter(ScriptGameObject other) override
            {
                collisionEnters++;
                lastOtherId = other.Id();
            }

            void OnTriggerEnter(ScriptGameObject other) override
            {
                triggerEnters++;
                lastOtherId = other.Id();
            }

            void OnTriggerExit(ScriptGameObject other) override
            {
                triggerExits++;
                lastOtherId = other.Id();
            }
        };

        Scene cbScene;

        // Layer 0: Static floor at y = -0.5 (top face at y = 0.0)
        GameObject floorObj;
        floorObj.name = "CbFloor";
        floorObj.collider = ColliderComponent{};
        floorObj.collider->layer = 0;
        floorObj.transform.position = { 0.0f, -0.5f, 0.0f };
        floorObj.transform.scale = { 20.0f, 1.0f, 20.0f };
        const uint32_t floorId = cbScene.Add(floorObj);

        // Layer 1: Trigger zone floating at y = 2.5 (sphere will pass right through it)
        GameObject triggerObj;
        triggerObj.name = "GoalTrigger";
        triggerObj.collider = ColliderComponent{};
        triggerObj.collider->isTrigger = true;
        triggerObj.collider->layer = 1;
        triggerObj.transform.position = { 0.0f, 2.5f, 0.0f };
        triggerObj.transform.scale = { 4.0f, 1.0f, 4.0f };
        const uint32_t triggerId = cbScene.Add(triggerObj);

        // Layer 2: Static capsule target off to the side for Raycast layerMask test
        GameObject capsuleObj;
        capsuleObj.name = "Layer2Capsule";
        capsuleObj.collider = ColliderComponent{};
        capsuleObj.collider->type = ColliderType::Capsule;
        capsuleObj.collider->radius = 0.5f;
        capsuleObj.collider->height = 2.0f;
        capsuleObj.collider->layer = 2;
        capsuleObj.transform.position = { 8.0f, 1.0f, 0.0f };
        const uint32_t capsuleId = cbScene.Add(capsuleObj);

        // Dynamic sphere starting above the trigger at y = 5.0
        GameObject sphereObj;
        sphereObj.name = "FallingSphere";
        sphereObj.collider = ColliderComponent{};
        sphereObj.collider->type = ColliderType::Sphere;
        sphereObj.collider->radius = 0.5f;
        sphereObj.collider->layer = 0;
        sphereObj.rigidBody = RigidBodyComponent{};
        sphereObj.rigidBody->bodyType = BodyType::Dynamic;
        sphereObj.rigidBody->restitution = 0.0f;
        sphereObj.transform.position = { 0.0f, 5.0f, 0.0f };
        const uint32_t sphereId = cbScene.Add(sphereObj);

        ScriptRunner runner;
        auto probePtr = std::make_unique<ContactProbe>(ScriptGameObject(cbScene, sphereId));
        ContactProbe* probe = probePtr.get();
        runner.Add(std::move(probePtr));
        runner.Step(0.016f); // Awake/Start

        PhysicsWorld world;
        world.BuildFromScene(cbScene);
        Physics::SetActiveWorld(&world);

        // Raycast from above straight down: ignoring triggers should skip triggerId and hit sphereId/floorId
        RaycastHit hit;
        Check(Physics::Raycast({ 0.0f, 4.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, hit, 0xFFFFFFFFu, true),
              "Raycast hits solid floor while ignoring triggers");
        Check(hit.objectId == floorId && std::abs(hit.distance - 4.0f) < 0.05f && hit.normal.y > 0.9f,
              "RaycastHit returns exact floor objectId, distance, and upward normal");

        // Same raycast with ignoreTriggers = false should hit the trigger first at y = 3.0 (distance ~1.0)
        Check(Physics::Raycast({ 0.0f, 4.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, hit, 0xFFFFFFFFu, false),
              "Raycast with ignoreTriggers=false detects trigger volume");
        Check(hit.objectId == triggerId && hit.distance < 1.5f,
              "Raycast hits trigger before floor when ignoreTriggers=false");

        // LayerMask filter: only layer 2 hits the capsule, misses floor
        Check(Physics::Raycast({ 5.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 10.0f, hit, (1u << 2), true),
              "Raycast layerMask hits layer 2 capsule");
        Check(hit.objectId == capsuleId, "Raycast layerMask hit objectId matches Layer2Capsule");
        Check(!Physics::Raycast({ 0.0f, 4.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, hit, (1u << 2), true),
              "Raycast layerMask ignores objects on other layers");

        // Simulate 1.8s: sphere passes through trigger (Enter + Exit) and lands on floor (CollisionEnter)
        for (int tick = 0; tick < 110; tick++)
        {
            world.Step(cbScene, 1.0f / 60.0f, &runner);
        }

        Check(probe->triggerEnters >= 1, "OnTriggerEnter fired on main thread");
        Check(probe->triggerExits >= 1, "OnTriggerExit fired after sphere passed through trigger");
        Check(probe->collisionEnters >= 1, "OnCollisionEnter fired when sphere hit solid floor");
        Check(cbScene.Find(sphereId)->transform.position.y < 0.8f,
              "Dynamic sphere passed through trigger without bouncing and landed on floor");

        // Dynamic topology: Instantiate and Destroy during Play update BodyCount automatically
        const std::size_t beforeCount = world.BodyCount();
        GameObject spawned;
        spawned.name = "RuntimeBox";
        spawned.collider = ColliderComponent{};
        spawned.transform.position = { 20.0f, 2.0f, 0.0f };
        const uint32_t spawnedId = cbScene.Add(spawned);
        world.Step(cbScene, 1.0f / 60.0f, &runner);
        Check(world.BodyCount() == beforeCount + 1, "Dynamic add in Play creates Jolt body");

        cbScene.Remove(spawnedId);
        world.Step(cbScene, 1.0f / 60.0f, &runner);
        Check(world.BodyCount() == beforeCount, "Dynamic remove in Play destroys Jolt body");

        Physics::SetActiveWorld(nullptr);
    }

}
