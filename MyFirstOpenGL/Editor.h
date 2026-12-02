#pragma once
#include "Renderer.h"
#include "Component.h"
#include "InputState.h"
#include "LiveScripts.h"
#include "Physics.h"
#include "BuyMenu.h"
#include "Project.h"
#include <optional>
#include <memory>
#include <future>
struct GLFWwindow;
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>
#include <imgui.h>
#include <ImGuizmo.h>

class Editor {
public:
    Editor(AssetManager& assets, Renderer& renderer,
           const std::filesystem::path& engineRoot,
           const std::filesystem::path& initialScene = {});
    ~Editor();
    void EnableInteractiveLoading() { interactiveLoading=true;preloadNeeded=true; }
    bool IsLoading() const { return preloadNeeded||assets.IsLoading()||pendingPlayer.valid()||loadCancelled; }
    void CancelLoading();
    void RetryLoading() { if(loadCancelled){loadCancelled=false;preloadNeeded=true;} }
    void Frame(float deltaTime);
    void Undo();
    void Redo();
    void StartPlay();
    void StopPlay();
    bool IsPlaying() const { return playing; }
    const Scene& RenderScene() const { return playing?playScene:scene; }
    void TickPlay(float deltaTime);
    void AttachWindow(GLFWwindow* window) { nativeWindow=window; }
    bool HasPlayer() const { return playerController!=nullptr; }
    const PlayerController* Player() const { return playerController.get(); }
    const BuySession* Purchases() const { return playing?buySession.get():nullptr; }
    bool IsBuyMenuOpen() const { return buyMenu&&buyMenu->IsOpen(); }
    void Remember();
    uint32_t CreatePlayer();
    uint32_t AddMesh(const std::string& key,const glm::vec3& point);
    void DuplicateSelection();
    void DeleteSelection();
    void SaveScene();
    void OpenScene(const std::filesystem::path& path);
    void SavePrefab();
    void RequestClose();
    void RequestProjectChange(const std::filesystem::path& file);
    std::optional<Project> TakeApprovedProject();
    void Log(const std::string& text);
    bool CloseApproved() const { return closeApproved; }
    ImVec2 ViewportOrigin() const { return sceneOrigin; }
    ImVec2 ViewportSize() const { return sceneSize; }
    Scene scene;
    EditorCamera camera;
    uint32_t selected=0;
    std::vector<std::string> messages;
private:
    friend void RunProjectChangeTests(Editor&, const std::filesystem::path&);
    enum class SceneChangeChoice { Save, Discard, Cancel };
    bool ResolveSceneChange(SceneChangeChoice choice);
    friend void RunLivePlayTest(Editor&, bool);
    friend void RunCharacterPlayTests(Editor&,Renderer&,AssetManager&,const std::filesystem::path&);
    struct Snapshot { Scene scene; uint32_t selected; };
    struct ThumbnailEntry {
        GLuint texture = 0;
        bool owned = false;
        bool flipY = false;
        float aspect = 1.0f;
    };
    AssetManager& assets;
    Renderer& renderer;
    std::filesystem::path engineRoot;
    std::vector<Snapshot> undo,redo;
    Scene playScene;
    LiveScripts liveScripts;
    std::optional<LiveScripts::Stamp> loadedSources;
    LiveScripts::Stamp buildingSources;
    std::future<std::filesystem::path> scriptBuild;
    bool playRequested=false;
    void EnterPlay();
    void PollScriptBuild();
    std::vector<std::unique_ptr<Component>> playScripts;
    bool scriptsStarted=false;
    InputState scriptInput;
    char newScriptName[64]{};
    EditorCamera editCamera;
    bool playing=false,paused=false;
    int characterTeam=0,previewClip=0;
    bool thirdPerson=false,characterDemo=true;
    uint32_t avatarId=0,partnerId=0;
    float characterClock=0;
    glm::vec3 partnerOrigin{0};
    bool interactiveLoading=false,preloadNeeded=false,loadCancelled=false;
    std::shared_ptr<PhysicsBuildProgress> physicsProgress;
    std::future<std::unique_ptr<PlayerController>> pendingPlayer;
    uint32_t playCameraId=0;
    std::unique_ptr<PlayerController> playerController;
    std::unique_ptr<BuySession> buySession;
    std::unique_ptr<BuyMenu> buyMenu;
    GLFWwindow* nativeWindow=nullptr;
    PlayerInput playerInput;
    bool playerCaptured=false,restoreKeyboardNav=false,rawMouseReady=false;
    double lastMouseX=0,lastMouseY=0;
    std::filesystem::path scenePath, pendingPath;
    bool confirmSceneChange=false, pendingNewScene=false, pendingClose=false, closeApproved=false;
    std::optional<Project> pendingProject;
    std::filesystem::path pendingProjectFolder;
    void RequestNewProject(const std::filesystem::path& folder);
    bool projectChangeApproved = false;
    char sceneName[128]="Principal";
    char prefabName[128]="MyPrefab";
    char hierarchyFilter[128] = {};
    char filter[128]="";
    char addComponentFilter[64]{};
    char assetPickerFilter[64]{};
    bool dirty=false,snap=false,local=false,resetLayout=false,gizmoWasUsing=false,navigating=false,showColliders=true;
    bool showPreferences=false,sceneThumbCaptured=false;
    float snapValue=1.f;
    int assetTab=0; // 0: All, 1: Models, 2: Textures, 3: Prefabs, 4: Scenes, 5: Scripts
    std::string selectedAssetKey;
    std::unordered_map<std::string, ThumbnailEntry> thumbnails;
    ImGuizmo::OPERATION operation=ImGuizmo::TRANSLATE;
    ImVec2 sceneOrigin{},sceneSize{};
    void Demo();
    void PrepareResources();
    bool LoadingFrame();
    void FinishPlayer();
    void CancelPlayerBuild();
    void ClearThumbnails();
    const ThumbnailEntry* GetThumbnail(const AssetEntry& entry, int& budget);
    void CaptureActiveSceneThumbnail();
    void PreferencesWindow();
    void Shell();
    void Hierarchy();
    void Inspector();
    void SceneSettings();
    void SceneSettingsPanel();
    void LightInspector(GameObject& object);
    void CameraInspector(GameObject& object);
    void ColliderInspector(GameObject& object);
    void PlayerInspector(GameObject& object);
    void DrawCollisionHelpers();
    void CapturePlayerInput();
    void ReleasePlayerInput();
    uint32_t CreateLight(LightType type);
    void ToggleFlashlight();
    void Assets();
    void Console();
    void Viewport(float dt);
    void FocusSelection();
    void RestoreSceneView();
    void Shortcuts();
    void ReplaceScene(const std::filesystem::path& path, bool empty);
    void SceneChangeDialog();
    glm::vec3 PlacementPoint(const ImVec2& mouse) const;
    void AddPrefab(const std::string& key,const glm::vec3& point);
    void OpenScript(const std::string& key);
};
void ApplyEditorTheme();
void ConfigureEditorFonts();
void DrawEditorButtonShowcase();

void RunCharacterPlayTests(Editor&,Renderer&,AssetManager&,const std::filesystem::path&);
