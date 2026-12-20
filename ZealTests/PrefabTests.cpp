#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/PrefabSystem.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("PrefabTests failed: ") + message);
    }
}

void TestLinkedPrefabOverridesApplyRevertAndGuidRename(const std::filesystem::path& dir) {
    const std::filesystem::path prefabsDir = dir / "Assets" / "Prefabs";
    std::filesystem::create_directories(prefabsDir);

    AssetManager assets(dir);
    Scene scene;

    // Build a 2-node hierarchy (Root + Child) and save it as a linked prefab
    GameObject root;
    root.name = "Crate";
    root.color = {0.8f, 0.4f, 0.2f, 1.0f};
    root.emission = 0.0f;
    const uint32_t origRootId = scene.Add(std::move(root));

    GameObject lid;
    lid.name = "CrateLid";
    lid.parent = origRootId;
    lid.transform.position = {0.0f, 1.0f, 0.0f};
    lid.color = {0.5f, 0.5f, 0.5f, 1.0f};
    const uint32_t origLidId = scene.Add(std::move(lid));
    (void)origLidId;

    const std::filesystem::path cratePath = prefabsDir / "Crate.prefab";
    Require(PrefabSystem::SaveAndLinkPrefab(scene, assets, origRootId, cratePath), "SaveAndLinkPrefab creates asset and links root");
    const std::string crateGuid = assets.GuidFor("Assets/Prefabs/Crate.prefab");
    Require(!crateGuid.empty(), "Saved prefab received a .zref GUID");
    Require(scene.Find(origRootId)->prefab.has_value() && scene.Find(origRootId)->prefab->prefabGuid == crateGuid,
            "Original root linked via prefabGuid");

    // Instantiate two linked copies at different positions
    const uint32_t instA = PrefabSystem::InstantiateLinked(scene, assets, crateGuid, {5.0f, 0.0f, 0.0f});
    const uint32_t instB = PrefabSystem::InstantiateLinked(scene, assets, crateGuid, {-5.0f, 0.0f, 0.0f});
    Require(instA != 0 && instB != 0 && instA != instB, "InstantiateLinked spawns distinct sibling instances");

    // Moving root position must not generate a spurious override
    Require(PrefabSystem::ComputeOverrides(scene, assets, instA).empty(), "Fresh linked instance has zero overrides");
    Require(PrefabSystem::ComputeOverrides(scene, assets, instB).empty(), "Fresh sibling instance has zero overrides");

    // Override color and emission on instA, and override emission only on instB
    scene.Find(instA)->color = {0.1f, 0.9f, 0.3f, 1.0f};
    scene.Find(instA)->emission = 2.5f;
    scene.Find(instB)->emission = 5.0f;

    const auto overridesA = PrefabSystem::ComputeOverrides(scene, assets, instA);
    Require(overridesA.size() == 2, "ComputeOverrides detects color and emission overrides on instA");

    // Scene JSON round-trip preserves prefabGuid and overrides map
    const std::filesystem::path scenePath = dir / "test_prefabs.zealscene";
    scene.Save(scenePath);
    const Scene reloaded = Scene::Load(scenePath);
    const GameObject* reloadedA = reloaded.Find(instA);
    Require(reloadedA && reloadedA->prefab && reloadedA->prefab->prefabGuid == crateGuid &&
            reloadedA->prefab->overrides.count("color") == 1 && reloadedA->prefab->overrides.count("emission") == 1,
            "Scene JSON persists prefabGuid and field overrides");

    // Revert single field (emission) on instA while keeping color override
    Require(PrefabSystem::RevertField(scene, assets, instA, "emission"), "RevertField reverts single property");
    Require(std::abs(scene.Find(instA)->emission) < 1e-4f, "Emission reverted to prefab default");
    Require(std::abs(scene.Find(instA)->color.g - 0.9f) < 1e-4f, "Color override retained after single-field revert");

    // Apply instA (new green color) -> instB must inherit green color while keeping its own emission=5.0 override
    std::vector<uint32_t> affected;
    Require(PrefabSystem::ApplyInstance(scene, assets, instA, &affected), "ApplyInstance succeeds");
    Require(PrefabSystem::ComputeOverrides(scene, assets, instA).empty(), "instA has zero overrides after Apply");
    Require(std::abs(scene.Find(instB)->color.g - 0.9f) < 1e-4f, "Sibling instB inherited applied color");
    Require(std::abs(scene.Find(instB)->emission - 5.0f) < 1e-4f, "Sibling instB preserved its own emission override");
    Require(std::abs(scene.Find(instB)->transform.position.x - (-5.0f)) < 1e-4f, "Sibling instB preserved world position");

    // Revert instB restores emission back to 0 while keeping world position
    Require(PrefabSystem::RevertInstance(scene, assets, instB), "RevertInstance succeeds");
    Require(std::abs(scene.Find(instB)->emission) < 1e-4f, "instB emission reverted");
    Require(std::abs(scene.Find(instB)->transform.position.x - (-5.0f)) < 1e-4f, "instB position preserved on Revert");

    // Rename prefab + .zref sidecar and verify GUID link still resolves
    const std::filesystem::path renamedPath = prefabsDir / "CrateRenamed.prefab";
    std::filesystem::rename(cratePath, renamedPath);
    std::filesystem::rename(cratePath.u8string() + ".zref", renamedPath.u8string() + ".zref");
    assets.Scan();

    scene.Find(instA)->emission = 3.0f;
    Require(PrefabSystem::ComputeOverrides(scene, assets, instA).size() == 1,
            "GUID link resolves after renaming prefab + .zref");
    Require(PrefabSystem::RevertInstance(scene, assets, instA), "Revert succeeds after rename via GUID");
    Require(std::abs(scene.Find(instA)->emission) < 1e-4f, "Reverted value matches renamed prefab");
}

void TestNestedPrefabsAndUnpackModes(const std::filesystem::path& dir) {
    const std::filesystem::path prefabsDir = dir / "Assets" / "Prefabs";
    std::filesystem::create_directories(prefabsDir);

    AssetManager assets(dir);
    Scene authoringScene;

    // Create inner prefab: Wheel.prefab
    GameObject wheel;
    wheel.name = "Wheel";
    wheel.color = {0.2f, 0.2f, 0.2f, 1.0f};
    const uint32_t wheelSrcId = authoringScene.Add(std::move(wheel));
    const std::filesystem::path wheelPath = prefabsDir / "Wheel.prefab";
    Require(PrefabSystem::SaveAndLinkPrefab(authoringScene, assets, wheelSrcId, wheelPath), "Save inner Wheel prefab");
    const std::string wheelGuid = assets.GuidFor("Assets/Prefabs/Wheel.prefab");

    // Create outer prefab: Car.prefab containing a linked Wheel instance as child
    GameObject car;
    car.name = "Car";
    car.color = {0.9f, 0.1f, 0.1f, 1.0f};
    const uint32_t carSrcId = authoringScene.Add(std::move(car));
    const uint32_t nestedWheelId = PrefabSystem::InstantiateLinked(authoringScene, assets, wheelGuid, {1.0f, 0.0f, 0.0f}, carSrcId);
    Require(nestedWheelId != 0, "Nested Wheel instantiated under Car");

    const std::filesystem::path carPath = prefabsDir / "Car.prefab";
    Require(PrefabSystem::SaveAndLinkPrefab(authoringScene, assets, carSrcId, carPath), "Save outer Car prefab");
    const std::string carGuid = assets.GuidFor("Assets/Prefabs/Car.prefab");

    // Instantiate two Cars in a fresh scene
    Scene playScene;
    const uint32_t car1 = PrefabSystem::InstantiateLinked(playScene, assets, carGuid, {0.0f, 0.0f, 0.0f});
    const uint32_t car2 = PrefabSystem::InstantiateLinked(playScene, assets, carGuid, {10.0f, 0.0f, 0.0f});
    Require(car1 != 0 && car2 != 0, "Two nested Car prefabs instantiated");

    uint32_t car1Wheel = 0;
    uint32_t car2Wheel = 0;
    for (const GameObject& obj : playScene.objects) {
        if (obj.parent == car1 && obj.name == "Wheel") car1Wheel = obj.id;
        if (obj.parent == car2 && obj.name == "Wheel") car2Wheel = obj.id;
    }
    Require(car1Wheel != 0 && car2Wheel != 0, "Both Cars expanded their nested Wheel prefabs");
    Require(playScene.Find(car1Wheel)->prefab &&
            playScene.Find(car1Wheel)->prefab->prefabGuid == wheelGuid &&
            playScene.Find(car1Wheel)->prefab->outerPrefabGuid == carGuid,
            "Nested Wheel preserves both inner Wheel GUID and outer Car GUID");

    // Modify and Apply the nested Wheel on Car1 -> Car2's nested Wheel updates automatically
    playScene.Find(car1Wheel)->color = {0.95f, 0.85f, 0.1f, 1.0f};
    Require(PrefabSystem::ApplyInstance(playScene, assets, car1Wheel), "Apply on nested Wheel propagates to sibling nested Wheel");
    Require(std::abs(playScene.Find(car2Wheel)->color.r - 0.95f) < 1e-4f,
            "Car2 nested Wheel inherited updated color from Wheel.prefab");

    // Shallow Unpack on Car1 breaks Car link but promotes nested Wheel to a standalone linked prefab
    Require(PrefabSystem::UnpackInstance(playScene, car1, false), "Shallow Unpack succeeds");
    Require(!playScene.Find(car1)->prefab.has_value(), "Car1 root link removed by Unpack");
    Require(playScene.Find(car1Wheel)->prefab.has_value() &&
            playScene.Find(car1Wheel)->prefab->prefabGuid == wheelGuid &&
            playScene.Find(car1Wheel)->prefab->outerPrefabGuid.empty(),
            "Shallow Unpack keeps nested Wheel linked and clears outer Car reference");

    // Completely Unpack on Car2 strips all prefab links including nested Wheel
    Require(PrefabSystem::UnpackInstance(playScene, car2, true), "Unpack Completely succeeds");
    Require(!playScene.Find(car2)->prefab.has_value() && !playScene.Find(car2Wheel)->prefab.has_value(),
            "Unpack Completely strips prefab links from entire nested subtree");
}

} // namespace

void RunPrefabTests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestLinkedPrefabOverridesApplyRevertAndGuidRename(tempRoot / "linked");
    TestNestedPrefabsAndUnpackModes(tempRoot / "nested");
}
