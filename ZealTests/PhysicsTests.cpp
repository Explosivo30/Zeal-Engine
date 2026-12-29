#include "Physics.h"
#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/JobSystem.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/ScriptRunner.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <vector>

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

    // Phase 1 (v1.1): Shared Zeal::JobSystem (ParallelFor + nested safety) & Jolt 1 vs N benchmark with batched build
    {
        Zeal::JobSystem::Initialize(0, false);
        Check(Zeal::JobSystem::IsInitialized(), "JobSystem initializes shared worker pool");
        Check(Zeal::JobSystem::TotalConcurrency() >= 1u, "JobSystem reports valid concurrency");

        constexpr std::size_t kWorkItems = 4096;
        std::vector<int> results(kWorkItems, 0);
        Zeal::JobSystem::ParallelFor(kWorkItems, 64, [&](std::size_t idx, std::size_t) {
            results[idx] = static_cast<int>(idx * 3u + 1u);
        });
        for (std::size_t i = 0; i < kWorkItems; ++i) {
            Check(results[i] == static_cast<int>(i * 3u + 1u), "JobSystem::ParallelFor writes every element accurately");
        }

        // Nested ParallelFor must complete without deadlocking
        std::atomic<int> nestedSum{ 0 };
        Zeal::JobSystem::ParallelFor(32, 4, [&](std::size_t outer, std::size_t) {
            Zeal::JobSystem::ParallelFor(16, 4, [&](std::size_t inner, std::size_t) {
                nestedSum.fetch_add(static_cast<int>(outer + inner), std::memory_order_relaxed);
            });
        });
        int expectedSum = 0;
        for (int o = 0; o < 32; ++o) {
            for (int in = 0; in < 16; ++in) expectedSum += (o + in);
        }
        Check(nestedSum.load() == expectedSum, "Nested JobSystem::ParallelFor completes without deadlock");

        // Reproducible Jolt 1 vs N benchmark with batched body creation (400 dynamic boxes + static floor)
        const auto runBench = [](bool singleThreaded, double& outBuildMs, double& outStepMs) {
            Scene benchScene;
            GameObject floor;
            floor.name = "BenchFloor";
            floor.transform.position = { 0.0f, -0.5f, 0.0f };
            floor.transform.scale = { 80.0f, 1.0f, 80.0f };
            floor.collider = ColliderComponent{};
            benchScene.Add(floor);

            for (int y = 0; y < 4; ++y) {
                for (int x = 0; x < 10; ++x) {
                    for (int z = 0; z < 10; ++z) {
                        GameObject box;
                        box.name = "Box";
                        box.transform.position = { (x - 4.5f) * 1.15f, 1.0f + y * 1.15f, (z - 4.5f) * 1.15f };
                        box.rigidBody = RigidBodyComponent{};
                        box.collider = ColliderComponent{};
                        benchScene.Add(box);
                    }
                }
            }

            PhysicsWorld world;
            world.SetSingleThreaded(singleThreaded);
            Check(world.IsSingleThreaded() == singleThreaded, "PhysicsWorld::SetSingleThreaded toggles mode");
            if (singleThreaded) {
                Check(world.GetMaxConcurrency() == 1, "Single-threaded PhysicsWorld reports concurrency 1");
            } else {
                Check(world.GetMaxConcurrency() >= 1, "Multi-threaded PhysicsWorld reports shared JobSystem concurrency");
            }

            const auto t0 = std::chrono::steady_clock::now();
            world.BuildFromScene(benchScene);
            const auto t1 = std::chrono::steady_clock::now();
            Check(world.BodyCount() == 401u, "Batched BuildFromScene creates all 401 bodies");

            for (int step = 0; step < 30; ++step) {
                world.Step(benchScene, 1.0f / 60.0f);
            }
            const auto t2 = std::chrono::steady_clock::now();

            for (const GameObject& obj : benchScene.objects) {
                Check(std::isfinite(obj.transform.position.x) &&
                      std::isfinite(obj.transform.position.y) &&
                      std::isfinite(obj.transform.position.z),
                      "All bodies remain finite after batched 30-step simulation");
            }
            outBuildMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
            outStepMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
        };

        double build1 = 0.0, step1 = 0.0;
        double buildN = 0.0, stepN = 0.0;
        runBench(true, build1, step1);
        runBench(false, buildN, stepN);
        std::cout << "[Bench][Jolt 400 boxes x 30 steps] 1T: build=" << build1 << "ms step=" << step1
                  << "ms | " << Zeal::JobSystem::TotalConcurrency() << "T: build=" << buildN
                  << "ms step=" << stepN << "ms\n";
    }

    // Phase 2 & 3 (v1.1): Joints (Distance, Hinge+Motor, Slider, Breakable Fixed), ShapeCasts, NonAlloc queries & CollisionContact
    {
        // 1) JointComponent JSON round-trip
        Scene jointSerScene;
        GameObject door;
        door.name = "HingeDoor";
        door.joint = JointComponent{};
        door.joint->type = JointType::Hinge;
        door.joint->connectedBodyId = 42;
        door.joint->useLimits = true;
        door.joint->limitMin = -30.0f;
        door.joint->limitMax = 60.0f;
        door.joint->useMotor = true;
        door.joint->motorTargetVelocity = 2.5f;
        door.joint->breakForce = 500.0f;
        const uint32_t doorId = jointSerScene.Add(door);
        const Scene loadedJointScene = Scene::FromJsonString(jointSerScene.ToJsonString());
        const GameObject* loadedDoor = loadedJointScene.Find(doorId);
        Check(loadedDoor && loadedDoor->joint.has_value() &&
              loadedDoor->joint->type == JointType::Hinge &&
              loadedDoor->joint->connectedBodyId == 42u &&
              loadedDoor->joint->useMotor && std::abs(loadedDoor->joint->breakForce - 500.0f) < 0.01f,
              "JointComponent JSON round-trip preserves all fields");

        // 2) Distance pendulum + Hinge motor + Breakable Fixed joint
        Scene jScene;
        GameObject pend;
        pend.name = "Pendulum";
        pend.transform.position = { 3.0f, 5.0f, 0.0f };
        pend.rigidBody = RigidBodyComponent{};
        pend.collider = ColliderComponent{};
        pend.collider->type = ColliderType::Sphere;
        pend.joint = JointComponent{};
        pend.joint->type = JointType::Distance;
        pend.joint->connectedBodyId = 0; // world anchor
        pend.joint->autoConfigureConnectedAnchor = false;
        pend.joint->connectedAnchor = { 0.0f, 5.0f, 0.0f }; // 3m rope
        const uint32_t pendId = jScene.Add(pend);

        GameObject hingeObj;
        hingeObj.name = "MotorHinge";
        hingeObj.transform.position = { 10.0f, 5.0f, 0.0f };
        hingeObj.rigidBody = RigidBodyComponent{};
        hingeObj.rigidBody->useGravity = false;
        hingeObj.collider = ColliderComponent{};
        hingeObj.joint = JointComponent{};
        hingeObj.joint->type = JointType::Hinge;
        hingeObj.joint->connectedBodyId = 0;
        hingeObj.joint->axis = { 0.0f, 1.0f, 0.0f };
        hingeObj.joint->useLimits = true;
        hingeObj.joint->limitMin = -45.0f;
        hingeObj.joint->limitMax = 45.0f;
        hingeObj.joint->useMotor = true;
        hingeObj.joint->motorTargetVelocity = 3.0f;
        hingeObj.joint->motorMaxForce = 50.0f;
        const uint32_t hingeId = jScene.Add(hingeObj);

        GameObject breakObj;
        breakObj.name = "BreakableWeld";
        breakObj.transform.position = { -10.0f, 5.0f, 0.0f };
        breakObj.rigidBody = RigidBodyComponent{};
        breakObj.collider = ColliderComponent{};
        breakObj.joint = JointComponent{};
        breakObj.joint->type = JointType::Fixed;
        breakObj.joint->connectedBodyId = 0;
        breakObj.joint->breakForce = 5.0f; // Weak weld broken by heavy impulse
        const uint32_t breakId = jScene.Add(breakObj);

        struct JointBreakProbe final : Component {
            int breakEvents = 0;
            explicit JointBreakProbe(ScriptGameObject o) : Component(o) {}
            void OnEvent(const char* name, const void* payload) override {
                if (name && std::string(name) == "Physics.JointBreak" && payload != nullptr) {
                    ++breakEvents;
                }
            }
        };
        ScriptRunner jRunner;
        auto jbPtr = std::make_unique<JointBreakProbe>(ScriptGameObject(jScene, breakId));
        JointBreakProbe* jbProbe = jbPtr.get();
        jRunner.Add(std::move(jbPtr));
        jRunner.Step(0.016f);

        PhysicsWorld jWorld;
        jWorld.BuildFromScene(jScene);
        Check(jWorld.JointCount() == 3u, "PhysicsWorld creates all 3 joints");
        jWorld.QueueAddImpulse(breakId, { 0.0f, -80.0f, 0.0f });
        for (int s = 0; s < 45; ++s) {
            jWorld.Step(jScene, 1.0f / 60.0f, &jRunner);
        }
        const glm::vec3 pendPos = jScene.Find(pendId)->transform.position;
        const float ropeLen = glm::length(pendPos - glm::vec3(0.0f, 5.0f, 0.0f));
        Check(std::abs(ropeLen - 3.0f) < 0.15f && pendPos.y < 4.5f,
              "Distance joint swings under gravity while preserving rope length");
        const float hingeYaw = jScene.Find(hingeId)->transform.rotation.y;
        Check(std::abs(hingeYaw) > 10.0f && std::abs(hingeYaw) < 55.0f,
              "Hinge motor rotates body and respects angular limits");
        Check(jbProbe->breakEvents >= 1 && jWorld.JointCount() == 2u,
              "Breakable Fixed joint snaps under impulse and fires Physics.JointBreak event");

        // 3) ShapeCasts, RaycastAllNonAlloc, OverlapSphereNonAlloc, OverlapBoxNonAlloc & CollisionContact
        Scene qScene;
        GameObject qFloor;
        qFloor.name = "QFloor";
        qFloor.transform.position = { 0.0f, -0.5f, 0.0f };
        qFloor.transform.scale = { 40.0f, 1.0f, 40.0f };
        qFloor.collider = ColliderComponent{};
        const uint32_t qFloorId = qScene.Add(qFloor);

        uint32_t rowIds[3]{};
        for (int i = 0; i < 3; ++i) {
            GameObject b;
            b.name = "RowBox" + std::to_string(i);
            b.transform.position = { 0.0f, 2.0f, -3.0f - i * 3.0f };
            b.collider = ColliderComponent{};
            b.collider->layer = 1;
            rowIds[i] = qScene.Add(b);
        }

        GameObject dropBall;
        dropBall.name = "ContactBall";
        dropBall.transform.position = { 8.0f, 1.8f, 0.0f };
        dropBall.rigidBody = RigidBodyComponent{};
        dropBall.collider = ColliderComponent{};
        dropBall.collider->type = ColliderType::Sphere;
        dropBall.collider->radius = 0.5f;
        const uint32_t ballId = qScene.Add(dropBall);

        struct FullContactProbe final : Component {
            bool capturedContact = false;
            CollisionContact contact{};
            explicit FullContactProbe(ScriptGameObject o) : Component(o) {}
            void OnCollisionEnter(ScriptGameObject) override {
                CollisionContact c{};
                if (Physics::GetCurrentCollision(c) && !capturedContact) {
                    capturedContact = true;
                    contact = c;
                }
            }
        };
        ScriptRunner qRunner;
        auto cpPtr = std::make_unique<FullContactProbe>(ScriptGameObject(qScene, ballId));
        FullContactProbe* cpProbe = cpPtr.get();
        qRunner.Add(std::move(cpPtr));
        qRunner.Step(0.016f);

        PhysicsWorld qWorld;
        qWorld.BuildFromScene(qScene);
        Physics::SetActiveWorld(&qWorld);

        RaycastHit allHits[4]{};
        const std::size_t hitCount = Physics::RaycastAllNonAlloc(
            { 0.0f, 2.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 20.0f, allHits, 4, (1u << 1), true);
        Check(hitCount == 3u && allHits[0].objectId == rowIds[0] &&
              allHits[1].objectId == rowIds[1] && allHits[2].objectId == rowIds[2] &&
              allHits[0].distance < allHits[1].distance && allHits[1].distance < allHits[2].distance,
              "RaycastAllNonAlloc returns all 3 boxes sorted by distance");

        RaycastHit sHit{};
        Check(Physics::SphereCast({ 0.0f, 2.0f, 0.0f }, 0.4f, { 0.0f, 0.0f, -1.0f }, 10.0f, sHit, (1u << 1), true) &&
              sHit.objectId == rowIds[0] && sHit.distance > 1.8f && sHit.distance < 2.3f,
              "SphereCast hits first box at expected radius-offset distance");

        RaycastHit cHit{};
        Check(Physics::CapsuleCast({ 0.0f, 1.7f, 0.0f }, { 0.0f, 2.3f, 0.0f }, 0.3f,
                                   { 0.0f, 0.0f, -1.0f }, 10.0f, cHit, (1u << 1), true) &&
              cHit.objectId == rowIds[0],
              "CapsuleCast hits first box");

        RaycastHit bHit{};
        Check(Physics::BoxCast({ 0.0f, 2.0f, 0.0f }, { 0.3f, 0.3f, 0.3f }, Quaternion{},
                               { 0.0f, 0.0f, -1.0f }, 10.0f, bHit, (1u << 1), true) &&
              bHit.objectId == rowIds[0],
              "BoxCast hits first box");

        uint32_t overlapIds[8]{};
        const std::size_t ovSphere = Physics::OverlapSphereNonAlloc(
            { 0.0f, 2.0f, -4.5f }, 2.2f, overlapIds, 8, (1u << 1), true);
        Check(ovSphere == 2u, "OverlapSphereNonAlloc finds the 2 nearest boxes on layer 1");

        const std::size_t ovBox = Physics::OverlapBoxNonAlloc(
            { 0.0f, 2.0f, -6.0f }, { 1.0f, 1.0f, 4.0f }, Quaternion{}, overlapIds, 8, (1u << 1), true);
        Check(ovBox == 3u, "OverlapBoxNonAlloc finds all 3 boxes inside volume");

        for (int s = 0; s < 60; ++s) {
            qWorld.Step(qScene, 1.0f / 60.0f, &qRunner);
        }
        Check(cpProbe->capturedContact &&
              cpProbe->contact.otherObjectId == qFloorId &&
              cpProbe->contact.normal.y > 0.85f &&
              cpProbe->contact.impulse > 0.5f &&
              std::abs(cpProbe->contact.point.y) < 0.25f,
              "Physics::GetCurrentCollision provides exact contact point, upward normal and positive impulse");

        Physics::SetActiveWorld(nullptr);
    }

    // -------------------------------------------------------------------------
    // CharacterController (JPH::CharacterVirtual) Parkour & Movement Suite
    // -------------------------------------------------------------------------
    {
        Scene ccScene;

        GameObject floor;
        floor.name = "CC_Floor";
        floor.transform.position = { 0.0f, -0.5f, 0.0f };
        floor.transform.scale = { 80.0f, 1.0f, 80.0f };
        floor.collider = ColliderComponent{};
        ccScene.Add(floor);

        // Vertical wall at z = -4.0 (thickness 1.0, front face at z = -3.5)
        GameObject ccWall;
        ccWall.name = "CC_Wall";
        ccWall.transform.position = { 0.0f, 2.0f, -4.0f };
        ccWall.transform.scale = { 12.0f, 4.0f, 1.0f };
        ccWall.collider = ColliderComponent{};
        const uint32_t wallId = ccScene.Add(ccWall);

        // Low ceiling at x = 8..12, bottom face at y = 1.35 (blocks standing 1.80m, allows crouched 0.95m)
        GameObject lowCeiling;
        lowCeiling.name = "CC_LowCeiling";
        lowCeiling.transform.position = { 10.0f, 1.85f, 0.0f };
        lowCeiling.transform.scale = { 4.0f, 1.0f, 4.0f };
        lowCeiling.collider = ColliderComponent{};
        ccScene.Add(lowCeiling);

        // Climbable step box at x = -4.0, top at y = 0.28 (< stepOffset 0.40)
        GameObject stepBox;
        stepBox.name = "CC_Step";
        stepBox.transform.position = { -5.0f, 0.14f, 0.0f };
        stepBox.transform.scale = { 4.0f, 0.28f, 4.0f };
        stepBox.collider = ColliderComponent{};
        ccScene.Add(stepBox);

        // Parkour ledge box at x = 0, z = 6.0 (front face at z = 5.0, top at y = 1.40)
        GameObject ledgeBox;
        ledgeBox.name = "CC_Ledge";
        ledgeBox.transform.position = { 0.0f, 0.70f, 6.0f };
        ledgeBox.transform.scale = { 4.0f, 1.40f, 2.0f };
        ledgeBox.collider = ColliderComponent{};
        const uint32_t ledgeId = ccScene.Add(ledgeBox);

        // Moving kinematic platform at x = 20, y = 0.25 (top at y = 0.50)
        GameObject platform;
        platform.name = "CC_MovingPlatform";
        platform.transform.position = { 20.0f, 0.25f, 0.0f };
        platform.transform.scale = { 4.0f, 0.50f, 4.0f };
        platform.collider = ColliderComponent{};
        platform.rigidBody = RigidBodyComponent{};
        platform.rigidBody->bodyType = BodyType::Kinematic;
        const uint32_t platformId = ccScene.Add(platform);

        // CharacterController actor starting slightly above the floor
        GameObject hero;
        hero.name = "Hero";
        hero.mesh.clear();
        hero.transform.position = { 0.0f, 0.5f, 0.0f };
        hero.characterController = CharacterControllerComponent{};
        hero.characterController->radius = 0.35f;
        hero.characterController->height = 1.80f;
        hero.characterController->minHeight = 0.90f;
        hero.characterController->stepOffset = 0.40f;
        hero.characterController->slopeLimit = 50.0f;
        const uint32_t heroId = ccScene.Add(hero);

        // Serialization + Reflection round-trip check
        {
            const std::filesystem::path ccScenePath = tempRoot / "cc_roundtrip.scene.json";
            ccScene.Save(ccScenePath);
            const Scene reloaded = Scene::Load(ccScenePath);
            const GameObject* reloadedHero = reloaded.Find(heroId);
            Check(reloadedHero != nullptr && reloadedHero->characterController.has_value() &&
                  std::abs(reloadedHero->characterController->height - 1.80f) < 1e-4f &&
                  std::abs(reloadedHero->characterController->stepOffset - 0.40f) < 1e-4f,
                  "CharacterControllerComponent serializes and deserializes cleanly");

            CharacterControllerComponent copyCc = *reloadedHero->characterController;
            FieldCaptureVisitor cap;
            ReflectComponent(cap, copyCc);
            Check(cap.captured.find("height") != cap.captured.end() &&
                  cap.captured.find("stepOffset") != cap.captured.end(),
                  "CharacterControllerComponent reflection captures fields");
        }

        PhysicsWorld ccWorld;
        ccWorld.BindScene(&ccScene);
        ccWorld.BuildFromScene(ccScene, tempRoot);
        Physics::SetActiveWorld(&ccWorld);
        Check(ccWorld.CharacterCount() == 1u && CharacterController::Has(heroId),
              "CharacterController registered in PhysicsWorld");

        // 1. Gravity & Grounding
        for (int i = 0; i < 60; ++i) {
            ccWorld.Step(ccScene, 1.0f / 60.0f);
        }
        Check(CharacterController::IsGrounded(heroId), "CharacterController lands and is grounded");
        Check(CharacterController::GetGroundNormal(heroId).y > 0.99f, "CharacterController ground normal points up");
        Check(std::abs(ccScene.Find(heroId)->transform.position.y) < 0.05f, "CharacterController rests at y=0");

        // 2. MoveAndSlide diagonally into vertical wall -> slides along X, detects wall normal (+Z)
        for (int i = 0; i < 90; ++i) {
            CharacterController::MoveAndSlide(heroId, { 3.0f, 0.0f, -6.0f }, 1.0f / 60.0f);
            ccWorld.Step(ccScene, 1.0f / 60.0f);
        }
        const CharacterState wallState = CharacterController::GetState(heroId);
        Check(wallState.isOnWall && wallState.wallObjectId == wallId && wallState.wallNormal.z > 0.9f,
              "CharacterController detects wall contact and outward wall normal");
        Check(wallState.position.z > -3.5f && wallState.position.x > 1.5f,
              "CharacterController slides along wall without tunneling");

        // 3. Stair stepping (walk onto 0.28m step box)
        CharacterController::Teleport(heroId, { -2.2f, 0.02f, 0.0f });
        for (int i = 0; i < 60; ++i) {
            CharacterController::MoveAndSlide(heroId, { -3.5f, 0.0f, 0.0f }, 1.0f / 60.0f);
            ccWorld.Step(ccScene, 1.0f / 60.0f);
        }
        const CharacterState stepState = CharacterController::GetState(heroId);
        Check(stepState.isGrounded && stepState.position.y >= 0.24f && stepState.position.x < -3.2f,
              "CharacterController automatically climbs stairs within stepOffset");

        // 4. Dynamic crouch / headroom clearance & ceiling contact under low ceiling (y = 1.35m)
        CharacterController::Teleport(heroId, { 7.0f, 0.02f, 0.0f });
        Check(CharacterController::SetHeight(heroId, 0.95f, true), "CharacterController shrinks to crouch height");
        Check(std::abs(CharacterController::GetHeight(heroId) - 0.95f) < 1e-3f, "GetHeight reflects crouched height");
        for (int i = 0; i < 60; ++i) {
            CharacterController::MoveAndSlide(heroId, { 3.2f, 0.0f, 0.0f }, 1.0f / 60.0f);
            ccWorld.Step(ccScene, 1.0f / 60.0f);
        }
        Check(!CharacterController::CanStandUp(heroId, 1.80f), "CanStandUp returns false under low ceiling");
        Check(!CharacterController::SetHeight(heroId, 1.80f, true), "SetHeight blocks standing up under low ceiling");
        Check(std::abs(CharacterController::GetHeight(heroId) - 0.95f) < 1e-3f, "Height stays crouched when blocked");

        // Jump upward under low ceiling -> detects ceiling contact
        bool hitCeiling = false;
        Vector3 ceilingNorm{};
        for (int i = 0; i < 20; ++i) {
            CharacterController::MoveAndSlide(heroId, { 0.0f, 5.0f, 0.0f }, 1.0f / 60.0f);
            ccWorld.Step(ccScene, 1.0f / 60.0f);
            if (CharacterController::IsOnCeiling(heroId)) {
                hitCeiling = true;
                ceilingNorm = CharacterController::GetCeilingNormal(heroId);
                break;
            }
        }
        Check(hitCeiling && ceilingNorm.y < -0.8f, "CharacterController detects ceiling contact and downward normal");

        // Move back out into open space -> standing up succeeds
        CharacterController::Teleport(heroId, { 0.0f, 0.02f, 0.0f });
        Check(CharacterController::CanStandUp(heroId, 1.80f), "CanStandUp returns true in open space");
        Check(CharacterController::SetHeight(heroId, 1.80f, true), "SetHeight restores full standing height");
        Check(std::abs(CharacterController::GetHeight(heroId) - 1.80f) < 1e-3f, "GetHeight reflects restored height");

        // 5. Parkour ledge detection against 1.40m box at z = 5.0
        CharacterController::Teleport(heroId, { 0.0f, 0.02f, 4.3f });
        CharacterLedgeInfo ledge{};
        Check(CharacterController::DetectLedge(heroId, { 0.0f, 0.0f, 1.0f }, 1.2f, 0.6f, 2.0f, ledge),
              "DetectLedge finds climbable parkour ledge");
        Check(ledge.detected && ledge.wallObjectId == ledgeId &&
              std::abs(ledge.ledgeHeight - 1.40f) < 0.10f &&
              ledge.topNormal.y > 0.95f && ledge.wallNormal.z < -0.9f,
              "DetectLedge returns accurate ledge height, wall normal, and top normal");

        // 6. Moving kinematic platform support
        CharacterController::Teleport(heroId, { 20.0f, 0.55f, 0.0f });
        CharacterController::SetVelocity(heroId, { 0.0f, 0.0f, 0.0f });
        for (int i = 0; i < 20; ++i) {
            ccWorld.Step(ccScene, 1.0f / 60.0f);
        }
        Check(CharacterController::IsGrounded(heroId), "CharacterController grounded on moving platform");
        const float startX = CharacterController::GetState(heroId).position.x;
        float platX = 20.0f;
        const float dt = 1.0f / 60.0f;
        for (int i = 0; i < 45; ++i) {
            platX += 4.0f * dt;
            Physics::MovePosition(platformId, { platX, 0.25f, 0.0f });
            ccWorld.Step(ccScene, dt);
        }
        const CharacterState rideState = CharacterController::GetState(heroId);
        Check(rideState.isGrounded && rideState.position.x > startX + 2.0f && rideState.groundVelocity.x > 2.5f,
              "CharacterController rides moving kinematic platform automatically");

        Physics::SetActiveWorld(nullptr);
    }

}
