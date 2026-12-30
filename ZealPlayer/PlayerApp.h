#pragma once

#include "../EngineRuntimeZeal/ZealConstants.h"
#include "../EngineRuntimeZeal/Animation.h"
#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Audio.h"
#include "../EngineRuntimeZeal/CrashHandler.h"
#include "../EngineRuntimeZeal/InputState.h"
#include "../EngineRuntimeZeal/Localization.h"
#include "../EngineRuntimeZeal/NavMeshWorld.h"
#include "../EngineRuntimeZeal/Particles.h"
#include "../EngineRuntimeZeal/Cloth.h"
#include "../EngineRuntimeZeal/VirtualCamera.h"
#include "../EngineRuntimeZeal/Destruction.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/PlatformServices.h"
#include "../EngineRuntimeZeal/LoadProfiler.h"
#include "../EngineRuntimeZeal/SaveSystem.h"
#include "../EngineRuntimeZeal/Scene.h"
#include "../EngineRuntimeZeal/ScriptRunner.h"
#include "../EngineRuntimeZeal/SplashScreen.h"
#include "../EngineRuntimeZeal/UISystem.h"
#include "../EngineRuntimeZeal/ZealBoot.h"

#include "LiveScripts.h"
#include "Physics.h"
#include "Renderer.h"
#include "ViewportInput.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct GLFWwindow;

struct PlayerLaunchOptions {
    std::filesystem::path gameRoot;
    std::filesystem::path overrideScene;
    std::filesystem::path screenshotPath;
    bool smokeTest = false;
    bool strictScripts = false;
    int smokeFrames = ZealConstants::Player::SmokeFrames;
    std::vector<std::string> smokeClickTargets;
};

// Standalone game host linking only EngineRuntimeZeal and core subsystems (zero ImGui/Editor).
class PlayerApp {
public:
    explicit PlayerApp(PlayerLaunchOptions options);
    ~PlayerApp();

    PlayerApp(const PlayerApp&) = delete;
    PlayerApp& operator=(const PlayerApp&) = delete;

    int Run();

private:
    void ResolvePathsAndManifests();
    void InitWindowAndOpenGL();
    void InitSplashScreen();
    void RenderSplashFrame(float progress, bool isIndeterminate, const char* phaseName);
    void LoadOptionalGameModule();
    void LoadInitialScene();
    void SetupActiveScene();
    void TearDownRuntimeBindings();

    void TickSimulation(float dt);
    void UpdateInputAndCamera(float dt, int fbWidth, int fbHeight);
    void UpdateUI(int fbWidth, int fbHeight);
    void UpdateParticles(float dt);
    void ToggleFullscreen();
    void ApplyVideoSettings(const GameSettings& settings);
    std::vector<DisplayResolution> QueryAvailableResolutions() const;
    void ToggleFlashlight();
    void CapturePlayerMouse();
    void ReleasePlayerMouse();
    void SyncCursorLock();

    static void OnSceneLoaded(void* userData);
    static void OnApplyVideoSettings(const GameSettings& settings, void* userData);
    static std::vector<DisplayResolution> OnQueryResolutions(void* userData);

    PlayerLaunchOptions options;
    double animationCpuMs = 0.0;
    std::filesystem::path gameRoot;
    std::filesystem::path shaderHostRoot;

    Zeal::ZealApp appMeta;
    Zeal::ZealBoot bootConfig;

    GLFWwindow* window = nullptr;
    bool glfwInitialized = false;
    bool isFullscreen = false;
    WindowMode currentWindowMode = WindowMode::Windowed;
    int lastAppliedWidth = 0;
    int lastAppliedHeight = 0;
    bool lastAppliedVsync = true;
    int windowedX = ZealConstants::Player::WindowOffset;
    int windowedY = ZealConstants::Player::WindowOffset;
    int windowedWidth = ZealConstants::Display::HdWidth;
    int windowedHeight = ZealConstants::Display::HdHeight;

    std::unique_ptr<AssetManager> assets;
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<Zeal::SplashScreenRenderer> splashRenderer;
    std::unique_ptr<SaveStore> saveStore;
    std::unique_ptr<PlayerController> playerController;

    bool windowShown = false;
    double splashStartTime = 0.0;
    float splashFadeOutRemaining = 0.0f;

    Scene scene;
    EditorCamera camera;
    std::uint32_t activeCameraId = 0;

    LiveScripts liveScripts;
    ScriptRunner scriptRunner;
    PhysicsWorld physicsWorld;
    DestructionWorld destructionWorld;
    ClothWorld clothWorld;
    CameraRigWorld cameraRigWorld;
    CameraRigInput pendingCameraRigInput{};
    AudioEngine audioEngine;
    NavMeshWorld navMeshWorld;
    UISystem uiSystem;
    LocalizationTable localizationTable;
    PlatformServiceHost platformHost;

    std::unordered_map<std::uint32_t, AnimatorInstance> animators;
    std::unordered_map<std::uint32_t, std::vector<glm::mat4>> skinPalettes;
    std::unordered_map<std::uint32_t, ParticleSystemRuntime> particleRuntimes;
    std::vector<ParticleRenderBatch> particleBatches;

    GlfwInputReader inputReader;
    InputState scriptInput;
    PlayerInput playerInput;
    float physicsAccumulator = 0.0f;

    bool playerMouseCaptured = false;
    bool rawMouseReady = false;
    bool scriptCursorLocked = false;
    double lastMouseX = 0.0;
    double lastMouseY = 0.0;

    bool prevLeftMouseDown = false;
    bool prevAltEnterDown = false;
    bool prevFlashlightDown = false;
    bool prevJumpDown = false;
    bool prevNavUp = false;
    bool prevNavDown = false;
    bool prevNavLeft = false;
    bool prevNavRight = false;
    bool prevNavSubmit = false;
};
