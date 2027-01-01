#include "../EngineRuntimeZeal/ZealConstants.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include "PlayerApp.h"

#include "../EngineRuntimeZeal/Csg.h"
#include "../EngineRuntimeZeal/Debug.h"
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/SceneManager.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;

namespace {

const int shortWarmupFrames = 20;
const int profileWarmupFrames = static_cast<int>(10 * ZealConstants::Time::FixedRateHz);
const int profileWindowFrames = static_cast<int>(30 * ZealConstants::Time::FixedRateHz);

void PrintTimings(const char* label, std::vector<double>& samples) {
    if (samples.empty()) return;
    std::sort(samples.begin(), samples.end());
    const size_t middle = samples.size() / 2;
    const double median = (samples[middle] + samples[(samples.size() - 1) / 2]) * 0.5;
    const size_t rank = static_cast<size_t>(std::ceil(0.95 * samples.size()));
    std::cout << " | " << label << " median/p95 (ms)=" << median << "/" << samples[rank - 1];
    samples.clear();
}

void PlayerDebugLogHandler(LogSeverity severity, const char* message, void*) {
    if (!message) return;
    if (severity == LogSeverity::Error) {
        std::cerr << "[ZealPlayer][Error] " << message << '\n';
    } else if (severity == LogSeverity::Warning) {
        std::cerr << "[ZealPlayer][Warn] " << message << '\n';
    } else {
        std::cout << "[ZealPlayer] " << message << '\n';
    }
}

void VerifyOpenGL46Context() {
    GLint major = 0;
    GLint minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < ZealConstants::OpenGL::Major || (major == ZealConstants::OpenGL::Major && minor < ZealConstants::OpenGL::Minor)) {
        throw std::runtime_error(
            "OpenGL 4.6 Core is required, but this GPU driver reported " +
            std::to_string(major) + "." + std::to_string(minor) + ".");
    }
}

fs::path ResolveShaderHostRoot(const fs::path& gameDir, const fs::path& exeDir) {
    if (fs::exists(gameDir / "Shaders/Scene.vert")) return gameDir;
    if (fs::exists(exeDir / "Shaders/Scene.vert")) return exeDir;

    // Fallback for local development runs inside the repository build tree.
    fs::path probe = exeDir;
    for (int depth = 0; depth < ZealConstants::Player::SearchDepth; ++depth) {
        if (fs::exists(probe / "ZealEditor/Shaders/Scene.vert")) {
            return probe / "ZealEditor";
        }
        if (!probe.has_parent_path() || probe.parent_path() == probe) break;
        probe = probe.parent_path();
    }
    throw std::runtime_error("Shaders directory not found next to the game executable.");
}

} // namespace

PlayerApp::PlayerApp(PlayerLaunchOptions launchOptions)
    : options(std::move(launchOptions)) {}

PlayerApp::~PlayerApp() {
    TearDownRuntimeBindings();
    playerController.reset();
    splashRenderer.reset();
    renderer.reset();
    assets.reset();
    inputReader.Detach();
    if (window) {
        glfwDestroyWindow(window);
        window = nullptr;
    }
    if (glfwInitialized) {
        glfwTerminate();
        glfwInitialized = false;
    }
    platformHost.Shutdown();
    CrashHandler::Shutdown();
}

void PlayerApp::ResolvePathsAndManifests() {
    const fs::path exeDir = Zeal::Platform::ExecutableDirectory();
    gameRoot = options.gameRoot.empty() ? exeDir : fs::weakly_canonical(options.gameRoot);

    const fs::path appPath = gameRoot / "game.zapp";
    if (fs::is_regular_file(appPath)) {
        appMeta = Zeal::ZealApp::Load(appPath);
    }

    const fs::path bootPath = gameRoot / "game.zboot";
    if (fs::is_regular_file(bootPath)) {
        bootConfig = Zeal::ZealBoot::Load(bootPath);
        if (!bootConfig.IsCompatibleWithCurrentRuntime()) {
            throw std::runtime_error(
                "Incompatible game.zboot runtime API version: expected v" +
                std::to_string(bootConfig.runtimeApiVersion) + ", EngineRuntimeZeal provides v" +
                std::to_string(GetRuntimeApiVersion()) + ".");
        }
    } else if (options.overrideScene.empty()) {
        throw std::runtime_error(
            "Missing game.zboot manifest in " + gameRoot.u8string() +
            ". Build the game from ZealEditor or pass --scene <path>.");
    }

    shaderHostRoot = ResolveShaderHostRoot(gameRoot, exeDir);
}

void PlayerApp::InitWindowAndOpenGL() {
    if (!glfwInit()) {
        throw std::runtime_error("Could not initialize GLFW.");
    }
    glfwInitialized = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, ZealConstants::OpenGL::Major);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, ZealConstants::OpenGL::Minor);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_RESIZABLE, bootConfig.resizable ? GLFW_TRUE : GLFW_FALSE);
    // Always create the window hidden so OS never presents a blank white frame before OpenGL draws.
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    windowedWidth = std::max(ZealConstants::Display::MinBootWidth, bootConfig.windowWidth);
    windowedHeight = std::max(ZealConstants::Display::MinBootHeight, bootConfig.windowHeight);

    GLFWmonitor* monitor = nullptr;
    int createW = windowedWidth;
    int createH = windowedHeight;
    if (bootConfig.fullscreen && !options.smokeTest) {
        monitor = glfwGetPrimaryMonitor();
        if (monitor) {
            if (const GLFWvidmode* mode = glfwGetVideoMode(monitor)) {
                createW = mode->width;
                createH = mode->height;
                isFullscreen = true;
            }
        }
    }

    const std::string title = appMeta.appName.empty() ? std::string("Zeal Game") : appMeta.appName;
    window = glfwCreateWindow(createW, createH, title.c_str(), monitor, nullptr);
    if (!window) {
        throw std::runtime_error("Could not create an OpenGL 4.6 window.");
    }

    if (!appMeta.iconAsset.empty()) {
        fs::path iconPath = fs::u8path(appMeta.iconAsset);
        if (!iconPath.is_absolute()) {
            const fs::path direct = gameRoot / iconPath;
            const fs::path underAssets = gameRoot / "Assets" / iconPath;
            iconPath = fs::is_regular_file(direct) ? direct : (fs::is_regular_file(underAssets) ? underAssets : fs::path{});
        }
        if (!iconPath.empty() && fs::is_regular_file(iconPath)) {
            Zeal::Platform::RgbaImage iconImg;
            std::string iconErr;
            if (Zeal::Platform::LoadIconImageRGBA(iconPath, iconImg, &iconErr)) {
                GLFWimage glfwIcon{};
                glfwIcon.width = iconImg.width;
                glfwIcon.height = iconImg.height;
                glfwIcon.pixels = iconImg.pixels.data();
                glfwSetWindowIcon(window, 1, &glfwIcon);
            } else {
                Debug::LogWarning(("Could not apply window icon: " + iconErr).c_str());
            }
        }
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(bootConfig.vsync ? 1 : 0);

    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) {
        throw std::runtime_error("Could not initialize GLEW.");
    }
    while (glGetError() != GL_NO_ERROR) {}
    VerifyOpenGL46Context();

    inputReader.Attach(window);
}

void PlayerApp::InitSplashScreen() {
    if (options.smokeTest || !window) {
        return;
    }
    splashRenderer = std::make_unique<Zeal::SplashScreenRenderer>();
    if (bootConfig.splash.enabled) {
        splashRenderer->Initialize(shaderHostRoot / "Shaders", gameRoot, bootConfig.splash);
        splashStartTime = glfwGetTime();
        RenderSplashFrame(0.0f, true, "Initializing engine...");
        glfwShowWindow(window);
        windowShown = true;
        Zeal::LoadProfiler::MarkFirstVisibleFrame();
    } else {
        // Clear backbuffer to background color while hidden so first shown frame is never white.
        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, std::max(1, fbW), std::max(1, fbH));
        glClearColor(bootConfig.splash.backgroundColor[0],
                     bootConfig.splash.backgroundColor[1],
                     bootConfig.splash.backgroundColor[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glfwSwapBuffers(window);
    }
}

void PlayerApp::RenderSplashFrame(float progress, bool isIndeterminate, const char* phaseName) {
    if (!window) return;
    glfwPollEvents();
    if (options.smokeTest || !bootConfig.splash.enabled || !splashRenderer || !splashRenderer->IsInitialized()) {
        return;
    }
    int fbW = 0, fbH = 0;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    if (fbW <= 0 || fbH <= 0) return;

    const float elapsed = static_cast<float>(std::max(0.0, glfwGetTime() - splashStartTime));
    float fadeAlpha = 0.0f;
    if (bootConfig.splash.fadeInDuration > 0.001f) {
        fadeAlpha = std::clamp(1.0f - (elapsed / bootConfig.splash.fadeInDuration), 0.0f, 1.0f);
    }
    splashRenderer->Render(fbW, fbH, elapsed, progress, isIndeterminate, phaseName, fadeAlpha);
    glfwSwapBuffers(window);
}

void PlayerApp::LoadOptionalGameModule() {
    if (bootConfig.gameModule.empty()) {
        return;
    }
    const fs::path modulePath = gameRoot / fs::u8path(bootConfig.gameModule);
    if (!fs::is_regular_file(modulePath)) {
        throw std::runtime_error("Packaged GameModule not found: " + modulePath.u8string());
    }
    liveScripts.Load(modulePath, false);
}

void PlayerApp::LoadInitialScene() {
    fs::path scenePath;
    if (!options.overrideScene.empty()) {
        scenePath = options.overrideScene.is_absolute()
            ? options.overrideScene
            : (gameRoot / options.overrideScene);
    } else {
        scenePath = assets->Path(bootConfig.startupScene);
    }

    if (!fs::is_regular_file(scenePath)) {
        throw std::runtime_error("Startup scene not found: " + scenePath.u8string());
    }

    SceneManager::Bind(&scene, assets->Root(), &PlayerApp::OnSceneLoaded, this, assets.get());
    AsyncSceneLoadOperation op = SceneManager::LoadSceneAsync(scenePath.u8string().c_str());
    if (op.HasFailed()) {
        throw std::runtime_error(op.GetError());
    }

    const bool useSplash = !options.smokeTest && bootConfig.splash.enabled;
    if (useSplash) {
        op.SetAllowSceneActivation(false);
    }

    while (!op.IsDone() && !glfwWindowShouldClose(window)) {
        SceneManager::Pump(8.0);
        if (useSplash && op.IsReadyToActivate()) {
            const float elapsed = static_cast<float>(std::max(0.0, glfwGetTime() - splashStartTime));
            if (elapsed >= bootConfig.splash.minDisplayDuration) {
                op.SetAllowSceneActivation(true);
                RenderSplashFrame(0.96f, true, "Initializing scene...");
                SceneManager::Pump(16.0);
                continue;
            }
        }
        const float overallProgress = 0.18f + 0.80f * std::clamp(op.GetProgress(), 0.0f, 1.0f);
        RenderSplashFrame(overallProgress, op.IsIndeterminate(), op.GetPhaseName());
        if (!useSplash) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    if (glfwWindowShouldClose(window)) {
        SceneManager::Unbind();
        return;
    }
    if (op.HasFailed()) {
        throw std::runtime_error(op.GetError());
    }

    if (useSplash) {
        RenderSplashFrame(1.0f, false, "Ready");
        splashFadeOutRemaining = std::max(0.0f, bootConfig.splash.fadeOutDuration);
    }
}

void PlayerApp::SetupActiveScene() {
    const std::unordered_set<std::uint32_t> retainedScriptIds =
        scriptRunner.RetainPersistent(SceneManager::LastPersistentIdMap());
    scriptRunner.SetInstantiateHandler(
        [](Scene& targetScene, uint32_t objId, ScriptRunner& runner, void* userData) {
            PlayerApp* app = static_cast<PlayerApp*>(userData);
            if (!app) return;
            const GameObject* obj = targetScene.Find(objId);
            if (!obj) return;
            const std::map<std::string, ScriptFactory>& types = app->liveScripts.Types();
            for (const std::string& scriptName : obj->scripts) {
                const auto it = types.find(scriptName);
                if (it == types.end()) {
                    Debug::LogWarning(("Script not found in GameModule: " + scriptName).c_str());
                    continue;
                }
                std::unique_ptr<Component> instance = it->second(ScriptGameObject(targetScene, obj->id));
                const auto fieldIt = obj->scriptFields.find(scriptName);
                const ScriptFieldMap* storedFields = (fieldIt != obj->scriptFields.end()) ? &fieldIt->second : nullptr;
                ScriptFieldApplier applier(storedFields);
                instance->SerializeFields(applier);
                runner.Add(std::move(instance));
            }
        },
        this);
    animators.clear();
    skinPalettes.clear();
    particleRuntimes.clear();
    particleBatches.clear();
    if (renderer) {
        renderer->InvalidateHiZ();
    }
    ReleasePlayerMouse();
    playerController.reset();
    playerInput = PlayerInput{};

    audioEngine.StopAll();
    audioEngine.SetOcclusionPhysics(&physicsWorld);
    Audio::Bind(&audioEngine, &scene, assets.get());
    Animator::Bind(&scene, assets.get(), &animators);
    uiSystem.Clear();
    GameUI::Bind(&uiSystem, &scene);

    if (assets) {
        RebuildSceneCsgMeshes(scene, *assets);
    }

    navMeshWorld.Clear();
    for (const GameObject& obj : scene.objects) {
        if (!obj.navMeshSurface || !obj.navMeshSurface->enabled || !scene.IsVisible(obj.id)) continue;
        bool loaded = false;
        if (!obj.navMeshSurface->bakedAsset.empty()) {
            loaded = navMeshWorld.LoadFromFile(assets->Path(obj.navMeshSurface->bakedAsset));
        }
        if (!loaded) {
            navMeshWorld.BakeFromScene(scene, assets.get(), *obj.navMeshSurface);
        }
        break;
    }
    NavMesh::Bind(&navMeshWorld, &scene);

    physicsAccumulator = 0.0f;
    {
        const Zeal::ScopedLoadTimer physicsTimer(Zeal::LoadMetricCategory::PhysicsInit, 1);
        physicsWorld.SetAssetManager(assets.get());
        physicsWorld.BindScene(&scene);
        physicsWorld.BuildFromScene(scene, assets->Root());
        Physics::SetActiveWorld(&physicsWorld);
    }
    destructionWorld.Clear(assets.get());
    destructionWorld.BindPhysics(&physicsWorld);
    destructionWorld.PrepareScene(scene, *assets);
    Destruction::Bind(&destructionWorld);

    clothWorld.Clear(assets.get());
    clothWorld.PrepareScene(scene, *assets);
    Cloth::Bind(&clothWorld);

    cameraRigWorld.PrepareScene(scene);
    CameraRig::Bind(&cameraRigWorld);

    Animator::PrepareScene(scene, *assets, animators, skinPalettes);

    {
        const Zeal::ScopedLoadTimer scriptTimer(Zeal::LoadMetricCategory::ScriptInit, 1);
        for (const GameObject& object : scene.objects) {
            if (retainedScriptIds.find(object.id) != retainedScriptIds.end()) {
                continue;
            }
            for (const std::string& scriptName : object.scripts) {
                const std::map<std::string, ScriptFactory>& types = liveScripts.Types();
                const std::map<std::string, ScriptFactory>::const_iterator it = types.find(scriptName);
                if (it == types.end()) {
                    if (options.strictScripts) {
                        throw std::runtime_error("Unregistered script in scene '" +
                                                 std::string(SceneManager::GetActiveSceneName()) + "': " + scriptName);
                    }
                    Debug::LogWarning(("Script not found in GameModule: " + scriptName).c_str());
                    continue;
                }
                std::unique_ptr<Component> instance = it->second(ScriptGameObject(scene, object.id));
                const std::map<std::string, ScriptFieldMap>::const_iterator fieldIt = object.scriptFields.find(scriptName);
                const ScriptFieldMap* storedFields = (fieldIt != object.scriptFields.end()) ? &fieldIt->second : nullptr;
                ScriptFieldApplier applier(storedFields);
                instance->SerializeFields(applier);
                scriptRunner.Add(std::move(instance));
            }
        }
    }

    const GameObject* chosen = nullptr;
    for (const GameObject& object : scene.objects) {
        if (object.camera && object.camera->enabled && scene.IsVisible(object.id) &&
            (!chosen || object.camera->main)) {
            chosen = &object;
            if (object.camera->main) break;
        }
    }
    activeCameraId = chosen ? chosen->id : 0;
    if (chosen) {
        const glm::mat4 world = scene.WorldMatrix(chosen->id);
        camera.position = glm::vec3(world[3]);
        camera.LookAt(camera.position + glm::normalize(glm::mat3(world) * glm::vec3(0.0f, 0.0f, -1.0f)));
        camera.fov = chosen->camera->fov;
        camera.nearPlane = chosen->camera->nearPlane;
        camera.farPlane = chosen->camera->farPlane;
        camera.speed = chosen->camera->moveSpeed;

        if (chosen->player && chosen->player->enabled) {
            playerController = std::make_unique<PlayerController>(scene, assets->Root(), chosen->id, nullptr, assets.get());
            camera.position = playerController->Eye();
            camera.nearPlane = ZealConstants::Player::FallbackNearPlane;
            if (!options.smokeTest) {
                CapturePlayerMouse();
            }
        }
    } else if (scene.view.hasCamera) {
        camera.position = scene.view.position;
        camera.yaw = scene.view.yaw;
        camera.pitch = scene.view.pitch;
        camera.fov = scene.view.fov;
        camera.nearPlane = scene.view.nearPlane;
        camera.farPlane = scene.view.farPlane;
    } else {
        camera.LookAt(glm::vec3(0.0f, 1.0f, 0.0f));
    }
}

void PlayerApp::OnSceneLoaded(void* userData) {
    PlayerApp* app = static_cast<PlayerApp*>(userData);
    if (app != nullptr) {
        app->SetupActiveScene();
    }
}

void PlayerApp::OnApplyVideoSettings(const GameSettings& settings, void* userData) {
    PlayerApp* app = static_cast<PlayerApp*>(userData);
    if (app != nullptr) {
        app->ApplyVideoSettings(settings);
    }
}

std::vector<DisplayResolution> PlayerApp::OnQueryResolutions(void* userData) {
    const PlayerApp* app = static_cast<const PlayerApp*>(userData);
    if (app != nullptr) {
        return app->QueryAvailableResolutions();
    }
    return {};
}

void PlayerApp::TearDownRuntimeBindings() {
    Debug::ClearDraw();
    Debug::SetLogHandler(nullptr, nullptr);
    SceneManager::Unbind();
    Physics::SetActiveWorld(nullptr);
    physicsWorld.Clear();
    Audio::Unbind();
    Animator::Unbind();
    Destruction::Unbind();
    destructionWorld.Clear(assets.get());
    Cloth::Unbind();
    clothWorld.Clear(assets.get());
    CameraRig::Unbind();
    cameraRigWorld.Clear();
    audioEngine.StopAll();
    audioEngine.Shutdown();
    GameUI::Unbind();
    uiSystem.Clear();
    Loc::Unbind();
    PlatformServices::Unbind();
    NavMesh::Unbind();
    navMeshWorld.Clear();
    SaveSystem::Unbind();
    scriptRunner.Clear();
    ReleasePlayerMouse();
}

void PlayerApp::ApplyVideoSettings(const GameSettings& settings) {
    if (!window || options.smokeTest) {
        return;
    }

    const int targetW = std::max(ZealConstants::Display::MinWidth, settings.windowWidth);
    const int targetH = std::max(ZealConstants::Display::MinHeight, settings.windowHeight);

    const bool modeChanged = (settings.windowMode != currentWindowMode);
    const bool sizeChanged = (settings.windowMode != WindowMode::Borderless) &&
                             (targetW != lastAppliedWidth || targetH != lastAppliedHeight);

    if (modeChanged || sizeChanged) {
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* desktopMode = (monitor != nullptr) ? glfwGetVideoMode(monitor) : nullptr;

        if (currentWindowMode == WindowMode::Windowed) {
            glfwGetWindowPos(window, &windowedX, &windowedY);
            glfwGetWindowSize(window, &windowedWidth, &windowedHeight);
        }

        if (settings.windowMode == WindowMode::Fullscreen && monitor != nullptr && desktopMode != nullptr) {
            glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
            glfwSetWindowMonitor(window, monitor, 0, 0, targetW, targetH, desktopMode->refreshRate);
            isFullscreen = true;
            lastAppliedWidth = targetW;
            lastAppliedHeight = targetH;
        } else if (settings.windowMode == WindowMode::Borderless && monitor != nullptr && desktopMode != nullptr) {
            int monX = 0;
            int monY = 0;
            glfwGetMonitorPos(monitor, &monX, &monY);
            glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
            glfwSetWindowMonitor(window, nullptr, monX, monY, desktopMode->width, desktopMode->height, 0);
            isFullscreen = true;
            lastAppliedWidth = desktopMode->width;
            lastAppliedHeight = desktopMode->height;
        } else {
            glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
            glfwSetWindowMonitor(window, nullptr, windowedX, windowedY, targetW, targetH, 0);
            windowedWidth = targetW;
            windowedHeight = targetH;
            lastAppliedWidth = targetW;
            lastAppliedHeight = targetH;
            isFullscreen = false;
        }

        currentWindowMode = settings.windowMode;
        inputReader.ResetMouse();
        rawMouseReady = false;
    }

    if (settings.vsync != lastAppliedVsync || modeChanged) {
        glfwSwapInterval(settings.vsync ? 1 : 0);
        lastAppliedVsync = settings.vsync;
    }
}

std::vector<DisplayResolution> PlayerApp::QueryAvailableResolutions() const {
    std::vector<DisplayResolution> list;
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (monitor != nullptr) {
        int count = 0;
        const GLFWvidmode* modes = glfwGetVideoModes(monitor, &count);
        for (int i = 0; i < count; ++i) {
            if (modes[i].width < ZealConstants::Display::MinWidth || modes[i].height < ZealConstants::Display::MinHeight) {
                continue;
            }
            bool merged = false;
            for (std::size_t k = 0; k < list.size(); ++k) {
                if (list[k].width == modes[i].width && list[k].height == modes[i].height) {
                    list[k].refreshRate = std::max(list[k].refreshRate, modes[i].refreshRate);
                    merged = true;
                    break;
                }
            }
            if (!merged) {
                list.push_back({modes[i].width, modes[i].height, modes[i].refreshRate});
            }
        }
    }
    std::sort(list.begin(), list.end(), [](const DisplayResolution& a, const DisplayResolution& b) {
        if (a.width != b.width) return a.width < b.width;
        return a.height < b.height;
    });
    if (list.empty()) {
        list.push_back({ZealConstants::Display::HdWidth, ZealConstants::Display::HdHeight, ZealConstants::Display::DefaultRefreshHz});
        list.push_back({ZealConstants::Display::FullHdWidth, ZealConstants::Display::FullHdHeight, ZealConstants::Display::DefaultRefreshHz});
    }
    return list;
}

void PlayerApp::ToggleFullscreen() {
    if (!window || options.smokeTest) return;
    GameSettings updated = SaveSystem::ActiveSettings();
    updated.windowMode = (currentWindowMode == WindowMode::Windowed) ? WindowMode::Fullscreen : WindowMode::Windowed;
    updated.fullscreen = (updated.windowMode == WindowMode::Fullscreen);
    SaveSystem::ApplySettings(updated);
}

void PlayerApp::ToggleFlashlight() {
    for (GameObject& object : scene.objects) {
        if (object.light && object.light->type == LightType::Spot && object.light->followCamera) {
            object.light->enabled = !object.light->enabled;
        }
    }
}

void PlayerApp::CapturePlayerMouse() {
    if (!window || !playerController || playerMouseCaptured) return;
    playerMouseCaptured = true;
    rawMouseReady = false;
    inputReader.ResetMouse();
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
}

void PlayerApp::ReleasePlayerMouse() {
    if (!playerMouseCaptured) return;
    playerMouseCaptured = false;
    rawMouseReady = false;
    playerInput = PlayerInput{};
    inputReader.ResetMouse();
    if (window) {
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        }
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

void PlayerApp::SyncCursorLock() {
    if (playerMouseCaptured) {
        scriptCursorLocked = false;
        return;
    }
    const bool wantLock = !options.smokeTest && scriptInput.IsCursorLocked();
    if (wantLock == scriptCursorLocked) return;

    scriptCursorLocked = wantLock;
    inputReader.ResetMouse();
    if (!window) return;

    if (wantLock) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        }
    } else {
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        }
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

void PlayerApp::UpdateInputAndCamera(float dt, int fbWidth, int fbHeight) {
    (void)dt;
    (void)fbWidth;
    (void)fbHeight;

    const bool windowFocused = options.smokeTest || glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
    if (!windowFocused) {
        if (playerMouseCaptured) {
            ReleasePlayerMouse();
        }
        if (scriptCursorLocked) {
            scriptInput.SetCursorLocked(false);
            SyncCursorLock();
        }
        scriptInput.Reset();
        inputReader.ResetMouse();
        rawMouseReady = false;
        playerInput = PlayerInput{};
        prevJumpDown = false;
        return;
    }

    const bool altDown = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS ||
                         glfwGetKey(window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS;
    const bool enterDown = glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS;
    const bool altEnter = altDown && enterDown;
    if (altEnter && !prevAltEnterDown) {
        ToggleFullscreen();
    }
    prevAltEnterDown = altEnter;

    scriptInput.Advance(inputReader.Sample(true, Vector2{}));
    SyncCursorLock();

    auto ensureDefaultAction = [this](const char* name, std::initializer_list<InputButton> defaults) {
        if (!scriptInput.HasAction(name)) {
            scriptInput.BindAction(name, defaults);
        }
    };
    ensureDefaultAction("MoveForward", {Key::W});
    ensureDefaultAction("MoveBackward", {Key::S});
    ensureDefaultAction("MoveLeft", {Key::A});
    ensureDefaultAction("MoveRight", {Key::D});
    ensureDefaultAction("Jump", {Key::Space, GamepadButton::South});
    ensureDefaultAction("Crouch", {Key::LeftControl, Key::C});
    ensureDefaultAction("Walk", {Key::LeftShift});
    ensureDefaultAction("Flashlight", {Key::F});

    const bool flashlightHeld = scriptInput.IsActionHeld(scriptInput.Current(), "Flashlight");
    if (flashlightHeld && !prevFlashlightDown) {
        ToggleFlashlight();
    }
    prevFlashlightDown = flashlightHeld;

    if (playerController) {
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS && playerMouseCaptured) {
            ReleasePlayerMouse();
        } else if (!playerMouseCaptured && !uiSystem.WantsMouseCapture() &&
                   glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS && !prevLeftMouseDown) {
            CapturePlayerMouse();
        }

        if (playerMouseCaptured) {
            double mx = 0.0;
            double my = 0.0;
            glfwGetCursorPos(window, &mx, &my);
            if (rawMouseReady) {
                const GameSettings& gs = SaveSystem::ActiveSettings();
                const float sensitivity = std::clamp(gs.mouseSensitivity, ZealConstants::Settings::MinMouseSensitivity, ZealConstants::Settings::MaxMouseSensitivity);
                const float ySign = gs.invertY ? 1.0f : -1.0f;
                const float dx = static_cast<float>(mx - lastMouseX);
                const float dy = static_cast<float>(my - lastMouseY);
                pendingCameraRigInput.lookDelta = { dx, dy };
                pendingCameraRigInput.inputActive = true;
                if (!cameraRigWorld.HasActiveCamera(scene)) {
                    camera.yaw += dx * sensitivity;
                    camera.pitch = std::clamp(
                        camera.pitch + dy * sensitivity * ySign, -ZealConstants::Camera::PitchLimitDegrees, ZealConstants::Camera::PitchLimitDegrees);
                }
            } else {
                pendingCameraRigInput = {};
            }
            lastMouseX = mx;
            lastMouseY = my;
            rawMouseReady = true;

            const InputSample& cur = scriptInput.Current();
            if (cur.hasGamepad && glm::length(glm::vec2(cur.rightStick.x, cur.rightStick.y)) > 0.05f) {
                pendingCameraRigInput.lookDelta += glm::vec2(cur.rightStick.x, -cur.rightStick.y) * (dt * 600.0f);
                pendingCameraRigInput.inputActive = true;
            }
            glm::vec2 move(0.0f);
            if (scriptInput.IsActionHeld(cur, "MoveForward")) move.y += 1.0f;
            if (scriptInput.IsActionHeld(cur, "MoveBackward")) move.y -= 1.0f;
            if (scriptInput.IsActionHeld(cur, "MoveRight")) move.x += 1.0f;
            if (scriptInput.IsActionHeld(cur, "MoveLeft")) move.x -= 1.0f;
            if (cur.hasGamepad && glm::length(move) < ZealConstants::Player::MovementThreshold) {
                move.x = cur.leftStick.x;
                move.y = cur.leftStick.y;
            }

            const bool jumpDown = scriptInput.IsActionHeld(cur, "Jump");
            playerInput.move = move;
            playerInput.yaw = camera.yaw;
            playerInput.jumpPressed = jumpDown && !prevJumpDown;
            playerInput.crouch = scriptInput.IsActionHeld(cur, "Crouch");
            playerInput.walk = scriptInput.IsActionHeld(cur, "Walk");
            prevJumpDown = jumpDown;
        } else {
            playerInput = PlayerInput{};
            prevJumpDown = false;
        }
    } else {
        rawMouseReady = false;
        const InputSample& cur = scriptInput.Current();
        pendingCameraRigInput = {};
        if (scriptCursorLocked) {
            pendingCameraRigInput.lookDelta = { cur.mouseDelta.x, cur.mouseDelta.y };
            pendingCameraRigInput.inputActive = true;
        }
        if (cur.hasGamepad && glm::length(glm::vec2(cur.rightStick.x, cur.rightStick.y)) > 0.05f) {
            pendingCameraRigInput.lookDelta += glm::vec2(cur.rightStick.x, -cur.rightStick.y) * (dt * 600.0f);
            pendingCameraRigInput.inputActive = true;
        }
    }
}

void PlayerApp::UpdateUI(int fbWidth, int fbHeight) {
    UIInputState uiInput;
    int winW = fbWidth;
    int winH = fbHeight;
    glfwGetWindowSize(window, &winW, &winH);

    double cursorX = 0.0;
    double cursorY = 0.0;
    glfwGetCursorPos(window, &cursorX, &cursorY);
    const float scaleX = winW > 0 ? static_cast<float>(fbWidth) / static_cast<float>(winW) : 1.0f;
    const float scaleY = winH > 0 ? static_cast<float>(fbHeight) / static_cast<float>(winH) : 1.0f;

    const bool windowFocused = options.smokeTest || glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
    const bool leftDown = windowFocused && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool pointerEnabled = windowFocused && !playerMouseCaptured && !scriptCursorLocked && !options.smokeTest;

    uiInput.pointerValid = pointerEnabled;
    uiInput.mouseX = static_cast<float>(cursorX) * scaleX;
    uiInput.mouseY = static_cast<float>(cursorY) * scaleY;
    uiInput.mouseDown = pointerEnabled && leftDown;
    uiInput.mousePressed = pointerEnabled && leftDown && !prevLeftMouseDown;
    uiInput.mouseReleased = pointerEnabled && !leftDown && prevLeftMouseDown;

    const bool altDown = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS ||
                         glfwGetKey(window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS;
    const bool navEnabled = pointerEnabled && !altDown;
    const bool navUp = navEnabled && glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS;
    const bool navDown = navEnabled && glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS;
    const bool navLeft = navEnabled && glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS;
    const bool navRight = navEnabled && glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS;
    const bool navSubmit = navEnabled && (glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS ||
                                          glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS);

    uiInput.navPrev = navUp && !prevNavUp;
    uiInput.navNext = navDown && !prevNavDown;
    uiInput.navLeft = navLeft && !prevNavLeft;
    uiInput.navRight = navRight && !prevNavRight;
    uiInput.navSubmit = navSubmit && !prevNavSubmit;

    prevLeftMouseDown = leftDown;
    prevNavUp = navUp;
    prevNavDown = navDown;
    prevNavLeft = navLeft;
    prevNavRight = navRight;
    prevNavSubmit = navSubmit;

    const bool smokeInteractive = options.smokeTest && !options.smokeClickTargets.empty();
    uiSystem.Update(scene, static_cast<float>(fbWidth), static_cast<float>(fbHeight), uiInput,
                    !options.smokeTest || smokeInteractive);

    if (!options.smokeTest) {
        for (const std::string& action : uiSystem.TriggeredActions()) {
            if (action == "ui.resume") {
                Time::SetChannelScale(TimeChannels::World, 1.0f);
                Time::SetTimeScale(1.0f);
            } else if (action == "ui.quicksave") {
                SaveData data;
                data.sceneKey = SceneManager::GetActiveSceneName();
                data.summary = "Quick Save";
                data.SetVector3("cameraPos", Vector3(camera.position));
                SaveSystem::SaveSlot("quicksave", data);
            } else if (action == "ui.quit") {
                if (window) {
                    glfwSetWindowShouldClose(window, GLFW_TRUE);
                }
            } else if (action.rfind("ui.load_scene:", 0) == 0) {
                const std::string target = action.substr(14);
                if (!target.empty()) {
                    fs::path targetPath = fs::u8path(target);
                    if (!targetPath.is_absolute()) {
                        const fs::path assetPath = assets ? assets->Path(target) : (gameRoot / targetPath);
                        targetPath = fs::is_regular_file(assetPath) ? assetPath : (gameRoot / targetPath);
                    }
                    if (fs::is_regular_file(targetPath)) {
                        SceneManager::LoadScene(targetPath.u8string().c_str());
                    }
                }
            }
        }
    }
}

void PlayerApp::UpdateParticles(float dt) {
    (void)dt;
    particleBatches.clear();
    std::unordered_set<std::uint32_t> aliveEmitters;
    struct SortedBatch {
        float distSq = 0.0f;
        ParticleRenderBatch batch;
    };
    std::vector<SortedBatch> sorted;

    for (const GameObject& object : scene.objects) {
        if (!object.particleSystem || !object.particleSystem->enabled || !scene.IsVisible(object.id)) {
            continue;
        }
        aliveEmitters.insert(object.id);
        const ParticleSystemComponent& ps = *object.particleSystem;
        ParticleSystemRuntime& rt = particleRuntimes[object.id];
        const float stepDt = Time::DeltaTimeFor(ps.timeChannel, object.timeScale);
        const glm::mat4 world = scene.WorldMatrix(object.id);
        rt.Update(ps, world, stepDt);

        if (rt.ActiveCount() > 0) {
            ParticleRenderBatch batch;
            batch.texture = ps.texture;
            batch.additiveBlend = ps.additiveBlend;
            rt.BuildInstances(ps, camera.position, batch.instances);
            if (!batch.instances.empty()) {
                const glm::vec3 d = glm::vec3(world[3]) - camera.position;
                sorted.push_back({glm::dot(d, d), std::move(batch)});
            }
        }
    }

    for (auto it = particleRuntimes.begin(); it != particleRuntimes.end();) {
        if (aliveEmitters.find(it->first) == aliveEmitters.end()) {
            it = particleRuntimes.erase(it);
        } else {
            ++it;
        }
    }

    std::stable_sort(sorted.begin(), sorted.end(), [](const SortedBatch& a, const SortedBatch& b) {
        if (a.batch.additiveBlend != b.batch.additiveBlend) {
            return !a.batch.additiveBlend; // Draw alpha-blended back-to-front before additive
        }
        return a.distSq > b.distSq;
    });
    particleBatches.reserve(sorted.size());
    for (SortedBatch& sb : sorted) {
        particleBatches.push_back(std::move(sb.batch));
    }
}

void PlayerApp::TickSimulation(float dt) {
    SceneManager::Pump();

    {
        const ScopedScriptInput inputScope(scriptInput);
        scriptRunner.Step(dt);
    }

    if (navMeshWorld.HasNavMesh()) {
        navMeshWorld.UpdateAgents(scene, Time::UnscaledDeltaTime());
    }

    const float fixedStep = Time::FixedDeltaTime();
    if (fixedStep > 0.0f && dt > 0.0f) {
        physicsAccumulator += dt;
        int steps = 0;
        const ScopedScriptInput inputScope(scriptInput);
        while (physicsAccumulator >= fixedStep && steps < ZealConstants::Time::MaxStepsPerFrame) {
            destructionWorld.Step(scene, physicsWorld, *assets, fixedStep, &scriptRunner);
            physicsWorld.Step(scene, fixedStep, &scriptRunner);
            clothWorld.Step(scene, *assets, fixedStep, &scriptRunner);
            physicsAccumulator -= fixedStep;
            ++steps;
        }
        if (physicsAccumulator > fixedStep) {
            physicsAccumulator = fixedStep;
        }
    }

    scene.UpdateDayNight(dt);

    const double animationStart = options.smokeTest ? glfwGetTime() : 0.0;
    Animator::StepScene(scene, *assets, animators, skinPalettes, &scriptRunner);
    if (options.smokeTest)
        animationCpuMs = (glfwGetTime() - animationStart) * ZealConstants::Time::MillisecondsPerSecond;

    const bool vcamActive = cameraRigWorld.HasActiveCamera(scene);
    if (playerController) {
        playerController->Update(dt, playerInput);
        playerInput.jumpPressed = false;
        if (!vcamActive) {
            camera.position = playerController->Eye();
            camera.roll = 0.0f;
        }
        if (const GameObject* camObj = scene.Find(activeCameraId)) {
            const glm::mat4 current = scene.WorldMatrix(camObj->id);
            Transform world;
            world.position = playerController->Feet();
            world.rotation = DirectionToRotation(glm::vec3(camera.Forward().x, 0.0f, camera.Forward().z));
            world.scale = {glm::length(glm::vec3(current[0])), glm::length(glm::vec3(current[1])),
                           glm::length(glm::vec3(current[2]))};
            scene.SetWorldMatrix(camObj->id, world.Matrix());
        }
    }

    const float aspect = (renderer && renderer->Height() > 0)
        ? (static_cast<float>(renderer->Width()) / static_cast<float>(renderer->Height()))
        : (16.0f / 9.0f);
    if (cameraRigWorld.Step(scene, &physicsWorld, Time::UnscaledDeltaTime(), pendingCameraRigInput, aspect)) {
        const CameraPose& pose = cameraRigWorld.OutputPose();
        camera.SetFromPose(pose.position, pose.orientation);
        camera.fov = pose.fov;
        camera.nearPlane = pose.nearPlane;
        camera.farPlane = pose.farPlane;
        camera.focusDistance = pose.focusDistance;
        camera.aperture = pose.aperture;
        if (!playerController && activeCameraId != 0) {
            if (GameObject* camObj = scene.Find(activeCameraId)) {
                const glm::mat4 rotMat = glm::mat4_cast(pose.orientation);
                glm::mat4 worldMat = rotMat;
                worldMat[3] = glm::vec4(pose.position, 1.0f);
                scene.SetWorldMatrix(camObj->id, worldMat);
                if (camObj->camera) {
                    camObj->camera->fov = pose.fov;
                    camObj->camera->nearPlane = pose.nearPlane;
                    camObj->camera->farPlane = pose.farPlane;
                }
            }
        }
    } else if (!playerController) {
        if (const GameObject* camObj = scene.Find(activeCameraId)) {
            // Sync render camera from the active scene Camera GameObject (e.g. driven by gameplay scripts).
            const glm::mat4 world = scene.WorldMatrix(camObj->id);
            camera.position = glm::vec3(world[3]);
            camera.roll = 0.0f;
            const glm::vec3 forward = glm::mat3(world) * glm::vec3(0.0f, 0.0f, -1.0f);
            if (glm::length(forward) > 1e-4f) {
                camera.LookAt(camera.position + glm::normalize(forward));
            }
            if (camObj->camera) {
                camera.fov = camObj->camera->fov;
                camera.nearPlane = camObj->camera->nearPlane;
                camera.farPlane = camObj->camera->farPlane;
            }
        }
    }
    pendingCameraRigInput = {};

    UpdateParticles(dt);
    audioEngine.SyncScene(scene, *assets, false);
}

int PlayerApp::Run() {
    Zeal::LoadProfiler::BeginSession("Startup");
    Debug::SetLogHandler(PlayerDebugLogHandler, nullptr);

    {
        const Zeal::ScopedLoadTimer initTimer(Zeal::LoadMetricCategory::EngineInit, 1);
        ResolvePathsAndManifests();

        const fs::path userDataDir = Zeal::Platform::UserDataDirectory(
            appMeta.appName.empty() ? std::string("ZealGame") : appMeta.appName);

        CrashHandlerConfig crashCfg;
        crashCfg.appName = appMeta.appName.empty() ? std::string("ZealGame") : appMeta.appName;
        crashCfg.appVersion = appMeta.version.empty() ? std::string("1.0.0") : appMeta.version;
        crashCfg.logDirectory = userDataDir;
        crashCfg.installSignalHandlers = !options.smokeTest;
        CrashHandler::Initialize(crashCfg);

        PlatformInitConfig platCfg;
        platCfg.appName = crashCfg.appName;
        if (appMeta.steamAppId > 0) {
            platCfg.appId = std::to_string(appMeta.steamAppId);
        }
        platCfg.localDataDir = userDataDir;
        platCfg.pluginDirectory = gameRoot;
        platCfg.allowExternalPlugin = !options.smokeTest;
        platformHost.Initialize(platCfg);

        localizationTable.LoadDirectory(gameRoot / "Assets" / "Localization");
        if (platformHost.Services() != nullptr) {
            localizationTable.SetLanguage(platformHost.Services()->GetUserLanguage());
        }

        InitWindowAndOpenGL();
        currentWindowMode = isFullscreen ? WindowMode::Fullscreen : WindowMode::Windowed;
        glfwGetWindowPos(window, &windowedX, &windowedY);
        glfwGetWindowSize(window, &lastAppliedWidth, &lastAppliedHeight);
        lastAppliedVsync = bootConfig.vsync;

        // Show splash screen immediately after GL context creation (zero white window).
        InitSplashScreen();

        {
            const Zeal::ScopedLoadTimer audioTimer(Zeal::LoadMetricCategory::Audio, 1);
            if (!audioEngine.Initialize(options.smokeTest)) {
                Debug::LogWarning("Audio device unavailable; falling back to headless audio mode.");
                if (!audioEngine.Initialize(true)) {
                    Debug::LogWarning("Headless audio initialization also failed; continuing without audio.");
                }
            }
        }

        // Scan project assets off the main thread while keeping the splash screen responsive.
        assets = std::make_unique<AssetManager>(gameRoot, false);
        auto scanFuture = std::async(std::launch::async, [this]() { assets->Scan(); });
        while (scanFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready &&
               !glfwWindowShouldClose(window)) {
            RenderSplashFrame(0.05f, true, "Indexing assets...");
            if (options.smokeTest || !bootConfig.splash.enabled) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        scanFuture.get();
        if (glfwWindowShouldClose(window)) {
            return 0;
        }

        RenderSplashFrame(0.10f, true, "Compiling shaders...");
        {
            const Zeal::ScopedLoadTimer shaderTimer(Zeal::LoadMetricCategory::Shaders, 1);
            renderer = std::make_unique<Renderer>(shaderHostRoot);
        }
        RenderSplashFrame(0.14f, true, "Preparing runtime...");

        saveStore = std::make_unique<SaveStore>(userDataDir);

        Loc::Bind(&localizationTable);
        PlatformServices::Bind(platformHost.Services());
        const bool hasSavedSettings = fs::is_regular_file(saveStore->SettingsFilePath());
        SaveSystem::SetVideoHandler(&PlayerApp::OnApplyVideoSettings, &PlayerApp::OnQueryResolutions, this);
        if (hasSavedSettings) {
            SaveSystem::Bind(saveStore.get(), &audioEngine, &scriptInput);
        } else {
            SaveSystem::SetVideoHandler(nullptr, &PlayerApp::OnQueryResolutions, this);
            SaveSystem::Bind(saveStore.get(), &audioEngine, &scriptInput);
            GameSettings initialSettings = SaveSystem::ActiveSettings();
            initialSettings.windowWidth = std::max(ZealConstants::Display::MinWidth, bootConfig.windowWidth);
            initialSettings.windowHeight = std::max(ZealConstants::Display::MinHeight, bootConfig.windowHeight);
            initialSettings.fullscreen = bootConfig.fullscreen;
            initialSettings.windowMode = bootConfig.fullscreen ? WindowMode::Fullscreen : WindowMode::Windowed;
            initialSettings.vsync = bootConfig.vsync;
            if (platformHost.Services() != nullptr && !platformHost.Services()->GetUserLanguage().empty()) {
                initialSettings.language = platformHost.Services()->GetUserLanguage();
            }
            SaveSystem::ApplySettings(initialSettings);
            SaveSystem::SetVideoHandler(&PlayerApp::OnApplyVideoSettings, &PlayerApp::OnQueryResolutions, this);
        }
    }

    Time::Reset();
    RenderSplashFrame(0.16f, true, "Loading game module...");
    LoadOptionalGameModule();
    LoadInitialScene();
    if (glfwWindowShouldClose(window)) {
        return 0;
    }

    Zeal::LoadProfiler::EndSession(true, true);

    double lastTime = glfwGetTime();
    int renderedFrames = 0;
    std::vector<double> animationSamples, sceneGpuSamples;
    const int warmupFrames = options.smokeFrames >= profileWarmupFrames + profileWindowFrames
        ? profileWarmupFrames : shortWarmupFrames;
    std::size_t nextSmokeClick = 0;
    int smokeClickPhase = 0; // 0 = wait/press, 1 = release
    bool minimizedPausedAudio = false;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        platformHost.Tick();

        int fbW = 0;
        int fbH = 0;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        if (fbW <= 0 || fbH <= 0) {
            if (options.smokeTest) {
                fbW = windowedWidth;
                fbH = windowedHeight;
            } else {
                if (!minimizedPausedAudio) {
                    audioEngine.SetPausedAll(true);
                    minimizedPausedAudio = true;
                }
                lastTime = glfwGetTime();
                glfwWaitEventsTimeout(ZealConstants::Player::IdleWaitSeconds);
                continue;
            }
        }
        if (minimizedPausedAudio) {
            audioEngine.SetPausedAll(false);
            minimizedPausedAudio = false;
        }

        const double now = glfwGetTime();
        const float rawDt = options.smokeTest
            ? (1.0f / ZealConstants::Time::FixedRateHz)
            : std::clamp(static_cast<float>(now - lastTime), 0.0f, ZealConstants::Time::MaxDeltaSeconds);
        lastTime = now;

        Time::BeginFrame(rawDt);

        // Apply qualityPreset and renderScale from active GameSettings
        const GameSettings& activeGs = SaveSystem::ActiveSettings();
        const float renderScale = options.smokeTest ? 1.0f : std::clamp(activeGs.renderScale, ZealConstants::Settings::MinRenderScale, ZealConstants::Settings::MaxRenderScale);
        const int renderW = std::max(1, static_cast<int>(std::round(static_cast<float>(fbW) * renderScale)));
        const int renderH = std::max(1, static_cast<int>(std::round(static_cast<float>(fbH) * renderScale)));
        if (renderer->Width() != renderW || renderer->Height() != renderH) {
            renderer->Resize(renderW, renderH);
        }
        const bool presetShadows = (activeGs.qualityPreset >= 1);
        const bool presetSsao = (activeGs.qualityPreset >= ZealConstants::Player::SsaoMinQuality);
        const bool presetBloom = (activeGs.qualityPreset >= 1);
        const bool presetFxaa = (activeGs.qualityPreset >= 1);
        renderer->shadowsEnabled = scene.lighting.shadowsEnabled && presetShadows;
        renderer->ssaoEnabled = scene.lighting.ssaoEnabled && presetSsao;
        renderer->skyboxEnabled = scene.lighting.skyboxEnabled;
        renderer->bloomEnabled = scene.lighting.bloomEnabled && presetBloom;
        renderer->fxaaEnabled = scene.lighting.fxaaEnabled && presetFxaa;
        renderer->exposure = scene.lighting.exposure;
        renderer->bloomThreshold = scene.lighting.bloomThreshold;
        renderer->bloomIntensity = scene.lighting.bloomIntensity;

        UpdateInputAndCamera(Time::DeltaTime(), renderW, renderH);
        if (options.smokeTest && nextSmokeClick < options.smokeClickTargets.size() && renderedFrames >= ZealConstants::Player::SmokeClickDelayFrames) {
            const std::string& targetName = options.smokeClickTargets[nextSmokeClick];
            uint32_t targetId = 0;
            for (const GameObject& obj : scene.objects) {
                if (obj.name == targetName && scene.IsVisible(obj.id)) {
                    targetId = obj.id;
                    break;
                }
            }
            if (targetId != 0) {
                if (const std::optional<UIRect> rect = uiSystem.GetScreenRect(targetId)) {
                    UIInputState clickInput{};
                    clickInput.pointerValid = true;
                    clickInput.mouseX = rect->x + rect->width * 0.5f;
                    clickInput.mouseY = rect->y + rect->height * 0.5f;
                    if (smokeClickPhase == 0) {
                        clickInput.mouseDown = true;
                        clickInput.mousePressed = true;
                        smokeClickPhase = 1;
                    } else {
                        clickInput.mouseReleased = true;
                        smokeClickPhase = 0;
                        ++nextSmokeClick;
                    }
                    uiSystem.Update(scene, static_cast<float>(renderW), static_cast<float>(renderH), clickInput, true);
                } else {
                    UpdateUI(renderW, renderH);
                }
            } else {
                UpdateUI(renderW, renderH);
            }
        } else {
            UpdateUI(renderW, renderH);
        }
        TickSimulation(Time::DeltaTime());

        renderer->Draw(scene, *assets, camera, 0, false, &skinPalettes, &particleBatches);
        renderer->DrawGameUI(uiSystem.DrawList(), *assets);
        renderer->PresentToBackbuffer(fbW, fbH);

        if (splashFadeOutRemaining > 0.0f && splashRenderer && splashRenderer->IsInitialized()) {
            const float denom = std::max(0.001f, bootConfig.splash.fadeOutDuration);
            const float alpha = std::clamp(splashFadeOutRemaining / denom, 0.0f, 1.0f);
            splashRenderer->RenderFadeOverlay(fbW, fbH, alpha);
            splashFadeOutRemaining = std::max(0.0f, splashFadeOutRemaining - Time::UnscaledDeltaTime());
            if (splashFadeOutRemaining <= 0.0f) {
                splashRenderer->Shutdown();
            }
        }

        glfwSwapBuffers(window);
        if (!windowShown && !options.smokeTest) {
            glfwShowWindow(window);
            windowShown = true;
            Zeal::LoadProfiler::MarkFirstVisibleFrame();
        }
        ++renderedFrames;
        if (options.smokeTest && renderedFrames > warmupFrames) {
            animationSamples.push_back(animationCpuMs);
            if (renderer->Stats().totalGpuMs > 0)
                sceneGpuSamples.push_back(renderer->Stats().totalGpuMs);
            if (animationSamples.size() == static_cast<size_t>(profileWindowFrames) ||
                renderedFrames == options.smokeFrames) {
                std::cout << "[Profile] Poses=" << skinPalettes.size() << " | Samples=" << animationSamples.size();
                PrintTimings("Animation CPU", animationSamples);
                PrintTimings("Scene GPU", sceneGpuSamples);
                std::cout << '\n';
            }
        }

        if (options.smokeTest && renderedFrames >= std::max(1, options.smokeFrames)) {
            if (!options.screenshotPath.empty()) {
                renderer->CaptureViewport(options.screenshotPath);
            }
            const GLenum err = glGetError();
            if (err != GL_NO_ERROR) {
                throw std::runtime_error("OpenGL error during ZealPlayer smoke test: " + std::to_string(err));
            }
            std::cout << "ZealPlayer smoke test OK | App=\"" << appMeta.appName
                      << "\" | Scene=\"" << SceneManager::GetActiveSceneName()
                      << "\" | Frames=" << renderedFrames
                      << " | Resolution=" << fbW << "x" << fbH << '\n';
            break;
        }
    }

    return 0;
}
