#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/NavMeshWorld.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("NavMeshTests failed: ") + message);
    }
}

void TestBakeObstaclePathAndBinarySave(const std::filesystem::path& dir) {
    Scene scene;

    // Static walkable floor (24m x 1m x 24m, top surface at y = 0)
    GameObject floorObj;
    floorObj.name = "Floor";
    floorObj.mesh = "builtin:cube";
    floorObj.transform.position = {0.0f, -0.5f, 0.0f};
    floorObj.transform.scale = {24.0f, 1.0f, 24.0f};
    scene.Add(std::move(floorObj));

    // Central wall blocking direct X travel between (-6, 0, 0) and (+6, 0, 0)
    GameObject wallObj;
    wallObj.name = "Wall";
    wallObj.mesh = "builtin:cube";
    wallObj.transform.position = {0.0f, 1.5f, 0.0f};
    wallObj.transform.scale = {1.2f, 3.0f, 12.0f};
    scene.Add(std::move(wallObj));

    // Dynamic obstacle should be ignored during static NavMesh bake
    GameObject dynCrate;
    dynCrate.name = "DynamicCrate";
    dynCrate.mesh = "builtin:cube";
    dynCrate.transform.position = {-3.0f, 0.5f, 0.0f};
    dynCrate.rigidBody = RigidBodyComponent{};
    dynCrate.rigidBody->bodyType = BodyType::Dynamic;
    scene.Add(std::move(dynCrate));

    GameObject surfaceObj;
    surfaceObj.name = "NavSurface";
    surfaceObj.mesh.clear();
    NavMeshSurfaceComponent surf;
    surf.agentRadius = 0.4f;
    surf.agentHeight = 1.8f;
    surf.cellSize = 0.25f;
    surf.cellHeight = 0.2f;
    surfaceObj.navMeshSurface = surf;
    const uint32_t surfaceId = scene.Add(std::move(surfaceObj));

    NavMeshWorld nav;
    Require(nav.BakeFromScene(scene, nullptr, surf), "NavMeshWorld::BakeFromScene succeeds on static floor + wall");
    Require(nav.HasNavMesh() && nav.Stats().polygonCount > 0, "Baked NavMesh contains walkable polygons");
    Require(!nav.DebugEdges().empty(), "Baked NavMesh populates debug wireframe edges");

    const auto sampledStart = nav.SamplePosition({-6.0f, 0.5f, 0.0f}, 2.0f);
    Require(sampledStart.has_value() && std::abs(sampledStart->y) < 0.35f, "SamplePosition snaps to floor surface");

    glm::vec3 hitPos{0.0f};
    Require(nav.Raycast({-6.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, &hitPos),
            "NavMesh Raycast detects blocking central wall");

    std::vector<glm::vec3> path;
    Require(nav.FindPath({-6.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, path), "FindPath computes route around wall");
    Require(path.size() >= 3, "Path around central wall contains detour waypoints");

    float maxAbsZ = 0.0f;
    for (const glm::vec3& wp : path) {
        maxAbsZ = std::max(maxAbsZ, std::abs(wp.z));
    }
    Require(maxAbsZ > 5.0f, "Detour path routes cleanly around the 12m wall");

    // Verify binary .zealnav save and reload
    const std::filesystem::path navFile = dir / "level.zealnav";
    Require(nav.SaveToFile(navFile), "SaveToFile writes binary .zealnav");

    NavMeshWorld reloadedNav;
    Require(reloadedNav.LoadFromFile(navFile), "LoadFromFile restores binary .zealnav");
    Require(reloadedNav.Stats().polygonCount == nav.Stats().polygonCount, "Reloaded NavMesh matches polygon count");

    std::vector<glm::vec3> reloadedPath;
    Require(reloadedNav.FindPath({-6.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, reloadedPath) && reloadedPath.size() >= 3,
            "Reloaded NavMesh finds valid path");

    // Scene JSON serialization and reflection sanity check
    const std::filesystem::path sceneFile = dir / "nav_scene.zealscene";
    scene.Save(sceneFile);
    const Scene loadedScene = Scene::Load(sceneFile);
    const GameObject* loadedSurf = loadedScene.Find(surfaceId);
    Require(loadedSurf && loadedSurf->navMeshSurface && std::abs(loadedSurf->navMeshSurface->agentRadius - 0.4f) < 1e-4f,
            "NavMeshSurfaceComponent JSON roundtrip");

    FieldCaptureVisitor capture;
    NavMeshAgentComponent sampleAgent;
    ReflectComponent(capture, sampleAgent);
    Require(capture.captured.count("speed") > 0 && capture.captured.count("timeChannel") > 0,
            "ComponentReflection exposes NavMeshAgent fields");
}

void TestCrowdAgentsAvoidanceAndTimeChannel() {
    Time::Reset();

    Scene scene;
    GameObject floorObj;
    floorObj.name = "Arena";
    floorObj.mesh = "builtin:cube";
    floorObj.transform.position = {0.0f, -0.5f, 0.0f};
    floorObj.transform.scale = {24.0f, 1.0f, 16.0f};
    scene.Add(std::move(floorObj));

    GameObject agentA;
    agentA.name = "EnemyA";
    agentA.transform.position = {-5.0f, 0.0f, 0.0f};
    NavMeshAgentComponent compA;
    compA.speed = 4.5f;
    compA.acceleration = 14.0f;
    compA.radius = 0.45f;
    compA.stoppingDistance = 0.35f;
    compA.timeChannel = TimeChannels::Enemies;
    agentA.navMeshAgent = compA;
    const uint32_t idA = scene.Add(std::move(agentA));

    GameObject agentB;
    agentB.name = "AllyB";
    agentB.transform.position = {5.0f, 0.0f, 0.0f};
    NavMeshAgentComponent compB;
    compB.speed = 4.5f;
    compB.acceleration = 14.0f;
    compB.radius = 0.45f;
    compB.stoppingDistance = 0.35f;
    compB.timeChannel = TimeChannels::World;
    agentB.navMeshAgent = compB;
    const uint32_t idB = scene.Add(std::move(agentB));

    NavMeshSurfaceComponent surf;
    surf.agentRadius = 0.45f;
    surf.cellSize = 0.25f;

    NavMeshWorld nav;
    Require(nav.BakeFromScene(scene, nullptr, surf), "Bake open arena for crowd test");
    NavMesh::Bind(&nav, &scene);

    // Register agents on the first tick, then assign opposing destinations
    nav.UpdateAgents(scene, 1.0f / 60.0f);
    Require(NavMesh::SetDestination(idA, {5.0f, 0.0f, 0.0f}), "SetDestination for Agent A");
    Require(NavMesh::SetDestination(idB, {-5.0f, 0.0f, 0.0f}), "SetDestination for Agent B");
    Require(NavMesh::HasPath(idA) && NavMesh::HasPath(idB), "Both agents report active path");

    // Freeze Enemies time channel: Agent A must freeze while Agent B moves toward (-5, 0, 0)
    Time::SetChannelScale(TimeChannels::Enemies, 0.0f);
    const glm::vec3 frozenStartA = scene.Find(idA)->transform.position;
    for (int step = 0; step < 60; ++step) {
        nav.UpdateAgents(scene, 1.0f / 30.0f);
    }
    const glm::vec3 afterFreezeA = scene.Find(idA)->transform.position;
    const glm::vec3 afterMoveB = scene.Find(idB)->transform.position;
    Require(glm::length(afterFreezeA - frozenStartA) < 0.05f, "Agent A stays frozen when Enemies TimeChannel is 0");
    Require(afterMoveB.x < 1.0f, "Agent B continues navigating on World TimeChannel while A is frozen");

    // Unfreeze Enemies channel and verify Agent A resumes and reaches its destination
    Time::SetChannelScale(TimeChannels::Enemies, 1.0f);
    for (int step = 0; step < 120; ++step) {
        nav.UpdateAgents(scene, 1.0f / 30.0f);
    }
    const glm::vec3 finalA = scene.Find(idA)->transform.position;
    const glm::vec3 finalB = scene.Find(idB)->transform.position;
    Require(glm::length(glm::vec2(finalA.x - 5.0f, finalA.z)) < 0.75f, "Agent A resumes after unfreeze and reaches destination");
    Require(glm::length(glm::vec2(finalB.x - (-5.0f), finalB.z)) < 0.75f, "Agent B reaches opposing destination");

    // Decorative prop subtree marked includeInNavMesh = false must be excluded from NavMesh bake
    {
        Scene decoScene;
        GameObject decoFloor;
        decoFloor.name = "Floor";
        decoFloor.mesh = "builtin:cube";
        decoFloor.transform.position = {0.0f, -0.5f, 0.0f};
        decoFloor.transform.scale = {16.0f, 1.0f, 16.0f};
        decoScene.Add(std::move(decoFloor));

        GameObject decoRoot;
        decoRoot.name = "DecoRoot";
        decoRoot.mesh.clear();
        decoRoot.includeInNavMesh = false;
        const uint32_t decoRootId = decoScene.Add(std::move(decoRoot));

        GameObject decoWall;
        decoWall.name = "DecoWallChild";
        decoWall.parent = decoRootId;
        decoWall.mesh = "builtin:cube";
        decoWall.transform.position = {0.0f, 1.5f, 0.0f};
        decoWall.transform.scale = {1.0f, 3.0f, 12.0f};
        decoScene.Add(std::move(decoWall));

        NavMeshWorld decoNav;
        Require(decoNav.BakeFromScene(decoScene, nullptr, surf), "Bake scene with excluded decorative subtree");
        Require(!decoNav.Raycast({-4.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}),
                "Excluded decorative child mesh does not obstruct NavMesh");
    }

    NavMesh::Unbind();
    Time::Reset();
}

} // namespace

void RunNavMeshTests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestBakeObstaclePathAndBinarySave(tempRoot / "bake");
    TestCrowdAgentsAvoidanceAndTimeChannel();
}
