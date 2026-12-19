#pragma once
#include "Renderer.h"
#include "Component.h"
#include "ViewportInput.h"
#include "InputState.h"
#include "LiveScripts.h"
#include "Physics.h"
#include "Project.h"
#include "CollabClient.h"
#include "CollabPeerBridge.h"
#include "CollabServer.h"
#include "ScriptRunner.h"
#include "ActionRegistry.h"
#include "AssetField.h"
#include "EditorSelection.h"
#include "EditCommand.h"
#include "Panels/EditorPanel.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/Animation.h"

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
    bool CanUndo() const { return history.CanUndo() || pendingSnapshot.has_value(); }
    bool CanRedo() const { return history.CanRedo(); }
    SelectionService& Selection() { return selection; }
    const SelectionService& Selection() const { return selection; }
    CommandHistory& History() { return history; }
    const CommandHistory& History() const { return history; }
    ActionRegistry& Actions() { return actions; }
    const ActionRegistry& Actions() const { return actions; }
    AssetFieldContext MakeAssetFieldContext();
    void PingAsset(const std::string& keyOrGuid);
    void StartPlay();
    void StopPlay();
    bool IsPlaying() const { return playing; }
    const Scene& RenderScene() const { return playing?playScene:scene; }
    void TickPlay(float deltaTime);

    void AttachWindow(GLFWwindow* window) 
    { 
        nativeWindow=window;
        inputReader.Attach(window);
    }

    bool HasPlayer() const { return playerController!=nullptr; }
    const PlayerController* Player() const { return playerController.get(); }
    uint32_t SelectedId() const { return selection.Active(); }
    void Remember(const std::string& label = "Edit Scene");
    void ExecuteCommand(std::unique_ptr<IEditCommand> command);
    void PushExecutedCommand(std::unique_ptr<IEditCommand> command);
    void CommitPendingSnapshot();
    uint32_t CreatePlayer();
    uint32_t CreateEmptyObject();
    uint32_t AddMesh(const std::string& key,const glm::vec3& point);
    bool ReparentObject(uint32_t id, uint32_t newParent);
    bool AssignMaterialToObject(uint32_t objectId, std::size_t slot, const std::string& token);
    bool AssignTextureToObject(uint32_t objectId, const std::string& token);
    bool ToggleObjectVisibility(uint32_t objectId);
    void DuplicateSelection();
    void DeleteSelection();
    void CopySelection();
    void PasteSelection();
    void SaveScene();
    void OpenScene(const std::filesystem::path& path);
    void SavePrefab();
    void RequestClose();
    void RequestProjectChange(const std::filesystem::path& file);
    std::optional<Project> TakeApprovedProject();
    void Log(const std::string& text);
    bool ConnectCollab(const std::string& host, std::uint16_t port);
    void DisconnectCollab();
    bool IsCollabConnected() const { return collab.IsConnected(); }
    bool HostCollab(std::uint16_t port);
    void StopCollabHost();
    bool IsHostingCollab() const { return collabServer.IsRunning(); }
    bool HostCollabByCode();
    bool JoinCollabByCode(const std::string& code);
    void StopCollabSession();
    bool CloseApproved() const { return closeApproved; }
    ImVec2 ViewportOrigin() const { return sceneOrigin; }
    ImVec2 ViewportSize() const { return sceneSize; }

    // Extensible panel system (add future menus/windows via RegisterPanel)
    void RegisterPanel(std::unique_ptr<EditorPanel> panel);
    EditorPanel* FindPanel(const char* id);
    const std::vector<std::unique_ptr<EditorPanel>>& Panels() const { return panels; }

    // Panel draw entrypoints invoked by built-in EditorPanel subclasses
    void DrawHierarchyPanel(bool* pOpen);
    void DrawInspectorPanel(bool* pOpen);
    void DrawSceneSettingsPanel(bool* pOpen);
    void DrawProjectPanel(bool* pOpen);
    void DrawConsolePanel(bool* pOpen);
    void DrawViewportPanel(float dt);
    void DrawHistoryPanel(bool* pOpen);

    Scene scene;
    EditorCamera camera;
    std::vector<std::string> messages;
private:
    enum class SceneChangeChoice { Save, Discard, Cancel };
    bool ResolveSceneChange(SceneChangeChoice choice);
    struct PendingSnapshot {
        Scene beforeScene;
        std::vector<uint32_t> beforeSelection;
        std::string label;
    };
    struct ThumbnailEntry {
        GLuint texture = 0;
        bool owned = false;
        bool flipY = false;
        float aspect = 1.0f;
    };
    AssetManager& assets;
    Renderer& renderer;
    std::filesystem::path engineRoot;
    SelectionService selection;
    CommandHistory history;
    ActionRegistry actions;
    bool commandPaletteOpen = false;
    char commandPaletteFilter[128]{};
    std::optional<PendingSnapshot> pendingSnapshot;
    Scene playScene;
    LiveScripts liveScripts;
    std::optional<LiveScripts::Stamp> loadedSources;
    LiveScripts::Stamp buildingSources;
    std::future<std::filesystem::path> scriptBuild;
    bool playRequested=false;
    void EnterPlay();
    void PollScriptBuild();
    std::optional<LiveScripts::Stamp> failedSources;
    float scriptWatchTimer = 0.0f;
    void StartScriptBuild(bool enterPlay);
    void PollScriptWatch(float dt);
  
    ScriptRunner scriptRunner;
    PhysicsWorld physicsWorld;
    std::unordered_map<uint32_t, AnimatorInstance> animators;
    std::unordered_map<uint32_t, std::vector<glm::mat4>> skinPalettes;
    std::unordered_map<uint32_t, ParticleSystemRuntime> particleRuntimes;
    std::vector<ParticleRenderBatch> particleBatches;
    std::vector<std::unique_ptr<EditorPanel>> panels;
    float physicsAccumulator = 0.0f;
    InputState scriptInput;
    GlfwInputReader inputReader;
    bool scriptCursorLocked = false;
    char newScriptName[64]{};
    EditorCamera editCamera;
    bool playing = false, paused = false, stepOneFrame = false;
    bool interactiveLoading=false,preloadNeeded=false,loadCancelled=false;
    std::shared_ptr<PhysicsBuildProgress> physicsProgress;
    std::future<std::unique_ptr<PlayerController>> pendingPlayer;
    uint32_t playCameraId=0;
    std::unique_ptr<PlayerController> playerController;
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
    bool showPreferences=false, sceneThumbCaptured=false;
    bool consoleShowInfo = true;
    bool consoleShowWarn = true;
    bool consoleShowError = true;
    std::vector<GameObject> clipboard;


    void SelectSingle(uint32_t id);
    void ToggleSelection(uint32_t id);
    bool IsSelected(uint32_t id) const;
    std::vector<uint32_t> ActiveSelection() const;
    float snapValue=1.f;
    int assetTab=0; // 0: All, 1: Models, 2: Textures, 3: Materials, 4: Prefabs, 5: Scenes, 6: Scripts
    std::string selectedAssetKey;
    std::string pingAssetKey;
    float pingHighlightTimer = 0.0f;
    bool pingScrollRequested = false;
    std::unordered_map<std::string, ThumbnailEntry> thumbnails;
    CollabClient collab;
    CollabServer collabServer;
    CollabPeerBridge peerBridge;
    CollabPeerSettings peerSettings;
    char collabUserName[48] = "User";
    //Buffer for IMGUI::InputText needs a fixed array
    char collabHost[64] = "127.0.0.1";
    char collabJoinCode[64]{};
    char peerSignalHost[128] = "0.peerjs.com";
    char peerSignalPath[64] = "/";
    char peerStunUrl[128] = "stun:stun.l.google.com:19302";
    char peerTurnUrl[256]{};
    char peerTurnUser[128]{};
    char peerTurnCred[128]{};
    int collabMode = 0; // 0 = IP / VPN, 1 = Session Code (PeerJS)
    bool showPeerAdvanced = false;
    bool showCollabCameras = true;
    bool showCollabPointers = true;
    bool showCollabNames = true;
    uint32_t lastSentLockId = 0;
    double lastPresenceSentAt = 0.0;
    glm::vec3 lastPresenceCamPos{0.0f};
    glm::vec3 lastPresenceCamFwd{0.0f};
    bool lastPresenceHasPtr = false;
    glm::vec3 lastPresencePtrPos{0.0f};
    std::string collabError;
    //TCP port InputInt (9876 default, matching EZ Scene Collab)
    int collabPort = 9876;
    ImGuizmo::OPERATION operation=ImGuizmo::TRANSLATE;
    ImVec2 sceneOrigin{},sceneSize{};
    void Demo();
    void PollCollab();
    bool IsInCollabSession() const { return collabServer.IsRunning() || collab.IsConnected(); }
    uint32_t CollabLocalPeerId() const;
    std::vector<CollabPeerInfo> CollabPeers() const;
    const std::unordered_map<uint32_t, uint32_t>& CollabLocks() const;
    const std::unordered_map<uint32_t, CollabPresence>& CollabPresences() const;
    std::optional<CollabPeerInfo> CollabLockOwnerInfo(uint32_t objectId) const;
    bool IsObjectLockedByOther(uint32_t objectId) const;
    void SyncCollabSelectionLock();
    void PublishCollabPresence(double nowSeconds, bool viewportHovered);
    void DrawCollabOverlays(double nowSeconds);
    void SendTransformToCollab(uint32_t objectId, const Transform& localTransform);
    void SendObjectToCollab(uint32_t objectId);
    void SendDeleteToCollab(uint32_t objectId);
    void SendSceneSnapshotToCollab();
    void PreserveLockedObjectsAndSyncDiff(const Scene& previous);
    void CollabPopUp();
    void PrepareResources();
    bool LoadingFrame();
    void FinishPlayer();
    void CancelPlayerBuild();
    void ClearThumbnails();
    const ThumbnailEntry* GetThumbnail(const AssetEntry& entry, int& budget);
    void CaptureActiveSceneThumbnail();
    void PreferencesWindow();
    void Shell();
    void SceneSettings();
    void LightInspector(GameObject& object);
    void CameraInspector(GameObject& object);
    void ColliderInspector(GameObject& object);
    void RigidBodyInspector(GameObject& object);
    void SkinnedMeshInspector(GameObject& object);
    void MaterialsInspector(GameObject& object);
    void AnimatorInspector(GameObject& object);
    void DecalInspector(GameObject& object);
    void LightProbeGroupInspector(GameObject& object);
    void ParticleSystemInspector(GameObject& object);
    void PlayerInspector(GameObject& object);
    void UpdateEditSkinPalettes();
    void UpdateParticles(const Scene& targetScene, float dt);
    void DrawCollisionHelpers();
    void CapturePlayerInput();
    void ReleasePlayerInput();
    void SyncCursorLock();
    void SetupPlaySceneObjects();
    static void OnPlaySceneLoaded(void* userData);
    uint32_t CreateLight(LightType type);
    void ToggleFlashlight();
    void FocusSelection();
    void RestoreSceneView();
    void RegisterActions();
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
