#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Destruction.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/ScriptRunner.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(std::string("DestructionTest failed: ") + message);
    }
}

void TestSelectiveTimePhysicsDEC02()
{
    Time::Reset();

    // 1) Freeze & Resume with Stasis impulse accumulation
    {
        Scene scene;
        GameObject body;
        body.name = "StasisBall";
        body.transform.position = { 0.0f, 10.0f, 0.0f };
        body.timeChannel = TimeChannels::Effects;
        body.rigidBody = RigidBodyComponent{};
        body.collider = ColliderComponent{};
        body.collider->type = ColliderType::Sphere;
        const uint32_t ballId = scene.Add(body);

        PhysicsWorld world;
        world.BuildFromScene(scene);

        // Fall normally for 10 steps
        for (int i = 0; i < 10; ++i) world.Step(scene, 1.0f / 60.0f);
        const glm::vec3 posAtFreeze = scene.Find(ballId)->transform.position;
        Require(posAtFreeze.y < 9.95f, "Ball falls under gravity before freeze");

        // Freeze Effects channel -> body stops moving and stores stasis impulse
        Time::SetChannelScale(TimeChannels::Effects, 0.0f);
        world.Step(scene, 1.0f / 60.0f);
        Require(world.IsTimeFrozen(ballId), "Body enters frozen stasis when channel scale == 0");

        world.QueueAddImpulse(ballId, { 25.0f, 0.0f, 0.0f });
        for (int i = 0; i < 20; ++i) world.Step(scene, 1.0f / 60.0f);
        const glm::vec3 posWhileFrozen = scene.Find(ballId)->transform.position;
        Require(glm::length(posWhileFrozen - posAtFreeze) < 0.05f,
                "Frozen body remains stationary while stasis impulse is stored");

        // Unfreeze -> stored impulse launches ball in +X immediately
        Time::SetChannelScale(TimeChannels::Effects, 1.0f);
        for (int i = 0; i < 15; ++i) world.Step(scene, 1.0f / 60.0f);
        const glm::vec3 posAfterResume = scene.Find(ballId)->transform.position;
        Require(posAfterResume.x > posWhileFrozen.x + 2.0f,
                "Resumed body releases accumulated stasis impulse along +X");
    }

    // 2) Continuous slow-motion parabolic scaling & mixed-scale contact (DEC02)
    {
        Time::Reset();
        Scene scene;
        GameObject normalBox;
        normalBox.name = "NormalFall";
        normalBox.transform.position = { -5.0f, 20.0f, 0.0f };
        normalBox.timeChannel = TimeChannels::World;
        normalBox.rigidBody = RigidBodyComponent{};
        normalBox.rigidBody->linearDamping = 0.0f;
        normalBox.collider = ColliderComponent{};
        const uint32_t normId = scene.Add(normalBox);

        GameObject slowBox;
        slowBox.name = "SlowFall";
        slowBox.transform.position = { 5.0f, 20.0f, 0.0f };
        slowBox.timeChannel = TimeChannels::Enemies;
        slowBox.rigidBody = RigidBodyComponent{};
        slowBox.rigidBody->linearDamping = 0.0f;
        slowBox.collider = ColliderComponent{};
        const uint32_t slowId = scene.Add(slowBox);

        Time::SetChannelScale(TimeChannels::Enemies, 0.25f);
        PhysicsWorld world;
        world.BuildFromScene(scene);

        for (int i = 0; i < 30; ++i) world.Step(scene, 1.0f / 60.0f);
        const float dropNormal = 20.0f - scene.Find(normId)->transform.position.y;
        const float dropSlow = 20.0f - scene.Find(slowId)->transform.position.y;
        const float ratio = dropSlow / std::max(0.001f, dropNormal);
        // Under gravity, d = 0.5*g*(s*t)^2 -> ratio should be s^2 = 0.0625
        Require(ratio > 0.03f && ratio < 0.12f,
                "Slow-motion body (s=0.25) falls at quadratic s^2 gravitational scale");

        // Mixed-scale contact: normal projectile (s=1) strikes slowed target (s=0.25)
        Time::Reset();
        Time::SetChannelScale(TimeChannels::Enemies, 0.25f);
        Scene mixScene;
        GameObject proj;
        proj.name = "Projectile";
        proj.transform.position = { -2.0f, 2.0f, 0.0f };
        proj.timeChannel = TimeChannels::World;
        proj.rigidBody = RigidBodyComponent{};
        proj.rigidBody->useGravity = false;
        proj.collider = ColliderComponent{};
        const uint32_t projId = mixScene.Add(proj);

        GameObject target;
        target.name = "SlowTarget";
        target.transform.position = { 0.0f, 2.0f, 0.0f };
        target.timeChannel = TimeChannels::Enemies;
        target.rigidBody = RigidBodyComponent{};
        target.rigidBody->useGravity = false;
        target.collider = ColliderComponent{};
        const uint32_t targetId = mixScene.Add(target);

        PhysicsWorld mixWorld;
        mixWorld.BuildFromScene(mixScene);
        mixWorld.QueueSetVelocity(projId, { 12.0f, 0.0f, 0.0f });
        for (int i = 0; i < 20; ++i) mixWorld.Step(mixScene, 1.0f / 60.0f);
        const float slowX = mixScene.Find(targetId)->transform.position.x;
        Require(slowX > 0.05f && std::isfinite(slowX), "Mixed-scale collision transfers momentum cleanly to slowed body");

        // Resume target to normal speed and confirm it retains finite logical momentum
        Time::SetChannelScale(TimeChannels::Enemies, 1.0f);
        for (int i = 0; i < 15; ++i) mixWorld.Step(mixScene, 1.0f / 60.0f);
        const float resumedX = mixScene.Find(targetId)->transform.position.x;
        Require(resumedX > slowX + 0.5f && std::isfinite(resumedX),
                "Slowed body carries logical momentum forward smoothly after resuming normal time");
    }

    Time::Reset();
}

void TestBlastMesh(const std::filesystem::path& root)
{
    // An L-shaped solid. The missing corner must stay empty, even across a UV seam.
    MeshAsset mesh;
    const glm::vec2 outline[] = {{0,0},{2,0},{2,1},{1,1},{1,2},{0,2}};
    for (int z=0; z<2; ++z)
        for (const glm::vec2& xy : outline)
            mesh.vertices.push_back({glm::vec3(xy,float(z)), xy, {0,0,1}});
    mesh.indices = {0,2,1, 0,3,2, 0,5,3, 3,5,4, 6,7,8, 6,8,9, 6,9,11, 9,10,11};
    for (std::uint32_t i=0; i<6; ++i)
    {
        const std::uint32_t j = (i+1)%6;
        mesh.indices.insert(mesh.indices.end(), {i,j,j+6, i,j+6,i+6});
    }
    MeshLod& lod = mesh.lods.emplace_back();
    lod.submeshes = {{0,24,0,0,"Caps"}, {24,36,0,1,"Sides"}};
    // An additional LOD must never participate in the cut.
    mesh.indices.insert(mesh.indices.end(), {0,1,2});
    mesh.vertices.push_back(mesh.vertices[0]);
    mesh.indices[0] = 12;
    ComputeMeshBounds(mesh);
    VoronoiFractureSettings settings;
    settings.chunks = 8;
    settings.seed = 42;
    settings.anchor = AnchorNone;
    const FractureAsset cut = VoronoiFracturer::FractureMesh(mesh,settings);
    Require(cut.chunks.size() == 8 && cut.insideSlot == 2, "Blast cuts LOD0 into eight chunks");
    Require(!cut.supportEdges.empty(), "Blast cut planes produce shared support edges");
    float volume = 0;
    bool seen[3]{};
    for (const FractureChunkData& ch : cut.chunks)
    {
        volume += ch.volume;
        for (const SubMesh& part : ch.mesh.lods[0].submeshes)
        {
            Require(part.materialSlot <= 2, "Valid material slot");
            seen[part.materialSlot] = true;
            for (std::uint32_t i=0; i<part.indexCount; ++i)
            {
                const MeshVertex& v = ch.mesh.vertices[ch.mesh.indices[part.indexOffset+i]];
                const glm::vec3 p = v.position + ch.centroid;
                Require(p.x < 1.001f || p.y < 1.001f, "Blast preserves the empty L corner");
                if (part.materialSlot != 2)
                    Require(glm::length(v.uv-glm::vec2(p)) < 0.001f, "Exterior UVs interpolated");
            }
        }
    }
    Require(std::abs(volume-3.0f) < 0.01f && seen[0] && seen[1] && seen[2], "L volume and inside/outside materials");
    std::filesystem::create_directories(root / "Assets");
    cut.Save(root / "Assets/L.zealfracture");
    const FractureAsset loaded = FractureAsset::Load(root / "Assets/L.zealfracture");
    Require(loaded.meshSignature && loaded.meshSignature == cut.meshSignature && loaded.insideSlot == 2,
            "Blast bake keeps its mesh key and material slots");
    MeshAsset open = mesh;
    open.lods.front().submeshes[0].indexCount -= 3;
    Require(VoronoiFracturer::FractureMesh(open,settings).chunks.empty(), "Open meshes never become boxes");

    // Load the same closed, translated octahedron via both importers. glTF uses
    // two independently indexed primitives sharing positions at the equator.
    const float xyz[] = {4,0,0, 3,1,0, 2,0,0, 3,-1,0, 3,0,1, 3,0,-1};
    const std::uint16_t faces[] = {0,1,4, 1,2,4, 2,3,4, 3,0,4, 1,0,5, 2,1,5, 3,2,5, 0,3,5};
    {
        std::ofstream obj(root / "Assets/diamond.obj");
        for (int i=0; i<18; i+=3) obj << "v " << xyz[i] << ' ' << xyz[i+1] << ' ' << xyz[i+2] << '\n';
        for (int i=0; i<24; i+=3) obj << "f " << faces[i]+1 << ' ' << faces[i+1]+1 << ' ' << faces[i+2]+1 << '\n';
        std::ofstream bin(root / "Assets/diamond.bin", std::ios::binary);
        bin.write(reinterpret_cast<const char*>(xyz),sizeof(xyz));
        bin.write(reinterpret_cast<const char*>(faces),sizeof(faces));
        std::ofstream(root / "Assets/diamond.gltf") << R"({
            "asset":{"version":"2.0"},"buffers":[{"uri":"diamond.bin","byteLength":120}],
            "bufferViews":[{"buffer":0,"byteLength":72},{"buffer":0,"byteOffset":72,"byteLength":48}],
            "accessors":[{"bufferView":0,"componentType":5126,"count":6,"type":"VEC3","min":[2,-1,-1],"max":[4,1,1]},
                         {"bufferView":1,"componentType":5123,"count":12,"type":"SCALAR"},
                         {"bufferView":1,"byteOffset":24,"componentType":5123,"count":12,"type":"SCALAR"}],
            "materials":[{},{}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0},
              {"attributes":{"POSITION":0},"indices":2,"material":1}]}],
            "nodes":[{"mesh":0}],"scenes":[{"nodes":[0]}],"scene":0})";
    }
    AssetManager assets(root);
    for (const char* path : {"Assets/diamond.obj", "Assets/diamond.gltf"})
    {
        const MeshAsset* imported = assets.GetMeshAsset(path);
        Require(imported != nullptr, "Read diamond file");
        const FractureAsset diamond = VoronoiFracturer::FractureMesh(*imported,settings);
        float actual = 0;
        for (const FractureChunkData& ch : diamond.chunks)
        {
            actual += ch.volume;
            for (const MeshVertex& v : ch.mesh.vertices)
            {
                const glm::vec3 p = glm::abs(v.position+ch.centroid-glm::vec3(3,0,0));
                Require(p.x+p.y+p.z < 1.001f, "All vertices stay inside the imported diamond");
            }
        }
        Require(std::abs(actual-4.0f/3.0f) < 0.001f, "Preserve imported volume");
        std::cout << "[Blast] " << path << " volume=" << actual << " (bounds volume=8)\n";
    }
    assets.RegisterRuntimeMesh("runtime:testL", mesh);
    for (int mode=0; mode<3; ++mode)
    {
        Scene scene;
        GameObject source;
        source.mesh = "runtime:testL";
        source.materials = {"cap","side"};
        source.collider = ColliderComponent{};
        DestructibleComponent& ds = source.destructible.emplace();
        ds.anchor = AnchorNone;
        ds.chunks = settings.chunks;
        ds.seed = settings.seed;
        ds.insideMaterial = "cut";
        if (mode == 1) ds.bakedAsset = "Assets/L.zealfracture";
        if (mode == 2)
        {
            ds.bakedAsset = "Assets/old.zealfracture";
            VoronoiFracturer::FractureBox({0,0,0},{2,2,1},settings).Save(root / ds.bakedAsset);
        }
        const std::uint32_t id = scene.Add(source);
        PhysicsWorld physics;
        physics.SetAssetManager(&assets);
        physics.BuildFromScene(scene,assets.Root());
        DestructionWorld world;
        world.BindPhysics(&physics);
        world.PrepareScene(scene,assets);
        world.QueueFracture(id);
        world.Step(scene,physics,assets,1.f/60);
        physics.Step(scene,1.f/60);
        Require(world.ActiveDebrisCount() == 8 && physics.BodyCount() == 8, "Jolt receives Blast fragments");
        for (const GameObject& o : scene.objects)
            if (o.id != id)
                Require(o.materials == std::vector<std::string>{"cap","side","cut"}, "Runtime material mapping");
        world.Clear(&assets);
    }
    std::cout << "[Blast] L mesh, " << cut.chunks.size() << " chunks, " << cut.supportEdges.size()
              << " bonds, volume=" << volume << " (bounds volume=4)\n";
}

void TestVoronoiGeneratorAndSerialization(const std::filesystem::path& tempRoot)
{
    VoronoiFractureSettings settings;
    settings.chunks = 27;
    settings.seed = 42;
    settings.anchor = AnchorBottom;
    settings.density = 100.0f;
    settings.internalStrength = 80.0f;
    settings.colliderShrink = 0.99f;

    const FractureAsset asset = VoronoiFracturer::FractureBox({ -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f }, settings);
    Require(asset.chunks.size() == 27u, "VoronoiFracturer generates all 27 cells for 2x2x2 box");
    Require(!asset.supportEdges.empty(), "VoronoiFracturer builds exact face-sharing support graph");

    float totalVolume = 0.0f;
    int anchoredCount = 0;
    int dualMaterialChunks = 0;
    for (const FractureChunkData& ch : asset.chunks)
    {
        totalVolume += ch.volume;
        if (ch.anchored) ++anchoredCount;
        Require(ch.mass > 0.0f && std::isfinite(ch.mass), "Chunk mass computed from exact volume");
        Require(!ch.mesh.vertices.empty() && !ch.mesh.indices.empty() && !ch.mesh.lods.empty(),
                "Chunk MeshAsset has valid vertices, indices and LOD0");
        if (ch.mesh.lods[0].submeshes.size() == 2u) ++dualMaterialChunks;
        Require(ch.colliderPoints.size() >= 4u, "Chunk has shrunken convex hull collider points");
    }
    Require(std::fabs(totalVolume - 8.0f) < 0.08f, "Voronoi chunk volumes sum to exact 2x2x2 box volume (8.0 m^3)");
    Require(anchoredCount >= 3 && anchoredCount < 27, "AnchorBottom marks bottom-touching chunks only");
    Require(dualMaterialChunks > 0, "Chunks expose both Outside (slot 0) and Inside (slot 1) submeshes");

    // Round-trip .zealfracture serialization
    std::filesystem::create_directories(tempRoot);
    const std::filesystem::path file = tempRoot / "wall.zealfracture";
    asset.Save(file);
    const FractureAsset loaded = FractureAsset::Load(file);
    Require(loaded.chunks.size() == asset.chunks.size() &&
            loaded.supportEdges.size() == asset.supportEdges.size(),
            "FractureAsset .zealfracture JSON round-trip matches chunk and edge counts");
}

void TestSupportGraphAtomicSwapAndPR07(const std::filesystem::path& tempRoot)
{
    Time::Reset();
    std::filesystem::create_directories(tempRoot / "Assets");
    AssetManager assets(tempRoot);

    // 1) Wall with AnchorBottom: localized bottom blast collapses unsupported upper island via BFS
    {
        Scene scene;
        GameObject floor;
        floor.name = "Floor";
        floor.transform.position = { 0.0f, -0.5f, 0.0f };
        floor.transform.scale = { 40.0f, 1.0f, 40.0f };
        floor.collider = ColliderComponent{};
        scene.Add(floor);

        GameObject wall;
        wall.name = "ConcreteWall";
        wall.transform.position = { 0.0f, 2.0f, 0.0f };
        wall.transform.scale = { 4.0f, 4.0f, 0.5f };
        wall.collider = ColliderComponent{};
        wall.destructible = DestructibleComponent{};
        wall.destructible->chunks = 20;
        wall.destructible->seed = 777;
        wall.destructible->anchor = AnchorBottom | AnchorLeft | AnchorRight;
        wall.destructible->internalStrength = 40.0f;
        wall.destructible->impactThreshold = 5.0f;
        wall.destructible->maxTimerDestruction = 0.25f;
        wall.destructible->maxActiveDebris = 12;
        const uint32_t wallId = scene.Add(wall);

        // JSON round-trip check for DestructibleComponent
        const Scene roundTripped = Scene::FromJsonString(scene.ToJsonString());
        const GameObject* rtWall = roundTripped.Find(wallId);
        Require(rtWall && rtWall->destructible.has_value() &&
                rtWall->destructible->chunks == 20 &&
                rtWall->destructible->anchor == (AnchorBottom | AnchorLeft | AnchorRight),
                "DestructibleComponent JSON round-trip preserves all fields");

        PhysicsWorld phys;
        phys.SetAssetManager(&assets);
        phys.BuildFromScene(scene, assets.Root());

        DestructionWorld dest;
        dest.BindPhysics(&phys);
        dest.PrepareScene(scene, assets);
        Destruction::Bind(&dest);

        // Localized punch right in the center of the wall (radius 1.1m): center detaches, anchored rim stays supported
        Destruction::ApplyImpact(wallId, { 0.0f, 2.0f, 0.0f }, { 0.0f, 0.0f, -180.0f }, 1.1f);
        dest.Step(scene, phys, assets, 1.0f / 60.0f);
        phys.Step(scene, 1.0f / 60.0f);

        Require(Destruction::IsFractured(wallId), "Atomic swap fractured wall on impact");
        Require(!scene.Find(wallId)->visible, "Intact source wall hidden atomically on fracture");
        Require(dest.SupportedChunkCount(wallId) >= 1u && dest.DetachedChunkCount(wallId) >= 1u,
                "Localized center impact punches hole while keeping anchored rim supported");

        // Advance past maxTimerDestruction (0.25s) to verify debris budget & lifetime cleanup
        for (int step = 0; step < 30; ++step)
        {
            dest.Step(scene, phys, assets, 1.0f / 60.0f);
            phys.Step(scene, 1.0f / 60.0f);
        }
        Require(dest.ActiveDebrisCount() == 0u, "Detached debris cleaned up after maxTimerDestruction expires");

        Destruction::Unbind();
        dest.Clear(&assets);
    }

    // 2) PR07: Inherited Selective Time on fractured chunks (frozen explosion stays suspended until resumed)
    {
        Time::Reset();
        Time::SetChannelScale(TimeChannels::Effects, 0.0f);

        Scene scene;
        GameObject cube;
        cube.name = "FrozenDestructible";
        cube.transform.position = { 0.0f, 6.0f, 0.0f };
        cube.transform.scale = { 2.0f, 2.0f, 2.0f };
        cube.timeChannel = TimeChannels::Effects;
        cube.collider = ColliderComponent{};
        cube.destructible = DestructibleComponent{};
        cube.destructible->chunks = 12;
        cube.destructible->anchor = AnchorNone; // All chunks immediately detached
        cube.destructible->inheritTimeScale = true;
        cube.destructible->internalStrength = 0.0f;
        const uint32_t cubeId = scene.Add(cube);

        PhysicsWorld phys;
        phys.SetAssetManager(&assets);
        phys.BuildFromScene(scene, assets.Root());

        DestructionWorld dest;
        dest.BindPhysics(&phys);
        dest.PrepareScene(scene, assets);
        dest.QueueImpact(cubeId, { 0.0f, 6.0f, 0.0f }, { 0.0f, 0.0f, -60.0f }, 2.0f);

        dest.Step(scene, phys, assets, 1.0f / 60.0f);
        phys.Step(scene, 1.0f / 60.0f);
        Require(dest.IsFractured(cubeId) && dest.DetachedChunkCount(cubeId) == 12u,
                "All 12 chunks spawned and detached on AnchorNone fracture");

        // Record initial Y of all chunks while Effects channel is frozen (scale == 0)
        float avgYBefore = 0.0f;
        int chunkCount = 0;
        for (const GameObject& o : scene.objects)
        {
            if (o.id != cubeId && o.rigidBody)
            {
                Require(o.timeChannel == TimeChannels::Effects, "Chunk inherited parent timeChannel (PR07)");
                avgYBefore += o.transform.position.y;
                ++chunkCount;
            }
        }
        avgYBefore /= std::max(1, chunkCount);

        for (int i = 0; i < 20; ++i)
        {
            dest.Step(scene, phys, assets, 1.0f / 60.0f);
            phys.Step(scene, 1.0f / 60.0f);
        }
        float avgYFrozen = 0.0f;
        for (const GameObject& o : scene.objects)
        {
            if (o.id != cubeId && o.rigidBody) avgYFrozen += o.transform.position.y;
        }
        avgYFrozen /= std::max(1, chunkCount);
        Require(std::fabs(avgYFrozen - avgYBefore) < 0.05f,
                "Fractured chunks stay suspended in mid-air while inherited TimeChannel is frozen (PR07)");

        // Resume time -> chunks fall immediately under gravity
        Time::SetChannelScale(TimeChannels::Effects, 1.0f);
        for (int i = 0; i < 30; ++i)
        {
            dest.Step(scene, phys, assets, 1.0f / 60.0f);
            phys.Step(scene, 1.0f / 60.0f);
        }
        float avgYResumed = 0.0f;
        for (const GameObject& o : scene.objects)
        {
            if (o.id != cubeId && o.rigidBody) avgYResumed += o.transform.position.y;
        }
        avgYResumed /= std::max(1, chunkCount);
        Require(avgYResumed < avgYFrozen - 0.5f,
                "Frozen chunks fall under gravity immediately once inherited TimeChannel resumes");

        dest.Clear(&assets);
        Time::Reset();
    }

    // 3) DEC03 Benchmark: Support Graph (Static supported chunks, 0 joints) vs FixedJoint grid on same wall
    {
        constexpr int kCols = 6, kRows = 5;
        auto runWallBench = [&](bool useFixedJoints, double& outMs, float& outMaxDrift) {
            Scene s;
            std::vector<uint32_t> ids;
            for (int r = 0; r < kRows; ++r)
            {
                for (int c = 0; c < kCols; ++c)
                {
                    GameObject b;
                    b.name = "WallCell";
                    b.transform.position = { c * 1.02f, 0.5f + r * 1.02f, 0.0f };
                    b.collider = ColliderComponent{};
                    b.rigidBody = RigidBodyComponent{};
                    b.rigidBody->bodyType = (useFixedJoints && r > 0) ? BodyType::Dynamic : BodyType::Static;
                    if (useFixedJoints && r > 0)
                    {
                        b.joint = JointComponent{};
                        b.joint->type = JointType::Fixed;
                        b.joint->connectedBodyId = ids[static_cast<std::size_t>((r - 1) * kCols + c)];
                    }
                    ids.push_back(s.Add(b));
                }
            }
            std::vector<glm::vec3> startPos;
            for (uint32_t id : ids) startPos.push_back(s.Find(id)->transform.position);

            PhysicsWorld pw;
            pw.BuildFromScene(s);
            const auto t0 = std::chrono::steady_clock::now();
            for (int step = 0; step < 30; ++step) pw.Step(s, 1.0f / 60.0f);
            const auto t1 = std::chrono::steady_clock::now();
            outMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
            outMaxDrift = 0.0f;
            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                outMaxDrift = std::max(outMaxDrift, glm::length(s.Find(ids[i])->transform.position - startPos[i]));
            }
        };

        double graphMs = 0.0, jointMs = 0.0;
        float graphDrift = 0.0f, jointDrift = 0.0f;
        runWallBench(false, graphMs, graphDrift);
        runWallBench(true, jointMs, jointDrift);
        Require(graphDrift < 1e-5f, "DEC03 Support Graph has strictly zero idle drift");
        std::cout << "[DEC03][30-cell wall x 30 steps] SupportGraph: " << graphMs << "ms (drift=" << graphDrift
                  << ") | FixedJoints: " << jointMs << "ms (drift=" << jointDrift << ")\n";
    }
}

} // namespace

void RunDestructionTests(const std::filesystem::path& tempRoot)
{
    TestSelectiveTimePhysicsDEC02();
    TestVoronoiGeneratorAndSerialization(tempRoot);
    TestBlastMesh(tempRoot / "blast");
    TestSupportGraphAtomicSwapAndPR07(tempRoot);
}
