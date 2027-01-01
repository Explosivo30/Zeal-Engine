#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Csg.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/Scene.h"

#include "CollabClient.h"
#include "CollabCommand.h"
#include "CollabServer.h"
#include "EditCommand.h"
#include "Physics.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

void CsgRequire(bool cond, const char* msg) {
    if (!cond) {
        throw std::runtime_error(std::string("CsgTests failed: ") + msg);
    }
}

void CsgRequire(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("CsgTests failed: " + msg);
    }
}

CsgBrush MakeBoxBrush(uint64_t id, const std::string& name, CsgOperation op,
                      const glm::vec3& pos, const glm::vec3& size) {
    CsgBrush b;
    b.brushId = id;
    b.name = name;
    b.op = op;
    b.shape = CsgShape::Box;
    b.localTransform.position = pos;
    b.localTransform.rotation = glm::vec3(0.0f);
    b.localTransform.scale = glm::vec3(1.0f);
    b.size = size;
    return b;
}

bool RayHitsBuild(const CsgBuildResult& build, const glm::vec3& origin, const glm::vec3& dir,
                  CsgTriangleOrigin* outOrigin = nullptr, float* outT = nullptr) {
    float t = 0.0f;
    CsgTriangleOrigin orig{};
    glm::vec3 n{}, p{};
    if (!RaycastCsgBuild(build, glm::mat4(1.0f), origin, glm::normalize(dir), t, orig, n, p)) {
        return false;
    }
    if (outOrigin) *outOrigin = orig;
    if (outT) *outT = t;
    return true;
}

void PumpCollab(CollabServer& server, Scene& hostScene,
                CollabClient* c1, Scene* s1,
                CollabClient* c2, Scene* s2,
                int iterations = 25, int sleepMs = 5) {
    double now = 1.0;
    for (int i = 0; i < iterations; ++i) {
        bool sceneModified = false;
        std::vector<std::string> logs;
        server.Poll(hostScene, true, now, sceneModified, logs);
        auto pumpClient = [&](CollabClient* c, Scene* s) {
            if (!c || !s) return;
            std::vector<CollabMessage> msgs;
            std::vector<std::string> cLogs;
            c->Poll(now, msgs, cLogs);
            for (const auto& m : msgs) {
                ApplyCollabMessage(*s, m);
            }
            for (const auto& cm : c->DrainCsgCommits()) {
                s->Upsert(cm.object);
            }
            for (const auto& sd : c->DrainSceneSettingsDeltas()) {
                s->lighting = sd.lighting;
                s->dayNight = sd.dayNight;
            }
        };
        pumpClient(c1, s1);
        pumpClient(c2, s2);
        now += 0.01;
        std::this_thread::sleep_for(std::chrono::milliseconds(sleepMs));
    }
}

void TestCsgSerializationAndBackwardsCompat(const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir);
    Scene scene;
    GameObject grp;
    grp.name = "Sala Norte";
    grp.csgGroup = CsgGroupComponent{};
    grp.csgGroup->version = 4;
    const uint64_t wallId = grp.csgGroup->AllocateBrushId(1);
    const uint64_t doorId = grp.csgGroup->AllocateBrushId(1);
    auto wall = MakeBoxBrush(wallId, "Pared Norte", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {6.0f, 3.0f, 0.30f});
    auto door = MakeBoxBrush(doorId, "Puerta", CsgOperation::Subtract, {0.0f, 1.1f, 0.15f}, {1.2f, 2.2f, 0.30f});
    door.depthMode = CsgCutDepthMode::Through;
    door.targetBrushId = wallId;
    door.targetFaceIndex = 4; // +Z face
    grp.csgGroup->operations.push_back(wall);
    grp.csgGroup->operations.push_back(door);
    const uint32_t gid = scene.Add(grp);

    const auto path = dir / "csg_group.zealscene";
    scene.Save(path);
    const Scene loaded = Scene::Load(path);
    const GameObject* lGrp = loaded.Find(gid);
    CsgRequire(lGrp && lGrp->csgGroup.has_value(), "CSG group loaded from .zealscene");
    CsgRequire(lGrp->csgGroup->version == 4, "CSG group version preserved");
    CsgRequire(lGrp->csgGroup->operations.size() == 2, "CSG group operation count preserved");
    CsgRequire(lGrp->csgGroup->operations[0].brushId == wallId && lGrp->csgGroup->operations[1].brushId == doorId,
               "CSG brush IDs and order preserved");
    CsgRequire(lGrp->csgGroup->operations[1].targetBrushId == wallId &&
               lGrp->csgGroup->operations[1].targetFaceIndex == 4,
               "CSG Through cut target reference preserved");

    // Legacy scene without CSG field
    Scene legacy;
    GameObject cube;
    cube.name = "LegacyCube";
    legacy.Add(cube);
    const auto legacyPath = dir / "legacy_no_csg.zealscene";
    legacy.Save(legacyPath);
    const Scene loadedLegacy = Scene::Load(legacyPath);
    CsgRequire(loadedLegacy.objects.size() == 1 && !loadedLegacy.objects.front().csgGroup.has_value(),
               "Legacy scene without CSG loads cleanly");
}

void TestCsgGeometryThroughManualOrderAndDeterminism() {
    CsgGroupComponent group;
    const uint64_t wallId = group.AllocateBrushId(1);
    const uint64_t doorId = group.AllocateBrushId(1);
    auto wall = MakeBoxBrush(wallId, "Pared", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {6.0f, 3.0f, 0.30f});
    auto door = MakeBoxBrush(doorId, "Puerta", CsgOperation::Subtract, {0.0f, 1.1f, 0.15f}, {1.2f, 2.2f, 0.30f});
    door.depthMode = CsgCutDepthMode::Through;
    door.targetBrushId = wallId;
    door.targetFaceIndex = 4; // +Z face
    group.operations = {wall, door};

    const CsgBuildResult b1 = EvaluateCsgGroup(group);
    const CsgBuildResult b2 = EvaluateCsgGroup(group);
    CsgRequire(!b1.mesh.vertices.empty() && !b1.mesh.indices.empty(), "CSG mesh non-empty");
    CsgRequire(b1.mesh.vertices.size() == b2.mesh.vertices.size() &&
               b1.mesh.indices.size() == b2.mesh.indices.size(),
               "CSG evaluation is deterministic");
    CsgRequire(b1.triangleOrigins.size() == b1.mesh.indices.size() / 3, "Origin per triangle matches");

    // Ray through doorway center (x=0, y=1.1) must NOT hit
    CsgRequire(!RayHitsBuild(b1, {0.0f, 1.1f, 2.0f}, {0.0f, 0.0f, -1.0f}),
               "Through doorway is open on 0.30m wall");

    // Ray at wall side (x=-2.0, y=1.5) must hit Wall brush
    CsgTriangleOrigin wallHit{};
    CsgRequire(RayHitsBuild(b1, {-2.0f, 1.5f, 2.0f}, {0.0f, 0.0f, -1.0f}, &wallHit),
               "Wall side blocks ray");
    CsgRequire(wallHit.brushId == wallId && !wallHit.isCutCap, "Wall side provenance matches Wall");

    // Ray inside doorway grazing the jamb (+X side of door at x=+0.6) hits cut cap from doorId
    CsgTriangleOrigin jambHit{};
    CsgRequire(RayHitsBuild(b1, {0.0f, 1.1f, 0.0f}, {1.0f, 0.0f, 0.0f}, &jambHit),
               "Doorway jamb hit from inside opening");
    CsgRequire(jambHit.brushId == doorId && jambHit.isCutCap, "Doorway jamb provenance matches Subtract door");

    // Widen wall from 0.30m to 0.40m -> Through doorway MUST stay open!
    group.operations[0].size.z = 0.40f;
    const CsgBuildResult bThick = EvaluateCsgGroup(group);
    CsgRequire(!RayHitsBuild(bThick, {0.0f, 1.1f, 2.0f}, {0.0f, 0.0f, -1.0f}),
               "Through doorway stays open when wall thickens to 0.40m");

    // Manual depth 0.15m on 0.40m wall -> leaves 0.25m solid backing!
    group.operations[1].depthMode = CsgCutDepthMode::Manual;
    group.operations[1].manualDepth = 0.15f;
    const CsgBuildResult bManual = EvaluateCsgGroup(group);
    CsgTriangleOrigin backHit{};
    float backT = 0.0f;
    CsgRequire(RayHitsBuild(bManual, {0.0f, 1.1f, 2.0f}, {0.0f, 0.0f, -1.0f}, &backHit, &backT),
               "Manual 0.15m cut on 0.40m wall leaves solid backing");
    // Entry face is at z=+0.20, recess bottom is at z=+0.05 -> t from z=2.0 should be ~1.95m
    CsgRequire(std::abs(backT - 1.95f) < 0.03f, "Manual cut recess depth matches 0.15m");
    CsgRequire(bManual.resolvedDepths.count(doorId) && std::abs(bManual.resolvedDepths.at(doorId) - 0.40f) < 0.01f,
               "Resolved wall thickness reported as 0.40m");

    // Hierarchy order test: [Wall, DoorCut (Through), Pillar] vs [Wall, Pillar, DoorCut (Through)]
    group.operations[1].depthMode = CsgCutDepthMode::Through;
    const uint64_t pillarId = group.AllocateBrushId(1);
    auto pillar = MakeBoxBrush(pillarId, "Pilar", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {0.30f, 3.0f, 0.40f});
    group.operations = {group.operations[0], group.operations[1], pillar};
    const CsgBuildResult bPillarAfter = EvaluateCsgGroup(group);
    CsgRequire(RayHitsBuild(bPillarAfter, {0.0f, 1.1f, 2.0f}, {0.0f, 0.0f, -1.0f}),
               "Pillar AFTER DoorCut blocks center of doorway (two passages)");

    // Reorder Pillar ABOVE DoorCut -> DoorCut carves away the pillar!
    group.operations = {group.operations[0], pillar, group.operations[1]};
    const CsgBuildResult bPillarBefore = EvaluateCsgGroup(group);
    CsgRequire(!RayHitsBuild(bPillarBefore, {0.0f, 1.1f, 2.0f}, {0.0f, 0.0f, -1.0f}),
               "Pillar BEFORE DoorCut is carved away leaving one wide passage");

    // Warning tests: OrderedBeforeTarget & MissingTarget
    CsgGroupComponent warnGroup;
    warnGroup.operations = {group.operations[2], group.operations[0]}; // DoorCut before Wall
    const CsgBuildResult bOrdWarn = EvaluateCsgGroup(warnGroup);
    CsgRequire(bOrdWarn.warnings.count(doorId) &&
               bOrdWarn.warnings.at(doorId) == CsgBrushWarning::OrderedBeforeTarget,
               "OrderedBeforeTarget warning reported");
    CsgRequire(RayHitsBuild(bOrdWarn, {0.0f, 1.1f, 2.0f}, {0.0f, 0.0f, -1.0f}),
               "Cut ordered before target wall leaves wall intact");

    warnGroup.operations.pop_back(); // remove wall
    const CsgBuildResult bMissWarn = EvaluateCsgGroup(warnGroup);
    CsgRequire(bMissWarn.warnings.count(doorId) &&
               bMissWarn.warnings.at(doorId) == CsgBrushWarning::MissingTarget,
               "MissingTarget warning reported");
}

void TestCsgPhysicsAndFpsDoorwayTraversal(const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir / "Assets");
    AssetManager assets(dir);

    auto buildTwoRoomScene = [&](float doorX) -> Scene {
        Scene s;
        // Floor
        GameObject floorObj;
        floorObj.name = "Floor";
        floorObj.mesh = "builtin:cube";
        floorObj.transform.position = {0.0f, -0.5f, 0.0f};
        floorObj.transform.scale = {12.0f, 1.0f, 12.0f};
        floorObj.collider = ColliderComponent{};
        floorObj.collider->type = ColliderType::Box;
        s.Add(floorObj);

        // Dividing wall CSG group between Room A (z < 0) and Room B (z > 0)
        GameObject grp;
        grp.name = "DividingWall";
        grp.csgGroup = CsgGroupComponent{};
        const uint64_t wallId = grp.csgGroup->AllocateBrushId(1);
        const uint64_t doorId = grp.csgGroup->AllocateBrushId(1);
        auto wall = MakeBoxBrush(wallId, "Wall", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {8.0f, 3.0f, 0.30f});
        auto door = MakeBoxBrush(doorId, "Door", CsgOperation::Subtract, {doorX, 1.15f, 0.15f}, {1.6f, 2.3f, 0.30f});
        door.depthMode = CsgCutDepthMode::Through;
        door.targetBrushId = wallId;
        door.targetFaceIndex = 4;
        grp.csgGroup->operations = {wall, door};
        s.Add(grp);

        // FPS Player
        GameObject player;
        player.name = "Player";
        player.transform.position = {doorX, 1.0f, -2.0f};
        player.player = PlayerComponent{};
        player.player->enabled = true;
        s.Add(player);

        RebuildSceneCsgMeshes(s, assets);
        return s;
    };

    // Pass 1: doorway at x = 0.0
    {
        Scene s = buildTwoRoomScene(0.0f);
        PhysicsWorld pw;
        pw.SetAssetManager(&assets);
        pw.BuildFromScene(s);
        RaycastHit hit{};
        CsgRequire(!pw.Raycast({0.0f, 1.1f, -2.0f}, {0.0f, 0.0f, 1.0f}, 4.0f, hit),
                   "PhysicsWorld raycast passes through doorway at x=0");
        CsgRequire(pw.Raycast({2.2f, 1.1f, -2.0f}, {0.0f, 0.0f, 1.0f}, 4.0f, hit),
                   "PhysicsWorld raycast blocked by wall at x=2.2");

        // FPS PlayerController walks through doorway at x=0 in BOTH directions
        uint32_t playerId = 0;
        for (const auto& o : s.objects) if (o.player) playerId = o.id;
        PlayerController pc(s, assets.Root(), playerId, nullptr, &assets);
        CsgRequire(!pc.TraceStatic({0.0f, 1.1f, -2.0f}, {0.0f, 1.1f, 2.0f}).has_value(),
                   "FPS PlayerController TraceStatic passes through doorway at x=0");
        CsgRequire(pc.TraceStatic({2.2f, 1.1f, -2.0f}, {2.2f, 1.1f, 2.0f}).has_value(),
                   "FPS PlayerController TraceStatic blocked by wall at x=2.2");
        PlayerInput fwd{};
        fwd.yaw = 90.0f; // +Z direction (cos=0, sin=1)
        fwd.move = {0.0f, 1.0f};
        for (int i = 0; i < 150; ++i) pc.Update(1.0f / 60.0f, fwd);
        CsgRequire(pc.Eye().z > 1.0f, "FPS controller walked from z=-2 through doorway to z>+1");

        PlayerInput back{};
        back.yaw = 90.0f;
        back.move = {0.0f, -1.0f};
        for (int i = 0; i < 200; ++i) pc.Update(1.0f / 60.0f, back);
        CsgRequire(pc.Eye().z < -1.0f, "FPS controller walked back through doorway to z<-1");
    }

    // Pass 2: move doorway to x = +2.0 -> x=+2.0 is passable, OLD doorway at x=0.0 is now SOLID!
    {
        Scene s = buildTwoRoomScene(2.0f);
        PhysicsWorld pw;
        pw.SetAssetManager(&assets);
        pw.BuildFromScene(s);
        RaycastHit hit{};
        CsgRequire(!pw.Raycast({2.0f, 1.1f, -2.0f}, {0.0f, 0.0f, 1.0f}, 4.0f, hit),
                   "PhysicsWorld raycast passes through moved doorway at x=+2.0");
        CsgRequire(pw.Raycast({0.0f, 1.1f, -2.0f}, {0.0f, 0.0f, 1.0f}, 4.0f, hit),
                   "Old doorway at x=0.0 is now closed and blocks raycast");

        // Place FPS player at OLD doorway x=0.0 and push forward -> MUST be blocked before z=0!
        uint32_t playerId = 0;
        for (auto& o : s.objects) {
            if (o.player) {
                o.transform.position = {0.0f, 1.0f, -2.0f};
                playerId = o.id;
            }
        }
        PlayerController pcBlocked(s, assets.Root(), playerId, nullptr, &assets);
        CsgRequire(pcBlocked.TraceStatic({0.0f, 1.1f, -2.0f}, {0.0f, 1.1f, 2.0f}).has_value(),
                   "FPS PlayerController TraceStatic blocked by closed old doorway at x=0.0");
        CsgRequire(!pcBlocked.TraceStatic({2.0f, 1.1f, -2.0f}, {2.0f, 1.1f, 2.0f}).has_value(),
                   "FPS PlayerController TraceStatic passes through moved doorway at x=+2.0");
        PlayerInput fwd{};
        fwd.yaw = 90.0f;
        fwd.move = {0.0f, 1.0f};
        for (int i = 0; i < 150; ++i) pcBlocked.Update(1.0f / 60.0f, fwd);
        CsgRequire(pcBlocked.Eye().z < -0.1f, "FPS controller is blocked by closed old doorway at x=0.0");
    }
}

void TestCsgCollabTwoRoomsLocksAndSafeUndo() {
    Scene hostScene;
    hostScene.SetIdNamespace(1);

    GameObject g1;
    g1.name = "Room A";
    g1.csgGroup = CsgGroupComponent{};
    const uint64_t g1WallId = g1.csgGroup->AllocateBrushId(1);
    g1.csgGroup->operations.push_back(
        MakeBoxBrush(g1WallId, "Wall A", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {4.0f, 3.0f, 0.30f}));
    const uint32_t g1Id = hostScene.Add(g1);

    GameObject g2;
    g2.name = "Room B";
    g2.csgGroup = CsgGroupComponent{};
    const uint64_t g2WallId = g2.csgGroup->AllocateBrushId(1);
    g2.csgGroup->operations.push_back(
        MakeBoxBrush(g2WallId, "Wall B", CsgOperation::Add, {6.0f, 1.5f, 0.0f}, {4.0f, 3.0f, 0.30f}));
    const uint32_t g2Id = hostScene.Add(g2);

    CollabServer server;
    std::string err;
    CsgRequire(server.Start(0, "Host", err), "CollabServer start: " + err);
    const uint16_t port = server.Port();

    CollabClient clientA, clientB;
    Scene sceneA, sceneB;
    CsgRequire(clientA.Connect("127.0.0.1", port, "PeerA", false), "ClientA connect");
    CsgRequire(clientB.Connect("127.0.0.1", port, "PeerB", false), "ClientB connect");
    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 40, 5);

    CsgRequire(clientA.ServerProtocolVersion() == kCollabProtocolVersion &&
               (clientA.ServerCapabilities() & CollabCap_CsgGroups) != 0,
               "Protocol v2 + CSG capability negotiated");
    CsgRequire(sceneA.Find(g1Id) && sceneB.Find(g2Id), "Both clients received initial CSG groups");

    // 1. Parallel edits on DIFFERENT groups succeed
    clientA.SendCsgGroupLockRequest(g1Id, false);
    clientB.SendCsgGroupLockRequest(g2Id, false);
    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 25, 5);

    auto resA = clientA.DrainCsgLockResults();
    auto resB = clientB.DrainCsgLockResults();
    CsgRequire(!resA.empty() && resA.back().granted, "PeerA granted lock on Room A");
    CsgRequire(!resB.empty() && resB.back().granted, "PeerB granted lock on Room B");

    // PeerB tries to lock Room A while PeerA holds it -> MUST be denied!
    clientB.SendCsgGroupLockRequest(g1Id, false);
    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 20, 5);
    auto denyB = clientB.DrainCsgLockResults();
    CsgRequire(!denyB.empty() && !denyB.back().granted && denyB.back().ownerName == "PeerA",
               "PeerB lock on Room A denied while PeerA holds it");

    // PeerA widens Room A wall 4m -> 6m (v1 -> v2) and releases lock
    GameObject propA = *sceneA.Find(g1Id);
    const CsgGroupComponent g1Before = *propA.csgGroup;
    propA.csgGroup->operations[0].size.x = 6.0f;
    clientA.SendCsgGroupCommit(propA, 1, "edit", true, 101);

    // PeerB widens Room B wall 4m -> 5m (v1 -> v2) and releases lock
    GameObject propB = *sceneB.Find(g2Id);
    propB.csgGroup->operations[0].size.x = 5.0f;
    clientB.SendCsgGroupCommit(propB, 1, "edit", true, 201);

    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 30, 5);
    CsgRequire(hostScene.Find(g1Id)->csgGroup->version == 2 &&
               std::abs(hostScene.Find(g1Id)->csgGroup->operations[0].size.x - 6.0f) < 1e-4f,
               "Host converged Room A v2 (6m)");
    CsgRequire(hostScene.Find(g2Id)->csgGroup->version == 2 &&
               std::abs(hostScene.Find(g2Id)->csgGroup->operations[0].size.x - 5.0f) < 1e-4f,
               "Host converged Room B v2 (5m)");
    CsgRequire(sceneB.Find(g1Id)->csgGroup->version == 2 && sceneA.Find(g2Id)->csgGroup->version == 2,
               "Both peers converged on both groups");

    // 2. Safe per-group Undo: PeerB adds a Door on Room A (v2 -> v3)
    GameObject propBOnG1 = *sceneB.Find(g1Id);
    const uint64_t doorId = propBOnG1.csgGroup->AllocateBrushId(clientB.LocalPeerId());
    auto door = MakeBoxBrush(doorId, "Door A", CsgOperation::Subtract, {0.5f, 1.1f, 0.15f}, {1.2f, 2.2f, 0.30f});
    door.depthMode = CsgCutDepthMode::Through;
    door.targetBrushId = g1WallId;
    door.targetFaceIndex = 4;
    propBOnG1.csgGroup->operations.push_back(door);
    clientB.SendCsgGroupCommit(propBOnG1, 2, "edit", true, 202);
    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 30, 5);
    CsgRequire(hostScene.Find(g1Id)->csgGroup->version == 3, "PeerB added Door on Room A -> v3");

    // PeerA tries stale Undo of its 4m->6m edit (expectedVersion = 2, current is 3) -> MUST be REJECTED!
    GameObject staleUndo = *sceneA.Find(g1Id);
    staleUndo.csgGroup = g1Before;
    clientA.SendCsgGroupCommit(staleUndo, 2, "undo", true, 102);
    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 25, 5);
    auto rejectsA = clientA.DrainCsgRejects();
    CsgRequire(!rejectsA.empty() && rejectsA.back().currentVersion == 3,
               "Stale Undo on Room A rejected because PeerB edited it");
    CsgRequire(hostScene.Find(g1Id)->csgGroup->operations.size() == 2 &&
               std::abs(hostScene.Find(g1Id)->csgGroup->operations[0].size.x - 6.0f) < 1e-4f,
               "Room A preserves 6m wall and PeerB's door after stale Undo rejection");

    // 3. SceneSettingsDelta updates lighting without clobbering CSG groups or locks
    SceneLighting newLight = sceneA.lighting;
    newLight.exposure = 1.6f;
    clientA.SendSceneSettingsDelta(newLight, sceneA.dayNight);
    PumpCollab(server, hostScene, &clientA, &sceneA, &clientB, &sceneB, 25, 5);
    CsgRequire(std::abs(hostScene.lighting.exposure - 1.6f) < 1e-4f &&
               std::abs(sceneB.lighting.exposure - 1.6f) < 1e-4f,
               "SceneSettingsDelta synced lighting cleanly");
    CsgRequire(hostScene.Find(g1Id)->csgGroup->version == 3, "SceneSettingsDelta preserved CSG group");

    clientA.Disconnect();
    clientB.Disconnect();
    server.Stop();
}

void TestCsgRegressionsEmptyPlayAndConsecutiveUndo(const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir / "Assets");
    AssetManager assets(dir);

    // 1. Empty CSG group must have empty mesh (no ghost cube fallback)
    Scene editScene;
    GameObject emptyGrp;
    emptyGrp.name = "EmptyGroup";
    emptyGrp.csgGroup = CsgGroupComponent{};
    const uint32_t gid = editScene.Add(emptyGrp);
    RebuildSceneCsgMeshes(editScene, assets, false);
    CsgRequire(editScene.Find(gid)->mesh.empty(), "Empty CSG group clears mesh key so no ghost cube renders");
    CsgRequire(assets.GetMeshAsset(CsgRuntimeMeshKey(gid, false)) == nullptr, "Empty CSG group has no runtime mesh");

    // 2. Play and Edit meshes use isolated runtime keys (remote edit during Play cannot desync Play mesh)
    auto* gEdit = editScene.Find(gid);
    const uint64_t wId = gEdit->csgGroup->AllocateBrushId(1);
    gEdit->csgGroup->operations.push_back(
        MakeBoxBrush(wId, "Wall", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {4.0f, 3.0f, 0.30f}));
    RebuildSceneCsgMeshes(editScene, assets, false);
    Scene playScene = editScene;
    RebuildSceneCsgMeshes(playScene, assets, true);
    CsgRequire(editScene.Find(gid)->mesh == CsgRuntimeMeshKey(gid, false), "Edit scene uses runtime:csg/<id>");
    CsgRequire(playScene.Find(gid)->mesh == CsgRuntimeMeshKey(gid, true), "Play scene uses runtime:csg_play/<id>");

    // Simulate remote edit widening Edit scene wall from 4m -> 8m while Play is running
    gEdit->csgGroup->operations[0].size.x = 8.0f;
    RebuildSceneCsgMeshes(editScene, assets, false);
    const MeshAsset* editMesh = assets.GetMeshAsset(editScene.Find(gid)->mesh);
    const MeshAsset* playMesh = assets.GetMeshAsset(playScene.Find(gid)->mesh);
    CsgRequire(editMesh && playMesh, "Both Edit and Play meshes exist simultaneously");
    CsgRequire(std::abs((editMesh->boundsMax.x - editMesh->boundsMin.x) - 8.0f) < 0.05f, "Edit mesh updated to 8m");
    CsgRequire(std::abs((playMesh->boundsMax.x - playMesh->boundsMin.x) - 4.0f) < 0.05f,
               "Play mesh stays isolated at 4m matching Play physics");
    UnregisterPlayCsgMeshes(playScene, assets);
    CsgRequire(assets.GetMeshAsset(CsgRuntimeMeshKey(gid, true)) == nullptr, "Play mesh cleaned up on StopPlay");

    // 3. Two consecutive own Undos + Redos in Collab must NOT cause a false version conflict
    Scene hostScene;
    hostScene.SetIdNamespace(1);
    GameObject g;
    g.name = "UndoChainGroup";
    g.csgGroup = CsgGroupComponent{};
    const uint64_t bwId = g.csgGroup->AllocateBrushId(1);
    g.csgGroup->operations.push_back(
        MakeBoxBrush(bwId, "Wall", CsgOperation::Add, {0.0f, 1.5f, 0.0f}, {4.0f, 3.0f, 0.30f}));
    const uint32_t ugId = hostScene.Add(g);

    CollabServer server;
    std::string err;
    CsgRequire(server.Start(0, "Host", err), "CollabServer start for Undo chain: " + err);

    CommandHistory hist;
    // Edit 1: 4m -> 6m (v1 -> v2)
    const CsgGroupComponent stateV1 = *hostScene.Find(ugId)->csgGroup;
    GameObject prop1 = *hostScene.Find(ugId);
    prop1.csgGroup->operations[0].size.x = 6.0f;
    auto c1 = server.TryCommitCsgGroup(hostScene, 0, prop1, 1, "edit", true, 1);
    CsgRequire(c1.accepted && c1.version == 2, "Edit 1 accepted (v2)");
    hist.PushExecuted(std::make_unique<ModifyCsgGroupCommand>(ugId, stateV1, *hostScene.Find(ugId)->csgGroup, "Edit 1"));

    // Edit 2: 6m -> 8m (v2 -> v3)
    const CsgGroupComponent stateV2 = *hostScene.Find(ugId)->csgGroup;
    GameObject prop2 = *hostScene.Find(ugId);
    prop2.csgGroup->operations[0].size.x = 8.0f;
    auto c2 = server.TryCommitCsgGroup(hostScene, 0, prop2, 2, "edit", true, 2);
    CsgRequire(c2.accepted && c2.version == 3, "Edit 2 accepted (v3)");
    hist.PushExecuted(std::make_unique<ModifyCsgGroupCommand>(ugId, stateV2, *hostScene.Find(ugId)->csgGroup, "Edit 2"));

    // Undo #1 (8m -> 6m): server v3 -> v4, rebases Edit 1's afterVersion 2 -> 4
    {
        auto cmd = hist.PopUndo();
        auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
        GameObject uProp = *hostScene.Find(ugId);
        uProp.csgGroup = typed->BeforeGroup();
        auto u1 = server.TryCommitCsgGroup(hostScene, 0, uProp, typed->AfterGroup().version, "undo", true, 3);
        CsgRequire(u1.accepted && u1.version == 4, "Consecutive Undo #1 accepted (v4)");
        const uint64_t oldBefore = typed->BeforeGroup().version;
        typed->SetBeforeVersion(u1.version);
        hist.RebaseCsgUndoVersion(ugId, oldBefore, u1.version);
        hist.PushRedo(std::move(cmd));
    }

    // Undo #2 (6m -> 4m): expects v4 (rebased!), server v4 -> v5
    {
        auto cmd = hist.PopUndo();
        auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
        GameObject uProp = *hostScene.Find(ugId);
        uProp.csgGroup = typed->BeforeGroup();
        auto u2 = server.TryCommitCsgGroup(hostScene, 0, uProp, typed->AfterGroup().version, "undo", true, 4);
        CsgRequire(u2.accepted && u2.version == 5, "Consecutive Undo #2 accepted (v5) without false version conflict");
        CsgRequire(std::abs(hostScene.Find(ugId)->csgGroup->operations[0].size.x - 4.0f) < 1e-4f,
                   "Wall restored to 4m after two consecutive Undos");
        const uint64_t oldBefore = typed->BeforeGroup().version;
        typed->SetBeforeVersion(u2.version);
        hist.RebaseCsgUndoVersion(ugId, oldBefore, u2.version);
        hist.PushRedo(std::move(cmd));
    }

    // Redo #1 (4m -> 6m): expects v5, server v5 -> v6, rebases Edit 2's beforeVersion 4 -> 6
    {
        auto cmd = hist.PopRedo();
        auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
        GameObject rProp = *hostScene.Find(ugId);
        rProp.csgGroup = typed->AfterGroup();
        auto r1 = server.TryCommitCsgGroup(hostScene, 0, rProp, typed->BeforeGroup().version, "redo", true, 5);
        CsgRequire(r1.accepted && r1.version == 6, "Consecutive Redo #1 accepted (v6)");
        const uint64_t oldAfter = typed->AfterGroup().version;
        typed->SetAfterVersion(r1.version);
        hist.RebaseCsgRedoVersion(ugId, oldAfter, r1.version);
        hist.PushUndoDirect(std::move(cmd));
    }

    // Redo #2 (6m -> 8m): expects v6 (rebased!), server v6 -> v7
    {
        auto cmd = hist.PopRedo();
        auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
        GameObject rProp = *hostScene.Find(ugId);
        rProp.csgGroup = typed->AfterGroup();
        auto r2 = server.TryCommitCsgGroup(hostScene, 0, rProp, typed->BeforeGroup().version, "redo", true, 6);
        CsgRequire(r2.accepted && r2.version == 7, "Consecutive Redo #2 accepted (v7) without false version conflict");
        CsgRequire(std::abs(hostScene.Find(ugId)->csgGroup->operations[0].size.x - 8.0f) < 1e-4f,
                   "Wall restored to 8m after two consecutive Redos");
    }

    server.Stop();
}

void TestCsgV2RampsStairsIntersectAndMaterials(const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir / "Assets");
    AssetManager assets(dir);

    // 1. Serialization roundtrip for Stairs (stairSteps), Ramp, Intersect, defaultMaterial & per-face faceMaterials
    {
        Scene s;
        GameObject grp;
        grp.name = "V2Group";
        grp.csgGroup = CsgGroupComponent{};
        const uint64_t stairId = grp.csgGroup->AllocateBrushId(1);
        CsgBrush stairs = MakeBoxBrush(stairId, "Escalera", CsgOperation::Add, {0.0f, 1.0f, 0.0f}, {2.0f, 2.0f, 4.0f});
        stairs.shape = CsgShape::Stairs;
        stairs.stairSteps = 12;
        stairs.defaultMaterial = "Assets/Materials/Concrete.zealmat";
        CsgFaceMaterial treadMat;
        treadMat.material = "Assets/Materials/Wood.zealmat";
        treadMat.uvScale = {2.0f, 1.5f};
        treadMat.uvOffset = {0.25f, 0.5f};
        treadMat.uvRotationDeg = 45.0f;
        stairs.faceMaterials[2] = treadMat;
        grp.csgGroup->operations.push_back(stairs);
        const uint32_t gid = s.Add(grp);

        const auto file = dir / "v2_roundtrip.zealscene";
        s.Save(file);
        const Scene loaded = Scene::Load(file);
        const GameObject* lGrp = loaded.Find(gid);
        CsgRequire(lGrp && lGrp->csgGroup && lGrp->csgGroup->operations.size() == 1, "V2 CSG group loaded");
        const CsgBrush& lb = lGrp->csgGroup->operations[0];
        CsgRequire(lb.shape == CsgShape::Stairs && lb.stairSteps == 12, "stairSteps roundtrip");
        CsgRequire(lb.defaultMaterial == "Assets/Materials/Concrete.zealmat", "defaultMaterial roundtrip");
        CsgRequire(lb.faceMaterials.count(2) == 1 &&
                   lb.faceMaterials.at(2).material == "Assets/Materials/Wood.zealmat" &&
                   glm::length(lb.faceMaterials.at(2).uvScale - glm::vec2(2.0f, 1.5f)) < 1e-4f &&
                   std::abs(lb.faceMaterials.at(2).uvRotationDeg - 45.0f) < 1e-4f,
                   "Per-face material & UV transform roundtrip");

        // Multi-material submesh generation & groupObject.materials sync
        Scene evalScene = loaded;
        CsgBuildResult build = RebuildCsgGroupMesh(*evalScene.Find(gid), assets, false);
        CsgRequire(build.materialSlots.size() == 3, "materialSlots has base + Concrete + Wood");
        CsgRequire(!build.mesh.lods.empty() && build.mesh.lods[0].submeshes.size() == 2,
                   "Emits 2 distinct SubMeshes for Concrete and Wood");
        CsgRequire(evalScene.Find(gid)->materials.size() == 3, "GameObject::materials synced to materialSlots");
        CsgRequire(build.triangleOrigins.size() == build.mesh.indices.size() / 3,
                   "Multi-submesh triangleOrigins stays aligned with indices");
    }

    // 2. Intersect operation: overlapping 4x4x4 boxes shifted by (2,0,0) -> overlap width is exactly 2m (x in [0, 2])
    {
        CsgGroupComponent g;
        const uint64_t aId = g.AllocateBrushId(1);
        const uint64_t bId = g.AllocateBrushId(1);
        g.operations.push_back(MakeBoxBrush(aId, "BoxA", CsgOperation::Add, {0.0f, 2.0f, 0.0f}, {4.0f, 4.0f, 4.0f}));
        g.operations.push_back(MakeBoxBrush(bId, "BoxB", CsgOperation::Intersect, {2.0f, 2.0f, 0.0f}, {4.0f, 4.0f, 4.0f}));
        const CsgBuildResult res = EvaluateCsgGroup(g);
        CsgRequire(!res.mesh.vertices.empty(), "Intersect produces non-empty overlap mesh");
        CsgRequire(std::abs(res.mesh.boundsMin.x - 0.0f) < 0.02f &&
                   std::abs(res.mesh.boundsMax.x - 2.0f) < 0.02f,
                   "Intersect bounds match exact [0, 2] overlap");
        CsgRequire(!RayHitsBuild(res, {-1.0f, 2.0f, 5.0f}, {0.0f, 0.0f, -1.0f}),
                   "Outside Intersect overlap (x=-1) is empty");
        CsgRequire(RayHitsBuild(res, {1.0f, 2.0f, 5.0f}, {0.0f, 0.0f, -1.0f}),
                   "Inside Intersect overlap (x=1) is solid");
    }

    // 3. FPS PlayerController climbs a CSG Ramp from y=0 up to y=1.5m!
    {
        Scene s;
        GameObject floorObj;
        floorObj.name = "Floor";
        floorObj.mesh = "builtin:cube";
        floorObj.transform.position = {0.0f, -0.5f, 0.0f};
        floorObj.transform.scale = {14.0f, 1.0f, 14.0f};
        floorObj.collider = ColliderComponent{};
        floorObj.collider->type = ColliderType::Box;
        s.Add(floorObj);

        GameObject grp;
        grp.name = "TwoLevelRamp";
        grp.csgGroup = CsgGroupComponent{};
        const uint64_t rampId = grp.csgGroup->AllocateBrushId(1);
        CsgBrush ramp = MakeBoxBrush(rampId, "Ramp", CsgOperation::Add, {0.0f, 0.75f, 0.0f}, {3.0f, 1.5f, 4.0f});
        ramp.shape = CsgShape::Wedge; // climbs -Z (z=-2, y=0) -> +Z (z=+2, y=1.5)
        grp.csgGroup->operations.push_back(ramp);
        // Upper landing at z in [2, 6], top at y=1.5
        const uint64_t deckId = grp.csgGroup->AllocateBrushId(1);
        grp.csgGroup->operations.push_back(
            MakeBoxBrush(deckId, "UpperDeck", CsgOperation::Add, {0.0f, 0.75f, 4.0f}, {4.0f, 1.5f, 4.0f}));
        s.Add(grp);

        GameObject player;
        player.name = "Player";
        player.transform.position = {0.0f, 1.0f, -3.0f};
        player.player = PlayerComponent{};
        player.player->enabled = true;
        const uint32_t pid = s.Add(player);

        RebuildSceneCsgMeshes(s, assets, true);
        PlayerController pc(s, assets.Root(), pid, nullptr, &assets);
        PlayerInput fwd{};
        fwd.yaw = 90.0f; // +Z direction
        fwd.move = {0.0f, 1.0f};
        for (int i = 0; i < 240 && pc.Feet().z < 3.5f; ++i) pc.Update(1.0f / 60.0f, fwd);
        CsgRequire(pc.Feet().y > 1.35f && pc.Feet().z > 2.5f,
                   "FPS PlayerController climbed CSG Ramp onto upper level (y > 1.35m)");
        UnregisterPlayCsgMeshes(s, assets);
    }
}

} // namespace

void RunCsgTests(const std::filesystem::path& tempRoot) {
    TestCsgSerializationAndBackwardsCompat(tempRoot / "serial");
    TestCsgGeometryThroughManualOrderAndDeterminism();
    TestCsgPhysicsAndFpsDoorwayTraversal(tempRoot / "physics");
    TestCsgCollabTwoRoomsLocksAndSafeUndo();
    TestCsgRegressionsEmptyPlayAndConsecutiveUndo(tempRoot / "regressions");
    TestCsgV2RampsStairsIntersectAndMaterials(tempRoot / "v2");
}
