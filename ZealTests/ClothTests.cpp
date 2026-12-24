#include "Assets.h"
#include "Cloth.h"
#include "JobSystem.h"
#include "Scene.h"
#include "ZealTime.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(std::string("ClothTest failed: ") + message);
    }
}

void TestClothSerializationAndGraphColoring(const std::filesystem::path& tempRoot)
{
    std::filesystem::create_directories(tempRoot / "Assets");
    AssetManager assets(tempRoot);

    Scene scene;
    GameObject flag;
    flag.name = "BannerCloth";
    flag.mesh = "builtin:cloth_plane";
    flag.transform.position = { 0.0f, 3.0f, 0.0f };
    flag.cloth = ClothComponent{};
    flag.cloth->gridCols = 16;
    flag.cloth->gridRows = 16;
    flag.cloth->planeSize = { 2.0f, 2.0f };
    flag.cloth->wind = { 4.5f, 0.0f, 1.5f };
    flag.cloth->allowTearing = true;
    flag.cloth->tearStretchRatio = 1.5f;
    const uint32_t flagId = scene.Add(flag);

    // JSON round-trip check
    const Scene rt = Scene::FromJsonString(scene.ToJsonString());
    const GameObject* rtFlag = rt.Find(flagId);
    Require(rtFlag && rtFlag->cloth.has_value() &&
            rtFlag->cloth->gridCols == 16 &&
            rtFlag->cloth->gridRows == 16 &&
            rtFlag->cloth->allowTearing &&
            std::fabs(rtFlag->cloth->wind.x - 4.5f) < 1e-4f,
            "ClothComponent JSON round-trip preserves all fields");

    ClothWorld cloth;
    cloth.PrepareScene(scene, assets);
    Require(cloth.InstanceCount() == 1u, "ClothWorld prepares active ClothComponent");
    Require(cloth.GetParticleCount(flagId) == 17u * 17u, "16x16 grid creates 289 physics particles");
    Require(cloth.ValidateColoring(flagId), "Greedy edge coloring guarantees zero shared vertices per color batch");
    Require(cloth.GetSpringColorCount(flagId) >= 2u && cloth.GetSpringColorCount(flagId) <= 16u,
            "Grid spring graph colors cleanly into compact parallel batches");

    // Step simulation with wind & gravity and confirm finite deformed vertices uploaded to AssetManager (PR06)
    const Vector3 bottomBefore = cloth.GetParticleWorldPosition(flagId, 0);
    for (int i = 0; i < 30; ++i)
    {
        cloth.Step(scene, assets, 1.0f / 60.0f);
    }
    const Vector3 bottomAfter = cloth.GetParticleWorldPosition(flagId, 0);
    Require(std::isfinite(bottomAfter.x) && std::isfinite(bottomAfter.y) && std::isfinite(bottomAfter.z),
            "Cloth particles stay finite after 30 steps with wind and gravity");
    Require(std::fabs(bottomAfter.x - bottomBefore.x) > 0.05f || std::fabs(bottomAfter.z - bottomBefore.z) > 0.05f,
            "Wind visibly displaces free bottom hem of pinned cloth");

    const MeshAsset* runtimeMesh = assets.GetMeshAsset(scene.Find(flagId)->mesh);
    Require(runtimeMesh != nullptr && runtimeMesh->vertices.size() == 289u,
            "PR06 double-buffered runtime MeshAsset is registered and updated in AssetManager");

    cloth.Clear(&assets);
}

void TestClothCollisionsAndSelectiveTime(const std::filesystem::path& tempRoot)
{
    Time::Reset();
    std::filesystem::create_directories(tempRoot / "Assets");
    AssetManager assets(tempRoot);

    Scene scene;

    // Static Sphere collider directly underneath an unpinned falling cloth
    GameObject sphere;
    sphere.name = "ClothSphere";
    sphere.transform.position = { 0.0f, 1.0f, 0.0f };
    sphere.collider = ColliderComponent{};
    sphere.collider->type = ColliderType::Sphere;
    sphere.collider->radius = 0.8f;
    scene.Add(sphere);

    // Rotated Box collider off to the side
    GameObject box;
    box.name = "ClothFloorBox";
    box.transform.position = { 0.0f, -0.5f, 0.0f };
    box.transform.scale = { 10.0f, 1.0f, 10.0f };
    box.collider = ColliderComponent{};
    box.collider->type = ColliderType::Box;
    scene.Add(box);

    GameObject sheet;
    sheet.name = "DrapeSheet";
    sheet.mesh = "builtin:cloth_plane";
    sheet.transform.position = { 0.0f, 2.4f, 0.0f };
    sheet.transform.rotation = { 90.0f, 0.0f, 0.0f }; // Horizontal sheet above sphere
    sheet.timeChannel = TimeChannels::Effects;
    sheet.cloth = ClothComponent{};
    sheet.cloth->gridCols = 12;
    sheet.cloth->gridRows = 12;
    sheet.cloth->planeSize = { 2.0f, 2.0f };
    sheet.cloth->pinningType = ClothPinningMethod::None;
    sheet.cloth->collisionOffset = 0.02f;
    sheet.cloth->solverIterations = 12;
    const uint32_t sheetId = scene.Add(sheet);

    ClothWorld cloth;
    cloth.PrepareScene(scene, assets);

    // Let sheet drape over the sphere
    for (int i = 0; i < 60; ++i)
    {
        cloth.Step(scene, assets, 1.0f / 60.0f);
    }

    // Verify no particle penetrates inside the sphere (r = 0.8) or below the floor (y = 0)
    const std::size_t pCount = cloth.GetParticleCount(sheetId);
    for (std::size_t i = 0; i < pCount; ++i)
    {
        const Vector3 p = cloth.GetParticleWorldPosition(sheetId, i);
        const float dx = p.x;
        const float dy = p.y - 1.0f;
        const float dz = p.z;
        const float distFromSphere = std::sqrt(dx * dx + dy * dy + dz * dz);
        Require(distFromSphere >= 0.78f, "Cloth particle does not penetrate Sphere collider");
        Require(p.y >= -0.02f, "Cloth particle does not penetrate Box floor collider");
    }

    // Freeze Effects channel -> cloth stays completely stationary
    Time::SetChannelScale(TimeChannels::Effects, 0.0f);
    const Vector3 frozenBefore = cloth.GetParticleWorldPosition(sheetId, 0);
    for (int i = 0; i < 20; ++i)
    {
        cloth.Step(scene, assets, 1.0f / 60.0f);
    }
    const Vector3 frozenAfter = cloth.GetParticleWorldPosition(sheetId, 0);
    Require(Vector3::Distance(frozenBefore, frozenAfter) < 1e-5f,
            "Cloth stays completely frozen when its TimeChannel scale is 0");

    Time::Reset();
    cloth.Clear(&assets);

    // Regression: when a moving Box collider pushes cloth up and then moves away,
    // the cloth must fall back down cleanly under gravity (never stay stuck in mid-air).
    {
        Scene s2;
        GameObject banner;
        banner.name = "DropBackBanner";
        banner.mesh = "builtin:cloth_plane";
        banner.transform.position = { 0.0f, 3.0f, 0.0f };
        banner.cloth = ClothComponent{};
        banner.cloth->gridCols = 10;
        banner.cloth->gridRows = 10;
        banner.cloth->planeSize = { 2.0f, 2.0f };
        banner.cloth->maxStretchPercent = 12.0f;
        banner.cloth->solverIterations = 10;
        banner.cloth->substeps = 1;
        banner.cloth->allowTearing = false;
        const std::uint32_t bannerId = s2.Add(banner);

        GameObject pusher;
        pusher.name = "MovingCube";
        pusher.mesh = "builtin:cube";
        pusher.transform.position = { 0.0f, 2.5f, 1.0f };
        pusher.transform.scale = { 2.5f, 1.2f, 1.2f };
        pusher.collider = ColliderComponent{};
        pusher.collider->type = ColliderType::Box;
        pusher.collider->size = { 1.0f, 1.0f, 1.0f };
        const std::uint32_t pusherId = s2.Add(pusher);

        ClothWorld cw;
        cw.PrepareScene(s2, assets);
        // Push cloth horizontally in -Z (matching a moving box dragging a skirt sideways)
        for (int i = 0; i < 35; ++i)
        {
            s2.Find(pusherId)->transform.position.z -= 0.05f;
            cw.Step(s2, assets, 1.0f / 60.0f);
        }
        auto avgPos = [&]() {
            const std::size_t n = cw.GetParticleCount(bannerId);
            Vector3 sum(0.0f, 0.0f, 0.0f);
            for (std::size_t i = 0; i < n; ++i)
            {
                const Vector3 p = cw.GetParticleWorldPosition(bannerId, i);
                sum.x += p.x;
                sum.y += p.y;
                sum.z += p.z;
            }
            const float inv = 1.0f / static_cast<float>(n);
            return Vector3(sum.x * inv, sum.y * inv, sum.z * inv);
        };
        const Vector3 whilePushed = avgPos();
        Require(whilePushed.z < -0.35f, "Moving box collider visibly drags the cloth sideways in -Z");

        // Move the box completely out of the way and let gravity pull the cloth back down & center
        s2.Find(pusherId)->transform.position = { 20.0f, 0.0f, 0.0f };
        for (int i = 0; i < 90; ++i)
        {
            cw.Step(s2, assets, 1.0f / 60.0f);
        }
        const Vector3 afterRelease = avgPos();
        Require(std::abs(afterRelease.z) < std::abs(whilePushed.z) - 0.20f &&
                afterRelease.y < whilePushed.y,
                "Cloth swings back and falls cleanly after horizontal box drag (no stretch deadlock)");
        cw.Clear(&assets);
    }
}

void TestClothTopologicalTearingAndBenchmark(const std::filesystem::path& tempRoot)
{
    Time::Reset();
    std::filesystem::create_directories(tempRoot / "Assets");
    AssetManager assets(tempRoot);

    // 1) Topological tearing via TryBeginGrab + MoveGrab
    {
        Scene scene;
        GameObject curtain;
        curtain.name = "TearableCurtain";
        curtain.mesh = "builtin:cloth_plane";
        curtain.transform.position = { 0.0f, 2.0f, 0.0f };
        curtain.cloth = ClothComponent{};
        curtain.cloth->gridCols = 10;
        curtain.cloth->gridRows = 10;
        curtain.cloth->planeSize = { 2.0f, 2.0f };
        curtain.cloth->allowTearing = true;
        curtain.cloth->tearStretchRatio = 1.35f;
        curtain.cloth->minTearExtension = 0.02f;
        curtain.cloth->maxStretchPercent = 80.0f;
        const uint32_t id = scene.Add(curtain);

        ClothWorld cloth;
        cloth.PrepareScene(scene, assets);
        Cloth::Bind(&cloth);

        const std::size_t initialParticles = cloth.GetParticleCount(id);
        Vector3 anchor{};
        const bool grabbed = Cloth::TryBeginGrab(id, Vector3(0.0f, 1.4f, 2.0f), Vector3(0.0f, 0.0f, -1.0f), anchor);
        Require(grabbed, "Cloth::TryBeginGrab raycast hits simulated cloth triangle");

        // Yank hard downward & outward to trigger topological vertex splits
        Cloth::MoveGrab(id, anchor + Vector3(0.0f, -3.5f, 1.5f));
        for (int i = 0; i < 25; ++i)
        {
            cloth.Step(scene, assets, 1.0f / 60.0f);
        }
        Cloth::EndGrab(id);

        Require(Cloth::GetTearCount(id) >= 1, "Strong pull tears cloth and increments TearCount");
        Require(cloth.GetParticleCount(id) > initialParticles, "Topological TrySplit adds split physics particle");
        Require(cloth.ValidateColoring(id), "Edge coloring remains valid after topological tear");

        Cloth::Unbind();
        cloth.Clear(&assets);
    }

    // 2) Multithreaded benchmark (1T vs NT on 36x36 = 1,369 particles x 30 steps)
    {
        auto runBench = [&](bool singleThread) -> double {
            Scene s;
            GameObject g;
            g.name = "DenseCloth";
            g.mesh = "builtin:cloth_plane";
            g.transform.position = { 0.0f, 4.0f, 0.0f };
            g.cloth = ClothComponent{};
            g.cloth->gridCols = 36;
            g.cloth->gridRows = 36;
            g.cloth->planeSize = { 4.0f, 4.0f };
            g.cloth->solverIterations = 10;
            g.cloth->wind = { 3.0f, 0.0f, 2.0f };
            s.Add(g);

            ClothWorld cw;
            cw.SetSingleThreaded(singleThread);
            cw.PrepareScene(s, assets);
            const auto t0 = std::chrono::steady_clock::now();
            for (int step = 0; step < 30; ++step) cw.Step(s, assets, 1.0f / 60.0f);
            const auto t1 = std::chrono::steady_clock::now();
            cw.Clear(&assets);
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        };

        const double ms1T = runBench(true);
        const double msNT = runBench(false);
        std::cout << "[Bench][Cloth 1x 36x36 (1369 pts) x 30 steps] 1T: " << ms1T << "ms | "
                  << Zeal::JobSystem::TotalConcurrency() << "T: " << msNT << "ms\n";

        // Multi-cloth scene benchmark (8 flags x 28x28 = 6728 particles)
        auto runMultiBench = [&](bool singleThread) -> double {
            Scene bScene;
            for (int k = 0; k < 8; ++k)
            {
                GameObject b;
                b.name = "Banner_" + std::to_string(k);
                b.mesh = "builtin:cloth_plane";
                b.transform.position = { static_cast<float>(k) * 3.0f, 3.0f, 0.0f };
                b.cloth = ClothComponent{};
                b.cloth->gridCols = 28;
                b.cloth->gridRows = 28;
                b.cloth->planeSize = { 2.5f, 2.5f };
                b.cloth->solverIterations = 10;
                b.cloth->substeps = 2;
                b.cloth->wind = { 4.5f, 0.2f, 2.0f };
                b.cloth->allowTearing = false;
                bScene.Add(b);
            }
            ClothWorld bw;
            bw.SetSingleThreaded(singleThread);
            bw.PrepareScene(bScene, assets);
            const auto t0 = std::chrono::steady_clock::now();
            for (int step = 0; step < 30; ++step)
            {
                bw.Step(bScene, assets, 1.0f / 60.0f, nullptr);
            }
            const auto t1 = std::chrono::steady_clock::now();
            bw.Clear(&assets);
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        };

        const double multi1T = runMultiBench(true);
        const double multiNT = runMultiBench(false);
        std::cout << "[Bench][Cloth 8x 28x28 (6728 pts) x 30 steps] 1T: " << multi1T << "ms | "
                  << Zeal::JobSystem::TotalConcurrency() << "T: " << multiNT << "ms\n";

        // Real-world high-poly skirt benchmark (if Starter project asset is present on disk)
        const std::filesystem::path starterRoot = "d:/Edgar Trabajos/Zeal-Engine/Projects/Starter";
        const std::string skirtRel = "Assets/Models/Women's Pleats Skirt OBJ.obj";
        if (std::filesystem::exists(starterRoot / skirtRel))
        {
            AssetManager skirtAssets(starterRoot);
            auto benchSkirt = [&](bool singleThread, std::size_t& outPts, std::size_t& outVerts, int& outTears) -> double {
                Scene skScene;
                GameObject sk;
                sk.name = "SkirtBench";
                sk.mesh = skirtRel;
                sk.transform.position = { -1.657f, -2.499f, 4.427f };
                sk.transform.scale = { 0.040576f, 0.040576f, 0.040576f };
                sk.cloth = ClothComponent{};
                sk.cloth->solverIterations = 10;
                sk.cloth->substeps = 1;
                sk.cloth->allowTearing = true;
                sk.cloth->tearStretchRatio = 1.65f;
                sk.cloth->minTearExtension = 0.10f;
                sk.cloth->maxStretchPercent = 12.0f;
                sk.cloth->topVerticesPinPercentage = 0.05f;
                const std::uint32_t skId = skScene.Add(sk);

                ClothWorld sw;
                sw.SetSingleThreaded(singleThread);
                sw.PrepareScene(skScene, skirtAssets);
                outPts = sw.GetParticleCount(skId);
                const MeshAsset* rMesh = skirtAssets.GetMeshAsset(skScene.Find(skId)->mesh);
                outVerts = rMesh ? rMesh->vertices.size() : 0u;

                const auto t0 = std::chrono::steady_clock::now();
                for (int step = 0; step < 30; ++step)
                {
                    sw.Step(skScene, skirtAssets, 1.0f / 60.0f, nullptr);
                }
                const auto t1 = std::chrono::steady_clock::now();
                outTears = sw.GetTearCount(skId);
                sw.Clear(&skirtAssets);
                return std::chrono::duration<double, std::milli>(t1 - t0).count();
            };

            std::size_t pts = 0, verts = 0;
            int tears1T = 0, tearsNT = 0;
            const double sk1T = benchSkirt(true, pts, verts, tears1T);
            const double skNT = benchSkirt(false, pts, verts, tearsNT);
            std::cout << "[Bench][Skirt OBJ (" << pts << " pts, " << verts << " renderVerts) x 30 steps] "
                      << "1T: " << sk1T << "ms (" << (sk1T / 30.0) << "ms/step) | "
                      << Zeal::JobSystem::TotalConcurrency() << "T: " << skNT << "ms (" << (skNT / 30.0) << "ms/step) | "
                      << "spontaneousTears=" << tearsNT << "\n";
            Require(tearsNT == 0, "Skirt does not spontaneously tear under normal gravity");

            // Also verify moving Box collider pushes the real 35k-vertex skirt solidly (no ghosting)
            // and the skirt swings back cleanly when the Box moves away (no mid-air freeze).
            {
                Scene pushScene;
                GameObject sk;
                sk.name = "SkirtPushTest";
                sk.mesh = skirtRel;
                sk.transform.position = { -1.657f, -2.499f, 4.427f };
                sk.transform.scale = { 0.040576f, 0.040576f, 0.040576f };
                sk.cloth = ClothComponent{};
                sk.cloth->solverIterations = 10;
                sk.cloth->substeps = 1;
                sk.cloth->allowTearing = true;
                sk.cloth->tearStretchRatio = 1.65f;
                sk.cloth->minTearExtension = 0.10f;
                sk.cloth->maxStretchPercent = 12.0f;
                sk.cloth->topVerticesPinPercentage = 0.05f;
                const std::uint32_t skId = pushScene.Add(sk);

                GameObject cube;
                cube.name = "MovingCube";
                cube.mesh = "builtin:cube";
                cube.transform.position = { -2.0f, 0.6f, 2.5f };
                cube.transform.scale = { 1.2f, 1.2f, 1.2f };
                cube.collider = ColliderComponent{};
                cube.collider->type = ColliderType::Box;
                cube.collider->size = { 1.0f, 1.0f, 1.0f };
                const std::uint32_t cubeId = pushScene.Add(cube);

                ClothWorld pw;
                pw.PrepareScene(pushScene, skirtAssets);
                auto skirtAvgZ = [&]() {
                    const std::size_t n = pw.GetParticleCount(skId);
                    double sum = 0.0;
                    for (std::size_t i = 0; i < n; ++i) sum += pw.GetParticleWorldPosition(skId, i).z;
                    return static_cast<float>(sum / static_cast<double>(n));
                };
                // Let skirt settle briefly
                for (int i = 0; i < 10; ++i) pw.Step(pushScene, skirtAssets, 1.0f / 60.0f);
                const float zRest = skirtAvgZ();

                // Drive cube at 4 m/s straight into the skirt in +Z
                for (int i = 0; i < 35; ++i)
                {
                    pushScene.Find(cubeId)->transform.position.z += 4.0f / 60.0f;
                    pw.Step(pushScene, skirtAssets, 1.0f / 60.0f);
                }
                const float zPushed = skirtAvgZ();
                Require(zPushed > zRest + 0.15f, "Moving box pushes 35k skirt solidly (no pass-through)");

                // Move cube completely out of the way and let skirt swing back cleanly
                pushScene.Find(cubeId)->transform.position = { 20.0f, 0.6f, 2.5f };
                for (int i = 0; i < 60; ++i) pw.Step(pushScene, skirtAssets, 1.0f / 60.0f);
                const float zReleased = skirtAvgZ();
                Require(zReleased < zPushed - 0.10f, "35k skirt falls back cleanly after cube leaves (no freeze)");
                pw.Clear(&skirtAssets);
            }
        }
    }
}

} // namespace

void RunClothTests(const std::filesystem::path& tempRoot)
{
    TestClothSerializationAndGraphColoring(tempRoot / "basic");
    TestClothCollisionsAndSelectiveTime(tempRoot / "collide");
    TestClothTopologicalTearingAndBenchmark(tempRoot / "tear");
}
