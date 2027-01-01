#include "../EngineRuntimeZeal/Debug.h"
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/Quaternion.h"
#include "../EngineRuntimeZeal/ZealTime.h"
#include "../EngineRuntimeZeal/Transform.h"
#include "../EngineRuntimeZeal/Vector3.h"
#include "../EngineRuntimeZeal/AssetRegistry.h"
#include "../EngineRuntimeZeal/SceneManager.h"
#include "../EngineRuntimeZeal/Animation.h"
#include "../EngineRuntimeZeal/AnimationStudio.h"
void TestAnimationStudio(const std::filesystem::path& dir);
#include "../EngineRuntimeZeal/CameraView.h"
#include "../EngineRuntimeZeal/RHI.h"
#include "../EngineRuntimeZeal/Mesh.h"
#include "../EngineRuntimeZeal/Material.h"
#include "../EngineRuntimeZeal/LightProbes.h"
#include "../EngineRuntimeZeal/Particles.h"
#include "../EngineRuntimeZeal/Audio.h"
#include "../EngineRuntimeZeal/ComponentReflection.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/ScriptRunner.h"

#include "ActionRegistry.h"
#include "AssetOperations.h"
#include "Assets.h"
#include "CollabCommand.h"
#include "CollabFrame.h"
#include "CollabPeerBridge.h"
#include "Component.h"
#include "EditCommand.h"
#include "EditorSelection.h"
#include "Input.h"
#include "InputState.h"
#include "LiveScripts.h"
#include "Model.h"
#include "Project.h"
#include "Scene.h"

#include <json.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

void RunPhysicsTests(const std::filesystem::path& tempRoot);
void RunDestructionTests(const std::filesystem::path& tempRoot);
void RunClothTests(const std::filesystem::path& tempRoot);
void RunCameraRigTests(const std::filesystem::path& tempRoot);
void RunUITests(const std::filesystem::path& tempRoot);
void RunCollabTests();
void RunPrefabTests(const std::filesystem::path& tempRoot);
void RunNavMeshTests(const std::filesystem::path& tempRoot);
void RunImpostorTests(const std::filesystem::path& tempRoot);
void RunGpuCullingTests();
void RunRenderV2Tests(const std::filesystem::path& tempRoot);
void RunPlayerBuildTests(const std::filesystem::path& tempRoot);
void RunSurvivalTests(const std::filesystem::path& tempRoot);
void RunCsgTests(const std::filesystem::path& tempRoot);

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("Test failed: ") + message);
    }
}

void WriteText(const std::filesystem::path& path, const std::string& content) {
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
    if (!out) throw std::runtime_error("Could not write test fixture: " + path.u8string());
}

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Could not read test fixture: " + path.u8string());
    return std::string(std::istreambuf_iterator<char>(in), {});
}


//  Vector3, Transform, and Quaternion

void TestMathAndQuaternionZYX() {
    Require(GetRuntimeApiVersion() >= 2, "runtime API version");

    const Vector3 origin;
    const Vector3 offset(3.f, 4.f, 0.f);
    Require(Vector3::Distance(origin, offset) == 5.f, "Vector3::Distance");
    Require(Vector3::Distance(offset.Normalized(), Vector3(.6f, .8f, 0.f)) < 1e-5f &&
                origin.Normalized() == origin,
            "Vector3::Normalized");
    Require(Vector3::Lerp(origin, offset, 2.f) == offset &&
                Vector3::Lerp(origin, offset, .5f) == Vector3(1.5f, 2.f, 0.f),
            "Vector3::Lerp");

    // Verify Quaternion::Euler matches Transform::Matrix() (intrinsic ZYX: Rz * Ry * Rx)
    // and roundtrips cleanly with Quaternion::ToEuler().
    const std::vector<Vector3> testAngles = {
        {0.f, 0.f, 0.f},
        {30.f, 0.f, 0.f},
        {0.f, 45.f, 0.f},
        {0.f, 0.f, 60.f},
        {25.f, 40.f, -35.f},
        {-55.f, 32.f, 110.f},
        {15.f, -65.f, 75.f},
        {80.f, -20.f, -140.f}
    };
    for (const Vector3& euler : testAngles) {
        const Quaternion q = Quaternion::Euler(euler);
        const Vector3 back = q.ToEuler();
        Require(Vector3::Distance(euler, back) < 1e-3f,
                "Quaternion::Euler -> ToEuler ZYX roundtrip");

        Transform t;
        t.rotation = glm::vec3(euler);
        const glm::mat3 transformMat(t.Matrix());
        const glm::mat3 quatMat = glm::mat3_cast(q.ToGLM());
        for (int c = 0; c < 3; ++c) {
            for (int r = 0; r < 3; ++r) {
                Require(std::abs(transformMat[c][r] - quatMat[c][r]) < 1e-4f,
                        "Quaternion::Euler matrix matches Transform::Matrix() ZYX order");
            }
        }
    }

    // Verify Transform::FromMatrix roundtrip with non-trivial rotation and scale
    Transform src;
    src.position = {3.5f, -2.f, 7.25f};
    src.rotation = {22.f, -38.f, 51.f};
    src.scale = {1.5f, 2.25f, 0.75f};
    const auto recovered = Transform::FromMatrix(src.Matrix());
    Require(recovered.has_value(), "Transform::FromMatrix succeeds");
    Require(glm::length(recovered->position - src.position) < 1e-4f, "Transform position roundtrip");
    Require(glm::length(recovered->rotation - src.rotation) < 1e-3f, "Transform rotation roundtrip");
    Require(glm::length(recovered->scale - src.scale) < 1e-4f, "Transform scale roundtrip");
}

// Scene serialization (zeal-scene & legacy), Upsert cycles Remove cleanup

void TestSceneSerializationAndBugFixes(const std::filesystem::path& folder) {
    static_assert(!std::is_copy_constructible_v<Model>, "GPU resources cannot be copied.");
    static_assert(std::is_nothrow_move_constructible_v<Model>, "GPU resources must be movable.");
    static_assert(std::has_virtual_destructor_v<FieldVisual>, "FieldVisual must have virtual destructor.");

    Scene scene;
    GameObject a;
    a.name = "Caja \"A\"";
    a.transform.position = {1, 2, 3};
    a.emission = 1.5f;
    const uint32_t first = scene.Add(a);
    const uint32_t second = scene.Add(a);
    Require(first != second, "independent IDs");

    scene.Find(second)->transform.position.x = 8.f;
    scene.Find(second)->scripts = {"Rotator"};
    Require(scene.Find(first)->transform.position.x == 1.f, "independent transforms");

    const auto sceneFile = folder / "roundtrip.zealscene";
    scene.Save(sceneFile);
    const auto savedDoc = nlohmann::json::parse(ReadText(sceneFile));
    Require(savedDoc.at("format") == "zeal-scene", "Scene::Save writes zeal-scene format");

    auto loaded = Scene::Load(sceneFile);
    Require(loaded.objects.size() == 2 && loaded.Find(second)->transform.position.x == 8.f,
            "Scene::Load restores transforms");
    Require(loaded.objects.front().name == a.name, "quoted names survive roundtrip");
    Require(loaded.objects.front().emission == 1.5f, "emission survives roundtrip");

    // Legacy myengine-scene backwards compatibility
    auto legacyDoc = savedDoc;
    legacyDoc["format"] = "myengine-scene";
    const auto legacyFile = folder / "legacy.zealscene";
    WriteText(legacyFile, legacyDoc.dump(2));
    const auto legacyLoaded = Scene::Load(legacyFile);
    Require(legacyLoaded.objects.size() == 2, "legacy myengine-scene loads cleanly");

    // Prefab roundtrip (zeal-prefab + legacy myengine-prefab)
    const auto prefabFile = folder / "roundtrip.prefab";
    Scene::SavePrefab(*scene.Find(second), prefabFile);
    const auto prefabDoc = nlohmann::json::parse(ReadText(prefabFile));
    Require(prefabDoc.at("format") == "zeal-prefab", "SavePrefab writes zeal-prefab format");
    const auto prefab = Scene::LoadPrefab(prefabFile);
    Require(prefab.id == 0 && prefab.scripts == std::vector<std::string>{"Rotator"} &&
                prefab.transform.position.x == 8.f,
            "LoadPrefab restores fields without ID");

    // Duplicate ID rejection
    auto invalidDoc = savedDoc;
    invalidDoc["objects"][1]["id"] = invalidDoc["objects"][0]["id"];
    WriteText(folder / "invalid.zealscene", invalidDoc.dump());
    bool rejected = false;
    try { Scene::Load(folder / "invalid.zealscene"); } catch (...) { rejected = true; }
    Require(rejected, "duplicate IDs rejected on load");

    // Bug fix: Scene::Upsert rejects ancestor cycles (2-node and 3-node)
    Scene hierarchy;
    GameObject n1; n1.name = "A"; const uint32_t idA = hierarchy.Add(n1);
    GameObject n2; n2.name = "B"; n2.parent = idA; const uint32_t idB = hierarchy.Add(n2);
    GameObject n3; n3.name = "C"; n3.parent = idB; const uint32_t idC = hierarchy.Add(n3);

    GameObject cyclic2 = *hierarchy.Find(idA);
    cyclic2.parent = idB;
    Require(!hierarchy.Upsert(cyclic2), "Scene::Upsert rejects 2-node parent cycle");

    GameObject cyclic3 = *hierarchy.Find(idA);
    cyclic3.parent = idC;
    Require(!hierarchy.Upsert(cyclic3), "Scene::Upsert rejects 3-node parent cycle");
    Require(hierarchy.Find(idA)->parent == 0, "rejected Upsert leaves hierarchy intact");
    hierarchy.ValidateHierarchy();

    // Bug fix: Scene::Remove clears dangling scriptObjects references (including descendants)
    Scene refs;
    GameObject switcher; switcher.name = "Switcher"; const uint32_t idSwitcher = refs.Add(switcher);
    GameObject doorRoot; doorRoot.name = "DoorRoot"; const uint32_t idDoorRoot = refs.Add(doorRoot);
    GameObject doorLeaf; doorLeaf.name = "DoorLeaf"; doorLeaf.parent = idDoorRoot; const uint32_t idDoorLeaf = refs.Add(doorLeaf);
    GameObject keeper; keeper.name = "Keeper"; const uint32_t idKeeper = refs.Add(keeper);

    refs.Find(idSwitcher)->scriptObjects["Interruptor"]["door"] = idDoorLeaf;
    refs.Find(idSwitcher)->scriptObjects["Interruptor"]["keep"] = idKeeper;
    refs.Find(idSwitcher)->scriptObjects["OnlyRemoved"]["target"] = idDoorRoot;

    Require(refs.Remove(idDoorRoot), "Scene::Remove removes parent and child");
    const GameObject* sw = refs.Find(idSwitcher);
    Require(sw != nullptr, "unrelated object remains");
    Require(sw->scriptObjects.count("OnlyRemoved") == 0, "empty scriptObjects map pruned after Remove");
    Require(sw->scriptObjects.at("Interruptor").count("door") == 0, "descendant reference cleared on Remove");
    Require(sw->scriptObjects.at("Interruptor").at("keep") == idKeeper, "valid reference preserved on Remove");

    // Bug fix: Collab concurrent ID allocation has zero collisions across peers
    Scene hostScene;
    Scene guestScene;
    hostScene.SetIdNamespace(1);
    guestScene.SetIdNamespace(2);

    const uint32_t hostObj1 = hostScene.Add(GameObject{});
    const uint32_t hostObj2 = hostScene.Add(GameObject{});
    const uint32_t guestObj1 = guestScene.Add(GameObject{});
    const uint32_t guestObj2 = guestScene.Add(GameObject{});

    Require(hostObj1 != guestObj1 && hostObj1 != guestObj2 &&
                hostObj2 != guestObj1 && hostObj2 != guestObj2,
            "peer-partitioned IDs never collide on concurrent creation");

    CollabMessage upsertGuest1;
    upsertGuest1.kind = CollabMessageKind::UpsertObject;
    upsertGuest1.object = *guestScene.Find(guestObj1);
    Require(ApplyCollabMessage(hostScene, upsertGuest1), "host applies guest upsert cleanly");
    Require(hostScene.Find(hostObj1) != nullptr && hostScene.Find(guestObj1) != nullptr,
            "host preserves both host and guest concurrently created objects");
}

// OBJ Importer pure CPU ReadOBJ

void TestObjImporter(const std::filesystem::path& folder) {
    WriteText(folder / "quad.obj", "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf -4 -3 -2 -1\n");
    const auto quad = ReadOBJ(folder / "quad.obj");
    Require(quad.size() == 6, "convex quad and negative indices");
    Require(std::abs(quad[0].normal.z - 1.f) < .001f, "computed face normals");

    WriteText(folder / "normal.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
    Require(ReadOBJ(folder / "normal.obj").size() == 3, "OBJ without UVs");

    WriteText(folder / "seam.obj",
              "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\n"
              "vt 0 0\nvt 1 0\nvt 0 1\nvt .25 .75\nvt 1 1\nvt .5 .5\n"
              "vn 0 0 1\nvn 0 1 0\nf 1/1/1 2/2/1 3/3/1\nf 1/4/2 4/5/2 2/6/2\n");
    const auto authored = ReadOBJ(folder / "seam.obj");
    const auto smooth = ReadOBJ(folder / "seam.obj", NormalsMode::Smooth);
    Require(authored.size() == smooth.size() && authored[0].normal.z == 1.f && authored[3].normal.y == 1.f,
            "default preserves authored normals");
    Require(glm::length(smooth[0].normal - smooth[3].normal) < 1e-5f,
            "smooth normals continuous across UV seam");

    WriteText(folder / "invalid.obj", "v 0 0 0\nf 1 2 9\n");
    bool rejected = false;
    try { ReadOBJ(folder / "invalid.obj"); } catch (...) { rejected = true; }
    Require(rejected, "out-of-range OBJ indices rejected");
}


// Component, ScriptTransform, Inactive hierarchy, Script templates & subfolders

void TestComponentsAndScripts(const std::filesystem::path& folder) {
    Scene scene;
    GameObject parent;
    parent.transform.position = {10, 2, 1};
    parent.transform.rotation.y = 90.f;
    parent.transform.scale = {2, 3, 4};
    const uint32_t parentId = scene.Add(parent);

    GameObject child;
    child.parent = parentId;
    const uint32_t childId = scene.Add(child);

    ScriptTransform bound(scene, childId);
    bound.SetPosition(Vector3(6, 4, -2));
    Require(Vector3::Distance(bound.GetPosition(), Vector3(6, 4, -2)) < 1e-4f,
            "ScriptTransform world position under rotated/scaled parent");
    bound.SetLocalPosition(Vector3(1, 0, 0));
    Require(Vector3::Distance(bound.GetPosition(), Vector3(10, 2, -1)) < 1e-4f,
            "ScriptTransform local position under rotated/scaled parent");

    // Inactive hierarchy check used by Play Mode script execution guard
    ScriptGameObject parentObj(scene, parentId);
    ScriptGameObject childObj(scene, childId);
    Require(childObj.IsActiveSelf() && childObj.IsActiveInHierarchy(), "initially active in hierarchy");
    parentObj.SetActive(false);
    Require(childObj.IsActiveSelf() && !childObj.IsActiveInHierarchy(),
            "deactivating parent deactivates child in hierarchy");
    parentObj.SetActive(true);
    Require(childObj.IsActiveInHierarchy(), "reactivating parent reactivates child in hierarchy");

    // Script template creation and overwrite protection
    const auto templateProject = folder / "ScriptTemplateTest";
    CreateScriptSource(templateProject, "SpinExample");
    const auto generated = templateProject / "Scripts/Script_SpinExample.cpp";
    bool protectedSource = false;
    try { CreateScriptSource(templateProject, "SpinExample"); } catch (const std::runtime_error&) { protectedSource = true; }
    Require(protectedSource && ReadText(generated).find("RegisterScript<Script_SpinExample>") != std::string::npos,
            "CreateScriptSource creates template exclusively");

    // Recursive subfolder discovery in LiveScripts::Sources
    const auto nested = templateProject / "Scripts/Subfolder/Script_Nested.cpp";
    WriteText(nested, "// nested script\n");
    const auto stamp = LiveScripts::Sources(templateProject / "Scripts");
    Require(stamp.count(generated) == 1 && stamp.count(nested) == 1,
            "LiveScripts::Sources discovers scripts in subfolders");
}

// Platform Abstraction Layer (PAL) & Project lifecycle
void TestPalAndProjects(const std::filesystem::path& folder) {
    Require(!Zeal::Platform::ExecutableDirectory().empty(), "PAL ExecutableDirectory");
    Require(!Zeal::Platform::UserConfigDirectory().empty(), "PAL UserConfigDirectory");
    Require(Zeal::Platform::PreferencesFilePath().filename() == "preferences.json",
            "PAL PreferencesFilePath uses JSON");
    Require(Zeal::Platform::ProcessId() != 0, "PAL ProcessId");
    Require(Zeal::Platform::MonotonicMilliseconds() > 0, "PAL MonotonicMilliseconds");

    // Atomic file write & replacement
    const auto atomicFile = folder / "pal" / "atomic.json";
    Zeal::Platform::WriteFileAtomic(atomicFile, "{\"v\":1}\n");
    Require(ReadText(atomicFile) == "{\"v\":1}\n", "PAL WriteFileAtomic creates file");
    Zeal::Platform::WriteFileAtomic(atomicFile, "{\"v\":2}\n");
    Require(ReadText(atomicFile) == "{\"v\":2}\n", "PAL WriteFileAtomic replaces file");
    Require(!std::filesystem::exists(folder / "pal" / "atomic.json.tmp"), "PAL leaves no .tmp file");

    // Exclusive creation
    const auto exclFile = folder / "pal" / "exclusive.txt";
    Zeal::Platform::CreateFileExclusive(exclFile, "hello");
    Require(ReadText(exclFile) == "hello", "PAL CreateFileExclusive writes content");
    bool existsRejected = false;
    try { Zeal::Platform::CreateFileExclusive(exclFile, "overwrite"); } catch (...) { existsRejected = true; }
    Require(existsRejected && ReadText(exclFile) == "hello", "PAL CreateFileExclusive rejects overwrite");

    // CopyString truncation
    char smallBuf[5];
    Zeal::Platform::CopyString(smallBuf, "ZealEngine");
    Require(std::string(smallBuf) == "Zeal", "PAL CopyString truncates safely");

    // Project create / open / collision protection
    const auto projDir = folder / "MyTestProject";
    const Project created = Project::Create(projDir);
    Require(created.Name() == "MyTestProject" && created.Root() == std::filesystem::absolute(projDir).lexically_normal(),
            "Project::Create initializes descriptor");
    const Project reopened = Project::Open(projDir / "MyTestProject.zeal");
    Require(reopened.Name() == "MyTestProject", "Project::Open reads descriptor");
    bool duplicateRejected = false;
    try { Project::Create(projDir); } catch (...) { duplicateRejected = true; }
    Require(duplicateRejected, "Project::Create refuses existing folder");
}


// Collab framing, commands, and session codes

void TestCollabProtocol() {
    std::string stream = MakeCollabFrame("{\"type\":\"hello\",\"name\":\"Alice\"}") +
                         MakeCollabFrame("{\"type\":\"lock_request\",\"objectId\":7}");
    const auto first = TryReadCollabFrame(stream);
    Require(first.has_value() && first->find("Alice") != std::string::npos, "TryReadCollabFrame first frame");
    const auto second = TryReadCollabFrame(stream);
    Require(second.has_value() && second->find("lock_request") != std::string::npos, "TryReadCollabFrame second frame");
    Require(!TryReadCollabFrame(stream).has_value() && stream.empty(), "TryReadCollabFrame drains buffer");

    SetTransformCommand cmd;
    cmd.objectId = 42;
    cmd.localTransform.position = {1.f, 2.f, 3.f};
    cmd.localTransform.rotation = {10.f, 20.f, 30.f};
    cmd.localTransform.scale = {2.f, 2.f, 2.f};
    const auto parsed = CollabMessageFromJson(TransformToJson(cmd));
    Require(parsed.has_value() && parsed->kind == CollabMessageKind::SetTransform &&
                parsed->transform.objectId == 42 &&
                glm::length(parsed->transform.localTransform.position - cmd.localTransform.position) < 1e-4f,
            "Collab SetTransform JSON roundtrip");

    const std::string code = CollabPeerBridge::NewCode();
    const auto normalized = CollabPeerBridge::NormalizeCode(code);
    Require(normalized.has_value() && normalized->size() == 16, "CollabPeerBridge session code valid");
    Require(!CollabPeerBridge::NormalizeCode("TOO-SHORT").has_value(), "CollabPeerBridge rejects short code");
}

// Runtime Time (global + dynamic channels) & Debug log handler

void TestTimeAndDebug() {
    Time::Reset();
    Require(Time::FrameCount() == 0, "Time::Reset clears frameCount");
    Require(Time::GetChannelCount() == 5, "Time has 5 default channels");
    Require(std::string(Time::GetChannelName(TimeChannels::World)) == "World", "World channel name");
    Require(Time::GetChannelIgnoresGlobal(TimeChannels::UI), "UI ignores global scale by default");
    Require(!Time::GetChannelIgnoresGlobal(TimeChannels::World), "World respects global scale");

    // Sandevistan scenario: World & Enemies slowed, Player full speed
    Time::SetChannelScale(TimeChannels::World, 0.1f);
    Time::SetChannelScale(TimeChannels::Enemies, 0.1f);
    Time::SetChannelScale(TimeChannels::Player, 1.0f);
    Time::BeginFrame(0.05f);

    Require(Time::FrameCount() == 1, "Time::BeginFrame increments frameCount");
    Require(std::abs(Time::UnscaledDeltaTime() - 0.05f) < 1e-6f, "UnscaledDeltaTime");
    Require(std::abs(Time::DeltaTimeFor(TimeChannels::World) - 0.005f) < 1e-6f, "World slow-mo dt");
    Require(std::abs(Time::DeltaTimeFor(TimeChannels::Player) - 0.05f) < 1e-6f, "Player full-speed dt");

    // Quantum Break scenario: World paused, dynamic custom channel + per-object scale
    Time::SetChannelScale(TimeChannels::World, 0.0f);
    const TimeChannelId bubble = Time::CreateChannel("TimeBubble", 0.5f, true);
    Require(bubble != TimeChannels::Invalid, "CreateChannel succeeds");
    Require(Time::CreateChannel("TimeBubble", 0.9f) == bubble, "CreateChannel deduplicates by name");
    Require(Time::FindChannel("TimeBubble") == bubble, "FindChannel finds custom channel");
    Require(std::string(Time::GetChannelName(bubble)) == "TimeBubble", "GetChannelName custom channel");

    Time::SetTimeScale(0.0f); // Global pause
    Require(std::abs(Time::DeltaTimeFor(TimeChannels::World)) < 1e-6f, "World frozen on global pause");
    Require(std::abs(Time::DeltaTimeFor(TimeChannels::UI) - 0.05f) < 1e-6f, "UI still runs on global pause");
    Require(std::abs(Time::DeltaTimeFor(bubble, 0.5f) - 0.0125f) < 1e-6f, "Custom ignoreGlobal channel * objectScale");

    // Debug log handler across DLL boundary
    struct CapturedLog {
        LogSeverity severity;
        std::string message;
    };
    std::vector<CapturedLog> logs;
    Debug::SetLogHandler(
        [](LogSeverity severity, const char* message, void* userData) {
            auto* out = static_cast<std::vector<CapturedLog>*>(userData);
            out->push_back({severity, message ? message : ""});
        },
        &logs);

    Debug::Log("hello");
    Debug::LogWarning("careful");
    Debug::LogError("boom");
    Debug::SetLogHandler(nullptr);

    Require(logs.size() == 3, "Debug captured 3 log messages");
    Require(logs[0].severity == LogSeverity::Info && logs[0].message == "hello", "Debug::Log info");
    Require(logs[1].severity == LogSeverity::Warning && logs[1].message == "careful", "Debug::LogWarning");
    Require(logs[2].severity == LogSeverity::Error && logs[2].message == "boom", "Debug::LogError");

    Time::Reset();
}

// GameModule linkage (EngineRuntimeZeal-only) & API contract verification

void TestGameModuleContractAndLinkage(const std::filesystem::path& folder) {
    Require(GetRuntimeApiVersion() == Zeal::kRuntimeApiVersion,
            "GetRuntimeApiVersion matches Zeal::kRuntimeApiVersion");
    Require(GetRuntimeApiVersion() >= 3, "Runtime API version bumped for runtime extraction");

    // Negative contract check: loading a DLL/SO that lacks ZealGameModuleApiVersion must fail.
    const std::filesystem::path exeDir = Zeal::Platform::ExecutableDirectory();
#if defined(_WIN32)
    const std::filesystem::path runtimeSharedLib = exeDir / "EngineRuntimeZeal.dll";
#else
    const std::filesystem::path runtimeSharedLib =
        exeDir / (std::string("libEngineRuntimeZeal") + Zeal::Platform::DynamicLibrary::SharedLibraryExtension());
#endif
    Require(std::filesystem::is_regular_file(runtimeSharedLib), "EngineRuntimeZeal shared library exists next to test binary");

    const std::filesystem::path badModuleDir = folder / "bad_module";
    std::filesystem::create_directories(badModuleDir);
    const std::filesystem::path badModuleCopy = badModuleDir / runtimeSharedLib.filename();
    std::filesystem::copy_file(runtimeSharedLib, badModuleCopy, std::filesystem::copy_options::overwrite_existing);

    bool rejectedMissingContract = false;
    try {
        LiveScripts badLoader;
        badLoader.Load(badModuleCopy);
    } catch (const std::exception& error) {
        rejectedMissingContract = std::string(error.what()).find("ZealGameModuleApiVersion") != std::string::npos;
    }
    Require(rejectedMissingContract, "LiveScripts::Load rejects module missing ZealGameModuleApiVersion");

    //End-to-end build & load of a GameModule linked solely against EngineRuntimeZeal.
    std::filesystem::path editorDir;
    std::filesystem::path probe = exeDir;
    for (int depth = 0; depth < 6; ++depth) {
        if (std::filesystem::is_regular_file(probe / "ZealEditor/GameModule.cpp")) {
            editorDir = probe / "ZealEditor";
            break;
        }
        if (!probe.has_parent_path() || probe.parent_path() == probe) break;
        probe = probe.parent_path();
    }
    Require(!editorDir.empty(), "Located ZealEditor/GameModule.cpp for GameModule build test");

    const std::filesystem::path scriptsDir = folder / "scripts";
    WriteText(scriptsDir / "Script_ContractProbe.cpp", R"cpp(
#include "Component.h"
#include "Debug.h"
#include "ZealTime.h"

namespace {
class ContractProbe : public Component {
public:
    using Component::Component;

    void Start() override {
        Debug::Log("ContractProbe::Start");
    }

    void Update(float deltaTime) override {
        const Vector3 pos = transform.GetLocalPosition();
        const float scaled = Time::DeltaTimeFor(TimeChannels::World);
        transform.SetLocalPosition(pos + Vector3(deltaTime + scaled, 0.0f, 0.0f));
    }
};

const bool registered = RegisterScript<ContractProbe>("ContractProbe");
}
)cpp");

    const std::filesystem::path builtModule = LiveScripts::Build(editorDir, scriptsDir);
    Require(std::filesystem::is_regular_file(builtModule), "LiveScripts::Build produced GameModule binary");

    LiveScripts live;
    live.Load(builtModule);

    const auto& types = live.Types();
    const auto it = types.find("ContractProbe");
    Require(it != types.end(), "GameModule registered ContractProbe script");

    Time::Reset();
    Time::BeginFrame(0.05f);
    Scene scene;
    GameObject obj;
    obj.name = "ProbeObj";
    const uint32_t id = scene.Add(obj);

    auto instance = it->second(ScriptGameObject(scene, id));
    Require(instance != nullptr, "GameModule factory created Component instance");
    instance->Start();
    instance->Update(0.5f);

    const GameObject* updated = scene.Find(id);
    Require(updated != nullptr, "Scene object still valid after script update");
    Require(std::abs(updated->transform.position.x - 0.55f) < 1e-4f,
            "GameModule script mutated Scene transform using EngineRuntimeZeal APIs");

    // Release script instance before LiveScripts unloads the module DLL.
    instance.reset();
    Time::Reset();
}

    void TestAssetGuidAndSubTreePrefabs(const std::filesystem::path& folder) 
    {
        //Asset guid (.zref) for when moving or renaming asset
        
        // Create a temporary project folder so the test never touches real project files
        const std::filesystem::path projRoot = folder / "proj";

        // Path for a dummy 3D model inside the temporary project
        const std::filesystem::path oldObj = projRoot / "Assets/Models/Rock.obj";

        // Write a minimal valid OBJ mesh (3 vertices + 1 triangle face) to test GUID tracking
        WriteText(oldObj, "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

        AssetRegistry registry;
        const std::string guid = registry.EnsureMetaAndRegister("Assets/Models/Rock.obj", oldObj);
        const std::filesystem::path oldZref = AssetRegistry::MetaPathFor(oldObj);
        Require(std::filesystem::is_regular_file(oldZref), ".zref sidecar created");
        Require(AssetRegistry::IsValidGuid(guid), "Generated GUID is valid 128-bit hex");

        // Simulate git mv to another folder and filename
        const std::filesystem::path newObj = projRoot / "Assets/Environment/Boulder.obj";
        std::filesystem::create_directories(newObj.parent_path());
        std::filesystem::rename(oldObj, newObj);
        std::filesystem::rename(oldZref, AssetRegistry::MetaPathFor(newObj));

        registry.Clear();
        const std::string movedGuid = registry.EnsureMetaAndRegister("Assets/Environment/Boulder.obj", newObj);
        Require(movedGuid == guid, "Moved asset kept the exact same GUID");
        Require(registry.ResolveKey(guid) == "Assets/Environment/Boulder.obj",
            "GUID resolves to moved/renamed asset");
        Require(registry.ResolveKey("guid:" + guid) == "Assets/Environment/Boulder.obj",
            "Prefixed guid: resolves to moved/renamed asset");

        // 2. Hierarchical subtree prefab + internal reference remapping
        Scene src;
        GameObject parent;
        parent.name = "Parent";
        const uint32_t parentId = src.Add(parent);

        GameObject child;
        child.name = "Child";
        child.parent = parentId;
        const uint32_t childId = src.Add(child);

        GameObject grand;
        grand.name = "GrandChild";
        grand.parent = childId;
        const uint32_t grandId = src.Add(grand);

        GameObject outside;
        outside.name = "Outside";
        const uint32_t outsideId = src.Add(outside);

        GameObject* childPtr = src.Find(childId);
        GameObjectReference internalRef;
        internalRef.id = grandId;
        GameObjectReference externalRef;
        externalRef.id = outsideId;
        childPtr->scriptFields["Switch"]["target"] = internalRef;
        childPtr->scriptFields["Switch"]["external"] = externalRef;

        const std::filesystem::path prefabPath = folder / "Tree.prefab";
        src.SavePrefabSubtree(parentId, prefabPath);

        const PrefabAsset prefab = Scene::LoadPrefabAsset(prefabPath);
        Require(prefab.objects.size() == 3, "Subtree prefab saved all 3 objects");

        // Instantiate twice in a fresh scene and verify independent IDs & internal refs
        Scene dst;
        const uint32_t rootA = dst.InstantiatePrefab(prefab, glm::vec3(1.0f, 0.0f, 0.0f));
        const uint32_t rootB = dst.InstantiatePrefab(prefab, glm::vec3(5.0f, 0.0f, 0.0f));
        Require(dst.objects.size() == 6, "Two prefab instances created 6 objects");
        Require(rootA != rootB, "Each instance gets distinct IDs");

        // Find each instance's Child and GrandChild
        uint32_t childA = 0, childB = 0, grandA = 0, grandB = 0;
        for (const GameObject& o : dst.objects)
        {
            if (o.parent == rootA) childA = o.id;
            else if (o.parent == rootB) childB = o.id;
        }
        for (const GameObject& o : dst.objects)
        {
            if (o.parent == childA) grandA = o.id;
            else if (o.parent == childB) grandB = o.id;
        }

        Require(childA != 0 && childB != 0 && grandA != 0 && grandB != 0,
            "Both instances preserved Parent -> Child -> GrandChild hierarchy");

        const ScriptFieldMap& fieldsA = dst.Find(childA)->scriptFields.at("Switch");
        const ScriptFieldMap& fieldsB = dst.Find(childB)->scriptFields.at("Switch");

        Require(fieldsA.find("external") == fieldsA.end(), "External ref stripped on save");
        Require(std::get<GameObjectReference>(fieldsA.at("target")).id == grandA,
            "Instance A remapped internal ref to grandA");
        Require(std::get<GameObjectReference>(fieldsB.at("target")).id == grandB,
            "Instance B remapped internal ref to grandB");

    }
    
    void TestInputAndActionMaps()
    {
        InputState state;
        ScopedScriptInput scoped(state);

        // Bind a multi-device action (Jump = Space or Gamepad South)
        Input::BindAction("Jump", { Key::Space, GamepadButton::South });

        //  idle + mouse position check
        InputSample frame1;
        frame1.mousePosition = Vector2(320.0f, 180.0f);
        state.Advance(frame1);

        Require(std::fabs(Input::GetMousePosition().x - 320.0f) < 0.001f &&
            std::fabs(Input::GetMousePosition().y - 180.0f) < 0.001f,
            "GetMousePosition returns current mouse coordinates");
        Require(!Input::GetAction("Jump"), "Action is false when idle");

        //  press Space -> Down is true
        InputSample frame2;
        frame2.keys[static_cast<std::size_t>(Key::Space)] = true;
        state.Advance(frame2);

        Require(Input::GetAction("Jump"), "Action held on press frame");
        Require(Input::GetActionDown("Jump"), "ActionDown true on press frame");
        Require(!Input::GetActionUp("Jump"), "ActionUp false on press frame");

        // keep Space held -> Down becomes false
        state.Advance(frame2);
        Require(Input::GetAction("Jump"), "Action stays held");
        Require(!Input::GetActionDown("Jump"), "ActionDown false while held");

        // release Space -> Up is true
        InputSample frame4;
        state.Advance(frame4);
        Require(!Input::GetAction("Jump"), "Action false on release");
        Require(Input::GetActionUp("Jump"), "ActionUp true on release");

        // cursor lock + Reset() unlocks cursor but keeps bindings
        Input::SetCursorLocked(true);
        Require(Input::IsCursorLocked(), "SetCursorLocked(true) locks cursor");
        state.Reset();
        Require(!Input::IsCursorLocked(), "Reset unlocks cursor");

        // same action still works with Gamepad after Reset()
        InputSample idleAfterReset;
        state.Advance(idleAfterReset);
        InputSample gamepadPress;
        gamepadPress.gamepad[static_cast<std::size_t>(GamepadButton::South)] = true;
        state.Advance(gamepadPress);
        Require(Input::GetActionDown("Jump"), "Gamepad binding triggers Jump after Reset");

        // ClearAction removes the binding
        Input::ClearAction("Jump");
        Require(!Input::GetAction("Jump"), "ClearAction removes binding");
    }

    void TestDebugDraw()
    {
        Debug::ClearDraw();

        // single-frame line  1 persistent ray  1 box (12 edges)  1 sphere (3 * 8 = 24 edges)
        Debug::DrawLine({ 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, 0.0f, true);
        Debug::DrawRay({ 0.0f, 0.0f, 0.0f }, { 0.0f, 2.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 1.0f }, 0.5f, false);
        Debug::DrawBox({ 0.0f, 0.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, { 0.0f, 0.0f, 1.0f, 1.0f }, 1.0f, true);
        Debug::DrawSphere({ 0.0f, 0.0f, 0.0f }, 1.0f, { 1.0f, 1.0f, 0.0f, 1.0f }, 0.0f, true, 8);

        Require(Debug::GetDrawLines().size() == 1 + 1 + 12 + 24, "Debug::Draw* queues expected line count");

        // After 0.25s 0s lines expire 1 + 24, 0.5s ray  and 1.0s box remain
        Debug::TickDraw(0.25f);
        Require(Debug::GetDrawLines().size() == 13, "Single-frame lines expire after first TickDraw");

        // After another 0.30s total 0.55s 0.5s ray expires, 1.0s box remains
        Debug::TickDraw(0.30f);
        Require(Debug::GetDrawLines().size() == 12, "Timed ray expires after its duration");

        Debug::ClearDraw();
        Require(Debug::GetDrawLines().empty(), "ClearDraw empties debug line queue");
    }

    void TestSceneManagerAsyncAndDontDestroy(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir / "Assets" / "Scenes");

        // Build Level1 and Level2 scene files on disk
        Scene level1;
        GameObject tempObj;
        tempObj.name = "Level1Only";
        level1.Add(tempObj);

        GameObject globalMgr;
        globalMgr.name = "GlobalAudioManager";
        const uint32_t mgrId = level1.Add(globalMgr);

        GameObject mgrChild;
        mgrChild.name = "MusicBus";
        mgrChild.parent = mgrId;
        level1.Add(mgrChild);

        Scene level2;
        GameObject l2Floor;
        l2Floor.name = "Level2Floor";
        level2.Add(l2Floor);
        level2.Save(dir / "Assets" / "Scenes" / "Level2.zealscene");

        int callbackCount = 0;
        auto onLoaded = [](void* userData) {
            int* count = static_cast<int*>(userData);
            (*count)++;
        };

        Scene activeScene = level1;
        SceneManager::Bind(&activeScene, dir, onLoaded, &callbackCount);
        SceneManager::SetActiveSceneName("Level1");

        // Mark GlobalAudioManager as DontDestroyOnLoad (its child MusicBus must survive too)
        ScriptGameObject mgrHandle(activeScene, mgrId);
        SceneManager::DontDestroyOnLoad(mgrHandle);
        Require(mgrHandle.IsDontDestroyOnLoad(), "DontDestroyOnLoad marks object");

        // Start async load by short name ("Level2")
        Require(SceneManager::LoadSceneAsync("Level2"), "LoadSceneAsync starts background load");

        // Pump until finished
        bool finished = false;
        for (int attempt = 0; attempt < 200; attempt++)
        {
            if (SceneManager::Pump())
            {
                finished = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        Require(finished, "Async scene load completes via Pump");
        Require(!SceneManager::IsLoading(), "IsLoading becomes false after completion");
        Require(SceneManager::GetProgress() >= 0.999f, "Progress reaches 1.0 after completion");
        Require(std::string(SceneManager::GetActiveSceneName()) == "Level2", "Active scene name updated to Level2");
        Require(callbackCount == 1, "SceneLoadedCallback invoked once");

        // Verify Level1Only is gone, Level2Floor exists, and GlobalAudioManager + MusicBus survived with valid parent link
        bool hasLevel1Only = false;
        bool hasLevel2Floor = false;
        uint32_t newMgrId = 0;
        uint32_t childParentId = 0;

        for (std::size_t i = 0; i < activeScene.objects.size(); i++)
        {
            const GameObject& obj = activeScene.objects[i];
            if (obj.name == "Level1Only") hasLevel1Only = true;
            if (obj.name == "Level2Floor") hasLevel2Floor = true;
            if (obj.name == "GlobalAudioManager") newMgrId = obj.id;
            if (obj.name == "MusicBus") childParentId = obj.parent;
        }

        Require(!hasLevel1Only, "Non-persistent Level1 objects are removed on scene switch");
        Require(hasLevel2Floor, "New Level2 objects are loaded");
        Require(newMgrId != 0, "DontDestroyOnLoad object survived scene transition");
        Require(childParentId == newMgrId, "DontDestroyOnLoad child kept its parent link after ID remap");

        SceneManager::Unbind();
    }

    void TestSkeletalAnimationGltf(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir);

        // Build a minimal valid glTF 2.0 + .bin with 2 bones (Root -> Tip), 1 skinned triangle, and 2 clips (Idle, Move).
        std::vector<uint8_t> bin;
        auto appendBytes = [&](const void* data, std::size_t size) -> std::size_t {
            while (bin.size() % 4 != 0) bin.push_back(0);
            const std::size_t offset = bin.size();
            const auto* bytes = static_cast<const uint8_t*>(data);
            bin.insert(bin.end(), bytes, bytes + size);
            return offset;
        };

        // 0: Positions (3 * vec3)
        const float positions[9] = { 0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 0.0f,  0.0f, 2.0f, 0.0f };
        const std::size_t posOff = appendBytes(positions, sizeof(positions));

        // 1: Normals (3 * vec3)
        const float normals[9] = { 0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f };
        const std::size_t normOff = appendBytes(normals, sizeof(normals));

        // 2: UVs (3 * vec2)
        const float uvs[6] = { 0.0f, 0.0f,  1.0f, 0.0f,  0.5f, 1.0f };
        const std::size_t uvOff = appendBytes(uvs, sizeof(uvs));

        // 3: JOINTS_0 (3 * u16vec4) -> v0/v1 bound to bone 0, v2 bound to bone 1
        const uint16_t joints[12] = { 0, 0, 0, 0,  0, 0, 0, 0,  1, 0, 0, 0 };
        const std::size_t jointsOff = appendBytes(joints, sizeof(joints));

        // 4: WEIGHTS_0 (3 * vec4)
        const float weights[12] = { 1, 0, 0, 0,  1, 0, 0, 0,  1, 0, 0, 0 };
        const std::size_t weightsOff = appendBytes(weights, sizeof(weights));

        // 5: Indices (3 * u16)
        const uint16_t indices[3] = { 0, 1, 2 };
        const std::size_t idxOff = appendBytes(indices, sizeof(indices));

        // 6: Inverse Bind Matrices (2 * mat4 column-major)
        // Root IBM = identity; Tip IBM = translate(0, -2, 0)
        const glm::mat4 ibms[2] = {
            glm::mat4(1.0f),
            glm::mat4(1.0f, 0.0f, 0.0f, 0.0f,
                      0.0f, 1.0f, 0.0f, 0.0f,
                      0.0f, 0.0f, 1.0f, 0.0f,
                      0.0f, -2.0f, 0.0f, 1.0f)
        };
        const std::size_t ibmOff = appendBytes(ibms, sizeof(ibms));

        // 7: Keyframe timestamps [0.0, 1.0]
        const float times[2] = { 0.0f, 1.0f };
        const std::size_t timeOff = appendBytes(times, sizeof(times));

        // 8: Idle Tip translations: (0,2,0) -> (0,2,0)
        const float idleTrans[6] = { 0.0f, 2.0f, 0.0f,  0.0f, 2.0f, 0.0f };
        const std::size_t idleOff = appendBytes(idleTrans, sizeof(idleTrans));

        // 9: Move Tip translations: (0,2,0) -> (0,6,0)
        const float moveTrans[6] = { 0.0f, 2.0f, 0.0f,  0.0f, 6.0f, 0.0f };
        const std::size_t moveOff = appendBytes(moveTrans, sizeof(moveTrans));

        const std::filesystem::path binPath = dir / "rig.bin";
        {
            std::ofstream out(binPath, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
            Require(static_cast<bool>(out), "Write rig.bin");
        }

        const nlohmann::json gltf = {
            {"asset", {{"version", "2.0"}}},
            {"buffers", {{{"uri", "rig.bin"}, {"byteLength", bin.size()}}}},
            {"bufferViews", {
                {{"buffer", 0}, {"byteOffset", posOff},     {"byteLength", sizeof(positions)}},
                {{"buffer", 0}, {"byteOffset", normOff},    {"byteLength", sizeof(normals)}},
                {{"buffer", 0}, {"byteOffset", uvOff},      {"byteLength", sizeof(uvs)}},
                {{"buffer", 0}, {"byteOffset", jointsOff},  {"byteLength", sizeof(joints)}},
                {{"buffer", 0}, {"byteOffset", weightsOff}, {"byteLength", sizeof(weights)}},
                {{"buffer", 0}, {"byteOffset", idxOff},     {"byteLength", sizeof(indices)}},
                {{"buffer", 0}, {"byteOffset", ibmOff},     {"byteLength", sizeof(ibms)}},
                {{"buffer", 0}, {"byteOffset", timeOff},    {"byteLength", sizeof(times)}},
                {{"buffer", 0}, {"byteOffset", idleOff},    {"byteLength", sizeof(idleTrans)}},
                {{"buffer", 0}, {"byteOffset", moveOff},    {"byteLength", sizeof(moveTrans)}}
            }},
            {"accessors", {
                {{"bufferView", 0}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}, {"min", {0, 0, 0}}, {"max", {1, 2, 0}}},
                {{"bufferView", 1}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}},
                {{"bufferView", 2}, {"componentType", 5126}, {"count", 3}, {"type", "VEC2"}},
                {{"bufferView", 3}, {"componentType", 5123}, {"count", 3}, {"type", "VEC4"}},
                {{"bufferView", 4}, {"componentType", 5126}, {"count", 3}, {"type", "VEC4"}},
                {{"bufferView", 5}, {"componentType", 5123}, {"count", 3}, {"type", "SCALAR"}},
                {{"bufferView", 6}, {"componentType", 5126}, {"count", 2}, {"type", "MAT4"}},
                {{"bufferView", 7}, {"componentType", 5126}, {"count", 2}, {"type", "SCALAR"}, {"min", {0.0f}}, {"max", {1.0f}}},
                {{"bufferView", 8}, {"componentType", 5126}, {"count", 2}, {"type", "VEC3"}},
                {{"bufferView", 9}, {"componentType", 5126}, {"count", 2}, {"type", "VEC3"}}
            }},
            {"meshes", {{
                {"name", "SkinnedTri"},
                {"primitives", {{
                    {"attributes", {
                        {"POSITION", 0}, {"NORMAL", 1}, {"TEXCOORD_0", 2},
                        {"JOINTS_0", 3}, {"WEIGHTS_0", 4}
                    }},
                    {"indices", 5}
                }}}
            }}},
            {"skins", {{
                {"inverseBindMatrices", 6},
                {"joints", {0, 1}}
            }}},
            {"nodes", {
                {{"name", "Root"}, {"children", {1}}, {"translation", {0.0f, 0.0f, 0.0f}}},
                {{"name", "Tip"},  {"translation", {0.0f, 2.0f, 0.0f}}},
                {{"name", "MeshNode"}, {"mesh", 0}, {"skin", 0}}
            }},
            {"scenes", {{{"nodes", {0, 2}}}}},
            {"scene", 0},
            {"animations", {
                {
                    {"name", "Idle"},
                    {"samplers", {{{"input", 7}, {"output", 8}, {"interpolation", "LINEAR"}}}},
                    {"channels", {{{"sampler", 0}, {"target", {{"node", 1}, {"path", "translation"}}}}}}
                },
                {
                    {"name", "Move"},
                    {"samplers", {{{"input", 7}, {"output", 9}, {"interpolation", "LINEAR"}}}},
                    {"channels", {{{"sampler", 0}, {"target", {{"node", 1}, {"path", "translation"}}}}}}
                }
            }}
        };

        const std::filesystem::path gltfPath = dir / "rig.gltf";
        {
            std::ofstream out(gltfPath);
            out << gltf.dump(2);
            Require(static_cast<bool>(out), "Write rig.gltf");
        }

        // Two primitives share a facial channel, but each has its own vertex range and material.
        {
            nlohmann::json face = gltf;
            face["materials"] = {{{"name", "Skin"}}, {{"name", "Lips"}}};
            face["accessors"].push_back({
                {"componentType", 5126}, {"type", "VEC3"}, {"count", 3},
                {"sparse", {{"count", 1},
                            {"indices", {{"bufferView", 5}, {"byteOffset", 4}, {"componentType", 5123}}},
                            {"values", {{"bufferView", 0}, {"byteOffset", 24}}}}}
            });
            nlohmann::json& mesh = face["meshes"][0];
            mesh["extras"]["targetNames"] = {"Smile"};
            mesh["primitives"][0]["material"] = 0;
            mesh["primitives"][0]["targets"] = {{{"POSITION", 0}}};
            nlohmann::json lips = mesh["primitives"][0];
            lips["material"] = 1;
            lips["targets"][0]["POSITION"] = 10;
            mesh["primitives"].push_back(lips);
            nlohmann::json& motion = face["animations"][0];
            motion["channels"][0]["target"] = {{"node", 2}, {"path", "weights"}};
            motion["samplers"][0]["output"] = 7;
            std::ofstream(dir / "face.gltf") << face.dump();
            const SkinnedModelAsset character = LoadGltfSkinnedAsset(dir / "face.gltf");
            Require(character.primitives.size() == 2 && character.primitives[1].firstVertex == 3 &&
                    character.primitives[1].materialSlot != character.primitives[0].materialSlot,
                    "Preserve each primitive and material");
            Require(character.deltas.size() == 6 && character.deltas[4].position.x == 0 &&
                    character.deltas[5].position.y == 2, "Unpack sparse deformations");
            std::vector<float> smile;
            SampleMorphWeights(character, character.clips[0], 0.5f, false, smile);
            Require(character.shapeNames.size() == 1 && character.shapeNames.front() == "Smile" &&
                    smile.size() == 1 && std::abs(smile.front() - 0.5f) < 0.001f, "Sample a shared shape once");
        }

        // A high joint index must survive loading a character without embedded clips.
        for (const int count : {127, 128, 129, 180}) {
            nlohmann::json large = gltf;
            large.erase("animations");
            large["skins"][0].erase("inverseBindMatrices");
            for (int i = 2; i < count; ++i) {
                large["nodes"].push_back({{"name", "Bone" + std::to_string(i)}});
                large["skins"][0]["joints"].push_back(i + 1);
            }
            large["buffers"][0]["uri"] = "large.bin";
            std::vector<uint8_t> bytes = bin;
            bytes[jointsOff + 8 * sizeof(uint16_t)] = static_cast<uint8_t>(count - 1);
            std::ofstream(dir / "large.bin", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            std::ofstream(dir / "large.gltf") << large.dump();
            const SkinnedModelAsset rig = LoadGltfSkinnedAsset(dir / "large.gltf");
            Require(rig.clips.empty() && rig.restMatrices.size() == static_cast<size_t>(count) &&
                    rig.vertices.back().joints.x == static_cast<uint32_t>(count - 1), "Joint count and rest palette");
        }
        // 1. Load glTF via cgltf
        SkinnedModelAsset asset = LoadGltfSkinnedAsset(gltfPath);
        Require(asset.vertices.size() == 3, "Loaded 3 skinned vertices");
        Require(asset.indices.size() == 3, "Loaded 3 indices");
        Require(asset.vertices[2].joints.x == 1u, "Vertex 2 bound to integer joint 1");
        Require(std::fabs(asset.vertices[2].weights.x - 1.0f) < 0.001f, "Vertex 2 weight normalized to 1");
        Require(asset.skeleton.bones.size() == 2, "Loaded 2 bones");
        Require(asset.skeleton.FindBoneIndex("Root") == 0, "Root bone at index 0");
        Require(asset.skeleton.FindBoneIndex("Tip") == 1, "Tip bone at index 1");
        Require(asset.skeleton.bones[1].parentIndex == 0, "Tip parent is Root");
        Require(asset.clips.size() == 2, "Loaded 2 animation clips");
        Require(asset.FindClipIndex("Idle") == 0 && asset.FindClipIndex("Move") == 1, "Found Idle and Move clips");

        // 2. Random-access EvaluateAtTime (Timeline scrubbing forward & backward)
        AnimatorInstance animator;
        Require(animator.EvaluateAtTime(asset, "Move", 0.0f, false), "EvaluateAtTime t=0");
        Require(std::fabs(animator.GetSkinMatrices()[1][3].y - 0.0f) < 0.001f, "Skin delta at t=0 is 0");

        Require(animator.EvaluateAtTime(asset, "Move", 0.5f, false), "EvaluateAtTime t=0.5");
        Require(std::fabs(animator.GetSkinMatrices()[1][3].y - 2.0f) < 0.001f, "Skin delta at t=0.5 is +2");

        Require(animator.EvaluateAtTime(asset, "Move", 1.0f, false), "EvaluateAtTime t=1.0");
        Require(std::fabs(animator.GetSkinMatrices()[1][3].y - 4.0f) < 0.001f, "Skin delta at t=1.0 is +4");

        Require(animator.EvaluateAtTime(asset, "Move", 0.25f, false), "EvaluateAtTime backward scrub t=0.25");
        Require(std::fabs(animator.GetSkinMatrices()[1][3].y - 1.0f) < 0.001f, "Skin delta at t=0.25 is +1");

        // 3. Socket world transform (GetBoneWorldMatrix)
        Require(animator.EvaluateAtTime(asset, "Move", 0.5f, false), "EvaluateAtTime for socket");
        glm::mat4 ownerWorld(1.0f);
        ownerWorld[3] = glm::vec4(10.0f, 0.0f, 0.0f, 1.0f);
        const glm::mat4 tipWorld = animator.GetBoneWorldMatrix(asset, "Tip", ownerWorld);
        Require(std::fabs(tipWorld[3].x - 10.0f) < 0.001f && std::fabs(tipWorld[3].y - 4.0f) < 0.001f,
            "GetBoneWorldMatrix returns ownerWorld * boneGlobalTransform");

        // 4. CrossFade + AnimationEvent + TimeChannels selective time
        asset.clips[1].events.push_back(AnimationEvent{ 0.30f, "Footstep" });
        int eventCount = 0;
        std::string lastEvent;
        struct EventCapture { int* count; std::string* last; } capture{ &eventCount, &lastEvent };
        auto onEvent = [](const char* name, void* ud) {
            auto* c = static_cast<EventCapture*>(ud);
            (*c->count)++;
            *c->last = name ? name : "";
        };

        Time::Reset();
        Time::SetChannelScale(TimeChannels::Enemies, 0.5f);
        animator.Play("Idle", true, 1.0f);
        animator.CrossFade("Move", 0.5f, true);

        // 5 frames of raw dt = 0.1s -> Enemies channel advances 5 * 0.05s = 0.25s (halfway through 0.5s fade)
        for (int i = 0; i < 5; ++i) {
            Time::BeginFrame(0.1f);
            animator.Update(asset, TimeChannels::Enemies, 1.0f, onEvent, &capture);
        }
        Require(animator.IsCrossFading(), "Animator is still crossfading at 0.25s / 0.5s");
        const float midY = animator.GetSkinMatrices()[1][3].y;
        Require(midY > 0.1f && midY < 0.9f, "CrossFade blends skin matrix between Idle and Move");
        Require(eventCount == 0, "Event at 0.30s not yet fired at 0.25s");

        // 5 more frames of raw dt = 0.1s -> Move reaches 0.50s (crosses 0.30s event & completes fade)
        for (int i = 0; i < 5; ++i) {
            Time::BeginFrame(0.1f);
            animator.Update(asset, TimeChannels::Enemies, 1.0f, onEvent, &capture);
        }
        Require(!animator.IsCrossFading(), "CrossFade completes at 0.50s");
        Require(eventCount == 1 && lastEvent == "Footstep", "AnimationEvent fired once when crossing timestamp");

        // Freeze Enemies time channel -> animation freezes
        const float frozenTime = animator.CurrentTime();
        Time::SetChannelScale(TimeChannels::Enemies, 0.0f);
        Time::BeginFrame(0.1f);
        animator.Update(asset, TimeChannels::Enemies, 1.0f, onEvent, &capture);
        Require(std::fabs(animator.CurrentTime() - frozenTime) < 0.0001f, "Frozen TimeChannel pauses AnimatorInstance");
        Time::Reset();

        // 5. Scene JSON round-trip for SkinnedMeshRendererComponent & AnimatorComponent
        Scene s;
        GameObject hero;
        hero.name = "Hero";
        hero.mesh.clear();
        hero.skinnedMesh = SkinnedMeshRendererComponent{};
        hero.skinnedMesh->modelAsset = "Assets/Hero.glb";
        hero.skinnedMesh->texture = "Assets/Hero.png";
        hero.skinnedMesh->color = glm::vec4(0.8f, 0.9f, 1.0f, 1.0f);
        hero.animator = AnimatorComponent{};
        hero.animator->clipName = "Move";
        hero.animator->speed = 1.25f;
        hero.animator->loop = false;
        hero.animator->playing = true;
        hero.animator->currentTime = 0.42f;
        hero.animator->defaultCrossFade = 0.25f;
        hero.animator->timeChannel = TimeChannels::Effects;
        hero.animator->events.push_back({ "Move", 0.30f, "Footstep" });
        const uint32_t heroId = s.Add(hero);

        const std::filesystem::path sceneFile = dir / "skinned.zealscene";
        s.Save(sceneFile);
        Scene loaded = Scene::Load(sceneFile);
        Require(loaded.objects.size() == 1, "Loaded skinned scene has 1 object");
        const GameObject& loadedHero = loaded.objects[0];
        Require(loadedHero.skinnedMesh.has_value() && loadedHero.skinnedMesh->modelAsset == "Assets/Hero.glb",
            "SkinnedMeshRendererComponent round-tripped");
        Require(loadedHero.animator.has_value() && loadedHero.animator->clipName == "Move"
            && std::fabs(loadedHero.animator->speed - 1.25f) < 0.001f
            && std::fabs(loadedHero.animator->defaultCrossFade - 0.25f) < 0.001f
            && loadedHero.animator->events.size() == 1u
            && loadedHero.animator->events[0].name == "Footstep"
            && loadedHero.animator->timeChannel == TimeChannels::Effects,
            "AnimatorComponent (including events & defaultCrossFade) round-tripped");

        // 6. Phase 5 (v1.1): Runtime Animator facade, CrossFade, GetBoneWorldMatrix & Component::OnEvent dispatch
        AssetManager animAssets(dir);
        loaded.Find(heroId)->skinnedMesh->modelAsset = gltfPath.filename().u8string();
        loaded.Find(heroId)->animator->clipName = "Idle";
        loaded.Find(heroId)->animator->currentTime = 0.0f;
        loaded.Find(heroId)->animator->speed = 1.0f;
        loaded.Find(heroId)->animator->loop = true;
        loaded.Find(heroId)->animator->timeChannel = TimeChannels::World;
        loaded.Find(heroId)->animator->events.clear();
        loaded.Find(heroId)->animator->events.push_back({ "Move", 0.25f, "CustomStep" });

        struct AnimEventProbe final : Component {
            int customStepHits = 0;
            explicit AnimEventProbe(ScriptGameObject o) : Component(o) {}
            void OnEvent(const char* name, const void* payload) override {
                if (name && std::string(name) == "CustomStep" && payload != nullptr) {
                    const auto* ev = static_cast<const AnimationEventPayload*>(payload);
                    if (ev->objectId == gameObject.Id()) ++customStepHits;
                }
            }
        };
        ScriptRunner animRunner;
        auto probePtr = std::make_unique<AnimEventProbe>(ScriptGameObject(loaded, heroId));
        AnimEventProbe* probe = probePtr.get();
        animRunner.Add(std::move(probePtr));
        animRunner.Step(0.016f);

        std::unordered_map<uint32_t, AnimatorInstance> instances;
        std::unordered_map<uint32_t, std::vector<glm::mat4>> palettes;
        Animator::Bind(&loaded, &animAssets, &instances);
        Require(Animator::Play(heroId, "Idle", true, 1.0f), "Animator::Play starts Idle clip");
        Time::Reset();
        Time::BeginFrame(0.05f);
        Animator::StepScene(loaded, animAssets, instances, palettes, &animRunner);
        Require(Animator::CrossFade(heroId, "Move", 0.2f, true), "Animator::CrossFade transitions to Move");
        Require(Animator::CurrentClip(heroId) == "Move" && Animator::IsPlaying(heroId),
                "Animator facade reports active Move clip");

        for (int f = 0; f < 10; ++f) {
            Time::BeginFrame(0.05f);
            Animator::StepScene(loaded, animAssets, instances, palettes, &animRunner);
        }
        Require(probe->customStepHits >= 1, "Animator::StepScene dispatches AnimatorComponent::events to Component::OnEvent");
        glm::mat4 boneMat(1.0f);
        Require(Animator::GetBoneWorldMatrix(heroId, "Tip", boneMat),
                "Animator::GetBoneWorldMatrix resolves bone socket matrix");
        Animator::Unbind();
        Time::Reset();
    }

    void TestCameraViewAndRhiTypes()
    {
        // Focal length (mm) <-> vertical FOV (deg) round-trip for standard cinema lenses
        const float lenses[] = { 24.0f, 35.0f, 50.0f, 85.0f };
        for (float mm : lenses)
        {
            const float fov = FocalLengthToFovDegrees(mm);
            const float back = FovDegreesToFocalLength(fov);
            Require(std::fabs(back - mm) < 0.001f, "FocalLength <-> FOV round-trip matches");
        }

        // CameraView + std140 CameraUniformData packing
        CameraView cam = CameraView::FromPerspective(
            glm::vec3(3.0f, 5.0f, 10.0f), glm::vec3(0.0f, 0.0f, -1.0f),
            50.0f, 16.0f / 9.0f, 0.1f, 500.0f, glm::vec2(1920.0f, 1080.0f));
        cam.focusDistance = 12.5f;
        cam.aperture = 1.8f;
        cam.jitter = glm::vec2(0.25f, -0.25f);

        const CameraUniformData ubo = CameraUniformData::FromView(cam, 4.5f);
        Require(sizeof(CameraUniformData) == 384, "CameraUniformData std140 size is 384 bytes");
        Require(std::fabs(ubo.positionAndNear.x - 3.0f) < 0.001f && std::fabs(ubo.positionAndNear.w - 0.1f) < 0.001f,
            "positionAndNear packed accurately");
        Require(std::fabs(ubo.forwardAndFar.z + 1.0f) < 0.001f && std::fabs(ubo.forwardAndFar.w - 500.0f) < 0.001f,
            "forwardAndFar packed accurately");
        Require(std::fabs(ubo.viewportAndJitter.x - 1920.0f) < 0.001f && std::fabs(ubo.viewportAndJitter.z - 0.25f) < 0.001f,
            "viewportAndJitter packed accurately");
        Require(std::fabs(ubo.lensParams.y - 12.5f) < 0.001f && std::fabs(ubo.lensParams.w - 4.5f) < 0.001f,
            "lensParams packed accurately");

        const glm::mat4 identityCheck = ubo.invViewProjection * ubo.viewProjection;
        Require(std::fabs(identityCheck[0][0] - 1.0f) < 0.001f && std::fabs(identityCheck[3][3] - 1.0f) < 0.001f,
            "invViewProjection is true inverse of viewProjection");

        // RHI RAII default-constructed & move safety without a GL context
        Zeal::RHI::GpuBuffer bufA;
        Require(!bufA.Valid() && bufA.Size() == 0, "Default GpuBuffer is empty");
        Zeal::RHI::GpuBuffer bufB(std::move(bufA));
        Require(!bufB.Valid(), "Moved empty GpuBuffer remains invalid");

        Zeal::RHI::Texture2D tex;
        Zeal::RHI::Cubemap cube;
        Zeal::RHI::Framebuffer fbo;
        Zeal::RHI::ShaderProgram prog;
        Zeal::RHI::ComputeShader comp;
        Require(!tex.Valid() && !cube.Valid() && !fbo.Valid() && !prog.Valid() && !comp.Valid(),
            "Default RHI handles are invalid and destruct cleanly without GL");
    }

    void TestGltfStaticMeshAndTangents(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir);

        // Build a static glTF 2.0 + .bin with 2 materials ("Wood", "Metal"), 2 nodes (node 1 translated +5 in X), and NO tangents
        std::vector<uint8_t> bin;
        auto appendBytes = [&](const void* data, std::size_t size) -> std::size_t {
            while (bin.size() % 4 != 0) bin.push_back(0);
            const std::size_t offset = bin.size();
            const auto* bytes = static_cast<const uint8_t*>(data);
            bin.insert(bin.end(), bytes, bytes + size);
            return offset;
        };

        const float positions[9] = { 0.0f, 0.0f, 0.0f,  2.0f, 0.0f, 0.0f,  0.0f, 2.0f, 0.0f };
        const std::size_t posOff = appendBytes(positions, sizeof(positions));

        const float normals[9] = { 0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f };
        const std::size_t normOff = appendBytes(normals, sizeof(normals));

        const float uvs[6] = { 0.0f, 0.0f,  1.0f, 0.0f,  0.0f, 1.0f };
        const std::size_t uvOff = appendBytes(uvs, sizeof(uvs));

        const uint16_t indices[3] = { 0, 1, 2 };
        const std::size_t idxOff = appendBytes(indices, sizeof(indices));

        {
            std::ofstream out(dir / "prop.bin", std::ios::binary);
            out.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
            Require(static_cast<bool>(out), "Write prop.bin");
        }

        const nlohmann::json gltf = {
            {"asset", {{"version", "2.0"}}},
            {"buffers", {{{"uri", "prop.bin"}, {"byteLength", bin.size()}}}},
            {"bufferViews", {
                {{"buffer", 0}, {"byteOffset", posOff},  {"byteLength", sizeof(positions)}},
                {{"buffer", 0}, {"byteOffset", normOff}, {"byteLength", sizeof(normals)}},
                {{"buffer", 0}, {"byteOffset", uvOff},   {"byteLength", sizeof(uvs)}},
                {{"buffer", 0}, {"byteOffset", idxOff},  {"byteLength", sizeof(indices)}}
            }},
            {"accessors", {
                {{"bufferView", 0}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}, {"min", {0, 0, 0}}, {"max", {2, 2, 0}}},
                {{"bufferView", 1}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}},
                {{"bufferView", 2}, {"componentType", 5126}, {"count", 3}, {"type", "VEC2"}},
                {{"bufferView", 3}, {"componentType", 5123}, {"count", 3}, {"type", "SCALAR"}}
            }},
            {"materials", {
                {{"name", "Wood"}},
                {{"name", "Metal"}}
            }},
            {"meshes", {
                {{"name", "Base"}, {"primitives", {{{"attributes", {{"POSITION", 0}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}}, {"indices", 3}, {"material", 0}}}}},
                {{"name", "Cap"},  {"primitives", {{{"attributes", {{"POSITION", 0}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}}, {"indices", 3}, {"material", 1}}}}}
            }},
            {"nodes", {
                {{"name", "BaseNode"}, {"mesh", 0}, {"translation", {0.0f, 0.0f, 0.0f}}},
                {{"name", "CapNode"},  {"mesh", 1}, {"translation", {5.0f, 0.0f, 0.0f}}}
            }},
            {"scenes", {{{"nodes", {0, 1}}}}},
            {"scene", 0}
        };

        const std::filesystem::path gltfPath = dir / "prop.gltf";
        {
            std::ofstream out(gltfPath);
            out << gltf.dump(2);
            Require(static_cast<bool>(out), "Write prop.gltf");
        }

        const MeshAsset asset = LoadGltfMeshAsset(gltfPath);
        Require(asset.vertices.size() == 6 && asset.indices.size() == 6, "Loaded 2 primitives (6 verts, 6 indices)");
        Require(asset.lods.size() == 1 && asset.lods[0].submeshes.size() == 2, "LOD0 has 2 multi-material submeshes");
        Require(asset.materialNames.size() == 2 && asset.materialNames[0] == "Wood" && asset.materialNames[1] == "Metal",
            "Preserved Wood and Metal material slots");
        Require(asset.lods[0].submeshes[0].materialSlot == 0 && asset.lods[0].submeshes[1].materialSlot == 1,
            "Submeshes bound to distinct material slots");
        Require(asset.lods[0].submeshes[1].baseVertex == 3, "Second submesh uses baseVertex = 3");

        // Verify node world transform applied (CapNode shifted +5 on X, so max X = 7)
        Require(std::fabs(asset.boundsMin.x - 0.0f) < 0.001f && std::fabs(asset.boundsMax.x - 7.0f) < 0.001f,
            "Node world transform reflected in bounds");
        Require(asset.boundsRadius > 3.5f, "Bounding sphere covers shifted geometry");

        // Verify computed tangents are unit-length, orthogonal to normal, and have valid handedness (+1/-1)
        for (const MeshVertex& v : asset.vertices)
        {
            const glm::vec3 t(v.tangent);
            Require(std::fabs(glm::length(t) - 1.0f) < 0.001f, "Tangent is unit length");
            Require(std::fabs(glm::dot(t, v.normal)) < 0.001f, "Tangent is orthogonal to normal");
            Require(std::fabs(std::fabs(v.tangent.w) - 1.0f) < 0.001f, "Tangent w stores +/-1 bitangent handedness");
        }

        // Verify OBJ Vertex -> MeshAsset bridge
        std::vector<Vertex> tri = {
            {{0, 0, 0}, {0, 0}, {0, 0, 1}},
            {{1, 0, 0}, {1, 0}, {0, 0, 1}},
            {{0, 1, 0}, {0, 1}, {0, 0, 1}}
        };
        const MeshAsset fromObj = BuildMeshAssetFromVertices(tri, "TestObj");
        Require(fromObj.lods.size() == 1 && fromObj.lods[0].submeshes.size() == 1 && fromObj.vertices.size() == 3,
            "BuildMeshAssetFromVertices creates indexed LOD0 MeshAsset with tangents");
    }

    void TestAutoLodsAndDitherSelection()
    {
        // Build a 16x16 subdivided planar grid (512 triangles) so meshoptimizer can simplify cleanly
        MeshAsset grid;
        const int side = 16;
        for (int z = 0; z <= side; ++z)
        {
            for (int x = 0; x <= side; ++x)
            {
                MeshVertex v;
                const float fx = static_cast<float>(x) / static_cast<float>(side) * 2.0f - 1.0f;
                const float fz = static_cast<float>(z) / static_cast<float>(side) * 2.0f - 1.0f;
                v.position = glm::vec3(fx, 0.05f * std::sin(fx * 3.14f) * std::cos(fz * 3.14f), fz);
                v.uv = glm::vec2(static_cast<float>(x) / static_cast<float>(side), static_cast<float>(z) / static_cast<float>(side));
                v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
                grid.vertices.push_back(v);
            }
        }
        for (int z = 0; z < side; ++z)
        {
            for (int x = 0; x < side; ++x)
            {
                const std::uint32_t i0 = static_cast<std::uint32_t>(z * (side + 1) + x);
                const std::uint32_t i1 = i0 + 1;
                const std::uint32_t i2 = i0 + static_cast<std::uint32_t>(side + 1);
                const std::uint32_t i3 = i2 + 1;
                grid.indices.push_back(i0); grid.indices.push_back(i2); grid.indices.push_back(i1);
                grid.indices.push_back(i1); grid.indices.push_back(i2); grid.indices.push_back(i3);
            }
        }
        SubMesh sub;
        sub.indexOffset = 0;
        sub.indexCount = static_cast<std::uint32_t>(grid.indices.size());
        sub.baseVertex = 0;
        sub.materialSlot = 0;
        sub.name = "Grid";
        MeshLod lod0;
        lod0.submeshes.push_back(sub);
        grid.lods.push_back(lod0);
        grid.materialNames.push_back("Grid");
        ComputeMeshTangents(grid);
        ComputeMeshBounds(grid);

        GenerateMeshLods(grid);
        Require(grid.lods.size() == 3, "GenerateMeshLods produced LOD0, LOD1, LOD2");

        const std::uint32_t c0 = grid.lods[0].submeshes[0].indexCount;
        const std::uint32_t c1 = grid.lods[1].submeshes[0].indexCount;
        const std::uint32_t c2 = grid.lods[2].submeshes[0].indexCount;
        Require(c0 == 512 * 3, "LOD0 kept full 512 triangles");
        Require(c1 < c0 && c2 < c1, "Triangle count strictly decreases from LOD0 -> LOD1 -> LOD2");

        // Camera close -> LOD0 (no fade), medium -> LOD1, far -> LOD2
        const LodSelection nearSel = SelectLodForCamera(grid.lods, glm::vec3(0.0f), 1.0f, glm::vec3(0.0f, 0.0f, 2.0f), 60.0f);
        Require(nearSel.primaryLod == 0 && nearSel.blend == 0.0f, "Close camera selects LOD0 without fade");

        const LodSelection midSel = SelectLodForCamera(grid.lods, glm::vec3(0.0f), 1.0f, glm::vec3(0.0f, 0.0f, 7.0f), 60.0f);
        Require(midSel.primaryLod == 1, "Medium distance camera selects LOD1");

        const LodSelection farSel = SelectLodForCamera(grid.lods, glm::vec3(0.0f), 1.0f, glm::vec3(0.0f, 0.0f, 25.0f), 60.0f);
        Require(farSel.primaryLod == 2 && farSel.blend == 0.0f, "Far camera selects LOD2");

        // Transition band just above LOD1 threshold (0.35): screenFraction ~ 0.38 -> dither cross-fade 0 -> 1
        const float halfTan = std::tan(glm::radians(30.0f));
        const float transitionDist = 1.0f / (0.38f * halfTan);
        const LodSelection fadeSel = SelectLodForCamera(grid.lods, glm::vec3(0.0f), 1.0f, glm::vec3(0.0f, 0.0f, transitionDist), 60.0f);
        Require(fadeSel.primaryLod == 0 && fadeSel.secondaryLod == 1 && fadeSel.blend > 0.0f && fadeSel.blend < 1.0f,
            "Transition band produces smooth dither blend between LOD0 and LOD1");
    }

    void TestMaterialAssetAndSceneSlots(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir / "Assets" / "Materials");

        // Save a StylizedToon material with extreme values to verify clamping on load
        MaterialAsset toon;
        toon.name = "HeroToon";
        toon.shader = MaterialShader::StylizedToon;
        toon.queue = RenderQueue::AlphaCutout;
        toon.albedoColor = glm::vec4(0.2f, 0.6f, 0.9f, 0.85f);
        toon.albedoMap = "Assets/Textures/hero.png";
        toon.metallic = 1.5f;   // should clamp to 1.0
        toon.roughness = 0.0f;  // should clamp to 0.04 (avoid GGX div-by-zero)
        toon.toonSteps = 4;
        toon.toonSmoothness = 0.1f;
        toon.rimColor = glm::vec3(1.0f, 0.8f, 0.4f);
        toon.rimStrength = 0.75f;
        toon.alphaCutoff = 0.4f;
        toon.doubleSided = true;

        const std::filesystem::path matPath = dir / "Assets" / "Materials" / "HeroToon.zealmat";
        toon.Save(matPath);
        const MaterialAsset loaded = MaterialAsset::Load(matPath);

        Require(loaded.name == "HeroToon", "Material name round-tripped");
        Require(loaded.shader == MaterialShader::StylizedToon, "MaterialShader::StylizedToon round-tripped");
        Require(loaded.queue == RenderQueue::AlphaCutout, "RenderQueue::AlphaCutout round-tripped");
        Require(std::fabs(loaded.metallic - 1.0f) < 0.001f, "Metallic clamped to 1.0");
        Require(std::fabs(loaded.roughness - 0.04f) < 0.001f, "Roughness clamped to 0.04 minimum");
        Require(loaded.toonSteps == 4 && std::fabs(loaded.rimStrength - 0.75f) < 0.001f, "Toon properties round-tripped");
        Require(loaded.doubleSided && std::fabs(loaded.alphaCutoff - 0.4f) < 0.001f, "Queue & culling flags round-tripped");

        // Verify GameObject::materials multi-slot round-trip in Scene JSON
        Scene s;
        GameObject prop;
        prop.name = "Chest";
        prop.materials = { "Assets/Materials/Wood.zealmat", "Assets/Materials/Metal.zealmat" };
        s.Add(prop);
        const std::filesystem::path sceneFile = dir / "mat_scene.zealscene";
        s.Save(sceneFile);
        const Scene loadedScene = Scene::Load(sceneFile);
        Require(loadedScene.objects.size() == 1 && loadedScene.objects[0].materials.size() == 2,
            "GameObject multi-material slot array persisted");
        Require(loadedScene.objects[0].materials[1] == "Assets/Materials/Metal.zealmat",
            "Second material slot matches");
    }

    void TestDecalComponentSerialization(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir);

        Scene s;
        GameObject bulletHole;
        bulletHole.name = "BulletHole";
        bulletHole.mesh.clear();
        bulletHole.decal = DecalComponent{};
        bulletHole.decal->texture = "Assets/Textures/bullet_hole.png";
        bulletHole.decal->color = glm::vec4(0.9f, 0.85f, 0.8f, 1.0f);
        bulletHole.decal->opacity = 0.85f;
        bulletHole.decal->normalAngleFade = 0.35f;
        bulletHole.decal->sortOrder = 5;
        s.Add(bulletHole);

        const std::filesystem::path sceneFile = dir / "decal_scene.zealscene";
        s.Save(sceneFile);
        const Scene loaded = Scene::Load(sceneFile);

        Require(loaded.objects.size() == 1 && loaded.objects[0].decal.has_value(),
            "DecalComponent persisted in Scene JSON");
        const DecalComponent& dc = *loaded.objects[0].decal;
        Require(dc.enabled && dc.texture == "Assets/Textures/bullet_hole.png", "Decal texture round-tripped");
        Require(std::fabs(dc.opacity - 0.85f) < 0.001f && std::fabs(dc.normalAngleFade - 0.35f) < 0.001f,
            "Decal opacity and normalAngleFade round-tripped");
        Require(dc.sortOrder == 5, "Decal sortOrder round-tripped");
    }

    void TestLightProbesSHL2AndSerialization(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir);

        // Bake a blue sky + dark warm ground probe and verify directional irradiance
        const glm::vec3 zenith(0.15f, 0.35f, 0.90f);
        const glm::vec3 horizon(0.45f, 0.60f, 0.85f);
        const glm::vec3 ground(0.10f, 0.08f, 0.06f);
        const glm::vec3 sunDir = glm::normalize(glm::vec3(0.4f, 0.85f, 0.3f));
        const glm::vec3 sunCol(1.0f, 0.95f, 0.85f);

        const SphericalHarmonicsL2 sh = SphericalHarmonicsL2::BakeSkyAndSun(zenith, horizon, ground, sunDir, sunCol);
        const glm::vec3 upIrr = sh.Evaluate(glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::vec3 downIrr = sh.Evaluate(glm::vec3(0.0f, -1.0f, 0.0f));
        Require(upIrr.b > upIrr.r, "Upward irradiance reflects blue sky");
        Require(glm::length(upIrr) > glm::length(downIrr), "Sky hemisphere is brighter than ground bounce");

        // Verify ProbeUniformData std140 packing
        const ProbeUniformData ubo = ProbeUniformData::FromSH(sh, sunDir, true);
        Require(sizeof(ProbeUniformData) == 10 * 16, "ProbeUniformData std140 size is 160 bytes");
        Require(ubo.skyParams.w > 0.5f, "ProbeUniformData marks SH active");

        // Verify LightProbeGroupComponent round-trip in Scene JSON
        Scene s;
        GameObject probeObj;
        probeObj.name = "HallwayProbes";
        probeObj.mesh.clear();
        probeObj.lightProbeGroup = LightProbeGroupComponent{};
        probeObj.lightProbeGroup->gridSize = glm::ivec3(3, 2, 4);
        probeObj.lightProbeGroup->spacing = glm::vec3(5.0f, 2.5f, 5.0f);
        probeObj.lightProbeGroup->bakedIrradiance = sh;
        probeObj.lightProbeGroup->baked = true;
        s.Add(probeObj);

        const std::filesystem::path sceneFile = dir / "probes.zealscene";
        s.Save(sceneFile);
        const Scene loaded = Scene::Load(sceneFile);
        Require(loaded.objects.size() == 1 && loaded.objects[0].lightProbeGroup.has_value(),
            "LightProbeGroupComponent persisted in Scene JSON");
        const LightProbeGroupComponent& lp = *loaded.objects[0].lightProbeGroup;
        Require(lp.baked && lp.gridSize == glm::ivec3(3, 2, 4), "Probe grid & baked flag round-tripped");
        const glm::vec3 reloadedUp = lp.bakedIrradiance.Evaluate(glm::vec3(0.0f, 1.0f, 0.0f));
        Require(glm::length(reloadedUp - upIrr) < 0.001f, "SH L2 coefficients round-tripped accurately");
    }

    void TestParticleSystemSimulationAndSerialization(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir);

        ParticleSystemComponent cfg;
        cfg.shape = EmitterShape::Cone;
        cfg.emissionRate = 20.0f;
        cfg.maxParticles = 200;
        cfg.startLifetimeMin = 0.4f;
        cfg.startLifetimeMax = 0.5f;
        cfg.startSpeedMin = 2.0f;
        cfg.startSpeedMax = 2.0f;
        cfg.gravity = -9.81f;
        cfg.startSize = 0.4f;
        cfg.endSize = 0.1f;
        cfg.flipbookCols = 2;
        cfg.flipbookRows = 2;
        cfg.additiveBlend = false;
        cfg.bursts.push_back(ParticleBurst{ 0.15f, 15 });

        ParticleSystemRuntime rt;
        const glm::mat4 emitterWorld(1.0f);

        // Simulate 0.30s -> should spawn ~6 from rate + 15 from burst at 0.15s
        for (int i = 0; i < 6; ++i)
            rt.Update(cfg, emitterWorld, 0.05f);
        Require(rt.ActiveCount() >= 20, "Emission rate + timed burst spawned expected particles");

        // Build instances with back-to-front sorting for alpha blend
        std::vector<ParticleInstanceGpu> instances;
        rt.BuildInstances(cfg, glm::vec3(0.0f, 0.0f, 10.0f), instances);
        Require(instances.size() == rt.ActiveCount(), "BuildInstances matches active count");
        Require(std::fabs(instances[0].uvRect.z - 0.5f) < 0.001f && std::fabs(instances[0].uvRect.w - 0.5f) < 0.001f,
            "Flipbook 2x2 UV scale is 0.5 x 0.5");

        // Stop emitting and advance past max lifetime -> all particles expire
        cfg.playing = false;
        for (int i = 0; i < 15; ++i)
            rt.Update(cfg, emitterWorld, 0.05f);
        Require(rt.ActiveCount() == 0, "All particles expire cleanly after lifetime");

        // Scene JSON round-trip
        Scene s;
        GameObject fx;
        fx.name = "SparksEmitter";
        fx.mesh.clear();
        cfg.playing = true;
        fx.particleSystem = cfg;
        s.Add(fx);

        const std::filesystem::path sceneFile = dir / "particles.zealscene";
        s.Save(sceneFile);
        const Scene loaded = Scene::Load(sceneFile);
        Require(loaded.objects.size() == 1 && loaded.objects[0].particleSystem.has_value(),
            "ParticleSystemComponent persisted in Scene JSON");
        const ParticleSystemComponent& lp = *loaded.objects[0].particleSystem;
        Require(lp.shape == EmitterShape::Cone && lp.bursts.size() == 1 && lp.bursts[0].count == 15,
            "Particle shape & bursts round-tripped");
        Require(lp.flipbookCols == 2 && lp.flipbookRows == 2 && !lp.additiveBlend,
            "Particle flipbook & blend mode round-tripped");
    }

    void TestSelectionAndCommandHistory()
    {
        Scene s;
        GameObject a;
        a.name = "CubeA";
        a.transform.position = glm::vec3(1.0f, 0.0f, 0.0f);
        const uint32_t idA = s.Add(a);

        GameObject b;
        b.name = "CubeB";
        b.transform.position = glm::vec3(2.0f, 0.0f, 0.0f);
        const uint32_t idB = s.Add(b);

        // SelectionService single, toggle, listener and invalid-id pruning
        SelectionService sel;
        int changeCount = 0;
        uint32_t lastActive = 0;
        sel.Subscribe([&](uint32_t active) {
            ++changeCount;
            lastActive = active;
        });

        sel.SelectSingle(idA);
        Require(sel.Count() == 1 && sel.Active() == idA && sel.Contains(idA), "SelectSingle sets active id");
        Require(changeCount == 1 && lastActive == idA, "Selection listener fired on SelectSingle");

        sel.Toggle(idB);
        Require(sel.Count() == 2 && sel.Active() == idB && sel.Contains(idA) && sel.Contains(idB),
            "Toggle adds second object to multi-selection");

        s.Remove(idB);
        sel.PruneInvalid(s);
        Require(sel.Count() == 1 && sel.Active() == idA && !sel.Contains(idB),
            "PruneInvalid removes deleted object from selection");

        // CommandHistory: continuous drag transforms merge into 1 single Undo step
        CommandHistory history;
        const uint64_t dragKey = CommandHistory::MakeMergeKey(idA, 1u);

        Transform t0 = s.Find(idA)->transform;
        Transform t1 = t0;
        t1.position.x = 5.0f;
        Transform t2 = t1;
        t2.position.x = 12.0f;

        std::vector<EditTransformCommand::Entry> step1;
        step1.push_back({idA, t0, t1});
        history.Execute(std::make_unique<EditTransformCommand>("Move CubeA", std::move(step1), dragKey), s);

        std::vector<EditTransformCommand::Entry> step2;
        step2.push_back({idA, t1, t2});
        history.Execute(std::make_unique<EditTransformCommand>("Move CubeA", std::move(step2), dragKey), s);

        Require(history.UndoStack().size() == 1, "Merged drag edits collapse into 1 undo step");
        Require(history.UndoName() == "Move CubeA", "Undo step exposes human-readable name");
        Require(std::fabs(s.Find(idA)->transform.position.x - 12.0f) < 0.001f, "Execute applied final dragged position");

        Require(history.Undo(s), "Undo succeeded");
        Require(std::fabs(s.Find(idA)->transform.position.x - 1.0f) < 0.001f,
            "Single Undo restores original pre-drag position");
        Require(history.CanRedo() && history.RedoName() == "Move CubeA", "Redo stack stores undone command");

        Require(history.Redo(s), "Redo succeeded");
        Require(std::fabs(s.Find(idA)->transform.position.x - 12.0f) < 0.001f, "Redo reapplies dragged position");

        // ModifyObjectsCommand JSON round-trip undo/redo
        const std::string beforeJson = Scene::EncodeObjectJson(*s.Find(idA));
        GameObject modified = *s.Find(idA);
        modified.name = "RenamedCubeA";
        modified.tag = "Hero";
        const std::string afterJson = Scene::EncodeObjectJson(modified);

        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
        deltas.push_back({idA, beforeJson, afterJson});
        history.Execute(std::make_unique<ModifyObjectsCommand>("Rename CubeA", std::move(deltas), 0ULL), s);
        Require(s.Find(idA)->name == "RenamedCubeA" && s.Find(idA)->tag == "Hero", "ModifyObjectsCommand executed");

        Require(history.Undo(s), "ModifyObjectsCommand undone");
        Require(s.Find(idA)->name == "CubeA" && s.Find(idA)->tag.empty(), "ModifyObjectsCommand restored original object");

        // SceneDiffCommand: no-op diff returns nullptr (no empty history entries)
        const Scene untouched = s;
        Require(SceneDiffCommand::CreateFromDiff("No-Op", untouched, s, {idA}, {idA}) == nullptr,
            "SceneDiffCommand::CreateFromDiff returns nullptr when scene did not change");

        // SceneDiffCommand: only records actually changed objects, not untouched ones
        Scene afterDiff = s;
        afterDiff.Find(idA)->materials.push_back("Assets/Materials/Wood.zealmat");
        std::unique_ptr<SceneDiffCommand> diffCmd =
            SceneDiffCommand::CreateFromDiff("Assign Mat Diff", s, afterDiff, {idA}, {idA});
        Require(diffCmd != nullptr && diffCmd->ModifiedCount() == 1 && diffCmd->AddedCount() == 0 && diffCmd->RemovedCount() == 0,
            "SceneDiffCommand stores only the 1 modified object");
        history.Execute(std::move(diffCmd), s);
        Require(s.Find(idA)->materials.size() == 1, "SceneDiffCommand executed material assignment");
        Require(history.Undo(s) && s.Find(idA)->materials.empty(), "SceneDiffCommand undone cleanly");

        // CreateObjectsCommand (parent + child) undo/redo preserves hierarchy & selection
        GameObject child;
        child.name = "ChildC";
        child.parent = idA;
        const uint32_t idC = s.Add(std::move(child));
        history.PushExecuted(CreateObjectsCommand::FromSceneObjects("Create ChildC", s, {idC}, {}, {idA}, {idC}));
        std::vector<uint32_t> restoredSel;
        bool hasSel = false;
        Require(history.Undo(s, &restoredSel, &hasSel) && s.Find(idC) == nullptr && hasSel && restoredSel.size() == 1 && restoredSel[0] == idA,
            "CreateObjectsCommand Undo removed object and restored prior selection");
        Require(history.Redo(s, &restoredSel, &hasSel) && s.Find(idC) != nullptr && s.Find(idC)->parent == idA && hasSel && restoredSel[0] == idC,
            "CreateObjectsCommand Redo restored object, parent, and selection");

        // ReparentObjectsCommand undo/redo
        GameObject parentB;
        parentB.name = "ParentB";
        const uint32_t idParentB = s.Add(std::move(parentB));
        const uint32_t prevParent = s.Find(idC)->parent;
        const Transform prevLocal = s.Find(idC)->transform;
        Require(s.SetParent(idC, idParentB), "SetParent to idParentB succeeded");
        std::vector<ReparentObjectsCommand::Entry> reparentEntries;
        reparentEntries.push_back({idC, prevParent, prevLocal, s.Find(idC)->parent, s.Find(idC)->transform});
        history.PushExecuted(std::make_unique<ReparentObjectsCommand>("Reparent ChildC", std::move(reparentEntries)));
        Require(history.Undo(s) && s.Find(idC)->parent == idA, "ReparentObjectsCommand Undo restored original parent");
        Require(history.Redo(s) && s.Find(idC)->parent == idParentB, "ReparentObjectsCommand Redo reapplied new parent");

        // DeleteObjectsCommand (subtree + script ref + dayNight cleanup) undo/redo
        s.Find(idA)->scriptObjects["FollowScript"]["target"] = idC;
        s.dayNight.sun = idParentB;
        s.dayNight.enabled = true;
        const DeleteObjectsCommand::Capture delCap = DeleteObjectsCommand::CaptureBeforeDelete(s, {idParentB});
        Require(s.Remove(idParentB), "Scene::Remove removed idParentB and child idC");
        Require(s.Find(idParentB) == nullptr && s.Find(idC) == nullptr, "Subtree removed");
        Require(s.Find(idA)->scriptObjects.empty() && !s.dayNight.enabled, "Dangling script ref and dayNight cleared");
        history.PushExecuted(DeleteObjectsCommand::FinalizeAfterDelete("Delete Subtree", delCap, s, {idParentB}, {}));
        Require(history.Undo(s), "DeleteObjectsCommand Undo succeeded");
        Require(s.Find(idParentB) != nullptr && s.Find(idC) != nullptr && s.Find(idC)->parent == idParentB,
            "DeleteObjectsCommand Undo restored full parent+child subtree");
        Require(s.Find(idA)->scriptObjects["FollowScript"]["target"] == idC && s.dayNight.enabled && s.dayNight.sun == idParentB,
            "DeleteObjectsCommand Undo restored external script ref and dayNight link");
        Require(history.Redo(s) && s.Find(idParentB) == nullptr && s.Find(idC) == nullptr,
            "DeleteObjectsCommand Redo removed subtree again");

        // ModifySceneSettingsCommand merge test
        const SceneLighting l0 = s.lighting;
        SceneLighting l1 = l0; l1.ambientIntensity = 0.5f;
        SceneLighting l2 = l0; l2.ambientIntensity = 1.25f;
        const uint64_t lightKey = CommandHistory::MakeMergeKey(0u, 9002u);
        history.Execute(std::make_unique<ModifySceneSettingsCommand>("Ambient", l0, l1, std::nullopt, std::nullopt, lightKey), s);
        const std::size_t depthAfterFirst = history.UndoStack().size();
        history.Execute(std::make_unique<ModifySceneSettingsCommand>("Ambient", l1, l2, std::nullopt, std::nullopt, lightKey), s);
        Require(history.UndoStack().size() == depthAfterFirst, "ModifySceneSettingsCommand merged continuous edits");
        Require(history.Undo(s) && std::fabs(s.lighting.ambientIntensity - l0.ambientIntensity) < 0.001f,
            "Single Undo restored original ambientIntensity");
    }

    void TestActionRegistryAndGuidPathResolution(const std::filesystem::path& dir)
    {
        // ActionRegistry: register, canRun guard, trigger, bilingual search
        ActionRegistry actions;
        bool allowDuplicate = false;
        int duplicateCalls = 0;
        actions.Register({"edit.duplicate", "Duplicate", "Duplicar", "Edit", "Ctrl+D",
                          [&]() { return allowDuplicate; },
                          [&]() { ++duplicateCalls; }});
        actions.Register({"object.create_cube", "Create Cube", "Crear cubo", "GameObject", "",
                          []() { return true; },
                          []() {}});

        Require(!actions.CanRun("edit.duplicate"), "canRun guard blocks disabled action");
        Require(!actions.Trigger("edit.duplicate") && duplicateCalls == 0, "Disabled action does not run");

        allowDuplicate = true;
        Require(actions.CanRun("edit.duplicate"), "Enabled action reports CanRun=true");
        Require(actions.Trigger("edit.duplicate") && duplicateCalls == 1, "Trigger invokes action callback");

        const std::vector<const EditorAction*> esMatches = actions.Search("duplicar", true);
        Require(esMatches.size() == 1 && esMatches[0]->id == "edit.duplicate", "Spanish Command Palette search works");
        const std::vector<const EditorAction*> enMatches = actions.Search("cube", false);
        Require(enMatches.size() == 1 && enMatches[0]->id == "object.create_cube", "English Command Palette search works");

        // AssetManager::Path resolves GUIDs to the real file path on disk
        std::filesystem::create_directories(dir / "Assets" / "Materials");
        const std::filesystem::path matFile = dir / "Assets" / "Materials" / "Steel.zealmat";
        MaterialAsset steel;
        steel.name = "Steel";
        steel.Save(matFile);

        AssetManager manager(dir);
        const std::string guid = manager.GuidFor("Assets/Materials/Steel.zealmat");
        Require(!guid.empty(), "Scanned .zealmat received a persistent GUID");
        const std::filesystem::path resolvedByGuid = manager.Path(guid);
        Require(std::filesystem::equivalent(resolvedByGuid, matFile),
            "AssetManager::Path resolves GUID directly to the file on disk");
        const MaterialAsset* loadedByGuid = manager.GetMaterial(guid);
        Require(loadedByGuid != nullptr && loadedByGuid->name == "Steel",
            "AssetManager::GetMaterial loads material via GUID");
    }

    void TestComponentReflectionCopyPasteAndMultiEdit()
    {
        // Copy / Paste LightComponent via FieldCaptureVisitor & FieldApplyMapVisitor
        LightComponent srcLight;
        srcLight.type = LightType::Spot;
        srcLight.color = glm::vec3(0.2f, 0.7f, 1.0f);
        srcLight.intensity = 6.5f;
        srcLight.range = 42.0f;
        srcLight.innerAngle = 15.0f;
        srcLight.outerAngle = 35.0f;
        srcLight.followCamera = true;

        FieldCaptureVisitor capture;
        ReflectComponent(capture, srcLight);
        Require(capture.captured.count("intensity") == 1 && capture.captured.count("outerAngle") == 1,
            "FieldCaptureVisitor captured LightComponent fields");

        LightComponent dstLight;
        FieldApplyMapVisitor pasteVisitor(capture.captured);
        ReflectComponent(pasteVisitor, dstLight);
        Require(dstLight.type == LightType::Spot && std::fabs(dstLight.intensity - 6.5f) < 0.001f &&
                    std::fabs(dstLight.range - 42.0f) < 0.001f && dstLight.followCamera,
            "FieldApplyMapVisitor pasted full LightComponent state");

        // Multi-object single-field edit preserves unrelated fields on sibling objects
        LightComponent siblingLight;
        siblingLight.type = LightType::Point;
        siblingLight.color = glm::vec3(1.0f, 0.2f, 0.1f);
        siblingLight.intensity = 2.0f;
        siblingLight.range = 10.0f;

        FieldApplySingleVisitor multiEdit("intensity", 9.25f);
        ReflectComponent(multiEdit, siblingLight);
        Require(multiEdit.Applied() && std::fabs(siblingLight.intensity - 9.25f) < 0.001f,
            "FieldApplySingleVisitor updated target field");
        Require(siblingLight.type == LightType::Point && std::fabs(siblingLight.color.x - 1.0f) < 0.001f &&
                    std::fabs(siblingLight.range - 10.0f) < 0.001f,
            "Multi-edit preserved sibling object's other fields");

        // Verify DecalComponent & RigidBodyComponent reflection round-trip
        DecalComponent decal;
        FieldApplySingleVisitor decalTexEdit("texture", AssetReference{"Assets/Textures/scorch.png", AssetRefKind::Texture});
        ReflectComponent(decalTexEdit, decal);
        Require(decal.texture == "Assets/Textures/scorch.png", "Decal texture updated via FieldVisual reflection");

        RigidBodyComponent rb;
        FieldApplySingleVisitor massEdit("mass", 15.0f);
        ReflectComponent(massEdit, rb);
        Require(std::fabs(rb.mass - 15.0f) < 0.001f, "RigidBody mass updated via FieldVisual reflection");

        // Verify PlayerComponent, SkinnedMeshRendererComponent & LightProbeGroupComponent reflection
        PlayerComponent player;
        FieldApplySingleVisitor speedEdit("speed", 11.5f);
        ReflectComponent(speedEdit, player);
        Require(std::fabs(player.speed - 11.5f) < 0.001f, "PlayerComponent speed updated via reflection");

        SkinnedMeshRendererComponent skinned;
        FieldApplySingleVisitor modelEdit("modelAsset", AssetReference{"Assets/Models/hero.glb", AssetRefKind::Mesh});
        ReflectComponent(modelEdit, skinned);
        Require(skinned.modelAsset == "Assets/Models/hero.glb", "SkinnedMesh modelAsset updated via reflection");

        LightProbeGroupComponent lpg;
        FieldApplySingleVisitor gridEdit("gridX", 8);
        ReflectComponent(gridEdit, lpg);
        Require(lpg.gridSize.x == 8, "LightProbeGroup gridX updated via reflection");
    }

    void TestAssetOperationsAndSearchQuery(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir / "External");
        const std::filesystem::path extTex = dir / "External" / "brick.png";
        const std::filesystem::path extScript = dir / "External" / "Script_Spin.cpp";
        {
            std::ofstream(extTex) << "PNG";
            std::ofstream(extScript) << "// script";
        }

        const std::filesystem::path projRoot = dir / "Proj";
        std::filesystem::create_directories(projRoot);

        // External file drop routing
        const AssetOperations::ImportSummary imp =
            AssetOperations::ImportExternalFiles(projRoot, {extTex, extScript});
        Require(imp.importedCount == 2 && imp.errors.empty(), "ImportExternalFiles imported texture & script");
        Require(std::filesystem::is_regular_file(projRoot / "Assets/Textures/brick.png"), "Texture routed to Assets/Textures");
        Require(std::filesystem::is_regular_file(projRoot / "Scripts/Script_Spin.cpp"), "Script routed to Scripts/");

        // Create material, scan GUID, rename preserving GUID, duplicate with new GUID, delete
        std::string matKey, err;
        Require(AssetOperations::CreateMaterialFile(projRoot, "Gold", matKey, err), "CreateMaterialFile created .zealmat");
        AssetManager mgr(projRoot);
        const std::string originalGuid = mgr.GuidFor(matKey);
        Require(!originalGuid.empty(), "Created material received GUID");

        std::string renamedKey;
        Require(AssetOperations::RenameAssetPreservingGuid(projRoot, matKey, "GoldPolished", renamedKey, err),
            "RenameAssetPreservingGuid succeeded");
        mgr.Scan();
        Require(mgr.GuidFor(renamedKey) == originalGuid, "Renamed asset preserved exact GUID");

        std::string dupKey;
        Require(AssetOperations::DuplicateAssetFile(projRoot, renamedKey, dupKey, err), "DuplicateAssetFile succeeded");
        mgr.Scan();
        const std::string dupGuid = mgr.GuidFor(dupKey);
        Require(!dupGuid.empty() && dupGuid != originalGuid, "Duplicated asset received distinct fresh GUID");

        Require(AssetOperations::DeleteAssetFile(projRoot, dupKey, err), "DeleteAssetFile removed duplicate");
        Require(!std::filesystem::exists(projRoot / dupKey), "Deleted file removed from disk");

        // Starter scene template has light, camera, ground
        const Scene starter = AssetOperations::CreateStarterScene();
        Require(starter.objects.size() == 3, "Starter scene creates light, camera, and ground");

        // Unity-style t:type search query matching
        AssetEntry matEntry{"Assets/Materials/GoldPolished.zealmat", "GoldPolished", AssetKind::Material, originalGuid};
        AssetEntry texEntry{"Assets/Textures/brick.png", "brick", AssetKind::Texture, ""};
        Require(AssetOperations::MatchesAssetQuery(matEntry, "t:mat gold"), "t:mat + name matches Material");
        Require(!AssetOperations::MatchesAssetQuery(texEntry, "t:mat"), "t:mat excludes Texture");
        Require(AssetOperations::MatchesAssetQuery(texEntry, "t:texture brick"), "t:texture + name matches Texture");
    }

    void WriteSyntheticWav(const std::filesystem::path& path, uint32_t sampleRate, float durationSeconds)
    {
        const uint16_t numChannels = 1;
        const uint16_t bitsPerSample = 16;
        const uint32_t numSamples = static_cast<uint32_t>(static_cast<float>(sampleRate) * durationSeconds);
        const uint32_t dataBytes = numSamples * numChannels * (bitsPerSample / 8u);
        const uint32_t riffChunkSize = 36u + dataBytes;
        const uint32_t byteRate = sampleRate * numChannels * (bitsPerSample / 8u);
        const uint16_t blockAlign = numChannels * (bitsPerSample / 8u);
        const uint16_t audioFormat = 1;
        const uint32_t fmtChunkSize = 16;

        std::ofstream out(path, std::ios::binary);
        Require(static_cast<bool>(out), "Open synthetic WAV for write");
        out.write("RIFF", 4);
        out.write(reinterpret_cast<const char*>(&riffChunkSize), 4);
        out.write("WAVE", 4);
        out.write("fmt ", 4);
        out.write(reinterpret_cast<const char*>(&fmtChunkSize), 4);
        out.write(reinterpret_cast<const char*>(&audioFormat), 2);
        out.write(reinterpret_cast<const char*>(&numChannels), 2);
        out.write(reinterpret_cast<const char*>(&sampleRate), 4);
        out.write(reinterpret_cast<const char*>(&byteRate), 4);
        out.write(reinterpret_cast<const char*>(&blockAlign), 2);
        out.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
        out.write("data", 4);
        out.write(reinterpret_cast<const char*>(&dataBytes), 4);

        for (uint32_t i = 0; i < numSamples; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
            const int16_t sample = static_cast<int16_t>(std::sin(2.0f * 3.14159265f * 440.0f * t) * 8000.0f);
            out.write(reinterpret_cast<const char*>(&sample), 2);
        }
        Require(static_cast<bool>(out), "Flush synthetic WAV");
    }

    void TestAudioSystemHeadless(const std::filesystem::path& dir)
    {
        std::filesystem::create_directories(dir / "Assets" / "Audio");
        const std::filesystem::path wavPath = dir / "Assets" / "Audio" / "tone.wav";
        WriteSyntheticWav(wavPath, 44100u, 1.0f);
        const AnimationCurve envelope = AnalyzeDialogue(wavPath);
        Require(envelope.keys.size() >= 50 && envelope.keys.back().value == 0, "RMS voice curve with closed final mouth");

        // Scan WAV as AssetKind::Audio with persistent GUID + probe duration
        AssetManager mgr(dir);
        const std::string clipKey = "Assets/Audio/tone.wav";
        const std::string clipGuid = mgr.GuidFor(clipKey);
        Require(!clipGuid.empty(), "Audio clip received persistent GUID");

        bool foundAudioEntry = false;
        for (const AssetEntry& e : mgr.Entries()) {
            if (e.key == clipKey && e.kind == AssetKind::Audio) {
                foundAudioEntry = true;
                break;
            }
        }
        Require(foundAudioEntry, "AssetManager scanned WAV as AssetKind::Audio");

        const float probed = AudioEngine::ProbeDurationSeconds(wavPath);
        Require(std::fabs(probed - 1.0f) < 0.05f, "ProbeDurationSeconds returned ~1.0s for synthetic WAV");

        // Scene serialization round-trip for AudioListenerComponent & AudioSourceComponent
        Scene s;
        GameObject listenerObj;
        listenerObj.name = "Listener";
        listenerObj.mesh.clear();
        listenerObj.audioListener = AudioListenerComponent{};
        listenerObj.audioListener->masterGain = 0.85f;
        const uint32_t listenerId = s.Add(listenerObj);

        GameObject speakerObj;
        speakerObj.name = "VoiceSpeaker";
        speakerObj.mesh.clear();
        speakerObj.transform.position = glm::vec3(4.0f, 1.0f, -2.0f);
        speakerObj.audioSource = AudioSourceComponent{};
        speakerObj.audioSource->clip = clipGuid;
        speakerObj.audioSource->bus = AudioBus::Voice;
        speakerObj.audioSource->loadMode = AudioLoadMode::Stream;
        speakerObj.audioSource->volume = 0.9f;
        speakerObj.audioSource->pitch = 1.25f;
        speakerObj.audioSource->loop = true;
        speakerObj.audioSource->playOnAwake = false;
        speakerObj.audioSource->spatialBlend = 0.75f;
        speakerObj.audioSource->minDistance = 2.0f;
        speakerObj.audioSource->maxDistance = 50.0f;
        speakerObj.audioSource->rolloff = AudioRolloff::Linear;
        const uint32_t speakerId = s.Add(speakerObj);
        (void)listenerId;

        const std::filesystem::path sceneFile = dir / "audio_scene.zealscene";
        s.Save(sceneFile);
        Scene loaded = Scene::Load(sceneFile);
        Require(loaded.objects.size() == 2, "Audio scene saved and loaded 2 objects");
        const GameObject* loadedListener = loaded.Find(listenerId);
        const GameObject* loadedSpeaker = loaded.Find(speakerId);
        Require(loadedListener != nullptr && loadedListener->audioListener.has_value() &&
                    std::fabs(loadedListener->audioListener->masterGain - 0.85f) < 0.001f,
            "AudioListenerComponent round-tripped");
        Require(loadedSpeaker != nullptr && loadedSpeaker->audioSource.has_value(),
            "AudioSourceComponent round-tripped");
        const AudioSourceComponent& ls = *loadedSpeaker->audioSource;
        Require(ls.clip == clipGuid && ls.bus == AudioBus::Voice && ls.loadMode == AudioLoadMode::Stream &&
                    ls.rolloff == AudioRolloff::Linear && std::fabs(ls.pitch - 1.25f) < 0.001f &&
                    std::fabs(ls.spatialBlend - 0.75f) < 0.001f,
            "AudioSource fields (Voice bus, Stream, Linear rolloff, GUID clip) round-tripped");

        // FieldVisual reflection on AudioSourceComponent
        AudioSourceComponent reflected = ls;
        FieldApplySingleVisitor volEdit("volume", 0.42f);
        ReflectComponent(volEdit, reflected);
        Require(volEdit.Applied() && std::fabs(reflected.volume - 0.42f) < 0.001f,
            "AudioSourceComponent reflection updated volume");

        // Headless AudioEngine + Audio:: script facade + PlayFrom seek + Q-D10 StopAll cleanup
        AudioEngine audio;
        Require(audio.Initialize(true) && audio.IsInitialized() && audio.IsHeadless(),
            "AudioEngine initialized in headless mode");

        audio.SetBusVolume(AudioBus::Master, 0.9f);
        audio.SetBusVolume(AudioBus::SFX, 0.8f);
        audio.SetBusVolume(AudioBus::Music, 0.6f);
        audio.SetBusVolume(AudioBus::Voice, 1.1f);
        Require(std::fabs(audio.GetBusVolume(AudioBus::Voice) - 1.1f) < 0.001f, "Voice bus volume applied");

        Audio::Bind(&audio, &loaded, &mgr);
        audio.SyncScene(loaded, mgr, false);

        Require(Audio::Play(speakerId) && Audio::IsPlaying(speakerId), "Audio::Play started source voice");
        Require(Audio::PlayFrom(speakerId, 0.5f) && Audio::IsPlaying(speakerId),
            "Audio::PlayFrom started voice at 0.5s for timeline sync");
        Require(Audio::GetPlaybackSeconds(speakerId) >= 0.45f,
            "Playback cursor matches PlayFrom seek point");

        Audio::Pause(speakerId);
        Require(!Audio::IsPlaying(speakerId), "Audio::Pause silenced source");

        Require(Audio::PlayOneShot(clipGuid, 0.7f, 1.0f, AudioBus::SFX, glm::vec3(1.0f, 0.0f, 0.0f), 1.0f),
            "Audio::PlayOneShot succeeded with GUID clip");

        Require(Audio::Play(speakerId) && Audio::IsPlaying(speakerId), "Restarted source before Q-D10 pause/stop test");
        audio.SetPausedAll(true);
        Require(!Audio::IsPlaying(speakerId), "SetPausedAll(true) silenced active voice");
        audio.SetPausedAll(false);
        Require(Audio::IsPlaying(speakerId), "SetPausedAll(false) resumed previously playing voice");

        audio.StopAll();
        Require(!Audio::IsPlaying(speakerId), "StopAll (Q-D10) released all active voices");

        // Audio Phase 2 (v1.1): Hierarchical AudioMixer, Ducking, Voice Pool Priority Stealing, Occlusion & SoundCue
        Require(Audio::CreateMixerGroup("SFX/Combat", AudioBus::SFX), "Created child mixer group under SFX");
        Require(Audio::CreateMixerGroup("SFX/Combat/Weapons", AudioBus::SFX, "SFX/Combat"), "Created nested mixer group");
        audio.SetBusVolume(AudioBus::Master, 1.0f);
        audio.SetBusVolume(AudioBus::SFX, 0.5f);
        Audio::SetMixerGroupVolume("SFX/Combat", 0.5f);
        Audio::SetMixerGroupVolume("SFX/Combat/Weapons", 0.5f);
        Require(std::fabs(audio.GetEffectiveMixerGroupGain("SFX/Combat/Weapons") - 0.125f) < 0.001f,
                "Hierarchical mixer group gain multiplies cleanly across parent chain");
        Audio::SetMixerGroupMuted("SFX/Combat", true);
        Require(audio.GetEffectiveMixerGroupGain("SFX/Combat/Weapons") < 0.0001f,
                "Muting parent mixer group silences child group");
        Audio::SetMixerGroupMuted("SFX/Combat", false);

        // Ducking: Voice ducks Music
        audio.SetBusVolume(AudioBus::Music, 1.0f);
        Audio::SetDuckingRule(AudioBus::Voice, AudioBus::Music, 0.3f);
        Require(Audio::PlayOneShot(clipGuid, 1.0f, 1.0f, AudioBus::Voice), "Started Voice one-shot for ducking test");
        Require(std::fabs(audio.GetBusEffectiveGain(AudioBus::Music) - 0.3f) < 0.01f,
                "Active Voice bus ducks Music bus gain");

        // Voice pool priority stealing
        audio.StopAll();
        Audio::SetMaxVoices(2);
        Require(Audio::PlayOneShot(clipGuid, 1.0f, 1.0f, AudioBus::SFX, glm::vec3(0.0f), 0.0f, 200), "Low-prio voice 1");
        Require(Audio::PlayOneShot(clipGuid, 1.0f, 1.0f, AudioBus::SFX, glm::vec3(0.0f), 0.0f, 200), "Low-prio voice 2");
        Require(Audio::ActiveVoiceCount() == 2u, "Voice pool at capacity (2)");
        Require(!Audio::PlayOneShot(clipGuid, 1.0f, 1.0f, AudioBus::SFX, glm::vec3(0.0f), 0.0f, 250),
                "Lower-priority voice rejected when pool is full");
        Require(Audio::PlayOneShot(clipGuid, 1.0f, 1.0f, AudioBus::SFX, glm::vec3(0.0f), 0.0f, 10),
                "High-priority voice steals slot from lower-priority voice");
        Require(Audio::ActiveVoiceCount() == 2u, "Voice pool stays capped at maxVoices after steal");
        Audio::SetMaxVoices(32);

        // Raycast occlusion behind solid wall
        audio.StopAll();
        Scene occScene;
        GameObject occListener;
        occListener.name = "Listener";
        occListener.transform.position = { 0.0f, 1.0f, 0.0f };
        occListener.audioListener = AudioListenerComponent{};
        occScene.Add(occListener);

        GameObject occSpeaker;
        occSpeaker.name = "OccludedSpeaker";
        occSpeaker.transform.position = { 0.0f, 1.0f, -10.0f };
        occSpeaker.audioSource = AudioSourceComponent{};
        occSpeaker.audioSource->clip = clipGuid;
        occSpeaker.audioSource->spatialBlend = 1.0f;
        occSpeaker.audioSource->occlusionEnabled = true;
        occSpeaker.audioSource->occlusionVolumeScale = 0.35f;
        const uint32_t occSpeakerId = occScene.Add(occSpeaker);

        GameObject occWall;
        occWall.name = "Wall";
        occWall.transform.position = { 0.0f, 1.0f, -5.0f };
        occWall.transform.scale = { 6.0f, 6.0f, 0.5f };
        occWall.collider = ColliderComponent{};
        occScene.Add(occWall);

        PhysicsWorld occWorld;
        occWorld.BuildFromScene(occScene);
        audio.SetOcclusionPhysics(&occWorld);
        audio.Play(occSpeakerId, occScene, mgr);
        audio.SyncScene(occScene, mgr, false);
        Require(audio.GetSourceOcclusionFactor(occSpeakerId) < 0.5f,
                "AudioSource behind physical wall is occluded via Raycast");
        audio.SetOcclusionPhysics(nullptr);

        // SoundCue serialization + concurrency cap + cooldown
        audio.StopAll();
        SoundCueAsset cue;
        cue.entries.push_back({ clipGuid, 1.0f });
        cue.entries.push_back({ clipGuid, 2.0f });
        cue.volumeMin = 0.8f; cue.volumeMax = 1.0f;
        cue.pitchMin = 0.9f; cue.pitchMax = 1.1f;
        cue.maxConcurrent = 2;
        cue.cooldownSeconds = 0.0f;
        const std::filesystem::path cueFile = dir / "Assets/Audio/footsteps.zealcue";
        cue.Save(cueFile);
        const SoundCueAsset loadedCue = SoundCueAsset::Load(cueFile);
        Require(loadedCue.entries.size() == 2u && loadedCue.maxConcurrent == 2u,
                "SoundCueAsset .zealcue JSON round-trip succeeded");
        Require(Audio::PlayCue(loadedCue, "footsteps"), "SoundCue play #1 succeeded");
        Require(Audio::PlayCue(loadedCue, "footsteps"), "SoundCue play #2 succeeded");
        Require(!Audio::PlayCue(loadedCue, "footsteps"), "SoundCue enforces maxConcurrent=2");

        Audio::Unbind();
        audio.Shutdown();
        Require(!audio.IsInitialized(), "AudioEngine shut down cleanly");
    }

}
//End of namespace






void TestEditorUxAndAuthoringImprovements(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder / "Assets" / "Audio");
    std::filesystem::create_directories(folder / "Assets" / "Models");
    std::filesystem::create_directories(folder / "Scripts");

    // 1. Builtin blockout primitives (plane, sphere, cylinder, capsule, ramp, cube)
    AssetManager assets(folder);
    const std::vector<std::string> primitives = {
        "builtin:cube", "builtin:plane", "builtin:sphere",
        "builtin:cylinder", "builtin:capsule", "builtin:ramp"
    };
    for (const std::string& key : primitives) {
        bool foundInScan = false;
        for (const auto& entry : assets.Entries()) {
            if (entry.key == key && entry.kind == AssetKind::Mesh) {
                foundInScan = true;
                break;
            }
        }
        Require(foundInScan, ("Builtin primitive present in AssetManager::Scan: " + key).c_str());
        const auto* mesh = assets.GetMeshAsset(key);
        Require(mesh != nullptr && !mesh->vertices.empty() && !mesh->indices.empty(),
                ("Non-empty MeshAsset geometry for " + key).c_str());
        for (const auto& v : mesh->vertices) {
            Require(std::isfinite(v.position.x) && std::isfinite(v.position.y) && std::isfinite(v.position.z), "Finite vertex position");
            Require(std::isfinite(v.normal.x) && std::isfinite(v.normal.y) && std::isfinite(v.normal.z), "Finite vertex normal");
            Require(glm::length(v.normal) > 0.5f, "Normalized vertex normal");
        }
    }

    // 2. SceneLighting post-processing persistence (.zealscene roundtrip)
    Scene scene;
    scene.lighting.shadowsEnabled = false;
    scene.lighting.ssaoEnabled = false;
    scene.lighting.skyboxEnabled = false;
    scene.lighting.bloomEnabled = false;
    scene.lighting.fxaaEnabled = false;
    scene.lighting.exposure = 1.75f;
    scene.lighting.bloomThreshold = 0.65f;
    scene.lighting.bloomIntensity = 0.85f;
    const auto sceneFile = folder / "Assets" / "lighting_pp.zealscene";
    scene.Save(sceneFile);
    const Scene loadedScene = Scene::Load(sceneFile);
    Require(!loadedScene.lighting.shadowsEnabled, "SceneLighting.shadowsEnabled roundtrip");
    Require(!loadedScene.lighting.ssaoEnabled, "SceneLighting.ssaoEnabled roundtrip");
    Require(!loadedScene.lighting.skyboxEnabled, "SceneLighting.skyboxEnabled roundtrip");
    Require(!loadedScene.lighting.bloomEnabled, "SceneLighting.bloomEnabled roundtrip");
    Require(!loadedScene.lighting.fxaaEnabled, "SceneLighting.fxaaEnabled roundtrip");
    Require(std::abs(loadedScene.lighting.exposure - 1.75f) < 1e-4f, "SceneLighting.exposure roundtrip");
    Require(std::abs(loadedScene.lighting.bloomThreshold - 0.65f) < 1e-4f, "SceneLighting.bloomThreshold roundtrip");
    Require(std::abs(loadedScene.lighting.bloomIntensity - 0.85f) < 1e-4f, "SceneLighting.bloomIntensity roundtrip");

    // 3. MaterialAsset uvTiling & uvOffset roundtrip
    MaterialAsset mat;
    mat.name = "TiledFloor";
    mat.uvTiling = {4.0f, 2.5f};
    mat.uvOffset = {0.25f, -0.5f};
    mat.normalScale = 1.4f;
    mat.aoStrength = 0.7f;
    mat.emissiveMap = "Assets/Textures/glow.png";
    const auto matFile = folder / "Assets" / "tiled_floor.zealmat";
    mat.Save(matFile);
    const MaterialAsset loadedMat = MaterialAsset::Load(matFile);
    Require(glm::length(loadedMat.uvTiling - glm::vec2(4.0f, 2.5f)) < 1e-4f, "MaterialAsset.uvTiling roundtrip");
    Require(glm::length(loadedMat.uvOffset - glm::vec2(0.25f, -0.5f)) < 1e-4f, "MaterialAsset.uvOffset roundtrip");
    Require(std::abs(loadedMat.normalScale - 1.4f) < 1e-4f, "MaterialAsset.normalScale roundtrip");
    Require(std::abs(loadedMat.aoStrength - 0.7f) < 1e-4f, "MaterialAsset.aoStrength roundtrip");
    Require(loadedMat.emissiveMap == "Assets/Textures/glow.png", "MaterialAsset.emissiveMap roundtrip");

    // 4. SoundCue (.zealcue) AssetKind scanning & roundtrip
    SoundCueAsset cue;
    cue.bus = AudioBus::SFX;
    cue.mixerGroup = "Footsteps";
    cue.priority = 180;
    cue.volumeMin = 0.75f;
    cue.volumeMax = 0.95f;
    cue.pitchMin = 0.9f;
    cue.pitchMax = 1.12f;
    cue.cooldownSeconds = 0.15f;
    cue.maxConcurrent = 3;
    cue.noRepeatLast = true;
    cue.entries = {{"Assets/Audio/step1.wav", 1.0f}, {"Assets/Audio/step2.wav", 0.5f}};
    const auto cueFile = folder / "Assets" / "Audio" / "footsteps.zealcue";
    cue.Save(cueFile);
    assets.Scan();
    bool foundCue = false;
    for (const auto& entry : assets.Entries()) {
        if (entry.key == "Assets/Audio/footsteps.zealcue" && entry.kind == AssetKind::SoundCue) {
            foundCue = true;
            break;
        }
    }
    Require(foundCue, ".zealcue indexed as AssetKind::SoundCue");
    const SoundCueAsset loadedCue = SoundCueAsset::Load(cueFile);
    Require(loadedCue.entries.size() == 2 && loadedCue.mixerGroup == "Footsteps" && loadedCue.maxConcurrent == 3,
            "SoundCueAsset roundtrip");

    // 5. External import rejects .fbx/.hdr cleanly and keeps .gltf + .bin together
    const auto extDir = folder / "external_drops";
    WriteText(extDir / "hero.fbx", "dummy fbx");
    WriteText(extDir / "sky.hdr", "dummy hdr");
    WriteText(extDir / "prop.bin", "0123456789abcdef");
    WriteText(extDir / "prop.gltf", R"({"asset":{"version":"2.0"},"buffers":[{"uri":"prop.bin","byteLength":16}]})");

    const auto importRes = AssetOperations::ImportExternalFiles(
        folder, {extDir / "hero.fbx", extDir / "sky.hdr", extDir / "prop.gltf"});
    Require(!std::filesystem::exists(folder / "Assets" / "Models" / "hero.fbx"), ".fbx must not be silently copied");
    Require(!std::filesystem::exists(folder / "Assets" / "Textures" / "sky.hdr"), ".hdr must not be silently copied");
    Require(importRes.errors.size() >= 2, ".fbx and .hdr produce clear user-facing errors");
    Require(std::filesystem::exists(folder / "Assets" / "Models" / "prop" / "prop.gltf"), ".gltf imported into subfolder");
    Require(std::filesystem::exists(folder / "Assets" / "Models" / "prop" / "prop.bin"), ".gltf sibling .bin copied alongside");
}

int main() {
    const std::filesystem::path tempRoot = std::filesystem::temp_directory_path() /
        ("ZealTests-" + std::to_string(Zeal::Platform::ProcessId()) + "-" +
         std::to_string(Zeal::Platform::MonotonicMilliseconds()));

    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(dir, ignored);
        }
    } cleanup{tempRoot};

    struct TestCase {
        const char* name;
        std::function<void()> fn;
    };

    const std::vector<TestCase> suite = {
        {"Math & Quaternion ZYX", [&] { TestMathAndQuaternionZYX(); }},
        {"Scene, Upsert Cycles, Remove Cleanup & Collab IDs", [&] { TestSceneSerializationAndBugFixes(tempRoot / "scene"); }},
        {"OBJ Importer", [&] { TestObjImporter(tempRoot / "obj"); }},
        {"Components, ScriptTransform & Inactive Hierarchy", [&] { TestComponentsAndScripts(tempRoot / "scripts"); }},
        {"PAL & Project Lifecycle", [&] { TestPalAndProjects(tempRoot / "pal"); }},
        {"Collab Protocol & Session Codes", [&] { TestCollabProtocol(); }},
        {"Runtime Time Channels & Debug", [&] { TestTimeAndDebug(); }},
        {"GameModule Contract & Runtime Linkage", [&] { TestGameModuleContractAndLinkage(tempRoot / "gamemodule"); }},
        {"Asset GUIDs (.zref) & Subtree Prefabs", [&] { TestAssetGuidAndSubTreePrefabs(tempRoot / "guids_prefabs"); }},
        {"Input MousePosition, CursorLock & Action Maps", [&] { TestInputAndActionMaps(); }},
        {"Debug Draw Geometry & Lifetimes", [&] { TestDebugDraw(); }},
        {"SceneManager Async Load & DontDestroyOnLoad", [&] { TestSceneManagerAsyncAndDontDestroy(tempRoot / "scenemanager"); }},
        {"Jolt Physics Character Controller", [&] { RunPhysicsTests(tempRoot / "physics"); }},
        {"Animation Studio: IK, native clips, graph masks and voice", [&] { TestAnimationStudio(tempRoot / "studio"); }},
        {"glTF Skeletal Animation, CrossFade, TimeChannels & Serialization", [&] { TestSkeletalAnimationGltf(tempRoot / "gltf_anim"); }},
        {"CameraView, Cinema Lenses (mm), std140 UBO & RHI RAII", [&] { TestCameraViewAndRhiTypes(); }},
        {"glTF Static Multi-Material MeshAsset, Tangents & Bounds", [&] { TestGltfStaticMeshAndTangents(tempRoot / "gltf_static"); }},
        {"Auto-LODs (meshoptimizer) & Dither LOD Selection", [&] { TestAutoLodsAndDitherSelection(); }},
        {"Materials (.zealmat) PBR/Toon/Custom & Scene Slots", [&] { TestMaterialAssetAndSceneSlots(tempRoot / "materials"); }},
        {"DecalComponent Projected OBB Serialization", [&] { TestDecalComponentSerialization(tempRoot / "decals"); }},
        {"LightProbes SH L2 Baking & Scene Serialization", [&] { TestLightProbesSHL2AndSerialization(tempRoot / "probes"); }},
        {"ParticleSystem Instanced Simulation, Bursts, Flipbook & Serialization", [&] { TestParticleSystemSimulationAndSerialization(tempRoot / "particles"); }},
        {"SelectionService & CommandHistory (Undo/Redo/Merge)", [&] { TestSelectionAndCommandHistory(); }},
        {"ActionRegistry (Ctrl+K) & GUID Asset Path Resolution", [&] { TestActionRegistryAndGuidPathResolution(tempRoot / "actions_guid"); }},
        {"Component Reflection (FieldVisual Copy/Paste & Multi-Edit)", [&] { TestComponentReflectionCopyPasteAndMultiEdit(); }},
        {"AssetOperations (Import, GUID-Safe Rename, Template Scene & t:Filter)", [&] { TestAssetOperationsAndSearchQuery(tempRoot / "asset_ops"); }},
        {"AudioEngine (miniaudio Headless, 4 Buses, 2D/3D, PlayFrom & Serialization)", [&] { TestAudioSystemHeadless(tempRoot / "audio"); }},
        {"Standalone Game UI (Canvas/RectTransform/Widgets) & SaveSystem", [&] { RunUITests(tempRoot / "ui"); }},
        {"SceneCollab Multi-Client TCP (IDs, Locks, Burst, Undo & Reconnect)", [&] { RunCollabTests(); }},
        {"Linked Prefabs (GUID, Overrides, Apply/Revert/Unpack & Nested)", [&] { RunPrefabTests(tempRoot / "linked_prefabs"); }},
        {"3D Navigation (Recast/Detour Bake, Paths, Crowd Avoidance & TimeChannels)", [&] { RunNavMeshTests(tempRoot / "navmesh"); }},
        {"Octahedral Impostors (Projection, 3-View Blend, Dilation, TGA & Metadata)", [&] { RunImpostorTests(tempRoot / "impostor"); }},
        {"GPU-Driven Culling (std430 Layouts, Frustum Planes & Hi-Z Projection)", [&] { RunGpuCullingTests(); }},
        {"Render v2 (Clustered Forward+, BC1/BC5/BC7 KTX2 & Atmospheric Fog)", [&] { RunRenderV2Tests(tempRoot / "render_v2"); }},
        {"ZealPlayer & Build Game (ZealBoot/ZealApp/BuildSpec, Packager & Notices)", [&] { RunPlayerBuildTests(tempRoot / "player_build"); }},
        {"Steam Survival (CrashHandler/zeal.log, Video/Remap, Localization & PlatformServices)", [&] { RunSurvivalTests(tempRoot / "survival"); }},
        {"v1.2 Voronoi Destruction (Support Graph, Atomic Swap, DEC03) & Selective Time Physics (DEC02/PR07)", [&] { RunDestructionTests(tempRoot / "destruction"); }},
        {"v1.3 Multithreaded Cloth (Graph Coloring PBD, Collisions, Tearing, Selective Time & PR06)", [&] { RunClothTests(tempRoot / "cloth"); }},
        {"Zeal Virtual Camera System (Cinemachine: Blends, Orbital, SphereCast, Lock-On, TargetGroup, Impulses & Dolly)", [&] { RunCameraRigTests(tempRoot / "camerarig"); }},
        {"Editor UX & Authoring (Primitives, SceneLighting, Material UV, .zealcue & Safe Import)", [&] { TestEditorUxAndAuthoringImprovements(tempRoot / "editor_ux"); }},
        {"Collaborative CSG Level Blocking (Geometry, Through/Manual, Order, FPS Physics & Collab v2)", [&] { RunCsgTests(tempRoot / "csg"); }}
    };

    int passed = 0;
    for (const TestCase& test : suite) {
        try {
            test.fn();
            std::cout << "[PASS] " << test.name << std::endl;
            ++passed;
        } catch (const std::exception& error) {
            std::cout << "[FAIL] " << test.name << ": " << error.what() << std::endl;
            std::cerr << "[FAIL] " << test.name << ": " << error.what() << std::endl;
            return 1;
        }
    }

    std::cout << "All " << passed << "/" << suite.size() << " ZealTests passed.\n";
    return 0;
}
