#pragma once
#include "../EngineRuntimeZeal/ZealConstants.h"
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
#include "EditorProfiler.h"
#include "EditorSelection.h"
#include "EditCommand.h"
#include "ToastManager.h"
#include "Panels/BuildGameDialog.h"
#include "Panels/EditorPanel.h"
#include "../EngineRuntimeZeal/Cloth.h"
#include "../EngineRuntimeZeal/VirtualCamera.h"
#include "../EngineRuntimeZeal/Destruction.h"
#include "../EngineRuntimeZeal/PhysicsWorld.h"
#include "../EngineRuntimeZeal/Animation.h"
#include "../EngineRuntimeZeal/Audio.h"
#include "../EngineRuntimeZeal/Localization.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/PlatformServices.h"
#include "../EngineRuntimeZeal/SaveSystem.h"
#include "../EngineRuntimeZeal/UISystem.h"
#include "../EngineRuntimeZeal/NavMeshWorld.h"
#include "../EngineRuntimeZeal/Csg.h"

#include <chrono>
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


enum class CsgToolMode { None = 0, Wall = 1, Cut = 2, Ramp = 3, Stairs = 4 };
enum class CsgSelectionMode { Piece = 0, Face = 1, Group = 2 };

struct CsgEditorState {
    bool enabled = false;
    CsgToolMode tool = CsgToolMode::None;
    CsgSelectionMode selectionMode = CsgSelectionMode::Piece;
    uint32_t activeGroupId = 0;
    uint64_t selectedBrushId = 0;
    int selectedFaceIndex = -1;
    bool autoRebuild = true;
    uint32_t activeLeaseGroupId = 0;
    bool leasePending = false;
    std::string leaseDeniedNotice;
};

class AnimationPanel;
class Editor {
    friend class AnimationPanel;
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
    uint32_t CreateEmptyObject(uint32_t parentId = 0);
    uint32_t CreateCameraObject(uint32_t parentId = 0);
    uint32_t AddMesh(const std::string& key,const glm::vec3& point, uint32_t parentId = 0);
    bool ReparentObject(uint32_t id, uint32_t newParent);
    bool AssignMaterialToObject(uint32_t objectId, std::size_t slot, const std::string& token);
    bool AssignTextureToObject(uint32_t objectId, const std::string& token);
    bool AttachScriptToObject(uint32_t objectId, const std::string& scriptKeyOrLabel);
    bool ToggleObjectVisibility(uint32_t objectId);
    bool SaveObjectAsPrefab(uint32_t objectId);
    void DropSelectionToGround();
    void ImportDroppedFiles(const std::vector<std::filesystem::path>& paths);
    void Notify(const std::string& text, ToastKind kind = ToastKind::Info, float duration = ZealConstants::Editor::ToastSeconds);
    std::string WindowTitle() const;
    bool IsDirty() const { return dirty; }
    void SelectAssetForInspector(const std::string& key);
    void BeginRenameSelectedObject();
    void DuplicateSelection();
    void DeleteSelection();
    void CopySelection();
    void PasteSelection();
    void SaveScene();
    void OpenScene(const std::filesystem::path& path);
    void OpenBuildGameDialog();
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
    void OpenAnimation(uint32_t objectId, const std::string& reference = {});
    void OpenScript(const std::string& key, int line = 0);
    void DrawProfilerPanel(bool* pOpen);
    EditorProfiler& Profiler() { return profiler; }
    const EditorProfiler& Profiler() const { return profiler; }

    Scene scene;
    EditorCamera camera;
    std::vector<std::string> messages;

    // CSG Editing & Collab Lease Contract
    CsgEditorState csgState;
    std::unordered_map<uint32_t, CsgBuildResult> csgBuilds;
    uint32_t CreateNewCsgGroup();
    uint32_t EnsureActiveCsgGroup();
    bool BeginCsgGroupEditLease(uint32_t groupId);
    void EndCsgGroupEditLease(uint32_t groupId = 0);
    bool IsCsgGroupLockedByOther(uint32_t groupId) const;
    std::string CsgGroupLockOwnerName(uint32_t groupId) const;
    bool CommitCsgGroupChange(uint32_t groupId,
                              const CsgGroupComponent& beforeGroup,
                              const CsgGroupComponent& afterGroup,
                              const std::string& label,
                              bool releaseLeaseAfter = true);
    void RebuildCsgGroup(uint32_t groupId);
    void ScheduleCsgRebuild(uint32_t groupId);
    const CsgBuildResult* GetCsgBuild(uint32_t groupId) const;
    void SendSceneSettingsToCollab();
    void SendMaterialDeltaToCollab(const std::string& materialKey, const MaterialAsset& material);

    struct CollabAssetWarning {
        uint32_t objectId = 0;
        std::string objectName;
        std::string assetKey;
        std::string kind;
    };
    std::vector<CollabAssetWarning> collabAssetWarnings;
    void RefreshCollabAssetWarnings();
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
    ToastManager toasts;
    BuildGameDialog buildGameDialog;
    bool commandPaletteOpen = false;
    char commandPaletteFilter[ZealConstants::Buffers::Editor::CommandPaletteFilterCapacity]{};
    bool inspectorLocked = false;
    uint32_t inspectorLockedId = 0;
    std::string inspectedAssetKey;
    uint32_t hierarchyRenamingId = 0;
    char hierarchyRenameBuf[ZealConstants::Buffers::Editor::HierarchyRenameBufCapacity]{};
    bool hierarchyRenameFocus = false;
    bool hierarchyScrollToActive = false;
    uint32_t hierarchyLastClickedId = 0;
    bool marqueeActive = false;
    ImVec2 marqueeStart{};
    ImVec2 marqueeEnd{};
    float cameraSpeedHudTimer = 0.0f;
    float autosaveTimer = 0.0f;
    char consoleSearch[ZealConstants::Buffers::Editor::ConsoleSearchCapacity]{};
    std::string projectRenamingKey;
    char projectRenameBuf[ZealConstants::Buffers::Editor::ProjectRenameBufCapacity]{};
    bool projectRenameFocus = false;
    std::string projectDeleteKey;
    bool projectDeleteModal = false;
    int projectCreateKind = 0; // 1=Folder, 2=Material, 3=Script, 4=Scene
    char projectCreateBuf[ZealConstants::Buffers::Editor::ProjectCreateBufCapacity]{};
    bool projectCreateModal = false;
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
    DestructionWorld destructionWorld;
    ClothWorld clothWorld;
    CameraRigWorld cameraRigWorld;
    AudioEngine audioEngine;
    NavMeshWorld navMeshWorld;
    UISystem uiSystem;
    LocalizationTable localizationTable;
    LocalPlatformServices playPlatformServices;
    std::unique_ptr<SaveStore> saveStore;
    std::unordered_map<uint32_t, AnimatorInstance> animators;
    std::unordered_map<uint32_t, std::vector<glm::mat4>> skinPalettes;
    std::unordered_map<uint32_t, ParticleSystemRuntime> particleRuntimes;
    std::vector<ParticleRenderBatch> particleBatches;
    std::vector<std::unique_ptr<EditorPanel>> panels;
    EditorProfiler profiler;
    float lastSimCpuMs = 0.0f;
    float animationCpuMs = 0.0f;
    float studioGpuMs = 0.0f;
    bool animationFocused = false;
    bool editorVsync = true;
    uint32_t soloVirtualCameraId = 0;
    CameraRigInput pendingCameraRigInput{};
    float vramPollTimer = 1.0f;
    VramStats cachedVramStats{};
    std::chrono::steady_clock::time_point lastFrameStartTime{};
    bool hasLastFrameStartTime = false;
    float physicsAccumulator = 0.0f;
    InputState scriptInput;
    GlfwInputReader inputReader;
    bool scriptCursorLocked = false;
    char newScriptName[ZealConstants::Buffers::Editor::NewScriptNameCapacity]{};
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
    bool confirmSceneChange=false, pendingNewScene=false, pendingNewSceneStarter=true, pendingClose=false, closeApproved=false;
    std::optional<Project> pendingProject;
    std::filesystem::path pendingProjectFolder;
    void RequestNewProject(const std::filesystem::path& folder);
    bool projectChangeApproved = false;
    char sceneName[ZealConstants::Buffers::Editor::SceneNameCapacity]="Principal";
    char prefabName[ZealConstants::Buffers::Editor::PrefabNameCapacity]="MyPrefab";
    char hierarchyFilter[ZealConstants::Buffers::Editor::HierarchyFilterCapacity] = {};
    char filter[ZealConstants::Buffers::Editor::FilterCapacity]="";
    char addComponentFilter[ZealConstants::Buffers::Editor::AddComponentFilterCapacity]{};
    char assetPickerFilter[ZealConstants::Buffers::Editor::AssetPickerFilterCapacity]{};
    bool dirty=false,snap=false,local=false,resetLayout=false,gizmoWasUsing=false,navigating=false,showColliders=true;
    int uiDragHandle = -1; // -1=none, 0=move, 1..8=TL,T,TR,R,BR,B,BL,L
    uint32_t uiDragObjectId = 0;
    ImVec2 uiDragStartMouse{};
    glm::vec2 uiDragStartPos{0.0f};
    glm::vec2 uiDragStartSize{0.0f};
    UIRect uiDragStartRect{};
    float uiDragScale = 1.0f;
    std::string uiDragBeforeJson;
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
    int assetTab=0; // 0: All, 1: Models, 2: Textures, 3: Materials, 4: Prefabs, 5: Scenes, 6: Scripts, 7: Audio
    std::string selectedAssetKey;
    std::string pingAssetKey;
    float pingHighlightTimer = 0.0f;
    bool pingScrollRequested = false;
    std::unordered_map<std::string, ThumbnailEntry> thumbnails;
    CollabClient collab;
    CollabServer collabServer;
    CollabPeerBridge peerBridge;
    CollabPeerSettings peerSettings;
    char collabUserName[ZealConstants::Buffers::Editor::CollabUserNameCapacity] = "User";
    //Buffer for IMGUI::InputText needs a fixed array
    char collabHost[ZealConstants::Buffers::Editor::CollabHostCapacity] = "127.0.0.1";
    char collabJoinCode[ZealConstants::Buffers::Editor::CollabJoinCodeCapacity]{};
    char peerSignalHost[ZealConstants::Buffers::Editor::PeerSignalHostCapacity] = "0.peerjs.com";
    char peerSignalPath[ZealConstants::Buffers::Editor::PeerSignalPathCapacity] = "/";
    char peerStunUrl[ZealConstants::Buffers::Editor::PeerStunUrlCapacity] = "stun:stun.l.google.com:19302";
    char peerTurnUrl[ZealConstants::Buffers::Editor::PeerTurnUrlCapacity]{};
    char peerTurnUser[ZealConstants::Buffers::Editor::PeerTurnUserCapacity]{};
    char peerTurnCred[ZealConstants::Buffers::Editor::PeerTurnCredCapacity]{};
    int collabMode = 0; // 0 = IP / VPN, 1 = Session Code (PeerJS)
    bool showPeerAdvanced = false;
    bool showCollabCameras = true;
    bool showCollabPointers = true;
    bool showCollabNames = true;
    bool previewDayNightInEditor = false;
    uint32_t lastSentLockId = 0;
    double lastPresenceSentAt = 0.0;
    glm::vec3 lastPresenceCamPos{0.0f};
    glm::vec3 lastPresenceCamFwd{0.0f};
    bool lastPresenceHasPtr = false;
    glm::vec3 lastPresencePtrPos{0.0f};
    std::string collabError;
    //TCP port InputInt (9876 default, matching EZ Scene Collab)
    int collabPort = ZealConstants::Collaboration::DefaultCollabPort;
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
    void SaveCollabPreferences();
    void PreserveLockedObjectsAndSyncDiff(const Scene& previous);
    std::unordered_map<uint32_t, double> pendingCsgRebuilds;
    uint64_t nextCsgRequestId = 1;
    void PumpScheduledCsgRebuilds(double nowSeconds);
    void RebuildAllCsgBuilds();
    bool TryUndoCsgCommand();
    bool TryRedoCsgCommand();
    void DrawCsgInspectorCard(GameObject* object, std::string& beforeObjectJson, bool& transformSent);
    void CancelCsgViewportGestures();
    void DrawCsgViewportToolbar(const glm::vec2& sceneOrigin, const glm::vec2& sceneSize,
                                bool viewportFocused, bool windowHovered, bool navigating, bool& hudHovered);
    bool DrawCsgPieceGizmo(GameObject* object, const glm::vec2& sceneOrigin, const glm::vec2& sceneSize,
                           bool selectedIsUI, bool navigating, bool dollyEditingWaypoint, bool colliderDragging);
    bool ShouldSuppressMainGizmoForCsg(const GameObject* object) const;
    void DrawCsgViewportTools(const glm::vec2& sceneOrigin, const glm::vec2& sceneSize,
                              bool hovered, bool hudHovered, bool navigating, bool& custom3DHandleCaptured);
    bool TryPickCsgInViewport(uint32_t picked, const glm::vec2& sceneOrigin, const glm::vec2& sceneSize);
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
    void JointInspector(GameObject& object);
    void DestructibleInspector(GameObject& object);
    void ClothInspector(GameObject& object);
    void CameraBrainInspector(GameObject& object);
    void VirtualCameraInspector(GameObject& object);
    void CameraTargetGroupInspector(GameObject& object);
    void CameraDollyTrackInspector(GameObject& object);
    void DrawCameraRigOverlays();
    void SkinnedMeshInspector(GameObject& object);
    void MaterialsInspector(GameObject& object);
    void AnimatorInspector(GameObject& object);
    void DecalInspector(GameObject& object);
    void LightProbeGroupInspector(GameObject& object);
    void ParticleSystemInspector(GameObject& object);
    void AudioListenerInspector(GameObject& object);
    void AudioSourceInspector(GameObject& object);
    void UIInspectors(GameObject& object);
    void NavMeshInspectors(GameObject& object);
    void PrefabInspector(GameObject& object);
    void CharacterControllerInspector(GameObject& object);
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
    void ReplaceScene(const std::filesystem::path& path, bool empty, bool starterTemplate = false);
    void TickAutosave(float dt);
    void DrawAssetInspector(const std::string& assetKey);
    void DrawMeshImpostorInspector(const std::string& meshKey);
    void SceneChangeDialog();
    glm::vec3 PlacementPoint(const ImVec2& mouse) const;
    void AddPrefab(const std::string& key,const glm::vec3& point);
};
void SetEditorUiScale(float scale);
void ApplyEditorTheme();
void ConfigureEditorFonts();
void DrawEditorButtonShowcase();
