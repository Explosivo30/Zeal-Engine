#include "../EngineRuntimeZeal/ZealConstants.h"
#include <utility>
#include "Editor.h"
#include "ActionRegistryUI.h"
#include "UIEditorActions.h"
#include "AssetOperations.h"
#include "ViewportInput.h"
#include "../EngineRuntimeZeal/SceneManager.h"
#include "Project.h"
#include "RebelUI.h"
#include <GLFW/glfw3.h>
#include <imgui_internal.h>
#include <gtc/type_ptr.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <chrono>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/PrefabSystem.h"
#include "CollabCommand.h"
#include "Debug.h"
#include "ScriptInspector.h"
#include "Panels/EditorPanelHelpers.h"
#include <ZealTime.h>

#if defined(_MSC_VER)
#pragma comment(lib, "Comdlg32.lib")
#pragma comment(lib, "Advapi32.lib")
#endif

using namespace ZealEditorUtil;
void ConfigureEditorFonts() {
    auto& io = ImGui::GetIO();
    const ImWchar* latin = io.Fonts->GetGlyphRangesDefault();
    auto findFirstExisting = [](std::initializer_list<const char*> candidates) -> const char* {
        for (const char* path : candidates) {
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) {
                return path;
            }
        }
        return nullptr;
    };

    const char* regularPath = findFirstExisting({
        "C:/Windows/Fonts/segoeui.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf"
    });
    if (regularPath)
        io.Fonts->AddFontFromFileTTF(regularPath, 15.5f, nullptr, latin);
    else
        io.Fonts->AddFontDefault();

    const char* boldPath = findFirstExisting({
        "C:/Windows/Fonts/segoeuib.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/noto/NotoSans-Bold.ttf"
    });
    if (boldPath) {
        ImFontConfig bold;
        Zeal::Platform::CopyString(bold.Name, "EditorBold");
        io.Fonts->AddFontFromFileTTF(boldPath, 15.5f, &bold, latin);
    }

    const char* displayPath = findFirstExisting({
        "C:/Windows/Fonts/bahnschrift.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-SemiBold.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-M.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"
    });
    if (displayPath) {
        ImFontConfig display;
        Zeal::Platform::CopyString(display.Name, "EditorDisplay");
        io.Fonts->AddFontFromFileTTF(displayPath, 19.f, &display, latin);
    }

    const char* classicPath = findFirstExisting({
        "C:/Windows/Fonts/tahoma.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf"
    });
    if (classicPath) {
        ImFontConfig classic;
        Zeal::Platform::CopyString(classic.Name, "BuyClassic");
        io.Fonts->AddFontFromFileTTF(classicPath, 15.f, &classic, latin);
    }
}

void DrawEditorButtonShowcase() {
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("Button study", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    ImGui::SetCursorPos({32, 26});
    SectionLabel("UI", "ZEAL ENGINE / BUTTON SYSTEM");
    ImGui::TextDisabled("Interactive state matrix");
    ImGui::Spacing();
    ImGui::Spacing();
    const char* names[] = {"DEFAULT", "HOVER", "PRESSED", "FOCUS", "SELECTED", "DISABLED"};
    const char* rows[] = {"PLAY", "PRIMARY", "SECONDARY", "UTILITY", "DESTRUCTIVE", "TOGGLE"};
    const char* labels[] = {"Play", "Apply", "Save", "Clear", "Delete", "Move"};
    const RebelUI::Kind kinds[] = {RebelUI::Kind::Play,    RebelUI::Kind::Primary,     RebelUI::Kind::Secondary,
                                   RebelUI::Kind::Utility, RebelUI::Kind::Destructive, RebelUI::Kind::Toggle};
    const RebelUI::Icon icons[] = {RebelUI::Icon::Play,  RebelUI::Icon::Plus,  RebelUI::Icon::Save,
                                   RebelUI::Icon::Close, RebelUI::Icon::Trash, RebelUI::Icon::Move};
    if (ImGui::BeginTable("States", 7, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn("Type");
        for (const char* name : names)
            ImGui::TableSetupColumn(name);
        ImGui::TableHeadersRow();
        for (int row = 0; row < 6; ++row) {
            ImGui::TableNextRow(0, 54);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", rows[row]);
            for (int column = 0; column < 6; ++column) {
                ImGui::TableNextColumn();
                const auto p = ImGui::GetCursorScreenPos();
                const float w = std::min(132.f, ImGui::GetContentRegionAvail().x - 6);
                RebelUI::State state{column == 1, column == 2, column == 3, column == 4, column == 5};
                ImGui::BeginDisabled(state.disabled);
                RebelUI::Surface(*ImGui::GetWindowDrawList(), p, {w, 28}, labels[row], kinds[row], state, icons[row]);
                ImGui::EndDisabled();
                ImGui::Dummy({w, 34});
            }
        }
        ImGui::EndTable();
    }
    ImGui::SeparatorText("INTERACTIVE / KEYBOARD + MOUSE");
    static bool toggle = false;
    RebelUI::Button("Save", {}, RebelUI::Kind::Secondary, false, RebelUI::Icon::Save);
    ImGui::SameLine();
    if (RebelUI::Button("Move [W]", {110, 28}, RebelUI::Kind::Toggle, toggle, RebelUI::Icon::Move))
        toggle = !toggle;
    ImGui::SameLine();
    ImGui::BeginDisabled();
    RebelUI::Button("Unavailable");
    ImGui::EndDisabled();
    ImGui::End();
}

namespace {
float gEditorUiScale = 1.0f;
}

void SetEditorUiScale(float scale) {
    if (std::isfinite(scale) && scale >= 1.0f) {
        gEditorUiScale = std::clamp(scale, 1.0f, 2.5f);
    }
}

void ApplyEditorTheme() {
    ImGui::StyleColorsDark();
    const auto pal = ZealUI::BuildPalette();
    auto& s = ImGui::GetStyle();
    s.WindowPadding = {10, 8};
    s.FramePadding = {8, 5};
    s.ItemSpacing = {8, 6};
    s.ItemInnerSpacing = {6, 4};
    s.WindowRounding = 0.0f;
    s.ChildRounding = pal.rounding;
    s.FrameRounding = pal.rounding;
    s.GrabRounding = std::max(2.0f, pal.rounding - 1.0f);
    s.ScrollbarRounding = pal.rounding;
    s.TabRounding = pal.rounding;
    s.PopupRounding = pal.rounding + 1.0f;
    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.DockingSeparatorSize = 2.0f;
    s.ScrollbarSize = 10.0f;
    s.IndentSpacing = 14.0f;
    s.DisabledAlpha = 0.48f;
    s.SeparatorTextBorderSize = 1.0f;
    s.TabBarBorderSize = 1.0f;

    auto* c = s.Colors;
    c[ImGuiCol_WindowBg] = pal.bgWindow;
    c[ImGuiCol_ChildBg] = {0.0f, 0.0f, 0.0f, 0.0f};
    c[ImGuiCol_PopupBg] = pal.bgCardHeader;
    c[ImGuiCol_Border] = pal.borderSubtle;
    c[ImGuiCol_BorderShadow] = {0.0f, 0.0f, 0.0f, 0.0f};
    c[ImGuiCol_FrameBg] = pal.bgInput;
    c[ImGuiCol_FrameBgHovered] = pal.bgInputHover;
    c[ImGuiCol_FrameBgActive] = pal.bgInputActive;
    c[ImGuiCol_Button] = pal.bgButton;
    c[ImGuiCol_ButtonHovered] = pal.bgButtonHover;
    c[ImGuiCol_ButtonActive] = pal.bgButtonActive;
    c[ImGuiCol_Header] = pal.accentSoft;
    c[ImGuiCol_HeaderHovered] = pal.accentSoftHover;
    c[ImGuiCol_HeaderActive] = pal.accent;
    c[ImGuiCol_CheckMark] = pal.accentHover;
    c[ImGuiCol_SliderGrab] = pal.accent;
    c[ImGuiCol_SliderGrabActive] = pal.accentHover;
    c[ImGuiCol_Tab] = pal.bgToolbar;
    c[ImGuiCol_TabSelected] = pal.bgWindow;
    c[ImGuiCol_TabHovered] = pal.bgCardHeader;
    c[ImGuiCol_TabSelectedOverline] = pal.accent;
    c[ImGuiCol_TabDimmed] = pal.bgMenu;
    c[ImGuiCol_TabDimmedSelected] = pal.bgToolbar;
    c[ImGuiCol_TabDimmedSelectedOverline] = ZealUI::ScaleColor(pal.accent, 0.65f, 0.85f);
    c[ImGuiCol_TitleBg] = pal.bgMenu;
    c[ImGuiCol_TitleBgActive] = pal.bgToolbar;
    c[ImGuiCol_TitleBgCollapsed] = pal.bgMenu;
    c[ImGuiCol_MenuBarBg] = pal.bgMenu;
    c[ImGuiCol_ScrollbarBg] = {0.0f, 0.0f, 0.0f, 0.0f};
    c[ImGuiCol_ScrollbarGrab] = pal.bgButtonHover;
    c[ImGuiCol_ScrollbarGrabHovered] = pal.borderStrong;
    c[ImGuiCol_ScrollbarGrabActive] = pal.accent;
    c[ImGuiCol_Separator] = pal.borderSubtle;
    c[ImGuiCol_SeparatorHovered] = pal.accent;
    c[ImGuiCol_SeparatorActive] = pal.accentHover;
    c[ImGuiCol_DockingEmptyBg] = pal.bgMenu;
    c[ImGuiCol_DockingPreview] = {pal.accent.x, pal.accent.y, pal.accent.z, 0.30f};
    c[ImGuiCol_Text] = pal.textPrimary;
    c[ImGuiCol_TextDisabled] = pal.textMuted;
    c[ImGuiCol_TextSelectedBg] = {pal.accent.x, pal.accent.y, pal.accent.z, 0.42f};
    c[ImGuiCol_NavHighlight] = pal.accentHover;
    c[ImGuiCol_TableHeaderBg] = pal.bgCardHeader;
    c[ImGuiCol_TableBorderLight] = pal.borderSubtle;
    c[ImGuiCol_TableBorderStrong] = pal.borderSubtle;
    c[ImGuiCol_TableRowBg] = {0.0f, 0.0f, 0.0f, 0.0f};
    c[ImGuiCol_TableRowBgAlt] = {1.0f, 1.0f, 1.0f, 0.025f};
    c[ImGuiCol_ResizeGrip] = {pal.accent.x, pal.accent.y, pal.accent.z, 0.16f};
    c[ImGuiCol_ResizeGripHovered] = pal.accent;
    c[ImGuiCol_ResizeGripActive] = pal.accentHover;
    c[ImGuiCol_DragDropTarget] = pal.accentHover;
    c[ImGuiCol_DragDropTargetBg] = {pal.accent.x, pal.accent.y, pal.accent.z, 0.16f};
    c[ImGuiCol_TextLink] = pal.accentHover;
    c[ImGuiCol_InputTextCursor] = pal.accentHover;
    c[ImGuiCol_UnsavedMarker] = pal.warnAmber;

    if (gEditorUiScale > 1.01f) {
        s.ScaleAllSizes(gEditorUiScale);
    }
}

static void EditorDebugLogHandler(LogSeverity severity, const char* message, void* userData) {
    Editor* editor = static_cast<Editor*>(userData);

    if (editor == nullptr || message == nullptr) {
        return;
    }

    std::string prefix;

    if (severity == LogSeverity::Warning) {
        prefix = "[Warning] ";
    } else if (severity == LogSeverity::Error) {
        prefix = "[Error] ";
    }

    editor->Log(prefix + message);
}

Editor::Editor(AssetManager& a, Renderer& r, const std::filesystem::path& engineFolder,
               const std::filesystem::path& initial)
    : assets(a), renderer(r), engineRoot(engineFolder) {

    Debug::SetLogHandler(EditorDebugLogHandler, this);
    selection.Subscribe([this](uint32_t activeId) {
        if (activeId != 0) {
            hierarchyScrollToActive = true;
            if (!inspectorLocked) {
                inspectedAssetKey.clear();
            }
        }
    });
    scenePath = initial.empty() ? assets.Root() / "Assets/Scenes/Principal.zealscene" : initial;
    if (!initial.empty() && !std::filesystem::exists(scenePath))
        throw std::runtime_error("Scene not found: " + initial.string());
    if (std::filesystem::exists(scenePath)) {
        try {
            scene = Scene::Load(scenePath);
        } catch (const std::exception& e) {
            if (!initial.empty())
                throw;
            Log(e.what());
            Demo();
        }
    } else if (assets.Root() == engineRoot) {
        Demo();
    }
    if (!scene.objects.empty() && !scene.Find(selection.Active())) {
        uint32_t initialSelected = scene.objects.front().id;
        for (const GameObject& object : scene.objects) {
            if (object.name == "Orange Box" || object.name == "Caja naranja") {
                initialSelected = object.id;
                break;
            }
        }
        selection.SelectSingle(initialSelected);
    }
    camera.LookAt(glm::vec3(0, 1, 0));
    RestoreSceneView();
    RebuildAllCsgBuilds();
    const std::string name = scenePath.stem().string();
    Zeal::Platform::CopyString(sceneName, name);

    // Load persistent Collab preferences (TURN password is never persisted)
    {
        const auto& prefs = ZealUI::Preferences();
        if (!prefs.collabUserName.empty()) {
            Zeal::Platform::CopyString(collabUserName, prefs.collabUserName);
        }
        if (!prefs.collabHostIp.empty()) {
            Zeal::Platform::CopyString(collabHost, prefs.collabHostIp);
        }
        collabPort = std::clamp(prefs.collabPort, 1, ZealConstants::Collaboration::MaxPort);
        collabMode = std::clamp(prefs.collabMode, 0, 1);
        if (!prefs.collabSignalingHost.empty()) {
            Zeal::Platform::CopyString(peerSignalHost, prefs.collabSignalingHost);
        }
        peerSettings.signalingPort = std::clamp(prefs.collabSignalingPort, 1, ZealConstants::Collaboration::MaxPort);
        if (!prefs.collabSignalingPath.empty()) {
            Zeal::Platform::CopyString(peerSignalPath, prefs.collabSignalingPath);
        }
        peerSettings.secure = prefs.collabSignalingSecure;
        if (!prefs.collabStunUrl.empty()) {
            Zeal::Platform::CopyString(peerStunUrl, prefs.collabStunUrl);
        }
        if (!prefs.collabTurnUrls.empty()) {
            Zeal::Platform::CopyString(peerTurnUrl, prefs.collabTurnUrls);
        }
        if (!prefs.collabTurnUser.empty()) {
            Zeal::Platform::CopyString(peerTurnUser, prefs.collabTurnUser);
        }
        peerSettings.relayOnly = prefs.collabRelayOnly;
        showCollabPointers = prefs.collabShowPointers;
        showCollabCameras = prefs.collabShowCameras;
        showCollabNames = prefs.collabShowNames;
    }

    // Register built-in dockable panels (future menus/windows can be added with one line)
    RegisterPanel(CreateHierarchyPanel());
    RegisterPanel(CreateInspectorPanel());
    RegisterPanel(CreateSceneSettingsPanel());
    RegisterPanel(CreateProjectPanel());
    RegisterPanel(CreateConsolePanel());
    RegisterPanel(CreateViewportPanel());
    RegisterPanel(CreateHistoryPanel());
    RegisterPanel(CreateProfilerPanel());
    RegisterPanel(CreateAnimationPanel());
    RegisterActions();

    // Initialize cross-platform audio backend (gracefully falls back to headless if no output device)
    if (!audioEngine.Initialize(false)) {
        audioEngine.Initialize(true);
        Log("Audio initialized in headless mode (no audio output device detected).");
    }

    const std::string projectName = assets.Root().filename().u8string();
    const std::filesystem::path playProfileDir =
        Zeal::Platform::UserDataDirectory("ZealEngine") /
        (projectName.empty() ? "DefaultProject" : projectName);
    saveStore = std::make_unique<SaveStore>(playProfileDir);
    SaveSystem::Bind(saveStore.get(), &audioEngine, &scriptInput);

    PlatformInitConfig playPlatCfg;
    playPlatCfg.appName = projectName.empty() ? "ZealEditorPlay" : projectName;
    playPlatCfg.localDataDir = playProfileDir;
    playPlatCfg.allowExternalPlugin = false;
    playPlatformServices.Initialize(playPlatCfg);
    localizationTable.LoadDirectory(assets.Root() / "Assets" / "Localization");

    Log("Editor ready. Press Ctrl+K for Command Palette or drag an asset into Scene / Inspector.");
}

AssetFieldContext Editor::MakeAssetFieldContext() {
    AssetFieldContext ctx;
    ctx.assets = &assets;
    ctx.onPing = [this](const std::string& keyOrGuid) { PingAsset(keyOrGuid); };
    ctx.getThumbnail = [this](const AssetEntry& entry) -> GLuint {
        int budget = 1;
        const ThumbnailEntry* thumb = GetThumbnail(entry, budget);
        return (thumb != nullptr) ? thumb->texture : 0u;
    };
    return ctx;
}

void Editor::PingAsset(const std::string& keyOrGuid) {
    if (keyOrGuid.empty()) {
        return;
    }
    const std::string resolvedKey = (keyOrGuid == "builtin:cube") ? keyOrGuid : assets.ResolveKey(keyOrGuid);
    const std::vector<AssetEntry>& entries = assets.Entries();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].key == resolvedKey || (!entries[i].guid.empty() && entries[i].guid == keyOrGuid)) {
            if (EditorPanel* projectPanel = FindPanel("Project")) {
                projectPanel->open = true;
            }
            assetTab = static_cast<int>(entries[i].kind) + 1;
            filter[0] = '\0';
            selectedAssetKey = entries[i].key;
            pingAssetKey = entries[i].key;
            pingHighlightTimer = 2.0f;
            pingScrollRequested = true;
            ImGui::SetWindowFocus("###Assets");
            return;
        }
    }
}

void Editor::RegisterActions() {
    actions.Clear();

    actions.Register({"file.save", "Save Scene", "Guardar escena", "File", "Ctrl+S",
                      [this]() { return !playing; }, [this]() { SaveScene(); }});
    actions.Register({"file.build_game", "Build Game...", "Compilar juego...", "File", "Ctrl+Shift+B",
                      [this]() { return !playing && !IsLoading() && !scriptBuild.valid(); },
                      [this]() { OpenBuildGameDialog(); }});
    actions.Register({"edit.undo", "Undo", "Deshacer", "Edit", "Ctrl+Z",
                      [this]() { return !playing && CanUndo(); }, [this]() { Undo(); }});
    actions.Register({"edit.redo", "Redo", "Rehacer", "Edit", "Ctrl+Y",
                      [this]() { return !playing && CanRedo(); }, [this]() { Redo(); }});
    actions.Register({"edit.duplicate", "Duplicate", "Duplicar", "Edit", "Ctrl+D",
                      [this]() { return !playing && !selection.Empty(); }, [this]() { DuplicateSelection(); }});
    actions.Register({"edit.copy", "Copy", "Copiar", "Edit", "Ctrl+C",
                      [this]() { return !playing && !selection.Empty(); }, [this]() { CopySelection(); }});
    actions.Register({"edit.paste", "Paste", "Pegar", "Edit", "Ctrl+V",
                      [this]() { return !playing && !clipboard.empty(); }, [this]() { PasteSelection(); }});
    actions.Register({"edit.delete", "Delete", "Eliminar", "Edit", "Del",
                      [this]() { return !playing && !selection.Empty(); }, [this]() { DeleteSelection(); }});
    actions.Register({"edit.rename", "Rename Selected Object", "Renombrar objeto seleccionado", "Edit", "F2",
                      [this]() { return !playing && selection.Active() != 0; },
                      [this]() { BeginRenameSelectedObject(); }});
    actions.Register({"edit.command_palette", "Command Palette...", "Paleta de Comandos...", "Edit", "Ctrl+K",
                      []() { return true; },
                      [this]() {
                          commandPaletteFilter[0] = '\0';
                          commandPaletteOpen = !commandPaletteOpen;
                      }});

    actions.Register({"play.toggle", "Play / Stop Scene", "Ejecutar / Detener escena", "Play", "Ctrl+P",
                      [this]() { return !IsLoading() && !scriptBuild.valid(); },
                      [this]() {
                          if (playing) StopPlay();
                          else StartPlay();
                      }});
    actions.Register({"play.pause", "Pause / Resume Play", "Pausar / Reanudar ejecución", "Play", "Ctrl+Shift+P",
                      [this]() { return playing; },
                      [this]() {
                          paused = !paused;
                          if (paused) ReleasePlayerInput();
                      }});
    actions.Register({"play.step", "Step One Frame", "Avanzar un fotograma", "Play", "Ctrl+Alt+P",
                      [this]() { return playing; },
                      [this]() {
                          if (!paused) {
                              paused = true;
                              ReleasePlayerInput();
                          }
                          stepOneFrame = true;
                      }});

    actions.Register({"gizmo.translate", "Gizmo: Move", "Gizmo: Mover", "Transform", "W",
                      [this]() { return !playing; }, [this]() { operation = ImGuizmo::TRANSLATE; }});
    actions.Register({"gizmo.rotate", "Gizmo: Rotate", "Gizmo: Rotar", "Transform", "E",
                      [this]() { return !playing; }, [this]() { operation = ImGuizmo::ROTATE; }});
    actions.Register({"gizmo.scale", "Gizmo: Scale", "Gizmo: Escalar", "Transform", "R",
                      [this]() { return !playing; }, [this]() { operation = ImGuizmo::SCALE; }});
    actions.Register({"object.drop_to_ground", "Snap Selection to Floor", "Bajar selección al suelo", "Transform", "End",
                      [this]() { return !playing && !selection.Empty(); }, [this]() { DropSelectionToGround(); }});

    actions.Register({"view.frame", "Frame Selection", "Enfocar selección", "View", "F",
                      [this]() { return !playing && !selection.Empty(); }, [this]() { FocusSelection(); }});
    actions.Register({"view.reset_layout", "Reset Panel Layout", "Restablecer diseño", "View", "",
                      []() { return true; }, [this]() { resetLayout = true; }});

    actions.Register({"assets.refresh", "Refresh Assets", "Actualizar recursos", "Assets", "",
                      [this]() { return !playing; },
                      [this]() {
                          assets.Scan();
                          ClearThumbnails();
                      }});

    actions.Register({"object.create_cube", "Create Cube", "Crear cubo", "GameObject", "",
                      [this]() { return !playing; },
                      [this]() { AddMesh("builtin:cube", {0, 0, 0}); }});
    actions.Register({"object.create_empty", "Create Empty Object", "Crear objeto vacío", "GameObject", "",
                      [this]() { return !playing; },
                      [this]() { CreateEmptyObject(); }});
    actions.Register({"object.create_camera", "Create Camera", "Crear cámara", "GameObject", "",
                      [this]() { return !playing; },
                      [this]() { CreateCameraObject(); }});
    actions.Register({"object.create_player", "Create Player FPS", "Crear jugador FPS", "GameObject", "",
                      [this]() { return !playing; }, [this]() { CreatePlayer(); }});
    actions.Register({"object.create_dir_light", "Create Directional Light", "Crear luz direccional", "GameObject", "",
                      [this]() { return !playing; }, [this]() { CreateLight(LightType::Directional); }});
    actions.Register({"object.create_point_light", "Create Point Light", "Crear luz puntual", "GameObject", "",
                      [this]() { return !playing; }, [this]() { CreateLight(LightType::Point); }});
    actions.Register({"object.create_spot_light", "Create Spot Light", "Crear foco (Spot)", "GameObject", "",
                      [this]() { return !playing; }, [this]() { CreateLight(LightType::Spot); }});
    actions.Register({"object.create_audio_source", "Create Audio Source", "Crear fuente de audio", "GameObject", "",
                      [this]() { return !playing; },
                      [this]() {
                          Remember("Create Audio Source");
                          GameObject obj;
                          obj.name = "Audio Source";
                          obj.mesh.clear();
                          obj.audioSource = AudioSourceComponent{};
                          const uint32_t id = scene.Add(std::move(obj));
                          selection.SelectSingle(id);
                          SendObjectToCollab(id);
                      }});
    RegisterUIEditorActions(actions, *this);
    actions.Register({"object.create_navmesh_surface", "Create NavMesh Surface", "Crear superficie NavMesh",
                      "Navigation", "", [this]() { return !playing; },
                      [this]() {
                          Remember("Create NavMesh Surface");
                          GameObject obj;
                          obj.name = "NavMesh Surface";
                          obj.mesh.clear();
                          obj.navMeshSurface = NavMeshSurfaceComponent{};
                          const uint32_t id = scene.Add(std::move(obj));
                          selection.SelectSingle(id);
                          SendObjectToCollab(id);
                      }});
    actions.Register({"object.create_navmesh_agent", "Create NavMesh Agent", "Crear agente NavMesh",
                      "Navigation", "", [this]() { return !playing; },
                      [this]() {
                          Remember("Create NavMesh Agent");
                          GameObject obj;
                          obj.name = "NavMesh Agent";
                          obj.navMeshAgent = NavMeshAgentComponent{};
                          const uint32_t id = scene.Add(std::move(obj));
                          selection.SelectSingle(id);
                          SendObjectToCollab(id);
                      }});

    // Auto-register toggle actions for every registered closeable panel
    for (const std::unique_ptr<EditorPanel>& panel : panels) {
        if (!panel->CanClose()) {
            continue;
        }
        const std::string panelId = panel->Id();
        actions.Register({"window.toggle." + panelId,
                          std::string("Toggle Panel: ") + panelId,
                          std::string("Mostrar/Ocultar panel: ") + panelId,
                          "Window",
                          "",
                          []() { return true; },
                          [this, panelId]() {
                              if (EditorPanel* found = FindPanel(panelId.c_str())) {
                                  if (!found->open || found->PrepareClose(*this))
                                      found->open = !found->open;
                              }
                          }});
    }
}

void Editor::RegisterPanel(std::unique_ptr<EditorPanel> panel) {
    if (panel) {
        panels.push_back(std::move(panel));
    }
}

EditorPanel* Editor::FindPanel(const char* id) {
    if (!id) {
        return nullptr;
    }
    for (const std::unique_ptr<EditorPanel>& panel : panels) {
        if (std::strcmp(panel->Id(), id) == 0) {
            return panel.get();
        }
    }
    return nullptr;
}

void Editor::OpenScript(const std::string& key, int line) {
    const auto file = assets.Path(key);
    if (!std::filesystem::is_regular_file(file)) {
        Log("Script not found: " + key);
        return;
    }
    const std::string& editorPref = ZealUI::Preferences().externalCodeEditor;
    if (!editorPref.empty()) {
        if (!Zeal::Platform::OpenFileWithApplication(file, std::filesystem::u8path(editorPref), line)) {
            Log("Could not launch the selected editor. Choose another under Edit > External Code Editor.");
        }
        return;
    }
    if (!Zeal::Platform::OpenFileWithApplication(file, {}, line)) {
        Log("Could not open " + key + " in the code editor.");
    }
}

void Editor::Log(const std::string& text) {
    messages.push_back(text);
    if (messages.size() > ZealConstants::Editor::MessageLimit)
        messages.erase(messages.begin());
}

namespace {
void OpenUrlInBrowser(const std::string& url) {
    Zeal::Platform::OpenUrl(url);
}

} // namespace

bool Editor::ConnectCollab(const std::string& host, std::uint16_t port) {
    StopCollabSession();
    collabError.clear();
    const std::string displayName = collabUserName[0] ? std::string(collabUserName) : std::string("Guest");
    return collab.Connect(host, port, displayName, true);
}

void Editor::DisconnectCollab() {
    StopCollabSession();
}

bool Editor::HostCollab(std::uint16_t port) {
    StopCollabSession();
    collabError.clear();
    const std::string displayName = collabUserName[0] ? std::string(collabUserName) : std::string("Host");
    const bool ok = collabServer.Start(port, false, displayName);
    const uint32_t activeId = selection.Active();
    if (ok && activeId != 0) {
        const GameObject* activeObj = scene.Find(activeId);
        if (!activeObj || !activeObj->csgGroup.has_value()) {
            collabServer.SetHostSelectionLock(activeId);
            lastSentLockId = activeId;
        }
    }
    return ok;
}

void Editor::StopCollabHost() {
    StopCollabSession();
}

bool Editor::HostCollabByCode() {
    StopCollabSession();
    collabError.clear();

    peerSettings.signalingHost = peerSignalHost;
    peerSettings.signalingPath = peerSignalPath;
    peerSettings.stunUrl = peerStunUrl;
    peerSettings.turnUrl = peerTurnUrl;
    peerSettings.turnUsername = peerTurnUser;
    peerSettings.turnCredential = peerTurnCred;

    const std::string displayName = collabUserName[0] ? std::string(collabUserName) : std::string("Host");
    if (!collabServer.Start(0, true, displayName)) {
        collabError = "Could not start local loopback host server.";
        Log(collabError);
        return false;
    }

    const std::filesystem::path webDir = engineRoot / "CollabWeb";
    if (!peerBridge.StartHost(collabServer.Port(), webDir, peerSettings, collabError)) {
        collabServer.Stop();
        Log("Collab Code Host failed: " + collabError);
        return false;
    }

    const uint32_t activeId = selection.Active();
    if (activeId != 0) {
        const GameObject* activeObj = scene.Find(activeId);
        if (!activeObj || !activeObj->csgGroup.has_value()) {
            collabServer.SetHostSelectionLock(activeId);
            lastSentLockId = activeId;
        }
    }
    Log("Collab Session Code created: " + peerBridge.Code());
    OpenUrlInBrowser(peerBridge.Url());
    return true;
}

bool Editor::JoinCollabByCode(const std::string& code) {
    StopCollabSession();
    collabError.clear();

    peerSettings.signalingHost = peerSignalHost;
    peerSettings.signalingPath = peerSignalPath;
    peerSettings.stunUrl = peerStunUrl;
    peerSettings.turnUrl = peerTurnUrl;
    peerSettings.turnUsername = peerTurnUser;
    peerSettings.turnCredential = peerTurnCred;

    const std::filesystem::path webDir = engineRoot / "CollabWeb";
    if (!peerBridge.StartGuest(code, webDir, peerSettings, collabError)) {
        Log("Collab Code Join failed: " + collabError);
        return false;
    }

    OpenUrlInBrowser(peerBridge.Url());
    const std::string displayName = collabUserName[0] ? std::string(collabUserName) : std::string("Guest");
    return collab.Connect("127.0.0.1", peerBridge.ClientPort(), displayName, true);
}

void Editor::StopCollabSession() {
    EndCsgGroupEditLease();
    csgState.leaseDeniedNotice.clear();
    if (peerBridge.IsActive())
        peerBridge.Stop();
    if (collab.IsConnected() || collab.IsConnecting() || collab.IsReconnecting())
        collab.Disconnect();
    if (collabServer.IsRunning())
        collabServer.Stop();
    lastSentLockId = 0;
}

uint32_t Editor::CollabLocalPeerId() const {
    if (collabServer.IsRunning())
        return collabServer.LocalPeerId();
    if (collab.IsConnected())
        return collab.LocalPeerId();
    return 0;
}

std::vector<CollabPeerInfo> Editor::CollabPeers() const {
    if (collabServer.IsRunning())
        return collabServer.Peers();
    if (collab.IsConnected())
        return collab.Peers();
    return {};
}

const std::unordered_map<uint32_t, uint32_t>& Editor::CollabLocks() const {
    static const std::unordered_map<uint32_t, uint32_t> empty;
    if (collabServer.IsRunning())
        return collabServer.Locks();
    if (collab.IsConnected())
        return collab.Locks();
    return empty;
}

const std::unordered_map<uint32_t, CollabPresence>& Editor::CollabPresences() const {
    static const std::unordered_map<uint32_t, CollabPresence> empty;
    if (collabServer.IsRunning())
        return collabServer.Presences();
    if (collab.IsConnected())
        return collab.Presences();
    return empty;
}

std::optional<CollabPeerInfo> Editor::CollabLockOwnerInfo(uint32_t objectId) const {
    if (objectId == 0 || !IsInCollabSession())
        return std::nullopt;
    const uint32_t ownerId = collabServer.IsRunning() ? collabServer.LockOwner(objectId) : collab.LockOwner(objectId);
    if (ownerId == 0)
        return std::nullopt;
    for (const CollabPeerInfo& p : CollabPeers()) {
        if (p.id == ownerId)
            return p;
    }
    return CollabPeerInfo{ownerId, "Peer #" + std::to_string(ownerId), CollabPeerColorForId(ownerId), ownerId == 1};
}

bool Editor::IsObjectLockedByOther(uint32_t objectId) const {
    if (objectId == 0 || !IsInCollabSession())
        return false;
    return collabServer.IsRunning() ? collabServer.IsLockedByOther(objectId) : collab.IsLockedByOther(objectId);
}

void Editor::SyncCollabSelectionLock() {
    if (!IsInCollabSession() || CollabLocalPeerId() == 0) {
        lastSentLockId = 0;
        return;
    }
    const uint32_t activeId = selection.Active();
    uint32_t desired = (playing || activeId == 0 || IsObjectLockedByOther(activeId)) ? 0u : activeId;
    if (desired != 0) {
        if (const GameObject* obj = scene.Find(desired); obj && obj->csgGroup.has_value()) {
            desired = 0u;
        }
    }
    if (desired == lastSentLockId)
        return;
    lastSentLockId = desired;
    if (collabServer.IsRunning()) {
        collabServer.SetHostSelectionLock(desired);
    } else if (collab.IsConnected()) {
        collab.SendLockRequest(desired);
    }
}

void Editor::PublishCollabPresence(double nowSeconds, bool viewportHovered) {
    if (playing || !IsInCollabSession())
        return;
    if (nowSeconds - lastPresenceSentAt < ZealConstants::Collaboration::PresenceIntervalSeconds)
        return; // Cap at ~20 Hz

    const glm::vec3 camPos = camera.position;
    const glm::vec3 camFwd = camera.Forward();
    const glm::vec3 camUp = camera.Up();
    const float camFov = camera.fov;
    const float camAspect = sceneSize.x / std::max(1.0f, sceneSize.y);
    const bool camOrtho = false;

    bool hasPtr = false;
    glm::vec3 ptrPos(0.0f);
    bool hasPtrNormal = false;
    glm::vec3 ptrNormal(0.0f, 1.0f, 0.0f);
    uint32_t ptrObjectId = 0;
    glm::vec3 ptrLocalPos(0.0f);
    glm::vec3 ptrLocalNormal(0.0f, 1.0f, 0.0f);

    if (viewportHovered && !navigating && !ImGuizmo::IsUsing() && sceneSize.x > 1.0f && sceneSize.y > 1.0f) {
        const auto& io = ImGui::GetIO();
        const int px = static_cast<int>((io.MousePos.x - sceneOrigin.x) / sceneSize.x * renderer.Width());
        const int py =
            renderer.Height() - 1 - static_cast<int>((io.MousePos.y - sceneOrigin.y) / sceneSize.y * renderer.Height());

        ptrObjectId = renderer.Pick(px, py);
        if (ptrObjectId != 0) {
            if (const GameObject* hitObj = scene.Find(ptrObjectId); hitObj && hitObj->csgGroup.has_value()) {
                if (const CsgBuildResult* csgBuild = GetCsgBuild(ptrObjectId)) {
                    const glm::mat4 invVp = glm::inverse(camera.Projection(camAspect) * camera.View());
                    const float nx = ((io.MousePos.x - sceneOrigin.x) / std::max(1.0f, sceneSize.x)) * 2.0f - 1.0f;
                    const float ny = 1.0f - ((io.MousePos.y - sceneOrigin.y) / std::max(1.0f, sceneSize.y)) * 2.0f;
                    glm::vec4 nearP = invVp * glm::vec4(nx, ny, -1.0f, 1.0f);
                    glm::vec4 farP = invVp * glm::vec4(nx, ny, 1.0f, 1.0f);
                    nearP /= (std::abs(nearP.w) > 1e-6f ? nearP.w : 1.0f);
                    farP /= (std::abs(farP.w) > 1e-6f ? farP.w : 1.0f);
                    const glm::vec3 rayOrigin(nearP);
                    const glm::vec3 rayDiff = glm::vec3(farP) - rayOrigin;
                    const float rayLen = glm::length(rayDiff);
                    const glm::vec3 rayDir = (rayLen > 1e-6f) ? (rayDiff / rayLen) : camFwd;

                    float hitT = 0.0f;
                    CsgTriangleOrigin triOrigin{};
                    glm::vec3 csgNormal(0.0f, 1.0f, 0.0f);
                    glm::vec3 csgPoint(0.0f);
                    if (RaycastCsgBuild(*csgBuild, scene.WorldMatrix(ptrObjectId), rayOrigin, rayDir,
                                        hitT, triOrigin, csgNormal, csgPoint)) {
                        hasPtr = true;
                        ptrPos = csgPoint;
                        hasPtrNormal = true;
                        ptrNormal = (glm::length(csgNormal) > 1e-5f) ? glm::normalize(csgNormal) : glm::vec3(0.0f, 1.0f, 0.0f);
                    }
                }
            }
        }

        if (!hasPtr) {
            if (const auto hit = renderer.SurfacePoint(px, py, camera)) {
                hasPtr = true;
                ptrPos = *hit;
            } else {
                const glm::vec3 groundPt = PlacementPoint(io.MousePos);
                if (glm::length(groundPt - camPos) < 120.0f) {
                    hasPtr = true;
                    ptrPos = groundPt;
                    hasPtrNormal = true;
                    ptrNormal = glm::vec3(0.0f, 1.0f, 0.0f);
                    ptrObjectId = 0;
                }
            }
        }

        if (hasPtr && ptrObjectId != 0 && scene.Find(ptrObjectId) != nullptr) {
            const glm::mat4 invWorld = glm::inverse(scene.WorldMatrix(ptrObjectId));
            ptrLocalPos = glm::vec3(invWorld * glm::vec4(ptrPos, 1.0f));
            if (hasPtrNormal) {
                const glm::vec3 ln = glm::mat3(invWorld) * ptrNormal;
                ptrLocalNormal = (glm::length(ln) > 1e-5f) ? glm::normalize(ln) : glm::vec3(0.0f, 1.0f, 0.0f);
            }
        } else {
            ptrObjectId = 0;
        }
    }

    const bool camChanged =
        glm::length(camPos - lastPresenceCamPos) > 0.01f || glm::length(camFwd - lastPresenceCamFwd) > 0.004f;
    const bool ptrChanged =
        (hasPtr != lastPresenceHasPtr) || (hasPtr && glm::length(ptrPos - lastPresencePtrPos) > 0.02f);
    const bool heartbeat = (nowSeconds - lastPresenceSentAt) >= 1.5;

    if (!camChanged && !ptrChanged && !heartbeat)
        return;

    lastPresenceSentAt = nowSeconds;
    lastPresenceCamPos = camPos;
    lastPresenceCamFwd = camFwd;
    lastPresenceHasPtr = hasPtr;
    lastPresencePtrPos = ptrPos;

    CollabPresence p{};
    p.peerId = CollabLocalPeerId();
    p.camPos = camPos;
    p.camForward = camFwd;
    p.camUp = camUp;
    p.camFov = camFov;
    p.camAspect = camAspect;
    p.camOrtho = camOrtho;
    p.hasPointer = hasPtr;
    p.pointerPos = ptrPos;
    p.hasPointerNormal = hasPtrNormal;
    p.pointerNormal = ptrNormal;
    p.pointerObjectId = ptrObjectId;
    p.pointerLocalPos = ptrLocalPos;
    p.pointerLocalNormal = ptrLocalNormal;

    if (collabServer.IsRunning()) {
        collabServer.BroadcastHostPresence(p);
    } else if (collab.IsConnected()) {
        collab.SendPresence(p);
    }
}

void Editor::DrawCollabOverlays(double nowSeconds) {
    if (playing || !IsInCollabSession() || sceneSize.x < 1.0f || sceneSize.y < 1.0f)
        return;

    const auto& prefs = ZealUI::Preferences();
    const bool showCams = prefs.collabShowCameras;
    const bool showPtrs = prefs.collabShowPointers;
    const bool showNames = prefs.collabShowNames;
    const bool usePeerColors = prefs.collabUsePeerColors;
    auto effectiveRgb = [&](const glm::vec3& peerRgb) -> glm::vec3 {
        return usePeerColors ? peerRgb : glm::vec3(205.0f / 255.0f, 212.0f / 255.0f, 224.0f / 255.0f);
    };

    const glm::mat4 vp = camera.Projection(sceneSize.x / sceneSize.y) * camera.View();
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(sceneOrigin, {sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y}, true);

    auto project = [&](const glm::vec3& world, ImVec2& outScreen) -> bool {
        const glm::vec4 clip = vp * glm::vec4(world, 1.0f);
        if (clip.w <= 0.0001f)
            return false;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.z < -1.0f || ndc.z > 1.0f)
            return false;
        outScreen = {sceneOrigin.x + (ndc.x + 1.0f) * 0.5f * sceneSize.x,
                     sceneOrigin.y + (1.0f - ndc.y) * 0.5f * sceneSize.y};
        return true;
    };

    auto drawLine3D = [&](const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness = 1.8f) {
        glm::vec4 ca = vp * glm::vec4(a, 1.0f);
        glm::vec4 cb = vp * glm::vec4(b, 1.0f);
        const float da = ca.z + ca.w;
        const float db = cb.z + cb.w;
        if (da <= 0.0f && db <= 0.0f)
            return;
        if (da <= 0.0f)
            ca = glm::mix(ca, cb, da / (da - db));
        else if (db <= 0.0f)
            cb = glm::mix(cb, ca, db / (db - da));
        if (ca.w <= 0.0001f || cb.w <= 0.0001f)
            return;
        const glm::vec3 na = glm::vec3(ca) / ca.w;
        const glm::vec3 nb = glm::vec3(cb) / cb.w;
        draw->AddLine(
            {sceneOrigin.x + (na.x + 1.0f) * 0.5f * sceneSize.x, sceneOrigin.y + (1.0f - na.y) * 0.5f * sceneSize.y},
            {sceneOrigin.x + (nb.x + 1.0f) * 0.5f * sceneSize.x, sceneOrigin.y + (1.0f - nb.y) * 0.5f * sceneSize.y},
            color, thickness);
    };

    auto drawTag = [&](const ImVec2& anchor, const std::string& text, const glm::vec3& rgb, float alpha) {
        if (text.empty() || alpha <= 0.02f)
            return;
        const ImVec2 tSz = ImGui::CalcTextSize(text.c_str());
        const float padX = 7.0f, dotSpace = 12.0f;
        const float w = tSz.x + padX * 2.0f + dotSpace;
        const float h = tSz.y + 6.0f;
        const ImVec2 pMin{anchor.x - w * 0.5f, anchor.y - h - 6.0f};
        const ImVec2 pMax{pMin.x + w, pMin.y + h};
        const ImU32 bgCol = IM_COL32(14, 17, 24, static_cast<int>(215.0f * alpha));
        const ImU32 brCol = IM_COL32(static_cast<int>(rgb.x * 255.0f), static_cast<int>(rgb.y * 255.0f),
                                     static_cast<int>(rgb.z * 255.0f), static_cast<int>(230.0f * alpha));
        const ImU32 txCol = IM_COL32(242, 245, 250, static_cast<int>(255.0f * alpha));
        draw->AddRectFilled(pMin, pMax, bgCol, 5.0f);
        draw->AddRect(pMin, pMax, brCol, 5.0f, 0, 1.2f);
        draw->AddCircleFilled({pMin.x + 9.0f, pMin.y + h * 0.5f}, 3.5f, brCol, 12);
        draw->AddText({pMin.x + padX + dotSpace - 2.0f, pMin.y + 3.0f}, txCol, text.c_str());
    };

    const uint32_t localId = CollabLocalPeerId();
    const std::vector<CollabPeerInfo> peers = CollabPeers();
    auto findPeer = [&](uint32_t id) -> CollabPeerInfo {
        for (const CollabPeerInfo& p : peers)
            if (p.id == id)
                return p;
        return CollabPeerInfo{id, "Peer #" + std::to_string(id), CollabPeerColorForId(id), id == 1};
    };

    // 1. Remote Locked Objects: 3D wireframe bounding box + owner badge
    for (const auto& [objId, ownerId] : CollabLocks()) {
        if (ownerId == 0 || ownerId == localId)
            continue;
        const GameObject* obj = scene.Find(objId);
        if (!obj || !scene.IsVisible(objId))
            continue;

        glm::vec3 bMin(-0.5f), bMax(0.5f);
        if (!obj->mesh.empty()) {
            const Model& mesh = assets.GetModel(obj->mesh);
            bMin = mesh.Min();
            bMax = mesh.Max();
        }
        const glm::vec3 center = (bMin + bMax) * 0.5f;
        const glm::vec3 half = (bMax - bMin) * 0.52f + glm::vec3(0.02f);
        bMin = center - half;
        bMax = center + half;

        const glm::mat4 world = scene.WorldMatrix(objId);
        glm::vec3 corners[8];
        glm::vec3 topCenter(0.0f, -1e9f, 0.0f);
        glm::vec3 sumPos(0.0f);
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 localPt((i & 1) ? bMax.x : bMin.x, (i & 2) ? bMax.y : bMin.y, (i & 4) ? bMax.z : bMin.z);
            corners[i] = glm::vec3(world * glm::vec4(localPt, 1.0f));
            sumPos += corners[i];
            if (corners[i].y > topCenter.y)
                topCenter.y = corners[i].y;
        }
        topCenter.x = sumPos.x / 8.0f;
        topCenter.z = sumPos.z / 8.0f;

        const CollabPeerInfo owner = findPeer(ownerId);
        const glm::vec3 ownerRgb = effectiveRgb(owner.color);
        const ImU32 wireCol =
            IM_COL32(static_cast<int>(ownerRgb.x * 255.0f), static_cast<int>(ownerRgb.y * 255.0f),
                     static_cast<int>(ownerRgb.z * 255.0f), 235);
        static constexpr int edges[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7},
                                             {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto& e : edges) {
            drawLine3D(corners[e[0]], corners[e[1]], wireCol, 2.2f);
        }

        if (showNames) {
            ImVec2 labelScreen{};
            if (project(topCenter + glm::vec3(0.0f, 0.2f, 0.0f), labelScreen)) {
                drawTag(labelScreen, owner.name, ownerRgb, 1.0f);
            }
        }
    }

    // 2. Remote Peer Cameras & 3D Pointers
    for (const auto& [peerId, presence] : CollabPresences()) {
        if (peerId == 0 || peerId == localId)
            continue;
        const double age = nowSeconds - presence.lastSeenTime;
        if (age > 15.0)
            continue;
        const float connAlpha = age < ZealConstants::Collaboration::PresenceFadeStart ? 1.0f : static_cast<float>(std::clamp((ZealConstants::Collaboration::PresenceLifetime - age) / ZealConstants::Collaboration::PresenceFadeDuration, 0.0, 1.0));
        if (connAlpha <= 0.01f)
            continue;

        const CollabPeerInfo peer = findPeer(peerId);
        const glm::vec3 peerRgb = effectiveRgb(peer.color);
        const ImU32 camCol = IM_COL32(static_cast<int>(peerRgb.x * 255.0f), static_cast<int>(peerRgb.y * 255.0f),
                                      static_cast<int>(peerRgb.z * 255.0f), static_cast<int>(235.0f * connAlpha));

        if (showCams) {
            const glm::vec3 fwd = (glm::length(presence.camForward) > 1e-5f)
                                      ? glm::normalize(presence.camForward)
                                      : glm::vec3(0.0f, 0.0f, -1.0f);
            glm::vec3 rawUp = (glm::length(presence.camUp) > 1e-5f)
                                  ? glm::normalize(presence.camUp)
                                  : (std::abs(fwd.y) > 0.96f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f));
            if (std::abs(glm::dot(fwd, rawUp)) > 0.99f) {
                rawUp = std::abs(fwd.y) > 0.96f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            }
            const glm::vec3 right = glm::normalize(glm::cross(fwd, rawUp));
            const glm::vec3 up = glm::normalize(glm::cross(right, fwd));

            const float distToMe = glm::length(presence.camPos - camera.position);
            const float frustumLen = std::clamp(distToMe * 0.10f, 0.40f, 2.0f);
            const float fovDeg = std::clamp(presence.camFov > 1.0f ? presence.camFov : 60.0f, 15.0f, 120.0f);
            const float aspect = std::clamp(presence.camAspect > 0.1f ? presence.camAspect : 1.777f, 0.35f, 3.5f);
            const float hh = std::tan(glm::radians(fovDeg) * 0.5f) * frustumLen;
            const float hw = hh * aspect;

            const glm::vec3 apex = presence.camPos;
            const glm::vec3 farCenter = apex + fwd * frustumLen;
            const glm::vec3 fTL = farCenter - right * hw + up * hh;
            const glm::vec3 fTR = farCenter + right * hw + up * hh;
            const glm::vec3 fBR = farCenter + right * hw - up * hh;
            const glm::vec3 fBL = farCenter - right * hw - up * hh;

            // Frustum rays & viewport rectangle
            drawLine3D(apex, fTL, camCol, 1.8f);
            drawLine3D(apex, fTR, camCol, 1.8f);
            drawLine3D(apex, fBR, camCol, 1.8f);
            drawLine3D(apex, fBL, camCol, 1.8f);
            drawLine3D(fTL, fTR, camCol, 2.0f);
            drawLine3D(fTR, fBR, camCol, 2.0f);
            drawLine3D(fBR, fBL, camCol, 2.0f);
            drawLine3D(fBL, fTL, camCol, 2.0f);

            // Small "up" indicator triangle on top edge of frustum
            const glm::vec3 upTip = farCenter + up * (hh + frustumLen * 0.22f);
            drawLine3D(fTL + right * (hw * 0.45f), upTip, camCol, 1.8f);
            drawLine3D(fTR - right * (hw * 0.45f), upTip, camCol, 1.8f);

            ImVec2 camScreen{};
            if (project(apex, camScreen)) {
                draw->AddCircleFilled(camScreen, 4.5f, camCol, 14);
                if (showNames) {
                    drawTag({camScreen.x, camScreen.y - 6.0f}, peer.name, peerRgb, connAlpha);
                }
            }
        }

        if (showPtrs && presence.hasPointer) {
            const double ptrAge = nowSeconds - presence.lastPointerTime;
            if (ptrAge < 4.0) {
                const float ptrAlpha =
                    connAlpha * (ptrAge < 2.5 ? 1.0f : static_cast<float>(std::clamp((4.0 - ptrAge) / 1.5, 0.0, 1.0)));
                const ImU32 ptrCol =
                    IM_COL32(static_cast<int>(peerRgb.x * 255.0f), static_cast<int>(peerRgb.y * 255.0f),
                             static_cast<int>(peerRgb.z * 255.0f), static_cast<int>(245.0f * ptrAlpha));

                glm::vec3 worldPtrPos = presence.pointerPos;
                glm::vec3 worldPtrNormal = (presence.hasPointerNormal && glm::length(presence.pointerNormal) > 1e-5f)
                                               ? glm::normalize(presence.pointerNormal)
                                               : glm::vec3(0.0f, 1.0f, 0.0f);
                if (presence.pointerObjectId != 0 && scene.Find(presence.pointerObjectId) != nullptr) {
                    const glm::mat4 objWorld = scene.WorldMatrix(presence.pointerObjectId);
                    worldPtrPos = glm::vec3(objWorld * glm::vec4(presence.pointerLocalPos, 1.0f));
                    if (presence.hasPointerNormal && glm::length(presence.pointerLocalNormal) > 1e-5f) {
                        const glm::mat3 normalMat = glm::transpose(glm::inverse(glm::mat3(objWorld)));
                        const glm::vec3 wn = normalMat * presence.pointerLocalNormal;
                        if (glm::length(wn) > 1e-5f) {
                            worldPtrNormal = glm::normalize(wn);
                        }
                    }
                }

                const float distToPtr = glm::length(worldPtrPos - camera.position);
                const float pinLen = std::clamp(distToPtr * 0.055f, 0.28f, 0.85f);
                const glm::vec3 pinTop = worldPtrPos + worldPtrNormal * pinLen;
                drawLine3D(worldPtrPos, pinTop, ptrCol, 2.0f);

                // Small 3D cone / arrowhead along the surface normal
                const glm::vec3 refAxis = std::abs(worldPtrNormal.y) > 0.9f
                                              ? glm::vec3(1.0f, 0.0f, 0.0f)
                                              : glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 t1 = glm::normalize(glm::cross(worldPtrNormal, refAxis));
                const glm::vec3 t2 = glm::normalize(glm::cross(worldPtrNormal, t1));
                const glm::vec3 coneBase = worldPtrPos + worldPtrNormal * (pinLen * 0.70f);
                const float coneR = pinLen * 0.14f;
                const glm::vec3 cPts[4] = {
                    coneBase + t1 * coneR,
                    coneBase + t2 * coneR,
                    coneBase - t1 * coneR,
                    coneBase - t2 * coneR
                };
                for (int ci = 0; ci < 4; ++ci) {
                    drawLine3D(pinTop, cPts[ci], ptrCol, 1.8f);
                    drawLine3D(cPts[ci], cPts[(ci + 1) & 3], ptrCol, 1.4f);
                }

                ImVec2 ptScreen{};
                if (project(worldPtrPos, ptScreen)) {
                    draw->AddCircleFilled(ptScreen, 4.5f, ptrCol, 16);
                    draw->AddCircle(ptScreen, 8.5f, ptrCol, 16, 1.5f);
                }
                if (showNames) {
                    ImVec2 topScreen{};
                    if (project(pinTop + worldPtrNormal * 0.06f, topScreen)) {
                        drawTag(topScreen, peer.name, peerRgb, ptrAlpha);
                    }
                }
            }
        }
    }

    draw->PopClipRect();
}

void Editor::DrawCameraRigOverlays() {
    using namespace ZealUI;
    if (sceneSize.x < 2.0f || sceneSize.y < 2.0f) return;

    const float aspect = sceneSize.x / std::max(1.0f, sceneSize.y);

    // Determine the exact camera used to render this frame (accounting for Edit-mode Solo Preview)
    EditorCamera viewCam = camera;
    const GameObject* soloObj = (!playing && soloVirtualCameraId != 0) ? scene.Find(soloVirtualCameraId) : nullptr;
    if (soloObj && soloObj->virtualCamera && soloObj->virtualCamera->enabled) {
        const CameraPose soloPose = CameraRigWorld::PreviewPose(scene, soloObj->id, aspect);
        viewCam.SetFromPose(soloPose.position, soloPose.orientation);
        viewCam.fov = soloPose.fov;
        viewCam.nearPlane = soloPose.nearPlane;
        viewCam.farPlane = soloPose.farPlane;
    } else {
        soloObj = nullptr;
    }

    const glm::mat4 vp = viewCam.Projection(aspect) * viewCam.View();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 clipMax(sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y);
    draw->PushClipRect(sceneOrigin, clipMax, true);

    auto project = [&](const glm::vec3& world, ImVec2& outScreen) -> bool {
        const glm::vec4 clip = vp * glm::vec4(world, 1.0f);
        if (clip.w <= 0.0001f) return false;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.z < -1.0f || ndc.z > 1.0f) return false;
        outScreen = { sceneOrigin.x + (ndc.x + 1.0f) * 0.5f * sceneSize.x,
                      sceneOrigin.y + (1.0f - ndc.y) * 0.5f * sceneSize.y };
        return true;
    };

    auto drawLine3D = [&](const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness = 1.6f) {
        glm::vec4 ca = vp * glm::vec4(a, 1.0f);
        glm::vec4 cb = vp * glm::vec4(b, 1.0f);
        const float da = ca.z + ca.w;
        const float db = cb.z + cb.w;
        if (da <= 0.0f && db <= 0.0f) return;
        if (da <= 0.0f) ca = glm::mix(ca, cb, da / (da - db));
        else if (db <= 0.0f) cb = glm::mix(cb, ca, db / (db - da));
        if (ca.w <= 0.0001f || cb.w <= 0.0001f) return;
        const glm::vec3 na = glm::vec3(ca) / ca.w;
        const glm::vec3 nb = glm::vec3(cb) / cb.w;
        draw->AddLine(
            { sceneOrigin.x + (na.x + 1.0f) * 0.5f * sceneSize.x, sceneOrigin.y + (1.0f - na.y) * 0.5f * sceneSize.y },
            { sceneOrigin.x + (nb.x + 1.0f) * 0.5f * sceneSize.x, sceneOrigin.y + (1.0f - nb.y) * 0.5f * sceneSize.y },
            color, thickness);
    };

    // 1. 3D Gizmos in Edit Mode (Virtual Camera frustums, Dolly Tracks, Target Group bounds)
    if (!playing && scene.view.showHelpers) {
        uint32_t highestVcamId = 0;
        int highestPrio = std::numeric_limits<int>::min();
        for (const GameObject& obj : scene.objects) {
            if (obj.virtualCamera && obj.virtualCamera->enabled && scene.IsVisible(obj.id)) {
                if (obj.virtualCamera->priority > highestPrio) {
                    highestPrio = obj.virtualCamera->priority;
                    highestVcamId = obj.id;
                }
            }
        }

        for (const GameObject& obj : scene.objects) {
            if (!scene.IsVisible(obj.id)) continue;

            // Dolly Track spline curve + waypoint markers
            if (obj.cameraDollyTrack && obj.cameraDollyTrack->enabled && obj.cameraDollyTrack->waypoints.size() >= 2u) {
                const bool isSel = (selection.Active() == obj.id);
                const ImU32 trackCol = isSel ? IM_COL32(255, 210, 72, 245) : IM_COL32(72, 215, 255, 200);
                const int steps = std::min(128, static_cast<int>(obj.cameraDollyTrack->waypoints.size()) * 16);
                glm::vec3 prevPt = CameraRigWorld::EvaluateDollyTrack(scene, obj.id, 0.0f);
                for (int s = 1; s <= steps; ++s) {
                    const float t = static_cast<float>(s) / static_cast<float>(steps);
                    const glm::vec3 curPt = CameraRigWorld::EvaluateDollyTrack(scene, obj.id, t);
                    drawLine3D(prevPt, curPt, trackCol, isSel ? 2.4f : 1.7f);
                    prevPt = curPt;
                }
                const glm::mat4 trackWorld = scene.WorldMatrix(obj.id);
                for (std::size_t wi = 0; wi < obj.cameraDollyTrack->waypoints.size(); ++wi) {
                    const glm::vec3 wp = glm::vec3(trackWorld * glm::vec4(obj.cameraDollyTrack->waypoints[wi], 1.0f));
                    ImVec2 sc{};
                    if (project(wp, sc)) {
                        draw->AddCircleFilled(sc, isSel ? 5.0f : 3.8f, trackCol, 12);
                        draw->AddCircle(sc, isSel ? 7.5f : 5.5f, IM_COL32(15, 20, 28, 220), 12, 1.3f);
                    }
                }
            }

            // Target Group weighted bounding sphere
            if (obj.cameraTargetGroup && obj.cameraTargetGroup->enabled) {
                const CameraTargetGroupBounds gb = CameraRigWorld::EvaluateTargetGroup(scene, obj.id);
                if (gb.valid) {
                    const ImU32 grpCol = (selection.Active() == obj.id) ? IM_COL32(110, 245, 165, 235) : IM_COL32(80, 200, 140, 165);
                    constexpr int kSegs = 28;
                    for (int plane = 0; plane < 3; ++plane) {
                        for (int s = 0; s < kSegs; ++s) {
                            const float a0 = static_cast<float>(s) / kSegs * 6.2831853f;
                            const float a1 = static_cast<float>(s + 1) / kSegs * 6.2831853f;
                            auto ringPt = [&](float a) {
                                const float c = std::cos(a) * gb.radius;
                                const float sn = std::sin(a) * gb.radius;
                                if (plane == 0) return gb.center + glm::vec3(c, 0.0f, sn);
                                if (plane == 1) return gb.center + glm::vec3(c, sn, 0.0f);
                                return gb.center + glm::vec3(0.0f, c, sn);
                            };
                            drawLine3D(ringPt(a0), ringPt(a1), grpCol, 1.4f);
                        }
                    }
                }
            }

            // Virtual Camera frustum & target link lines
            if (obj.virtualCamera && obj.virtualCamera->enabled && obj.id != soloVirtualCameraId) {
                const CameraPose pose = CameraRigWorld::PreviewPose(scene, obj.id, aspect);
                const bool isActiveTop = (obj.id == highestVcamId);
                const bool isSel = (selection.Active() == obj.id);
                const ImU32 col = isSel
                    ? IM_COL32(255, 210, 75, 250)
                    : (isActiveTop ? IM_COL32(255, 168, 52, 225) : IM_COL32(72, 196, 255, 195));

                const glm::vec3 fwd = pose.Forward();
                const glm::vec3 right = pose.Right();
                const glm::vec3 up = pose.Up();
                const float frustumLen = 1.4f;
                const float halfH = std::tan(glm::radians(pose.fov) * 0.5f) * frustumLen;
                const float halfW = halfH * aspect;
                const glm::vec3 apex = pose.position;
                const glm::vec3 fc = apex + fwd * frustumLen;
                const glm::vec3 fTL = fc - right * halfW + up * halfH;
                const glm::vec3 fTR = fc + right * halfW + up * halfH;
                const glm::vec3 fBR = fc + right * halfW - up * halfH;
                const glm::vec3 fBL = fc - right * halfW - up * halfH;

                const float th = isSel ? 2.2f : 1.6f;
                drawLine3D(apex, fTL, col, th);
                drawLine3D(apex, fTR, col, th);
                drawLine3D(apex, fBR, col, th);
                drawLine3D(apex, fBL, col, th);
                drawLine3D(fTL, fTR, col, th);
                drawLine3D(fTR, fBR, col, th);
                drawLine3D(fBR, fBL, col, th);
                drawLine3D(fBL, fTL, col, th);

                // Up indicator chevron
                const glm::vec3 upTip = fc + up * (halfH + 0.25f);
                drawLine3D(fTL + right * (halfW * 0.55f), upTip, col, th);
                drawLine3D(fTR - right * (halfW * 0.55f), upTip, col, th);

                // Follow & LookAt link lines when selected
                if (isSel) {
                    if (obj.virtualCamera->followTargetId != 0) {
                        if (const GameObject* fObj = scene.Find(obj.virtualCamera->followTargetId)) {
                            const glm::vec3 fp(scene.WorldMatrix(fObj->id)[3]);
                            drawLine3D(apex, fp, IM_COL32(80, 235, 140, 210), 1.6f);
                        }
                    }
                    if (obj.virtualCamera->lookAtTargetId != 0) {
                        if (const GameObject* lObj = scene.Find(obj.virtualCamera->lookAtTargetId)) {
                            const glm::vec3 lp(scene.WorldMatrix(lObj->id)[3]);
                            drawLine3D(apex, lp + obj.virtualCamera->trackedObjectOffset, IM_COL32(255, 110, 110, 210), 1.6f);
                        }
                    }
                }
            }
        }
    }

    // 2. Live Composer Dead Zone / Soft Zone Overlay (when Solo Previewing a Composer VCam or selected in Play)
    const GameObject* composerVcam = soloObj;
    if (!composerVcam && playing) {
        const uint32_t liveId = cameraRigWorld.ActiveVirtualCameraId();
        if (liveId != 0 && selection.Active() == liveId) {
            composerVcam = playScene.Find(liveId);
        }
    }
    if (composerVcam && composerVcam->virtualCamera && composerVcam->virtualCamera->aimMode == CameraAimMode::Composer) {
        const VirtualCameraComponent& vc = *composerVcam->virtualCamera;
        const float cx = sceneOrigin.x + vc.screenX * sceneSize.x;
        const float cy = sceneOrigin.y + vc.screenY * sceneSize.y;
        const float dzW = vc.deadZoneWidth * sceneSize.x * 0.5f;
        const float dzH = vc.deadZoneHeight * sceneSize.y * 0.5f;
        const float szW = std::max(dzW, vc.softZoneWidth * sceneSize.x * 0.5f);
        const float szH = std::max(dzH, vc.softZoneHeight * sceneSize.y * 0.5f);

        // Outer soft zone tint (reddish border)
        const ImVec2 szMin(cx - szW, cy - szH);
        const ImVec2 szMax(cx + szW, cy + szH);
        draw->AddRect(szMin, szMax, IM_COL32(240, 82, 82, 200), 0.0f, 0, 1.8f);

        // Inner dead zone (cyan box)
        const ImVec2 dzMin(cx - dzW, cy - dzH);
        const ImVec2 dzMax(cx + dzW, cy + dzH);
        draw->AddRectFilled(dzMin, dzMax, IM_COL32(72, 196, 255, 28));
        draw->AddRect(dzMin, dzMax, IM_COL32(72, 196, 255, 210), 0.0f, 0, 1.6f);

        // Composition crosshair at (screenX, screenY)
        draw->AddLine({ cx - 9.0f, cy }, { cx + 9.0f, cy }, IM_COL32(255, 215, 72, 235), 1.6f);
        draw->AddLine({ cx, cy - 9.0f }, { cx, cy + 9.0f }, IM_COL32(255, 215, 72, 235), 1.6f);
        draw->AddCircle({ cx, cy }, 4.5f, IM_COL32(255, 215, 72, 235), 14, 1.4f);
    }

    draw->PopClipRect();

    // 3. Solo Preview banner pill (top-center) with Exit button
    if (soloObj != nullptr) {
        const std::string bannerText = std::string(TR("SOLO PREVIEW: ", "VISTA PREVIA SOLO: ")) + soloObj->name;
        const ImVec2 tSz = ImGui::CalcTextSize(bannerText.c_str());
        const float pillW = tSz.x + 116.0f;
        const float pillH = 30.0f;
        const ImVec2 pillPos(sceneOrigin.x + (sceneSize.x - pillW) * 0.5f, sceneOrigin.y + 12.0f);
        ImGui::SetCursorScreenPos(pillPos);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.14f, 0.20f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.96f, 0.68f, 0.22f, 0.95f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 8.0f, 4.0f });
        if (ImGui::BeginChild("##SoloVCamBanner", { pillW, pillH }, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.30f, 1.0f), "%s", bannerText.c_str());
            ImGui::SameLine(0.0f, 10.0f);
            if (RebelUI::Button(TR("Exit Solo", "Salir Solo"), { 0.0f, 20.0f }, RebelUI::Kind::Secondary)) {
                soloVirtualCameraId = 0;
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }
}

void Editor::PollCollab() {
    const double nowSeconds = glfwGetTime();

    std::unordered_map<uint32_t, uint64_t> prevCsgVersions;
    if (collabServer.IsRunning()) {
        for (const GameObject& obj : scene.objects) {
            if (obj.csgGroup.has_value()) {
                prevCsgVersions[obj.id] = obj.csgGroup->version;
            }
        }
    }

    std::vector<std::string> serverLogs;
    bool serverModified = false;
    // Always apply remote edits to the edit Scene even while Play runs on playScene
    collabServer.Poll(scene, true, nowSeconds, serverModified, serverLogs);
    for (const std::string& msg : serverLogs) {
        Log(msg);
    }
    if (serverModified) {
        dirty = true;
        bool csgChanged = false;
        for (const GameObject& obj : scene.objects) {
            if (obj.csgGroup.has_value()) {
                const auto it = prevCsgVersions.find(obj.id);
                if (it == prevCsgVersions.end() || it->second != obj.csgGroup->version) {
                    ScheduleCsgRebuild(obj.id);
                    csgChanged = true;
                }
            }
        }
        for (auto it = csgBuilds.begin(); it != csgBuilds.end();) {
            const GameObject* cur = scene.Find(it->first);
            if (!cur || !cur->csgGroup.has_value()) {
                it = csgBuilds.erase(it);
            } else {
                ++it;
            }
        }
        if (!playing && !csgChanged) {
            preloadNeeded = interactiveLoading;
        }
        selection.PruneInvalid(scene);
        RefreshCollabAssetWarnings();
    }

    auto applyIncomingMaterialDelta = [&](const std::string& materialKey, const std::string& materialJson) {
        if (materialKey.empty() || materialJson.empty())
            return;
        std::string lowerKey = materialKey;
        std::transform(lowerKey.begin(), lowerKey.end(), lowerKey.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lowerKey.size() < 8 || lowerKey.compare(lowerKey.size() - 8, 8, ".zealmat") != 0)
            return;
        std::error_code ec;
        const std::filesystem::path canonRoot = std::filesystem::weakly_canonical(assets.Root(), ec);
        if (ec)
            return;
        const std::filesystem::path canonTarget = std::filesystem::weakly_canonical(assets.Path(materialKey), ec);
        if (ec)
            return;
        const std::filesystem::path rel = canonTarget.lexically_relative(canonRoot);
        if (rel.empty() || rel.is_absolute() || *rel.begin() == "..")
            return;
        try {
            Zeal::Platform::WriteFileAtomic(canonTarget, materialJson);
            assets.ReloadMaterial(materialKey);
            RefreshCollabAssetWarnings();
        } catch (const std::exception& e) {
            Log(std::string("Collab: failed to apply MaterialDelta for ") + materialKey + ": " + e.what());
        }
    };

    if (collabServer.IsRunning()) {
        for (const CollabServer::MaterialDeltaEvent& ev : collabServer.DrainMaterialDeltas()) {
            applyIncomingMaterialDelta(ev.materialKey, ev.materialJson);
        }
    }

    std::vector<CollabMessage> incoming;
    std::vector<std::string> logs;
    collab.Poll(nowSeconds, incoming, logs);

    for (const std::string& msg : logs) {
        Log(msg);
    }

    // Force lock re-acquisition after initial join or reconnect (history is cleared ONLY on full SceneSnapshot)
    if (collab.ConsumeJustSynced()) {
        lastSentLockId = 0;
        csgState.activeLeaseGroupId = 0;
        csgState.leasePending = false;
    }

    if (collab.ConsumeRecoveredIncrementally()) {
        RebuildAllCsgBuilds();
        RefreshCollabAssetWarnings();
        Notify(ZealUI::TR("Collab: reconnected with deltas (Undo history preserved)",
                          "Collab: reconectado con deltas (historial Undo conservado)"),
               ToastKind::Success, 4.0f);
        Log("Collab: reconnected incrementally with deltas (Undo history preserved).");
    }

    for (const CollabMessage& msg : incoming) {
        if (msg.kind == CollabMessageKind::SceneSnapshot) {
            pendingSnapshot.reset();
            history.Clear();
            lastSentLockId = 0;
            csgState.activeLeaseGroupId = 0;
            csgState.leasePending = false;
            scene = msg.scene;
            RebuildAllCsgBuilds();
            RefreshCollabAssetWarnings();
            selection.PruneInvalid(scene);
            if (selection.Empty() && !scene.objects.empty()) {
                selection.SelectSingle(scene.objects.front().id);
            }
            dirty = true;
            if (!playing) {
                preloadNeeded = interactiveLoading;
            }
            Log("Collab: synced scene snapshot rev #" + std::to_string(msg.revision) + " (" +
                std::to_string(scene.objects.size()) + " objects).");
        } else if (ApplyCollabMessage(scene, msg)) {
            dirty = true;
            if (msg.kind == CollabMessageKind::UpsertObject) {
                if (msg.object.csgGroup.has_value()) {
                    ScheduleCsgRebuild(msg.object.id);
                } else if (!playing) {
                    preloadNeeded = interactiveLoading;
                }
                RefreshCollabAssetWarnings();
            }
            if (msg.kind == CollabMessageKind::DeleteObject) {
                csgBuilds.erase(msg.objectId);
                pendingCsgRebuilds.erase(msg.objectId);
                if (csgState.activeGroupId == msg.objectId) {
                    csgState.activeGroupId = 0;
                }
                if (csgState.activeLeaseGroupId == msg.objectId) {
                    csgState.activeLeaseGroupId = 0;
                    csgState.leasePending = false;
                }
                selection.PruneInvalid(scene);
                RefreshCollabAssetWarnings();
            }
        } else {
            collab.RequestSnapshot();
        }
    }

    for (const CollabClient::CsgLockResultEvent& ev : collab.DrainCsgLockResults()) {
        if (ev.groupId == csgState.activeLeaseGroupId) {
            csgState.leasePending = false;
            if (!ev.granted) {
                csgState.activeLeaseGroupId = 0;
                const std::string owner = !ev.ownerName.empty() ? ev.ownerName : CsgGroupLockOwnerName(ev.groupId);
                csgState.leaseDeniedNotice = !ev.reason.empty()
                    ? ev.reason
                    : ("Grupo CSG bloqueado por " + (owner.empty() ? std::string("otro usuario") : owner));
                Notify(csgState.leaseDeniedNotice, ToastKind::Warning, 4.0f);
                Log("CSG lease denied: " + csgState.leaseDeniedNotice);
            } else {
                csgState.leaseDeniedNotice.clear();
            }
        }
    }

    for (const CollabClient::CsgCommitEvent& ev : collab.DrainCsgCommits()) {
        scene.Upsert(ev.object);
        dirty = true;
        ScheduleCsgRebuild(ev.groupId);
        RefreshCollabAssetWarnings();
        if (ev.authorPeerId == CollabLocalPeerId()) {
            if (ev.commitMode == "undo") {
                if (auto* topRedo = dynamic_cast<ModifyCsgGroupCommand*>(history.PeekRedo());
                    topRedo != nullptr && topRedo->GroupId() == ev.groupId) {
                    const uint64_t prevBefore = topRedo->BeforeGroup().version;
                    topRedo->SetBeforeVersion(ev.newVersion);
                    history.RebaseCsgUndoVersion(ev.groupId, prevBefore, ev.newVersion);
                }
            } else {
                if (auto* topUndo = dynamic_cast<ModifyCsgGroupCommand*>(history.PeekUndo());
                    topUndo != nullptr && topUndo->GroupId() == ev.groupId) {
                    const uint64_t prevAfter = topUndo->AfterGroup().version;
                    topUndo->SetAfterVersion(ev.newVersion);
                    if (ev.commitMode == "redo") {
                        history.RebaseCsgRedoVersion(ev.groupId, prevAfter, ev.newVersion);
                    }
                }
            }
        }
    }

    for (const CollabClient::CsgRejectEvent& ev : collab.DrainCsgRejects()) {
        if (ev.authoritativeObject.has_value()) {
            scene.Upsert(*ev.authoritativeObject);
            RebuildCsgGroup(ev.groupId);
            RefreshCollabAssetWarnings();
        }
        if (csgState.activeLeaseGroupId == ev.groupId) {
            csgState.activeLeaseGroupId = 0;
            csgState.leasePending = false;
        }
        const std::string reason = !ev.reason.empty() ? ev.reason : "Edicion CSG rechazada por el servidor.";
        csgState.leaseDeniedNotice = reason;
        Notify(reason, ToastKind::Warning, 4.5f);
        Log("CSG commit rejected: " + reason);
    }

    for (const CollabClient::SceneSettingsDeltaEvent& ev : collab.DrainSceneSettingsDeltas()) {
        scene.lighting = ev.lighting;
        scene.dayNight = ev.dayNight;
        dirty = true;
    }

    for (const CollabClient::MaterialDeltaEvent& ev : collab.DrainMaterialDeltas()) {
        applyIncomingMaterialDelta(ev.materialKey, ev.materialJson);
    }

    scene.SetIdNamespace(IsInCollabSession() ? CollabLocalPeerId() : 0u);
    SyncCollabSelectionLock();
}

void Editor::SendTransformToCollab(uint32_t objectId, const Transform& localTransform) {
    if (playing || !IsInCollabSession())
        return;

    SetTransformCommand cmd{};
    cmd.objectId = objectId;
    cmd.localTransform = localTransform;

    if (collabServer.IsRunning()) {
        collabServer.BroadcastTransform(cmd);
    } else if (collab.IsConnected()) {
        collab.SendTransform(cmd);
    }
}

void Editor::SendObjectToCollab(uint32_t objectId) {
    if (playing || !IsInCollabSession())
        return;
    const GameObject* obj = scene.Find(objectId);
    if (!obj)
        return;
    if (collabServer.IsRunning()) {
        collabServer.BroadcastUpsertObject(*obj);
    } else if (collab.IsConnected()) {
        collab.SendUpsertObject(*obj);
    }
}

void Editor::SendDeleteToCollab(uint32_t objectId) {
    if (playing || !IsInCollabSession() || objectId == 0)
        return;
    if (collabServer.IsRunning()) {
        collabServer.BroadcastDeleteObject(objectId);
    } else if (collab.IsConnected()) {
        collab.SendDeleteObject(objectId);
    }
}

void Editor::SendSceneSnapshotToCollab() {
    if (playing || !IsInCollabSession())
        return;
    if (collabServer.IsRunning()) {
        collabServer.BroadcastSceneSnapshot(scene);
    } else if (collab.IsConnected()) {
        collab.SendSceneSnapshot(scene);
    }
}

void Editor::SendSceneSettingsToCollab() {
    if (playing || !IsInCollabSession())
        return;
    if (collabServer.IsRunning()) {
        collabServer.BroadcastSceneSettings(scene.lighting, scene.dayNight);
    } else if (collab.IsConnected()) {
        collab.SendSceneSettingsDelta(scene.lighting, scene.dayNight);
    }
}

void Editor::SendMaterialDeltaToCollab(const std::string& materialKey, const MaterialAsset& material) {
    if (playing || !IsInCollabSession() || materialKey.empty())
        return;
    try {
        const std::filesystem::path matPath = assets.Path(materialKey);
        if (!std::filesystem::is_regular_file(matPath)) {
            material.Save(matPath);
        }
        std::ifstream in(matPath, std::ios::binary);
        if (!in)
            return;
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string materialJson = ss.str();
        if (materialJson.empty())
            return;
        if (collabServer.IsRunning()) {
            collabServer.BroadcastMaterialDelta(materialKey, materialJson);
        } else if (collab.IsConnected()) {
            collab.SendMaterialDelta(materialKey, materialJson);
        }
    } catch (const std::exception& e) {
        Log(std::string("Collab: failed to send MaterialDelta for ") + materialKey + ": " + e.what());
    }
}

void Editor::RefreshCollabAssetWarnings() {
    collabAssetWarnings.clear();

    auto checkAsset = [&](const GameObject& obj, const std::string& rawKey, const char* kind) {
        if (rawKey.empty())
            return;
        const std::string key = assets.ResolveKey(rawKey);
        if (key.empty())
            return;
        if (key.rfind("builtin:", 0) == 0 || key.rfind("runtime:", 0) == 0)
            return;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(assets.Path(key), ec)) {
            collabAssetWarnings.push_back(CollabAssetWarning{obj.id, obj.name, key, kind});
        }
    };

    for (const GameObject& obj : scene.objects) {
        checkAsset(obj, obj.mesh, "Mesh");
        checkAsset(obj, obj.texture, "Texture");
        for (const std::string& matKey : obj.materials) {
            checkAsset(obj, matKey, "Material");
        }
        if (obj.skinnedMesh.has_value()) {
            checkAsset(obj, obj.skinnedMesh->modelAsset, "SkinnedMesh");
        }
        if (obj.audioSource.has_value()) {
            checkAsset(obj, obj.audioSource->clip, "Audio");
        }
        if (obj.csgGroup.has_value()) {
            for (const CsgBrush& brush : obj.csgGroup->operations) {
                checkAsset(obj, brush.defaultMaterial, "CSG Material");
                for (const auto& [faceIdx, faceMat] : brush.faceMaterials) {
                    (void)faceIdx;
                    checkAsset(obj, faceMat.material, "CSG Face Material");
                }
            }
        }
    }
}

void Editor::SaveCollabPreferences() {
    auto& prefs = ZealUI::Preferences();
    prefs.collabUserName = collabUserName;
    prefs.collabHostIp = collabHost;
    prefs.collabPort = std::clamp(collabPort, 1, ZealConstants::Collaboration::MaxPort);
    prefs.collabMode = std::clamp(collabMode, 0, 1);
    prefs.collabSignalingHost = peerSignalHost;
    prefs.collabSignalingPort = std::clamp(peerSettings.signalingPort, 1, ZealConstants::Collaboration::MaxPort);
    prefs.collabSignalingPath = peerSignalPath;
    prefs.collabSignalingSecure = peerSettings.secure;
    prefs.collabStunUrl = peerStunUrl;
    prefs.collabTurnUrls = peerTurnUrl;
    prefs.collabTurnUser = peerTurnUser;
    prefs.collabRelayOnly = peerSettings.relayOnly;
    // Security rule: NEVER persist peerTurnCred / TURN password to disk!
    prefs.Save();
}

void Editor::PreserveLockedObjectsAndSyncDiff(const Scene& previous) {
    if (playing || !IsInCollabSession())
        return;

    // Never overwrite or delete objects currently locked by another peer.
    for (const GameObject& prevObj : previous.objects) {
        if (!IsObjectLockedByOther(prevObj.id))
            continue;
        if (GameObject* curObj = scene.Find(prevObj.id)) {
            *curObj = prevObj;
        } else {
            scene.Upsert(prevObj);
        }
    }

    // Delete objects removed locally (skipping any locked by another peer).
    for (const GameObject& prevObj : previous.objects) {
        if (!IsObjectLockedByOther(prevObj.id) && !scene.Find(prevObj.id)) {
            SendDeleteToCollab(prevObj.id);
        }
    }

    // Upsert added or modified unlocked objects in parent-before-child order.
    std::unordered_set<uint32_t> sent;
    std::vector<uint32_t> pending;
    for (const GameObject& curObj : scene.objects) {
        if (IsObjectLockedByOther(curObj.id))
            continue;
        const GameObject* prevObj = previous.Find(curObj.id);
        if (!prevObj || Scene::EncodeObjectJson(*prevObj) != Scene::EncodeObjectJson(curObj)) {
            pending.push_back(curObj.id);
        }
    }
    bool progressed = true;
    while (progressed && !pending.empty()) {
        progressed = false;
        for (auto it = pending.begin(); it != pending.end();) {
            const GameObject* obj = scene.Find(*it);
            if (!obj) {
                it = pending.erase(it);
                continue;
            }
            const bool parentPending =
                obj->parent != 0 && std::find(pending.begin(), pending.end(), obj->parent) != pending.end();
            if (!parentPending) {
                SendObjectToCollab(obj->id);
                sent.insert(obj->id);
                it = pending.erase(it);
                progressed = true;
            } else {
                ++it;
            }
        }
    }
    for (uint32_t remainingId : pending) {
        SendObjectToCollab(remainingId);
    }
}

void Editor::CollabPopUp() {
    using namespace ZealUI;
    const ThemePalette palette = BuildPalette();

    if (!ImGui::BeginPopup("CollabPopup")) {
        return;
    }

    const bool hosting = collabServer.IsRunning();
    const bool connected = collab.IsConnected();
    const bool connecting = collab.IsConnecting();
    const bool reconnecting = collab.IsReconnecting();
    const bool usingCode = peerBridge.IsActive();
    const bool inSession = hosting || connected || connecting || reconnecting || usingCode;
    const float panelW = 290.0f;

    // Header
    ImGui::PushFont(BoldFont());
    ImGui::TextUnformatted(TR("Scene Collab", "Colaboración de Escena"));
    ImGui::PopFont();

    // Live status line
    const std::string helperStatus = usingCode ? peerBridge.Status() : std::string();
    const bool readyGreen = usingCode ? (peerBridge.IsReady() && (hosting || connected)) : (hosting || connected);
    const bool warnState = (usingCode && !peerBridge.IsReady()) || connecting || reconnecting;
    const ImVec4 statusColor = readyGreen ? palette.playGreen : warnState ? palette.warnAmber : palette.textMuted;

    std::string statusText;
    if (reconnecting) {
        statusText = std::string(TR("Reconnecting (", "Reconectando (")) + std::to_string(collab.ReconnectAttempt()) +
                     "/" + std::to_string(collab.MaxReconnectAttempts()) + ")...";
    } else if (usingCode && hosting) {
        if (peerBridge.IsReady()) {
            statusText = std::string(TR("Session Code ready (", "Código listo (")) +
                         std::to_string(collabServer.ClientCount()) + " " +
                         TR(collabServer.ClientCount() == 1 ? "client)" : "clients)",
                            collabServer.ClientCount() == 1 ? "cliente)" : "clientes)");
        } else {
            statusText = TR("Opening PeerJS browser helper...", "Abriendo pestaña PeerJS...");
        }
    } else if (usingCode && !hosting) {
        if (helperStatus == "connected") {
            statusText = TR("Connected via Session Code", "Conectado por Código de sesión");
        } else {
            statusText = TR("Connecting via PeerJS...", "Conectando por PeerJS...");
        }
    } else if (hosting) {
        statusText = std::string(TR("Hosting on port ", "Anfitrión en puerto ")) + std::to_string(collabServer.Port()) +
                     " (" + std::to_string(collabServer.ClientCount()) + " " +
                     TR(collabServer.ClientCount() == 1 ? "client)" : "clients)",
                        collabServer.ClientCount() == 1 ? "cliente)" : "clientes)");
    } else if (connected) {
        statusText = std::string(TR("Connected: ", "Conectado: ")) + collab.EndpointLabel();
    } else if (connecting) {
        statusText = TR("Connecting...", "Conectando...");
    } else {
        statusText = TR("Offline — choose IP / VPN or Session Code", "Desconectado — elige IP / VPN o Código");
    }
    ImGui::TextColored(statusColor, "%s", statusText.c_str());

    ImGui::Separator();
    ImGui::Spacing();

    if (inSession) {
        if (usingCode) {
            if (hosting) {
                const std::string codeStr = peerBridge.Code();
                ImGui::TextDisabled("%s", TR("Session Code (share with teammates):", "Código de sesión (compártelo):"));
                ImGui::PushFont(BoldFont());
                ImGui::TextColored(palette.playGreen, "%s", codeStr.c_str());
                ImGui::PopFont();
                if (RebelUI::Button(TR("Copy Session Code", "Copiar código de sesión"), {panelW, 28.0f},
                                    RebelUI::Kind::Primary)) {
                    ImGui::SetClipboardText(codeStr.c_str());
                    Log("Session code copied to clipboard.");
                }
                ImGui::Spacing();
            }

            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + panelW);
            ImGui::TextDisabled("%s", TR("Keep the browser helper tab open while collaborating.",
                                         "Mantén abierta la pestaña auxiliar del navegador durante la sesión."));
            const std::string helperErr = peerBridge.LastError();
            if (!helperErr.empty()) {
                ImGui::TextColored(palette.warnAmber, "%s", helperErr.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::Spacing();

            if (RebelUI::Button(TR("Reopen Browser Helper", "Reabrir pestaña auxiliar"), {panelW, 26.0f},
                                RebelUI::Kind::Utility)) {
                OpenUrlInBrowser(peerBridge.Url());
            }
            ImGui::Spacing();
        } else if (hosting) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + panelW);
            ImGui::TextDisabled("%s", TR("Share your IP (127.0.0.1 / LAN / Tailscale) and port.",
                                         "Comparte tu IP (127.0.0.1 / LAN / Tailscale) y puerto."));
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
        }

        // Participants List (Feature #1) + Go-to-camera jump
        const std::vector<CollabPeerInfo> peers = CollabPeers();
        const uint32_t localId = CollabLocalPeerId();
        const auto& presences = CollabPresences();
        if (!peers.empty()) {
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::PushFont(BoldFont());
            ImGui::Text("%s (%zu)", TR("Participants", "Participantes"), peers.size());
            ImGui::PopFont();
            ImGui::Spacing();

            for (const CollabPeerInfo& peer : peers) {
                ImGui::PushID(static_cast<int>(peer.id));
                const ImVec2 rowPos = ImGui::GetCursorScreenPos();
                const ImU32 dotU32 =
                    IM_COL32(static_cast<int>(peer.color.x * 255.0f), static_cast<int>(peer.color.y * 255.0f),
                             static_cast<int>(peer.color.z * 255.0f), 255);
                ImGui::GetWindowDrawList()->AddCircleFilled({rowPos.x + 6.0f, rowPos.y + 11.0f}, 4.5f, dotU32, 12);
                ImGui::Dummy({14.0f, 22.0f});
                ImGui::SameLine(0.0f, 4.0f);

                std::string label = peer.name;
                if (peer.isHost)
                    label += " (Host)";
                if (peer.id == localId)
                    label += TR(" (You)", " (Tú)");
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(label.c_str());

                if (peer.id != localId) {
                    const auto presIt = presences.find(peer.id);
                    if (presIt != presences.end()) {
                        const char* goLabel = TR("Go to", "Ir");
                        const float goW = ImGui::CalcTextSize(goLabel).x + 16.0f;
                        ImGui::SameLine();
                        const float jumpX =
                            ImGui::GetCursorPosX() + std::max(4.0f, ImGui::GetContentRegionAvail().x - goW);
                        ImGui::SetCursorPosX(jumpX);
                        if (RebelUI::Button(goLabel, {goW, 22.0f}, RebelUI::Kind::Utility)) {
                            camera.position = presIt->second.camPos;
                            camera.LookAt(presIt->second.camPos + presIt->second.camForward * 5.0f);
                        }
                    }
                }
                ImGui::PopID();
            }

            // Presence view toggles (synced with persistent EditorPreferences)
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            {
                auto& prefs = ZealUI::Preferences();
                bool prefsDirty = false;
                if (ImGui::Checkbox(TR("Cameras", "Cámaras"), &prefs.collabShowCameras)) {
                    showCollabCameras = prefs.collabShowCameras;
                    prefsDirty = true;
                }
                ImGui::SameLine(0.0f, 10.0f);
                if (ImGui::Checkbox(TR("Pointers", "Punteros"), &prefs.collabShowPointers)) {
                    showCollabPointers = prefs.collabShowPointers;
                    prefsDirty = true;
                }
                if (ImGui::Checkbox(TR("Names", "Nombres"), &prefs.collabShowNames)) {
                    showCollabNames = prefs.collabShowNames;
                    prefsDirty = true;
                }
                ImGui::SameLine(0.0f, 10.0f);
                if (ImGui::Checkbox(TR("Colors", "Colores"), &prefs.collabUsePeerColors)) {
                    prefsDirty = true;
                }
                if (prefsDirty) {
                    prefs.Save();
                }
            }
            ImGui::Spacing();

            // Active Locks (Object locks + CSG group locks)
            const auto& objLocks = CollabLocks();
            const std::unordered_map<uint32_t, uint32_t> csgLocks =
                hosting ? collabServer.CsgGroupLocks() : collab.CsgGroupLocks();
            const std::size_t totalLocks = objLocks.size() + csgLocks.size();
            const std::string locksHeader =
                std::string(TR("Active Locks", "Bloqueos activos")) + " (" + std::to_string(totalLocks) + ")###CollabActiveLocks";
            if (ImGui::CollapsingHeader(locksHeader.c_str())) {
                if (totalLocks == 0) {
                    ImGui::TextDisabled("%s", TR("No active locks.", "Sin bloqueos activos."));
                } else {
                    const bool usePeerColors = ZealUI::Preferences().collabUsePeerColors;
                    auto findPeerInfo = [&](uint32_t ownerId) -> CollabPeerInfo {
                        for (const CollabPeerInfo& p : peers) {
                            if (p.id == ownerId)
                                return p;
                        }
                        return CollabPeerInfo{ownerId, "Peer #" + std::to_string(ownerId), CollabPeerColorForId(ownerId), ownerId == 1};
                    };
                    auto drawLockRow = [&](const std::string& targetName, uint32_t ownerId) {
                        const CollabPeerInfo owner = findPeerInfo(ownerId);
                        const glm::vec3 rgb = usePeerColors
                                                  ? owner.color
                                                  : glm::vec3(205.0f / 255.0f, 212.0f / 255.0f, 224.0f / 255.0f);
                        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
                        const ImU32 dotCol = IM_COL32(static_cast<int>(rgb.x * 255.0f),
                                                      static_cast<int>(rgb.y * 255.0f),
                                                      static_cast<int>(rgb.z * 255.0f), 255);
                        ImGui::GetWindowDrawList()->AddCircleFilled({rowPos.x + 6.0f, rowPos.y + 9.0f}, 4.0f, dotCol, 12);
                        ImGui::Dummy({14.0f, 18.0f});
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::Text("%s — %s", targetName.c_str(), owner.name.c_str());
                    };
                    for (const auto& [objId, ownerId] : objLocks) {
                        const GameObject* obj = scene.Find(objId);
                        const std::string name = obj ? obj->name : ("#" + std::to_string(objId));
                        drawLockRow(name, ownerId);
                    }
                    for (const auto& [groupId, ownerId] : csgLocks) {
                        const GameObject* obj = scene.Find(groupId);
                        const std::string name = std::string("[CSG] ") + (obj ? obj->name : ("#" + std::to_string(groupId)));
                        drawLockRow(name, ownerId);
                    }
                }
            }

            // Asset Validator Warnings
            const bool hasWarnings = !collabAssetWarnings.empty();
            const std::string warnHeader =
                std::string(TR("Asset Warnings", "Avisos de Assets")) + " (" +
                std::to_string(collabAssetWarnings.size()) + ")###CollabAssetWarnings";
            if (hasWarnings) {
                ImGui::PushStyleColor(ImGuiCol_Text, palette.warnAmber);
            }
            const bool warnOpen = ImGui::CollapsingHeader(warnHeader.c_str());
            if (hasWarnings) {
                ImGui::PopStyleColor();
            }
            if (warnOpen) {
                if (RebelUI::Button(TR("Re-check", "Re-verificar"), {panelW, 24.0f}, RebelUI::Kind::Utility)) {
                    RefreshCollabAssetWarnings();
                }
                ImGui::Spacing();
                if (collabAssetWarnings.empty()) {
                    ImGui::TextDisabled("%s", TR("All scene assets found on disk.",
                                                 "Todos los assets de la escena existen en disco."));
                } else {
                    const float listH = std::min(140.0f, static_cast<float>(collabAssetWarnings.size()) * 36.0f + 8.0f);
                    if (ImGui::BeginChild("##CollabAssetWarnList", {panelW, listH}, ImGuiChildFlags_Borders)) {
                        for (const CollabAssetWarning& w : collabAssetWarnings) {
                            ImGui::TextColored(palette.warnAmber, "%s (%s)", w.objectName.c_str(), w.kind.c_str());
                            ImGui::TextDisabled("  %s", w.assetKey.c_str());
                        }
                    }
                    ImGui::EndChild();
                }
            }
            ImGui::Spacing();
        }

        if (hosting) {
            ImGui::TextDisabled("Rev #%llu", static_cast<unsigned long long>(collabServer.SceneRevision()));
            if (RebelUI::Button(TR("Sync Scene to All", "Sincronizar escena"), {panelW, 28.0f},
                                RebelUI::Kind::Secondary)) {
                SendSceneSnapshotToCollab();
                Log("Collab Host pushed full scene snapshot to clients.");
            }
            ImGui::Spacing();
        } else if (connected) {
            ImGui::TextDisabled("Rev #%llu  |  Ping %.0f ms",
                                static_cast<unsigned long long>(collab.SceneRevision()),
                                collab.LastRttMs());
            if (RebelUI::Button(TR("Resync from Host", "Resincronizar del Host"), {panelW, 28.0f},
                                RebelUI::Kind::Secondary)) {
                collab.RequestSnapshot();
                Log("Collab: requested full scene resync from Host.");
            }
            ImGui::Spacing();
        }

        const char* stopLabel = hosting                        ? TR("Stop Session", "Detener sesión")
                                : (connecting || reconnecting) ? TR("Cancel", "Cancelar")
                                                               : TR("Disconnect", "Desconectar");
        if (RebelUI::Button(stopLabel, {panelW, 28.0f}, RebelUI::Kind::Destructive)) {
            StopCollabSession();
        }
    } else {
        // Your Name input (Feature #1)
        ImGui::SetNextItemWidth(175.0f);
        ImGui::InputText(TR("Your Name", "Tu nombre"), collabUserName, sizeof(collabUserName));
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            SaveCollabPreferences();
        }
        ImGui::Spacing();

        // Mode switcher: IP / VPN  |  Session Code (PeerJS)
        const float halfW = (panelW - 6.0f) * 0.5f;
        if (RebelUI::Button("IP / VPN", {halfW, 26.0f}, RebelUI::Kind::Toggle, collabMode == 0)) {
            collabMode = 0;
            collabError.clear();
            SaveCollabPreferences();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Session Code", "Código sesión"), {halfW, 26.0f}, RebelUI::Kind::Toggle,
                            collabMode == 1)) {
            collabMode = 1;
            collabError.clear();
            SaveCollabPreferences();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (collabMode == 0) {
            // IP / VPN Direct TCP Mode
            ImGui::SetNextItemWidth(170.0f);
            if (ImGui::InputInt(TR("Port", "Puerto"), &collabPort, 1, 100)) {
                collabPort = std::clamp(collabPort, 1, ZealConstants::Collaboration::MaxPort);
                SaveCollabPreferences();
            }

            ImGui::Spacing();
            ImGui::PushFont(BoldFont());
            ImGui::TextUnformatted(TR("Host", "Anfitrión (Host)"));
            ImGui::PopFont();
            ImGui::TextDisabled("%s",
                                TR("Others connect to your open scene.", "Los demás se conectan a tu escena abierta."));
            if (RebelUI::Button(TR("Start Host", "Iniciar Host"), {panelW, 28.0f}, RebelUI::Kind::Primary)) {
                SaveCollabPreferences();
                HostCollab(static_cast<std::uint16_t>(collabPort));
                RefreshCollabAssetWarnings();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushFont(BoldFont());
            ImGui::TextUnformatted(TR("Client", "Cliente"));
            ImGui::PopFont();
            ImGui::SetNextItemWidth(170.0f);
            ImGui::InputText(TR("Host Address", "IP del Host"), collabHost, sizeof(collabHost));
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                SaveCollabPreferences();
            }
            if (RebelUI::Button(TR("Join", "Entrar"), {panelW, 28.0f}, RebelUI::Kind::Secondary)) {
                SaveCollabPreferences();
                ConnectCollab(collabHost, static_cast<std::uint16_t>(collabPort));
            }
        } else {
            // Session Code (PeerJS WebRTC Bridge) Mode
            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + panelW);
            ImGui::TextDisabled("%s", TR("Connect across different networks without VPN or port forwarding. A local "
                                         "browser helper opens automatically.",
                                         "Conecta desde redes distintas sin VPN ni abrir puertos. Se abrirá una "
                                         "pestaña auxiliar automáticamente."));
            ImGui::PopTextWrapPos();
            ImGui::Spacing();

            ImGui::PushFont(BoldFont());
            ImGui::TextUnformatted(TR("Host", "Anfitrión (Host)"));
            ImGui::PopFont();
            if (RebelUI::Button(TR("Create Session Code", "Crear código de sesión"), {panelW, 28.0f},
                                RebelUI::Kind::Primary)) {
                SaveCollabPreferences();
                HostCollabByCode();
                RefreshCollabAssetWarnings();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushFont(BoldFont());
            ImGui::TextUnformatted(TR("Join with Code", "Entrar con código"));
            ImGui::PopFont();
            ImGui::SetNextItemWidth(panelW);
            ImGui::InputTextWithHint("##JoinCodeInput", "XXXX-XXXX-XXXX-XXXX", collabJoinCode, sizeof(collabJoinCode));
            if (RebelUI::Button(TR("Join with Code", "Entrar con código"), {panelW, 28.0f}, RebelUI::Kind::Secondary)) {
                SaveCollabPreferences();
                JoinCollabByCode(collabJoinCode);
            }

            ImGui::Spacing();
            if (ImGui::TreeNode(TR("Advanced (Signaling / TURN)", "Avanzado (Signaling / TURN)"))) {
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("Signaling", "Servidor"), peerSignalHost, sizeof(peerSignalHost));
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    SaveCollabPreferences();
                }
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::InputInt(TR("Sig. Port", "Puerto"), &peerSettings.signalingPort)) {
                    peerSettings.signalingPort = std::clamp(peerSettings.signalingPort, 1, ZealConstants::Collaboration::MaxPort);
                    SaveCollabPreferences();
                }
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("Path", "Ruta"), peerSignalPath, sizeof(peerSignalPath));
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    SaveCollabPreferences();
                }
                if (ImGui::Checkbox("TLS", &peerSettings.secure)) {
                    SaveCollabPreferences();
                }
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText("STUN", peerStunUrl, sizeof(peerStunUrl));
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    SaveCollabPreferences();
                }
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText("TURN URL", peerTurnUrl, sizeof(peerTurnUrl));
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    SaveCollabPreferences();
                }
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("TURN User", "Usuario"), peerTurnUser, sizeof(peerTurnUser));
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    SaveCollabPreferences();
                }
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("TURN Pass", "Clave"), peerTurnCred, sizeof(peerTurnCred),
                                 ImGuiInputTextFlags_Password);
                if (ImGui::Checkbox(TR("Relay only", "Solo relay"), &peerSettings.relayOnly)) {
                    SaveCollabPreferences();
                }
                ImGui::TreePop();
            }
        }

        if (!collabError.empty()) {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + panelW);
            ImGui::TextColored(palette.warnAmber, "%s", collabError.c_str());
            ImGui::PopTextWrapPos();
        }
    }

    ImGui::EndPopup();
}

Editor::~Editor() {
    if (playing) {
        StopPlay();
    }
    NavMesh::Unbind();
    GameUI::Unbind();
    Loc::Unbind();
    PlatformServices::Unbind();
    playPlatformServices.Shutdown();
    SaveSystem::Unbind();
    Audio::Unbind();
    Animator::Unbind();
    Destruction::Unbind();
    destructionWorld.Clear(&assets);
    Cloth::Unbind();
    clothWorld.Clear(&assets);
    CameraRig::Unbind();
    cameraRigWorld.Clear();
    audioEngine.Shutdown();
    Debug::SetLogHandler(nullptr, nullptr);
    StopCollabSession();
    ClearThumbnails();
    CancelPlayerBuild();
    if (scriptBuild.valid()) {
        try {
            const auto file = scriptBuild.get();
            std::filesystem::remove_all(file.parent_path());
        } catch (const std::exception&) {
        }
    }
}

void Editor::ClearThumbnails() {
    for (auto& [key, entry] : thumbnails) {
        if (entry.owned && entry.texture) {
            glDeleteTextures(1, &entry.texture);
        }
    }
    thumbnails.clear();
    sceneThumbCaptured = false;
}

void Editor::CaptureActiveSceneThumbnail() {
    if (scenePath.empty())
        return;
    std::error_code ec;
    const auto rel = std::filesystem::relative(scenePath, assets.Root(), ec);
    if (ec || rel.empty())
        return;
    const std::string key = rel.generic_string();
    const GLuint tex = renderer.CaptureViewportThumbnail(160, 100);
    if (!tex)
        return;
    auto it = thumbnails.find(key);
    if (it != thumbnails.end() && it->second.owned && it->second.texture) {
        glDeleteTextures(1, &it->second.texture);
    }
    thumbnails[key] = ThumbnailEntry{tex, true, true, 1.6f};
    sceneThumbCaptured = true;
}

const Editor::ThumbnailEntry* Editor::GetThumbnail(const AssetEntry& entry, int& budget) {
    auto it = thumbnails.find(entry.key);
    if (it != thumbnails.end()) {
        return it->second.texture ? &it->second : nullptr;
    }
    if (budget <= 0)
        return nullptr;

    if (entry.kind == AssetKind::Texture) {
        --budget;
        const GLuint tex = assets.GetTexture(entry.key, false);
        float aspect = 1.0f;
        if (tex) {
            GLint w = 0, h = 0;
            glBindTexture(GL_TEXTURE_2D, tex);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
            glBindTexture(GL_TEXTURE_2D, 0);
            if (w > 0 && h > 0)
                aspect = static_cast<float>(w) / static_cast<float>(h);
        }
        auto [ins, _] = thumbnails.emplace(entry.key, ThumbnailEntry{tex, false, false, aspect});
        return ins->second.texture ? &ins->second : nullptr;
    }

    if (entry.kind == AssetKind::Mesh) {
        --budget;
        const GLuint tex = renderer.RenderMeshThumbnail(entry.key, "", {1.0f, 1.0f, 1.0f, 1.0f}, assets, 160);
        auto [ins, _] = thumbnails.emplace(entry.key, ThumbnailEntry{tex, true, true, 1.0f});
        return ins->second.texture ? &ins->second : nullptr;
    }

    if (entry.kind == AssetKind::Prefab) {
        --budget;
        GLuint tex = 0;
        try {
            const GameObject prefab = Scene::LoadPrefab(assets.Path(entry.key));
            const std::string meshKey = prefab.mesh.empty() ? "builtin:cube" : prefab.mesh;
            tex = renderer.RenderMeshThumbnail(meshKey, prefab.texture, prefab.color, assets, 160);
        } catch (const std::exception&) {
            tex = 0;
        }
        auto [ins, _] = thumbnails.emplace(entry.key, ThumbnailEntry{tex, true, true, 1.0f});
        return ins->second.texture ? &ins->second : nullptr;
    }

    return nullptr;
}

void Editor::PreferencesWindow() {
    if (!showPreferences)
        return;
    using namespace ZealUI;
    auto& prefs = Preferences();
    const auto pal = BuildPalette();

    ImGui::SetNextWindowSize({440.0f, 385.0f}, ImGuiCond_FirstUseEver);
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f},
                            ImGuiCond_Appearing, {0.5f, 0.5f});

    const std::string title = std::string(TR("Preferences", "Preferencias")) + "###Preferences";
    if (!ImGui::Begin(title.c_str(), &showPreferences, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }

    bool changed = false;

    // Language Section
    ImGui::PushFont(BoldFont());
    ImGui::TextUnformatted(TR("Language", "Idioma"));
    ImGui::PopFont();
    ImGui::TextDisabled("%s",
                        TR("Switch interface language immediately.", "Cambia el idioma de la interfaz al instante."));
    ImGui::Spacing();
    const float langW = (ImGui::GetContentRegionAvail().x - 8.0f) * 0.5f;
    if (RebelUI::Button("English", {langW, 30.0f}, RebelUI::Kind::Toggle, prefs.language == EditorLanguage::English)) {
        prefs.language = EditorLanguage::English;
        changed = true;
    }
    ImGui::SameLine();
    if (RebelUI::Button("Español", {langW, 30.0f}, RebelUI::Kind::Toggle, prefs.language == EditorLanguage::Spanish)) {
        prefs.language = EditorLanguage::Spanish;
        changed = true;
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Theme & Accent Color Section
    ImGui::PushFont(BoldFont());
    ImGui::TextUnformatted(TR("Appearance & Accent Color", "Apariencia y Color de Acento"));
    ImGui::PopFont();
    ImGui::TextDisabled("%s", TR("Keep Zeal's signature crimson or customize your own palette.",
                                 "Conserva el carmesí de Zeal o personaliza tu propia paleta."));
    ImGui::Spacing();

    const ThemePreset presets[6] = {ThemePreset::Crimson, ThemePreset::Cobalt, ThemePreset::Emerald,
                                    ThemePreset::Amber,   ThemePreset::Violet, ThemePreset::Slate};
    const float pillW = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
    for (int i = 0; i < 6; ++i) {
        if (i % 3 != 0)
            ImGui::SameLine();
        const ThemePreset pr = presets[i];
        const bool active = (prefs.themePreset == pr);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (RebelUI::Button(PresetName(pr), {pillW, 28.0f}, RebelUI::Kind::Toggle, active)) {
            prefs.ApplyPreset(pr);
            changed = true;
        }
        // Color swatch dot on the left of each preset pill
        const ImVec4 dot = EditorPreferences::PresetAccent(pr);
        ImGui::GetWindowDrawList()->AddCircleFilled({p.x + 12.0f, p.y + 14.0f}, 5.0f, ImGui::GetColorU32(dot), 16);
        ImGui::PopID();
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##PrefProps", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 145.0f);
        ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);

        RebelUI::PropertyLabel(TR("Custom Accent", "Acento personalizado"));
        float col[3] = {prefs.accent.x, prefs.accent.y, prefs.accent.z};
        if (ImGui::ColorEdit3("##CustomAccent", col, ImGuiColorEditFlags_NoInputs)) {
            prefs.accent = {col[0], col[1], col[2], 1.0f};
            prefs.themePreset = ThemePreset::Custom;
            changed = true;
        }
        ImGui::SameLine();
        ImGui::TextColored(pal.textMuted, "#%02X%02X%02X", static_cast<int>(prefs.accent.x * 255.0f),
                           static_cast<int>(prefs.accent.y * 255.0f), static_cast<int>(prefs.accent.z * 255.0f));

        RebelUI::PropertyLabel(TR("Surface Brightness", "Brillo de paneles"));
        if (ImGui::SliderFloat("##SurfaceLift", &prefs.surfaceLift, ZealConstants::Editor::Preferences::MinSurfaceLift, ZealConstants::Editor::Preferences::MaxSurfaceLift, "%.3f")) {
            changed = true;
        }

        RebelUI::PropertyLabel(TR("Corner Rounding", "Redondeo"));
        if (ImGui::SliderFloat("##Rounding", &prefs.rounding, ZealConstants::Editor::Preferences::MinRounding, ZealConstants::Editor::Preferences::MaxRounding, "%.0f px")) {
            changed = true;
        }

        RebelUI::PropertyLabel(TR("Play Mode Tint", "Tinte en Play"));
        if (RebelUI::ToggleSwitch("##PlayTintOn", &prefs.playModeTintEnabled)) {
            changed = true;
        }
        if (prefs.playModeTintEnabled) {
            ImGui::SameLine(0.0f, 8.0f);
            float pt[3] = {prefs.playModeTint.x, prefs.playModeTint.y, prefs.playModeTint.z};
            if (ImGui::ColorEdit3("##PlayTintCol", pt, ImGuiColorEditFlags_NoInputs)) {
                prefs.playModeTint = {pt[0], pt[1], pt[2], 1.0f};
                changed = true;
            }
        }

        RebelUI::PropertyLabel(TR("Autosave Backup", "Autoguardado"));
        if (RebelUI::ToggleSwitch("##AutosaveOn", &prefs.autosaveEnabled)) {
            changed = true;
        }
        if (prefs.autosaveEnabled) {
            RebelUI::PropertyLabel(TR("Interval (min)", "Intervalo (min)"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderInt("##AutosaveMin", &prefs.autosaveIntervalMinutes, ZealConstants::Editor::Preferences::MinAutosaveMin, ZealConstants::Editor::Preferences::MaxAutosaveMin)) {
                changed = true;
            }
        }
        ImGui::EndTable();
    }

    if (ImGui::CollapsingHeader(TR("Keyboard Shortcuts", "Atajos de teclado"))) {
        if (ImGui::BeginTable("##ShortcutTable", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg, {0.0f, 130.0f})) {
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Keys", ImGuiTableColumnFlags_WidthFixed, 110.0f);
            const bool es = prefs.language == EditorLanguage::Spanish;
            for (const EditorAction& act : actions.All()) {
                if (act.shortcut.empty()) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted((es && !act.labelEs.empty()) ? act.labelEs.c_str() : act.labelEn.c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(pal.accentHover, "%s", act.shortcut.c_str());
            }
            ImGui::EndTable();
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (RebelUI::Button(TR("Reset Defaults", "Restaurar valores"), {150.0f, 28.0f}, RebelUI::Kind::Utility)) {
        prefs.ApplyPreset(ThemePreset::Crimson);
        prefs.surfaceLift = 0.0f;
        prefs.rounding = 5.0f;
        changed = true;
    }
    ImGui::SameLine();
    const float rightOffset = std::max(0.0f, ImGui::GetContentRegionAvail().x - 90.0f);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + rightOffset);
    if (RebelUI::Button(TR("Close", "Cerrar"), {90.0f, 28.0f}, RebelUI::Kind::Primary)) {
        showPreferences = false;
    }

    if (changed) {
        ApplyEditorTheme();
        prefs.Save();
    }
    ImGui::End();
}

void Editor::PrepareResources() {
    if (!preloadNeeded)
        return;
    std::vector<std::string> meshes, textures;
    for (const auto& object : scene.objects) {
        if (!object.mesh.empty())
            meshes.push_back(object.mesh);
        if (object.meshVisible && !object.mesh.empty())
            textures.push_back(object.texture);
    }
    assets.Preload(meshes, textures, true);
    preloadNeeded = false;
}

void Editor::CancelPlayerBuild() {
    if (physicsProgress)
        physicsProgress->cancel = true;
    if (pendingPlayer.valid()) {
        try {
            pendingPlayer.get();
        } catch (...) {
        }
    }
    physicsProgress.reset();
}

void Editor::CancelLoading() {
    if (pendingPlayer.valid())
        StopPlay();
    else {
        assets.CancelLoading();
        preloadNeeded = false;
        loadCancelled = true;
    }
}

bool Editor::LoadingFrame() {
    PrepareResources();
    assets.PumpLoading();
    if (pendingPlayer.valid() && pendingPlayer.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            playerController = pendingPlayer.get();
            physicsProgress.reset();
            FinishPlayer();
        } catch (const std::exception& e) {
            Log(e.what());
            StopPlay();
        }
    }
    if (!IsLoading())
        return false;
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("##SceneLoading", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings);
    const bool physics = pendingPlayer.valid();
    ImGui::SetCursorPos({40, 65});
    ImGui::TextUnformatted(sceneName);
    ImGui::SetCursorPosX(40);
    ImGui::TextUnformatted(loadCancelled ? "Loading cancelled"
                           : physics     ? "Preparing collisions..."
                                         : "Loading models and textures...");
    float progress = assets.LoadingProgress();
    if (physics) {
        const auto total = physicsProgress->total.load();
        progress = total ? float(physicsProgress->completed.load()) / float(total) : 0.f;
    }
    ImGui::SetCursorPosX(40);
    ImGui::ProgressBar(progress, {std::max(200.f, viewport->WorkSize.x - 80), 18});
    ImGui::SetCursorPosX(40);
    ImGui::TextWrapped("%s", physics ? "Building player collisions." : assets.LoadingAsset().c_str());
    ImGui::SetCursorPosX(40);
    ImGui::TextDisabled("You can move or minimize this window while loading.");
    ImGui::SetCursorPosX(40);
    if (loadCancelled) {
        if (RebelUI::Button("Retry"))
            RetryLoading();
    } else if (RebelUI::Button("Cancel"))
        CancelLoading();
    ImGui::End();
    return true;
}

void Editor::Demo() {
    scene = Scene{};
    selection.Clear();
    auto cube = [&](const char* name, glm::vec3 p, glm::vec3 scale, glm::vec4 color) {
        GameObject o;
        o.name = name;
        o.transform.position = p;
        o.transform.scale = scale;
        o.color = color;
        return scene.Add(std::move(o));
    };
    cube("Ground", {0, -.12f, 0}, {18, .2f, 18}, {.26f, .31f, .36f, 1});
    cube("North Wall", {0, 1.5f, -6}, {12, 3, .35f}, {.38f, .48f, .53f, 1});
    cube("West Wall", {-6, 1.5f, 0}, {.35f, 3, 12}, {.38f, .48f, .53f, 1});
    cube("Platform", {2, .25f, -3}, {4, .5f, 3}, {.34f, .40f, .46f, 1});
    const uint32_t orangeBoxId = cube("Orange Box", {2.4f, .75f, 1.8f}, {1.5f, 1.5f, 1.5f}, {.92f, .42f, .13f, 1});
    cube("Blue Box", {-2, .6f, 2}, {1.2f, 1.2f, 1.2f}, {.14f, .50f, .67f, 1});
    cube("Stacked Box", {-2, 1.65f, 2}, {.9f, .9f, .9f}, {.26f, .69f, .72f, 1});
    for (const auto& e : assets.Entries()) {
        if (e.kind != AssetKind::Mesh || e.key == "builtin:cube")
            continue;
        const auto label = std::filesystem::path(e.key).stem().string();
        if (Contains(label, "troll"))
            AddMesh(e.key, {0, 0, -1.5f});
        else if (Contains(label, "rock"))
            AddMesh(e.key, {-3.8f, 0, -2.f});
    }
    pendingSnapshot.reset();
    history.Clear();
    dirty = false;
    selection.SelectSingle(orangeBoxId);
}

void Editor::CommitPendingSnapshot() {
    if (!pendingSnapshot.has_value()) {
        return;
    }
    PendingSnapshot pending = std::move(*pendingSnapshot);
    pendingSnapshot.reset();
    std::unique_ptr<SceneDiffCommand> diffCmd = SceneDiffCommand::CreateFromDiff(
        std::move(pending.label), pending.beforeScene, scene, std::move(pending.beforeSelection), ActiveSelection());
    if (diffCmd) {
        history.PushExecuted(std::move(diffCmd));
        history.BreakMergeChain();
        dirty = true;
    }
}

void Editor::Remember(const std::string& label) {
    CommitPendingSnapshot();
    PendingSnapshot pending;
    pending.beforeScene = scene;
    pending.beforeSelection = ActiveSelection();
    pending.label = label.empty() ? std::string("Edit Scene") : label;
    pendingSnapshot = std::move(pending);
}

void Editor::ExecuteCommand(std::unique_ptr<IEditCommand> command) {
    if (!command) {
        return;
    }
    CommitPendingSnapshot();
    history.Execute(std::move(command), scene);
    dirty = true;
}

void Editor::PushExecutedCommand(std::unique_ptr<IEditCommand> command) {
    if (!command) {
        return;
    }
    CommitPendingSnapshot();
    history.PushExecuted(std::move(command));
    dirty = true;
}

void Editor::Undo() {
    CommitPendingSnapshot();
    if (!history.CanUndo()) {
        return;
    }

    if (TryUndoCsgCommand()) return;

    const Scene previous = scene;
    std::vector<uint32_t> restoredSelection;
    bool hasSelection = false;
    if (!history.Undo(scene, &restoredSelection, &hasSelection)) {
        return;
    }
    if (hasSelection) {
        selection.SetSelection(restoredSelection);
    } else {
        selection.PruneInvalid(scene);
    }
    for (const GameObject& obj : scene.objects) {
        if (!obj.csgGroup.has_value())
            continue;
        const GameObject* prevObj = previous.Find(obj.id);
        if (!prevObj || !prevObj->csgGroup.has_value() || *prevObj->csgGroup != *obj.csgGroup ||
            csgBuilds.find(obj.id) == csgBuilds.end()) {
            RebuildCsgGroup(obj.id);
        }
    }
    for (auto it = csgBuilds.begin(); it != csgBuilds.end();) {
        const GameObject* cur = scene.Find(it->first);
        if (!cur || !cur->csgGroup.has_value()) {
            it = csgBuilds.erase(it);
        } else {
            ++it;
        }
    }
    dirty = true;
    preloadNeeded = interactiveLoading;
    loadCancelled = false;
    scene.SetIdNamespace(IsInCollabSession() ? CollabLocalPeerId() : 0u);
    PreserveLockedObjectsAndSyncDiff(previous);
}

void Editor::Redo() {
    CommitPendingSnapshot();
    if (!history.CanRedo()) {
        return;
    }

    if (TryRedoCsgCommand()) return;

    const Scene previous = scene;
    std::vector<uint32_t> restoredSelection;
    bool hasSelection = false;
    if (!history.Redo(scene, &restoredSelection, &hasSelection)) {
        return;
    }
    if (hasSelection) {
        selection.SetSelection(restoredSelection);
    } else {
        selection.PruneInvalid(scene);
    }
    for (const GameObject& obj : scene.objects) {
        if (!obj.csgGroup.has_value())
            continue;
        const GameObject* prevObj = previous.Find(obj.id);
        if (!prevObj || !prevObj->csgGroup.has_value() || *prevObj->csgGroup != *obj.csgGroup ||
            csgBuilds.find(obj.id) == csgBuilds.end()) {
            RebuildCsgGroup(obj.id);
        }
    }
    for (auto it = csgBuilds.begin(); it != csgBuilds.end();) {
        const GameObject* cur = scene.Find(it->first);
        if (!cur || !cur->csgGroup.has_value()) {
            it = csgBuilds.erase(it);
        } else {
            ++it;
        }
    }
    dirty = true;
    preloadNeeded = interactiveLoading;
    loadCancelled = false;
    scene.SetIdNamespace(IsInCollabSession() ? CollabLocalPeerId() : 0u);
    PreserveLockedObjectsAndSyncDiff(previous);
}

uint32_t Editor::AddMesh(const std::string& key, const glm::vec3& point, uint32_t parentId) {
    std::string ext = std::filesystem::path(key).extension().string();
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    auto extractEmbeddedMaterials = [&](GameObject& target) {
        try {
            const std::filesystem::path gltfFullPath = assets.Path(key);
            const std::filesystem::path outMatDir =
                assets.Root() / "Assets" / "Materials" / gltfFullPath.stem();
            const std::vector<std::string> extracted =
                ExtractGltfMaterials(gltfFullPath, outMatDir, assets.Root(), false);
            if (!extracted.empty()) {
                assets.Scan();
                target.materials.resize(extracted.size());
                for (std::size_t slot = 0; slot < extracted.size(); ++slot) {
                    const std::string guid = assets.GuidFor(extracted[slot]);
                    target.materials[slot] = guid.empty() ? extracted[slot] : guid;
                }
            }
        } catch (const std::exception& e) {
            Log(std::string("glTF material extraction skipped: ") + e.what());
        }
    };

    if (ext == ".glb" || ext == ".gltf") {
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(key);
        const bool isSkinned = asset && (!asset->skeleton.bones.empty() || !asset->clips.empty());
        if (isSkinned) {
            GameObject o;
            o.parent = (parentId != 0 && scene.Find(parentId) != nullptr) ? parentId : 0u;
            o.mesh.clear();
            o.name = std::filesystem::path(key).stem().string();
            o.skinnedMesh = SkinnedMeshRendererComponent{};
            o.skinnedMesh->modelAsset = key;
            o.skinnedMesh->texture = assets.MatchingTexture(key);
            extractEmbeddedMaterials(o);
            o.animator = AnimatorComponent{};
            if (!asset->clips.empty()) {
                o.animator->clipName = asset->clips.front().name;
                o.animator->loop = true;
                o.animator->playing = true;
            }
            o.transform.scale = glm::vec3(1.0f);
            const glm::vec3 center = (asset->boundsMin + asset->boundsMax) * 0.5f;
            o.transform.position = point - glm::vec3(center.x, asset->boundsMin.y, center.z);
            const std::vector<uint32_t> beforeSel = ActiveSelection();
            const uint32_t newId = scene.Add(std::move(o));
            selection.SelectSingle(newId);
            PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
                "Add " + scene.Find(newId)->name, scene, {newId}, {}, beforeSel, ActiveSelection()));
            SendObjectToCollab(newId);
            return newId;
        }
    }

    const Model& model = assets.GetModel(key);
    GameObject o;
    o.parent = (parentId != 0 && scene.Find(parentId) != nullptr) ? parentId : 0u;
    o.mesh = key;
    o.collider = ColliderComponent{};
    if (key == "builtin:cube") {
        o.name = "Cube";
        o.collider->type = ColliderType::Box;
    } else if (key == "builtin:plane") {
        o.name = "Plane";
        o.collider->type = ColliderType::Box;
    } else if (key == "builtin:sphere") {
        o.name = "Sphere";
        o.collider->type = ColliderType::Sphere;
    } else if (key == "builtin:cylinder") {
        o.name = "Cylinder";
        o.collider->type = ColliderType::ConvexHull;
    } else if (key == "builtin:capsule") {
        o.name = "Capsule";
        o.collider->type = ColliderType::Capsule;
    } else if (key == "builtin:ramp") {
        o.name = "Ramp";
        o.collider->type = ColliderType::ConvexHull;
    } else {
        o.name = std::filesystem::path(key).stem().string();
        o.collider->type = ColliderType::Mesh;
    }
    o.texture = assets.MatchingTexture(key);
    if (ext == ".glb" || ext == ".gltf") {
        extractEmbeddedMaterials(o);
    }
    o.transform.scale = glm::vec3(1.0f);
    const glm::vec3 center = (model.Min() + model.Max()) * 0.5f;
    o.transform.position = point - glm::vec3(center.x, model.Min().y, center.z);
    const std::vector<uint32_t> beforeSel = ActiveSelection();
    const uint32_t newId = scene.Add(std::move(o));
    selection.SelectSingle(newId);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Add " + scene.Find(newId)->name, scene, {newId}, {}, beforeSel, ActiveSelection()));
    SendObjectToCollab(newId);
    return newId;
}

uint32_t Editor::CreateEmptyObject(uint32_t parentId) {
    if (scene.objects.size() >= ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return 0;
    }
    const std::vector<uint32_t> beforeSel = ActiveSelection();
    GameObject o;
    o.parent = (parentId != 0 && scene.Find(parentId) != nullptr) ? parentId : 0u;
    o.name = "Empty Object";
    o.mesh.clear();
    const uint32_t newId = scene.Add(std::move(o));
    selection.SelectSingle(newId);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Create Empty Object", scene, {newId}, {}, beforeSel, ActiveSelection()));
    SendObjectToCollab(newId);
    return newId;
}

uint32_t Editor::CreateCameraObject(uint32_t parentId) {
    if (scene.objects.size() >= ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return 0;
    }
    const std::vector<uint32_t> beforeSel = ActiveSelection();
    GameObject o;
    o.parent = (parentId != 0 && scene.Find(parentId) != nullptr) ? parentId : 0u;
    o.name = "Camera";
    o.mesh.clear();
    o.camera = CameraComponent{};
    o.camera->main = false;
    o.transform.position = camera.position + camera.Forward() * 3.0f;
    o.transform.rotation = DirectionToRotation(camera.Forward());
    const uint32_t newId = scene.Add(std::move(o));
    selection.SelectSingle(newId);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Create Camera", scene, {newId}, {}, beforeSel, ActiveSelection()));
    SendObjectToCollab(newId);
    return newId;
}

bool Editor::AttachScriptToObject(uint32_t objectId, const std::string& scriptKeyOrLabel) {
    GameObject* obj = scene.Find(objectId);
    if (!obj) return false;
    if (IsObjectLockedByOther(objectId)) {
        const auto owner = CollabLockOwnerInfo(objectId);
        Log("Collab: cannot attach script — locked by " + (owner ? owner->name : std::string("another user")) + ".");
        return false;
    }
    // Resolve asset key -> script label (class name)
    std::string scriptName = scriptKeyOrLabel;
    for (const AssetEntry& e : assets.Entries()) {
        if (e.kind == AssetKind::Script && (e.key == scriptKeyOrLabel || e.guid == scriptKeyOrLabel || e.label == scriptKeyOrLabel)) {
            scriptName = e.label;
            break;
        }
    }
    if (scriptName.empty()) return false;
    if (std::find(obj->scripts.begin(), obj->scripts.end(), scriptName) != obj->scripts.end()) {
        Notify("Script already attached: " + scriptName, ToastKind::Warning, 2.2f);
        return false;
    }
    const std::string beforeJson = Scene::EncodeObjectJson(*obj);
    obj->scripts.push_back(scriptName);
    const std::string afterJson = Scene::EncodeObjectJson(*obj);
    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
    deltas.push_back({objectId, beforeJson, afterJson});
    PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Attach Script " + scriptName, std::move(deltas), 0ULL));
    history.BreakMergeChain();
    SendObjectToCollab(objectId);
    Notify("Attached " + scriptName + " -> " + obj->name, ToastKind::Success, 2.5f);
    return true;
}

bool Editor::SaveObjectAsPrefab(uint32_t objectId) {
    const GameObject* o = scene.Find(objectId);
    if (!o) return false;
    try {
        const std::string stem = SafeName(o->name.empty() ? "Prefab" : o->name.c_str());
        std::filesystem::path dir = assets.Root() / "Assets" / "Prefabs";
        std::filesystem::create_directories(dir);
        std::filesystem::path path = dir / (stem + ".prefab");
        int suffix = 1;
        while (std::filesystem::exists(path)) {
            path = dir / (stem + "_" + std::to_string(suffix++) + ".prefab");
        }
        Remember("Save Prefab");
        PrefabSystem::SaveAndLinkPrefab(scene, assets, o->id, path);
        SendObjectToCollab(o->id);
        Log("Prefab saved: " + path.filename().string());
        Notify("Prefab created: " + path.filename().string(), ToastKind::Success, 2.8f);
        return true;
    } catch (const std::exception& e) {
        Log(e.what());
        Notify(e.what(), ToastKind::Error, 3.5f);
        return false;
    }
}

void Editor::DropSelectionToGround() {
    const std::vector<uint32_t> ids = ActiveSelection();
    if (ids.empty()) return;
    std::vector<EditTransformCommand::Entry> entries;
    for (uint32_t id : ids) {
        GameObject* obj = scene.Find(id);
        if (!obj || IsObjectLockedByOther(id)) continue;
        const Transform before = obj->transform;
        float minY = 0.0f;
        if (!obj->mesh.empty()) {
            const Model& m = assets.GetModel(obj->mesh);
            const glm::mat4 world = scene.WorldMatrix(id);
            float lowest = 1e30f;
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner((c & 1) ? m.Max().x : m.Min().x,
                                       (c & 2) ? m.Max().y : m.Min().y,
                                       (c & 4) ? m.Max().z : m.Min().z);
                const glm::vec3 wp = glm::vec3(world * glm::vec4(corner, 1.0f));
                lowest = std::min(lowest, wp.y);
            }
            minY = lowest;
        } else {
            minY = scene.WorldMatrix(id)[3].y;
        }
        if (std::fabs(minY) > 0.0005f) {
            obj->transform.position.y -= minY;
            scene.MarkTransformDirty(id);
            SendTransformToCollab(id, obj->transform);
            entries.push_back({id, before, obj->transform});
        }
    }
    if (!entries.empty()) {
        PushExecutedCommand(std::make_unique<EditTransformCommand>("Snap to Floor", std::move(entries), 0ULL));
        history.BreakMergeChain();
        Notify("Snapped to floor (Y = 0)", ToastKind::Info, 1.8f);
    }
}

void Editor::ImportDroppedFiles(const std::vector<std::filesystem::path>& paths) {
    if (paths.empty()) return;
    const AssetOperations::ImportSummary res = AssetOperations::ImportExternalFiles(assets.Root(), paths);
    if (res.importedCount > 0) {
        assets.Scan();
        ClearThumbnails();
        const std::string msg = "Imported " + std::to_string(res.importedCount) +
                                (res.importedCount == 1 ? " asset" : " assets");
        Log(msg);
        Notify(msg, ToastKind::Success, 3.0f);
    }
    for (const std::string& err : res.errors) {
        if (err.rfind("[Warning] ", 0) == 0) {
            Log(err);
            Notify(err.substr(10), ToastKind::Warning, 5.0f);
        } else {
            Log("[Error] Import failed: " + err);
            Notify(err, ToastKind::Error, 4.5f);
        }
    }
    if (res.importedCount == 0 && res.errors.empty() && res.skippedCount > 0) {
        Notify("Unsupported file type(s) dropped.", ToastKind::Warning, 2.5f);
    }
}

void Editor::Notify(const std::string& text, ToastKind kind, float duration) {
    toasts.Push(text, kind, duration);
}

std::string Editor::WindowTitle() const {
    std::string title = "Zeal Engine - ";
    title += (sceneName[0] != '\0') ? std::string(sceneName) : std::string("Untitled");
    if (dirty) {
        title += "*";
    }
    if (playing) {
        title += paused ? " [PAUSED]" : " [PLAYING]";
    }
    return title;
}

void Editor::SelectAssetForInspector(const std::string& key) {
    if (inspectorLocked) return;
    inspectedAssetKey = key;
}

void Editor::BeginRenameSelectedObject() {
    const uint32_t activeId = selection.Active();
    const GameObject* obj = scene.Find(activeId);
    if (!obj || IsObjectLockedByOther(activeId)) return;
    hierarchyRenamingId = activeId;
    Zeal::Platform::CopyString(hierarchyRenameBuf, obj->name);
    hierarchyRenameFocus = true;
}

void Editor::TickAutosave(float dt) {
    const auto& prefs = ZealUI::Preferences();
    if (!prefs.autosaveEnabled || playing || !dirty || scenePath.empty()) {
        autosaveTimer = 0.0f;
        return;
    }
    autosaveTimer += dt;
    const float intervalSec = static_cast<float>(std::clamp(prefs.autosaveIntervalMinutes, 1, ZealConstants::Editor::MaxAutosaveMinutes)) * ZealConstants::Time::SecondsPerMinute;
    if (autosaveTimer >= intervalSec) {
        autosaveTimer = 0.0f;
        try {
            std::filesystem::path backup = scenePath;
            backup += ".autosave";
            scene.Save(backup);
            Notify("Autosaved backup: " + backup.filename().string(), ToastKind::Info, 2.5f);
        } catch (const std::exception& e) {
            Log(std::string("[Warning] Autosave failed: ") + e.what());
        }
    }
}

bool Editor::ReparentObject(uint32_t id, uint32_t newParent) {
    if (IsObjectLockedByOther(id)) {
        const auto owner = CollabLockOwnerInfo(id);
        Log("Collab: cannot reparent — locked by " + (owner ? owner->name : std::string("another user")) + ".");
        return false;
    }
    const GameObject* existing = scene.Find(id);
    if (!existing || existing->parent == newParent) {
        return false;
    }
    const uint32_t beforeParent = existing->parent;
    const Transform beforeTransform = existing->transform;
    const std::string objName = existing->name;
    if (!scene.SetParent(id, newParent)) {
        Log("Cannot keep the world transform under this parent.");
        return false;
    }
    const GameObject* updated = scene.Find(id);
    std::vector<ReparentObjectsCommand::Entry> entries;
    entries.push_back({id, beforeParent, beforeTransform, updated->parent, updated->transform});
    PushExecutedCommand(std::make_unique<ReparentObjectsCommand>("Reparent " + objName, std::move(entries)));
    history.BreakMergeChain();
    SendObjectToCollab(id);
    return true;
}

bool Editor::AssignMaterialToObject(uint32_t objectId, std::size_t slot, const std::string& token) {
    GameObject* obj = scene.Find(objectId);
    if (!obj) {
        return false;
    }
    if (IsObjectLockedByOther(objectId)) {
        const auto owner = CollabLockOwnerInfo(objectId);
        Log("Collab: cannot assign material — locked by " + (owner ? owner->name : std::string("another user")) + ".");
        return false;
    }
    const std::string beforeJson = Scene::EncodeObjectJson(*obj);
    if (obj->materials.size() <= slot) {
        obj->materials.resize(slot + 1);
    }
    obj->materials[slot] = token;
    const std::string afterJson = Scene::EncodeObjectJson(*obj);
    if (afterJson == beforeJson) {
        return false;
    }
    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
    deltas.push_back({objectId, beforeJson, afterJson});
    PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Assign Material", std::move(deltas), 0ULL));
    history.BreakMergeChain();
    SendObjectToCollab(objectId);
    return true;
}

bool Editor::AssignTextureToObject(uint32_t objectId, const std::string& token) {
    GameObject* obj = scene.Find(objectId);
    if (!obj) {
        return false;
    }
    if (IsObjectLockedByOther(objectId)) {
        const auto owner = CollabLockOwnerInfo(objectId);
        Log("Collab: cannot assign texture — locked by " + (owner ? owner->name : std::string("another user")) + ".");
        return false;
    }
    const std::string beforeJson = Scene::EncodeObjectJson(*obj);
    obj->texture = token;
    const std::string afterJson = Scene::EncodeObjectJson(*obj);
    if (afterJson == beforeJson) {
        return false;
    }
    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
    deltas.push_back({objectId, beforeJson, afterJson});
    PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Assign Texture", std::move(deltas), 0ULL));
    history.BreakMergeChain();
    SendObjectToCollab(objectId);
    return true;
}

bool Editor::ToggleObjectVisibility(uint32_t objectId) {
    GameObject* obj = scene.Find(objectId);
    if (!obj || IsObjectLockedByOther(objectId)) {
        return false;
    }
    const std::string beforeJson = Scene::EncodeObjectJson(*obj);
    obj->visible = !obj->visible;
    const std::string afterJson = Scene::EncodeObjectJson(*obj);
    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
    deltas.push_back({objectId, beforeJson, afterJson});
    PushExecutedCommand(
        std::make_unique<ModifyObjectsCommand>("Toggle Visibility " + obj->name, std::move(deltas), 0ULL));
    history.BreakMergeChain();
    SendObjectToCollab(objectId);
    return true;
}

uint32_t Editor::CreatePlayer() {
    if (scene.objects.size() >= ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return 0;
    }
    const std::vector<uint32_t> beforeSel = ActiveSelection();
    GameObject player;
    player.name = "Player FPS";
    player.tag = "Player";
    player.mesh.clear();
    player.player = PlayerComponent{};
    player.camera = CameraComponent{};
    player.camera->fov = 74;
    player.camera->nearPlane = .05f;
    player.transform.position = camera.position + camera.Forward() * 3.f;
    player.transform.rotation = DirectionToRotation(glm::vec3(camera.Forward().x, 0, camera.Forward().z));

    std::vector<uint32_t> updatedCameras;
    std::vector<ModifyObjectsCommand::ObjectDelta> sideEffects;
    for (auto& object : scene.objects) {
        if (object.camera && object.camera->main && !IsObjectLockedByOther(object.id)) {
            const std::string beforeJson = Scene::EncodeObjectJson(object);
            object.camera->main = false;
            const std::string afterJson = Scene::EncodeObjectJson(object);
            sideEffects.push_back({object.id, beforeJson, afterJson});
            updatedCameras.push_back(object.id);
        }
    }
    const uint32_t newId = scene.Add(std::move(player));
    selection.SelectSingle(newId);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Create Player FPS", scene, {newId}, std::move(sideEffects), beforeSel, ActiveSelection()));
    for (uint32_t camId : updatedCameras)
        SendObjectToCollab(camId);
    SendObjectToCollab(newId);
    return newId;
}

void Editor::DuplicateSelection() {
    const uint32_t activeId = selection.Active();
    const auto* object = scene.Find(activeId);
    if (!object)
        return;
    if (IsObjectLockedByOther(activeId)) {
        const auto owner = CollabLockOwnerInfo(activeId);
        Log("Cannot duplicate: locked by " + (owner ? owner->name : std::string("another user")) + ".");
        return;
    }
    std::vector<GameObject> copies{*object};
    std::unordered_set<uint32_t> collected{activeId};
    for (size_t i = 0; i < copies.size(); ++i)
        for (const auto& child : scene.objects)
            if (child.parent == copies[i].id && collected.insert(child.id).second)
                copies.push_back(child);
    if (scene.objects.size() + copies.size() > ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return;
    }
    const std::vector<uint32_t> beforeSel = ActiveSelection();
    std::unordered_map<uint32_t, uint32_t> ids;
    std::vector<uint32_t> createdIds;
    uint32_t root = 0;
    for (auto copy : copies) {
        const uint32_t old = copy.id;
        if (ids.count(copy.parent))
            copy.parent = ids.at(copy.parent);
        if (!root)
            copy.name = (copy.name + " copy").substr(0, 127);
        if (copy.camera)
            copy.camera->main = false;
        const auto id = scene.Add(std::move(copy));
        ids[old] = id;
        createdIds.push_back(id);
        if (!root)
            root = id;
    }
    selection.SelectSingle(root);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Duplicate Selection", scene, createdIds, {}, beforeSel, ActiveSelection()));
    for (uint32_t createdId : createdIds)
        SendObjectToCollab(createdId);
}

void Editor::SelectSingle(uint32_t id) {
    selection.SelectSingle(id);
}

void Editor::ToggleSelection(uint32_t id) {
    selection.Toggle(id);
}

bool Editor::IsSelected(uint32_t id) const {
    return selection.Contains(id);
}

std::vector<uint32_t> Editor::ActiveSelection() const {
    return selection.ValidIds(scene);
}

void Editor::CopySelection() {
    const std::vector<uint32_t> ids = ActiveSelection();
    if (ids.empty()) {
        return;
    }

    clipboard.clear();
    std::unordered_set<uint32_t> collected;

    // Collect each selected object and all its descendants without duplicates
    for (std::size_t s = 0; s < ids.size(); s++) {
        const GameObject* root = scene.Find(ids[s]);
        if (root == nullptr || !collected.insert(root->id).second) {
            continue;
        }
        const std::size_t startIdx = clipboard.size();
        clipboard.push_back(*root);

        for (std::size_t i = startIdx; i < clipboard.size(); i++) {
            for (std::size_t c = 0; c < scene.objects.size(); c++) {
                const GameObject& child = scene.objects[c];
                if (child.parent == clipboard[i].id && collected.insert(child.id).second) {
                    clipboard.push_back(child);
                }
            }
        }
    }
}

void Editor::PasteSelection() {
    if (clipboard.empty()) {
        return;
    }
    if (scene.objects.size() + clipboard.size() > ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return;
    }

    const std::vector<uint32_t> beforeSel = ActiveSelection();
    std::unordered_map<uint32_t, uint32_t> idMap;
    std::vector<uint32_t> createdIds;
    std::vector<uint32_t> pastedRoots;

    for (std::size_t i = 0; i < clipboard.size(); i++) {
        GameObject copy = clipboard[i];
        const uint32_t oldId = copy.id;
        const auto parentIt = idMap.find(copy.parent);
        const bool isRoot = (parentIt == idMap.end());
        if (!isRoot) {
            copy.parent = parentIt->second;
        } else {
            // Top-level pasted root: offset slightly so it is immediately visible
            copy.transform.position += glm::vec3(0.5f, 0.0f, 0.5f);
            copy.name = (copy.name + " copy").substr(0, 127);
        }

        if (copy.camera) {
            copy.camera->main = false;
        }

        const uint32_t newId = scene.Add(std::move(copy));
        idMap[oldId] = newId;
        createdIds.push_back(newId);
        if (isRoot) {
            pastedRoots.push_back(newId);
        }
    }

    selection.SetSelection(pastedRoots);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Paste Selection", scene, createdIds, {}, beforeSel, ActiveSelection()));
    for (std::size_t i = 0; i < createdIds.size(); i++) {
        SendObjectToCollab(createdIds[i]);
    }
}

void Editor::DeleteSelection() {
    const std::vector<uint32_t> ids = ActiveSelection();
    if (ids.empty()) {
        return;
    }

    std::vector<uint32_t> removable;
    for (std::size_t i = 0; i < ids.size(); i++) {
        if (IsObjectLockedByOther(ids[i])) {
            const auto owner = CollabLockOwnerInfo(ids[i]);
            Log("Cannot delete: locked by " + (owner ? owner->name : std::string("another user")) + ".");
            continue;
        }
        removable.push_back(ids[i]);
    }

    if (removable.empty()) {
        return;
    }

    const std::vector<uint32_t> beforeSel = ActiveSelection();
    const DeleteObjectsCommand::Capture capture = DeleteObjectsCommand::CaptureBeforeDelete(scene, removable);
    for (std::size_t i = 0; i < removable.size(); i++) {
        if (scene.Find(removable[i]) != nullptr) {
            scene.Remove(removable[i]);
            SendDeleteToCollab(removable[i]);
        }
    }
    selection.Clear();
    if (std::unique_ptr<DeleteObjectsCommand> cmd = DeleteObjectsCommand::FinalizeAfterDelete(
            "Delete Selection", capture, scene, beforeSel, {})) {
        PushExecutedCommand(std::move(cmd));
    }
}

void Editor::RestoreSceneView() {
    if (!scene.view.hasCamera)
        return;
    camera.position = scene.view.position;
    camera.yaw = scene.view.yaw;
    camera.pitch = scene.view.pitch;
    camera.fov = scene.view.fov;
    camera.nearPlane = scene.view.nearPlane;
    camera.farPlane = scene.view.farPlane;
}

void Editor::FocusSelection() {
    const uint32_t activeId = selection.Active();
    const auto* object = scene.Find(activeId);
    if (!object)
        return;
    const auto world = scene.WorldMatrix(activeId);
    glm::vec3 center(world[3]);
    float distance = 3.f;
    if (!object->mesh.empty()) {
        const auto& mesh = assets.GetModel(object->mesh);
        center = glm::vec3(world * glm::vec4((mesh.Min() + mesh.Max()) * .5f, 1));
        const auto size = glm::vec3(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])),
                                    glm::length(glm::vec3(world[2])));
        distance = std::max(2.f, glm::length((mesh.Max() - mesh.Min()) * size) * 1.6f);
    }
    camera.position = center - camera.Forward() * distance;
    camera.LookAt(center);
}

void Editor::StartPlay() {
    if (playing || IsLoading()) {
        return;
    }

    if (ZealUI::Preferences().consoleClearOnPlay) {
        messages.clear();
        assets.messages.clear();
    }

    if (scriptBuild.valid()) {
        playRequested = true;
        return;
    }

    StartScriptBuild(true);
}

void Editor::PollScriptBuild() {
    if (!scriptBuild.valid() || scriptBuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    try {
        const auto file = scriptBuild.get();

        const bool shouldEnterPlay = playRequested;
        playRequested = false;
        if (LiveScripts::Sources(assets.Root() / "Scripts") != buildingSources) {
            std::error_code ec;
            std::filesystem::remove_all(file.parent_path(), ec);
            StartScriptBuild(shouldEnterPlay);
            return;
        }
        liveScripts.Load(file);
        loadedSources = buildingSources;
        failedSources.reset();
        Log("Scripts reloaded.");
        if (shouldEnterPlay) {
            EnterPlay();
        }

    } catch (const std::exception& e) {
        playRequested = false;
        failedSources = buildingSources;
        Log(std::string("[Error] ") + e.what());
        ImGui::SetWindowFocus("###Console");
    }
}

void Editor::StartScriptBuild(bool enterPlay) {
    if (playing || IsLoading() || scriptBuild.valid()) {
        return;
    }

    if (interactiveLoading && std::filesystem::exists(engineRoot / "GameModule.cpp")) {
        const std::filesystem::path scriptsFolder = assets.Root() / "Scripts";

        try {
            buildingSources = LiveScripts::Sources(scriptsFolder);
            if (buildingSources.empty()) {
                loadedSources = buildingSources;
                failedSources.reset();
            } else if (!loadedSources || *loadedSources != buildingSources) {
                scriptRunner.Clear();

                scriptBuild = std::async(std::launch::async, [engineFolder = engineRoot, scriptsFolder] {
                    return LiveScripts::Build(engineFolder, scriptsFolder);
                });

                playRequested = enterPlay;
                Log(enterPlay ? "Compiling scripts before Play..." : "Compiling scripts...");
                return;
            }
        } catch (const std::exception& error) {
            failedSources = buildingSources;
            Log(std::string("[Error] ") + error.what());
            return;
        }
    }

    if (enterPlay) {
        EnterPlay();
    }
}

void Editor::PollScriptWatch(float dt) {
    if (playing || IsLoading() || scriptBuild.valid() || !interactiveLoading)
        return;

    if (!loadedSources && !failedSources) {
        StartScriptBuild(false);
        return;
    }
    scriptWatchTimer += dt;
    if (scriptWatchTimer < 0.75f) {
        return;
    }
    scriptWatchTimer = 0.0f;

    try {
        const LiveScripts::Stamp current = LiveScripts::Sources(assets.Root() / "Scripts");
        if ((!loadedSources || *loadedSources != current) && (!failedSources || *failedSources != current)) {
            StartScriptBuild(false);
        }
    } catch (const std::exception&) {
    }
}

void Editor::SetupPlaySceneObjects() {
    const std::unordered_set<uint32_t> retainedScriptIds =
        scriptRunner.RetainPersistent(SceneManager::LastPersistentIdMap());
    scriptRunner.SetInstantiateHandler(
        [](Scene& targetScene, uint32_t objId, ScriptRunner& runner, void* userData) {
            Editor* ed = static_cast<Editor*>(userData);
            if (!ed) return;
            const GameObject* obj = targetScene.Find(objId);
            if (!obj) return;
            const auto& types = ed->liveScripts.Types();
            for (const std::string& name : obj->scripts) {
                const auto type = types.find(name);
                if (type == types.end()) {
                    ed->Log("Script not compiled: " + name);
                    continue;
                }
                std::unique_ptr instance = type->second(ScriptGameObject(targetScene, obj->id));
                const auto fieldIt = obj->scriptFields.find(name);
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
    renderer.InvalidateHiZ();
    audioEngine.StopAll();
    audioEngine.SetOcclusionPhysics(&physicsWorld);
    Audio::Bind(&audioEngine, &playScene, &assets);
    Animator::Bind(&playScene, &assets, &animators);
    uiSystem.Clear();
    GameUI::Bind(&uiSystem, &playScene);
    Loc::Bind(&localizationTable);
    PlatformServices::Bind(&playPlatformServices);
    SaveSystem::Bind(saveStore.get(), &audioEngine, &scriptInput);

    RebuildSceneCsgMeshes(playScene, assets, true);

    navMeshWorld.Clear();
    for (const GameObject& obj : playScene.objects) {
        if (!obj.navMeshSurface || !obj.navMeshSurface->enabled || !playScene.IsVisible(obj.id)) continue;
        bool loaded = false;
        if (!obj.navMeshSurface->bakedAsset.empty()) {
            loaded = navMeshWorld.LoadFromFile(assets.Path(obj.navMeshSurface->bakedAsset));
        }
        if (!loaded) {
            navMeshWorld.BakeFromScene(playScene, &assets, *obj.navMeshSurface);
        }
        break;
    }
    NavMesh::Bind(&navMeshWorld, &playScene);

    physicsAccumulator = 0.0f;
    physicsWorld.SetAssetManager(&assets);
    physicsWorld.BindScene(&playScene);
    physicsWorld.BuildFromScene(playScene, assets.Root());
    Physics::SetActiveWorld(&physicsWorld);
    destructionWorld.Clear(&assets);
    destructionWorld.BindPhysics(&physicsWorld);
    destructionWorld.PrepareScene(playScene, assets);
    Destruction::Bind(&destructionWorld);

    clothWorld.Clear(&assets);
    clothWorld.PrepareScene(playScene, assets);
    Cloth::Bind(&clothWorld);

    soloVirtualCameraId = 0;
    cameraRigWorld.PrepareScene(playScene);
    CameraRig::Bind(&cameraRigWorld);

    Animator::PrepareScene(playScene, assets, animators, skinPalettes);

    for (const GameObject& object : playScene.objects) {
        if (retainedScriptIds.find(object.id) != retainedScriptIds.end()) {
            continue;
        }
        for (const std::string& name : object.scripts) {
            const auto& types = liveScripts.Types();
            const auto type = types.find(name);

            if (type == types.end()) {
                Log("Script not compiled: " + name);
                continue;
            }
            std::unique_ptr instance = type->second(ScriptGameObject(playScene, object.id));

            const std::map<std::string, ScriptFieldMap>::const_iterator fieldIt = object.scriptFields.find(name);
            const ScriptFieldMap* storedFields = (fieldIt != object.scriptFields.end()) ? &fieldIt->second : nullptr;
            ScriptFieldApplier applier(storedFields);
            instance->SerializeFields(applier);

            scriptRunner.Add(std::move(instance));
        }
    }

    const GameObject* chosen = nullptr;
    for (const auto& object : playScene.objects)
        if (object.camera && object.camera->enabled && playScene.IsVisible(object.id) &&
            (!chosen || object.camera->main)) {
            chosen = &object;
            if (object.camera->main)
                break;
        }
    playCameraId = chosen ? chosen->id : 0;
    if (chosen) {
        const auto world = playScene.WorldMatrix(chosen->id);
        camera.position = glm::vec3(world[3]);
        camera.LookAt(camera.position + glm::normalize(glm::mat3(world) * glm::vec3(0, 0, -1)));
        camera.fov = chosen->camera->fov;
        camera.nearPlane = chosen->camera->nearPlane;
        camera.farPlane = chosen->camera->farPlane;
        camera.speed = chosen->camera->moveSpeed;
    }
}

void Editor::OnPlaySceneLoaded(void* userData) {
    Editor* editor = static_cast<Editor*>(userData);
    if (editor == nullptr || !editor->playing) {
        return;
    }
    editor->ReleasePlayerInput();
    editor->playerController.reset();
    editor->playerInput = PlayerInput{};
    editor->SetupPlaySceneObjects();
    if (const GameObject* chosen = editor->playScene.Find(editor->playCameraId);
        chosen && chosen->player && chosen->player->enabled) {
        try {
            editor->playerController =
                std::make_unique<PlayerController>(editor->playScene, editor->assets.Root(), chosen->id,
                                                   std::shared_ptr<PhysicsBuildProgress>{}, &editor->assets);
            editor->FinishPlayer();
        } catch (const std::exception& e) {
            editor->Log(e.what());
        }
    }
    editor->Log(std::string("Scene loaded in Play: ") + SceneManager::GetActiveSceneName());
}

void Editor::EnterPlay() {
    EndCsgGroupEditLease();
    playScene = scene;
    editCamera = camera;
    playing = true;
    paused = false;
    Time::Reset();
    scriptInput.Reset();
    localizationTable.Clear();
    localizationTable.LoadDirectory(assets.Root() / "Assets" / "Localization");
    SceneManager::Bind(&playScene, assets.Root(), &Editor::OnPlaySceneLoaded, this, &assets);
    SceneManager::SetActiveSceneName(scenePath.stem().string().c_str());
    SetupPlaySceneObjects();

    const GameObject* chosen = playScene.Find(playCameraId);
    if (chosen && chosen->player && chosen->player->enabled) {
        if (interactiveLoading) {
            physicsProgress = std::make_shared<PhysicsBuildProgress>();
            pendingPlayer = std::async(std::launch::async, [snapshot = playScene, root = assets.Root(), id = chosen->id,
                                                            progress = physicsProgress, assetsPtr = &assets] {
                return std::make_unique<PlayerController>(snapshot, root, id, progress, assetsPtr);
            });
            return;
        }
        try {
            playerController = std::make_unique<PlayerController>(playScene, assets.Root(), chosen->id,
                                                                  std::shared_ptr<PhysicsBuildProgress>{}, &assets);
            FinishPlayer();
        } catch (const std::exception& e) {
            Log(e.what());
            StopPlay();
            return;
        }
    } else
        Log("Play: hold the right mouse button and use WASD to move. F toggles the flashlight.");
}

void Editor::FinishPlayer() {
    camera.position = playerController->Eye();
    camera.nearPlane = .05f;
    Log("Click the scene to play. WASD moves, Space jumps, Ctrl crouches and Shift walks. Esc releases the mouse.");
}

void Editor::StopPlay() {
    EndCsgGroupEditLease();
    scriptInput.Reset();
    Debug::ClearDraw();
    SceneManager::Unbind();
    Physics::SetActiveWorld(nullptr);
    physicsWorld.Clear();
    physicsAccumulator = 0.0f;
    animators.clear();
    skinPalettes.clear();
    particleRuntimes.clear();
    particleBatches.clear();
    Audio::Unbind();
    Animator::Unbind();
    Destruction::Unbind();
    destructionWorld.Clear(&assets);
    Cloth::Unbind();
    clothWorld.Clear(&assets);
    CameraRig::Unbind();
    cameraRigWorld.Clear();
    pendingCameraRigInput = {};
    audioEngine.StopAll();
    uiSystem.Clear();
    GameUI::Unbind();
    Loc::Unbind();
    PlatformServices::Unbind();
    navMeshWorld.Clear();
    NavMesh::Unbind();
    Time::Reset();
    scriptInput.ClearAllActions();
    inputReader.ResetMouse();
    playRequested = false;
    CancelPlayerBuild();
    scriptRunner.Clear();
    if (!playing) {
        SyncCursorLock();
        return;
    }
    ReleasePlayerInput();
    playerController.reset();
    playerInput = PlayerInput{};
    playing = false;
    paused = false;
    stepOneFrame = false;
    SyncCursorLock();
    camera = editCamera;
    UnregisterPlayCsgMeshes(playScene, assets);
    playScene = Scene{};
    renderer.InvalidateHiZ();
}

void Editor::TickPlay(float dt) {
    if (!playing || pendingPlayer.valid())
        return;
    if (paused && !stepOneFrame)
        return;

    // Step by a deterministic fixed timestep when frame-stepping while paused
    const bool didStepOneFrame = stepOneFrame;
    const float rawStepDt = didStepOneFrame ? Time::FixedDeltaTime() : dt;
    const float stepDt = didStepOneFrame ? Time::FixedDeltaTime() : Time::DeltaTime();
    stepOneFrame = false;

    // Complete any pending async scene transition on the main-thread frame boundary
    SceneManager::Pump();

    {
        const ScopedScriptInput input(scriptInput);
        scriptRunner.Step(stepDt);
    }

    if (navMeshWorld.HasNavMesh()) {
        navMeshWorld.UpdateAgents(playScene, rawStepDt);
    }

    // Step Jolt PhysicsWorld  fixed capped at 8 substeps to prevent spiral of death
    const float fixedStep = Time::FixedDeltaTime();
    if (fixedStep > 0.0f && stepDt > 0.0f) {
        physicsAccumulator += stepDt;
        int steps = 0;
        const ScopedScriptInput input(scriptInput);
        while (physicsAccumulator >= fixedStep && steps < ZealConstants::Time::MaxStepsPerFrame) {
            destructionWorld.Step(playScene, physicsWorld, assets, fixedStep, &scriptRunner);
            physicsWorld.Step(playScene, fixedStep, &scriptRunner);
            clothWorld.Step(playScene, assets, fixedStep, &scriptRunner);
            physicsAccumulator -= fixedStep;
            steps++;
        }
        if (physicsAccumulator > fixedStep) {
            physicsAccumulator = fixedStep;
        }
    }

    playScene.UpdateDayNight(stepDt);

    // Advance skeletal animations during Play Mode (shared Editor/Player step with AnimationEvent dispatch)
    const auto animationStart = std::chrono::steady_clock::now();
    Animator::StepScene(playScene, assets, animators, skinPalettes, &scriptRunner);
    animationCpuMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - animationStart).count();
    const bool vcamActive = cameraRigWorld.HasActiveCamera(playScene);
    if (playerController) {
        playerController->Update(stepDt, playerInput);
        playerInput.jumpPressed = false;
        if (!vcamActive) {
            camera.position = playerController->Eye();
            camera.roll = 0.0f;
        }
        if (const auto* object = playScene.Find(playCameraId)) {
            const auto current = playScene.WorldMatrix(object->id);
            Transform world;
            world.position = playerController->Feet();
            world.rotation = DirectionToRotation(glm::vec3(camera.Forward().x, 0, camera.Forward().z));
            world.scale = {glm::length(glm::vec3(current[0])), glm::length(glm::vec3(current[1])),
                           glm::length(glm::vec3(current[2]))};
            playScene.SetWorldMatrix(object->id, world.Matrix());
        }
    }

    const float viewAspect = (sceneSize.y > 1.0f) ? (sceneSize.x / sceneSize.y) : (16.0f / 9.0f);
    if (cameraRigWorld.Step(playScene, &physicsWorld, rawStepDt, pendingCameraRigInput, viewAspect)) {
        const CameraPose& pose = cameraRigWorld.OutputPose();
        camera.SetFromPose(pose.position, pose.orientation);
        camera.fov = pose.fov;
        camera.nearPlane = pose.nearPlane;
        camera.farPlane = pose.farPlane;
        camera.focusDistance = pose.focusDistance;
        camera.aperture = pose.aperture;
        if (!playerController && playCameraId != 0) {
            if (GameObject* camObj = playScene.Find(playCameraId)) {
                glm::mat4 worldMat = glm::mat4_cast(pose.orientation);
                worldMat[3] = glm::vec4(pose.position, 1.0f);
                playScene.SetWorldMatrix(camObj->id, worldMat);
                if (camObj->camera) {
                    camObj->camera->fov = pose.fov;
                    camObj->camera->nearPlane = pose.nearPlane;
                    camObj->camera->farPlane = pose.farPlane;
                }
            }
        }
    } else if (!playerController) {
        if (const auto* camObj = playScene.Find(playCameraId)) {
            // Sync render camera from the active scene Camera GameObject (matching ZealPlayer).
            const glm::mat4 world = playScene.WorldMatrix(camObj->id);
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

    UpdateParticles(playScene, didStepOneFrame ? stepDt : dt);
}

void Editor::ToggleFlashlight() {
    auto& target = playing ? playScene : scene;
    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
    for (auto& object : target.objects) {
        if (object.light && object.light->type == LightType::Spot && object.light->followCamera) {
            const std::string beforeJson = !playing ? Scene::EncodeObjectJson(object) : std::string();
            object.light->enabled = !object.light->enabled;
            if (!playing) {
                deltas.push_back({object.id, beforeJson, Scene::EncodeObjectJson(object)});
                SendObjectToCollab(object.id);
            }
        }
    }
    if (!playing && !deltas.empty()) {
        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Toggle Flashlight", std::move(deltas), 0ULL));
    }
}

uint32_t Editor::CreateLight(LightType type) {
    if (scene.objects.size() >= ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return 0;
    }
    const std::vector<uint32_t> beforeSel = ActiveSelection();
    GameObject object;
    object.mesh.clear();
    object.light = LightComponent{};
    object.light->type = type;
    object.name = type == LightType::Directional ? "Directional Light"
                  : type == LightType::Point     ? "Point Light"
                                                 : "Spot Light";
    object.transform.position = camera.position + camera.Forward() * 3.f;
    object.transform.rotation = DirectionToRotation(camera.Forward());
    const std::string label = "Create " + object.name;
    const uint32_t newId = scene.Add(std::move(object));
    selection.SelectSingle(newId);
    PushExecutedCommand(
        CreateObjectsCommand::FromSceneObjects(label, scene, {newId}, {}, beforeSel, ActiveSelection()));
    SendObjectToCollab(newId);
    return newId;
}

void Editor::SaveScene() {
    CommitPendingSnapshot();
    try {
        scenePath = assets.Root() / "Assets/Scenes" / (SafeName(sceneName) + ".zealscene");
        scene.view.hasCamera = true;
        scene.view.position = camera.position;
        scene.view.yaw = camera.yaw;
        scene.view.pitch = camera.pitch;
        scene.view.fov = camera.fov;
        scene.view.nearPlane = camera.nearPlane;
        scene.view.farPlane = camera.farPlane;
        scene.Save(scenePath);
        dirty = false;
        autosaveTimer = 0.0f;
        ZealUI::Preferences().RecordRecentScene(scenePath.u8string());
        assets.Scan();
        CaptureActiveSceneThumbnail();
        Log("Scene saved: " + scenePath.filename().string());
        Notify("Saved " + scenePath.filename().string(), ToastKind::Success, 2.2f);
    } catch (const std::exception& e) {
        Log(e.what());
    }
}

void Editor::OpenScene(const std::filesystem::path& path) {
    CommitPendingSnapshot();
    if (dirty) {
        pendingPath = path;
        pendingNewScene = false;
        pendingClose = false;
        confirmSceneChange = true;
        return;
    }
    ReplaceScene(path, false);
}

void Editor::OpenBuildGameDialog() {
    std::string activeSceneKey;
    std::error_code ec;
    const std::filesystem::path rel = std::filesystem::relative(scenePath, assets.Root(), ec);
    if (!ec && !rel.empty()) {
        activeSceneKey = rel.generic_u8string();
    }
    buildGameDialog.Open(assets.Root(), engineRoot, activeSceneKey);
}

void Editor::ReplaceScene(const std::filesystem::path& path, bool empty, bool starterTemplate) {
    if (EditorPanel* studio = FindPanel("Animation"); studio && !studio->PrepareClose(*this))
        return;
    try {
        auto loaded = empty ? (starterTemplate ? AssetOperations::CreateStarterScene() : Scene{}) : Scene::Load(path);
        pendingSnapshot.reset();
        history.Clear();
        EndCsgGroupEditLease();
        csgState.activeGroupId = 0;
        csgState.selectedBrushId = 0;
        csgState.selectedFaceIndex = -1;
        navMeshWorld.Clear();
        particleRuntimes.clear();
        particleBatches.clear();
        renderer.InvalidateHiZ();
        scene = std::move(loaded);
        RebuildAllCsgBuilds();
        animators.clear();
        if (EditorPanel* studio = FindPanel("Animation"))
            studio->open = false;
        selection.Clear();
        inspectedAssetKey.clear();
        sceneThumbCaptured = false;
        preloadNeeded = interactiveLoading;
        loadCancelled = false;
        autosaveTimer = 0.0f;
        if (empty) {
            Zeal::Platform::CopyString(sceneName, "Untitled");
            if (!scene.objects.empty()) {
                selection.SelectSingle(scene.objects.front().id);
            }
            dirty = true;
        } else {
            scenePath = path;
            const auto name = path.stem().string();
            Zeal::Platform::CopyString(sceneName, name);
            ZealUI::Preferences().RecordRecentScene(path.u8string());
            RestoreSceneView();
            if (!scene.objects.empty())
                selection.SelectSingle(scene.objects.front().id);
            dirty = false;
            Log("Scene opened: " + path.filename().string());
        }
        SendSceneSnapshotToCollab();
    } catch (const std::exception& e) {
        Log(e.what());
    }
}

void Editor::RequestClose() {
    if (EditorPanel* studio = FindPanel("Animation"); studio && !studio->PrepareClose(*this))
        return;
    CommitPendingSnapshot();
    pendingProject.reset();
    pendingProjectFolder.clear();
    projectChangeApproved = false;
    ReleasePlayerInput();
    StopPlay();
    if (!dirty)
        closeApproved = true;
    else {
        pendingClose = true;
        confirmSceneChange = true;
    }
}

void Editor::RequestProjectChange(const std::filesystem::path& file) {
    if (EditorPanel* studio = FindPanel("Animation"); studio && !studio->PrepareClose(*this))
        return;
    CommitPendingSnapshot();
    pendingProject = Project::Open(file);
    pendingProjectFolder.clear();
    pendingClose = false;
    projectChangeApproved = !dirty;
    confirmSceneChange = dirty;
}

void Editor::RequestNewProject(const std::filesystem::path& folder) {
    if (EditorPanel* studio = FindPanel("Animation"); studio && !studio->PrepareClose(*this))
        return;
    CommitPendingSnapshot();
    pendingProjectFolder = folder;
    pendingProject.reset();
    pendingClose = false;
    projectChangeApproved = !dirty;
    confirmSceneChange = dirty;
}

std::optional<Project> Editor::TakeApprovedProject() {
    if (!projectChangeApproved)
        return std::nullopt;

    projectChangeApproved = false;
    if (!pendingProjectFolder.empty()) {
        // Create files only after the user confirms the scene change.
        const std::filesystem::path folder = std::exchange(pendingProjectFolder, {});
        try {
            return Project::Create(folder);
        } catch (const std::exception& error) {
            Log(error.what());
            return std::nullopt;
        }
    }

    return std::exchange(pendingProject, std::nullopt);
}

bool Editor::ResolveSceneChange(SceneChangeChoice choice) {
    if (choice == SceneChangeChoice::Cancel) {
        pendingProject.reset();
        pendingProjectFolder.clear();
        pendingClose = false;
        return true;
    }

    if (choice == SceneChangeChoice::Save) {
        SaveScene();
        if (dirty)
            return false;
    }

    if (pendingProject || !pendingProjectFolder.empty()) {
        projectChangeApproved = true;
    } else if (pendingClose) {
        closeApproved = true;
    } else {
        ReplaceScene(pendingPath, pendingNewScene, pendingNewSceneStarter);
    }
    return true;
}

void Editor::SceneChangeDialog() {
    if (confirmSceneChange) {
        ImGui::OpenPopup("Unsaved Changes");
        confirmSceneChange = false;
    }
    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Save changes to the current scene before continuing?");
        if (RebelUI::Button("Save and Continue")) {
            if (ResolveSceneChange(SceneChangeChoice::Save))
                ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (RebelUI::Button("Discard Changes", {}, RebelUI::Kind::Destructive)) {
            ResolveSceneChange(SceneChangeChoice::Discard);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (RebelUI::Button("Cancel")) {
            ResolveSceneChange(SceneChangeChoice::Cancel);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void Editor::SavePrefab() {
    const auto* o = scene.Find(selection.Active());
    if (!o)
        return;
    try {
        const auto path = assets.Root() / "Assets/Prefabs" / (SafeName(prefabName) + ".prefab");
        Remember("Save Prefab");
        PrefabSystem::SaveAndLinkPrefab(scene, assets, o->id, path);
        SendObjectToCollab(o->id);
        Log("Prefab saved: " + path.filename().string());
    } catch (const std::exception& e) {
        Log(e.what());
    }
}

void Editor::AddPrefab(const std::string& key, const glm::vec3& point) {
    try {
        const PrefabAsset prefab = Scene::LoadPrefabAsset(assets.Path(key));
        if (prefab.objects.empty()) {
            return;
        }

        const GameObject& root = prefab.objects[0];
        glm::vec3 spawnPos = point;

        if (!root.mesh.empty()) {
            const Model& mesh = assets.GetModel(root.mesh);
            Transform shape = root.transform;
            shape.position = glm::vec3(0.0f);
            const glm::mat4 matrix = shape.Matrix();

            glm::vec3 minimum(1e30f);
            glm::vec3 maximum(-1e30f);
            for (int corner = 0; corner < 8; ++corner) {
                const glm::vec3 p((corner & 1) ? mesh.Max().x : mesh.Min().x,
                                  (corner & 2) ? mesh.Max().y : mesh.Min().y,
                                  (corner & 4) ? mesh.Max().z : mesh.Min().z);
                const glm::vec3 transformed = glm::vec3(matrix * glm::vec4(p, 1.0f));
                minimum = glm::min(minimum, transformed);
                maximum = glm::max(maximum, transformed);
            }

            const glm::vec3 center = (minimum + maximum) * 0.5f;
            spawnPos = point - glm::vec3(center.x, minimum.y, center.z);
        }

        const std::vector<uint32_t> beforeSel = ActiveSelection();
        const std::size_t beforeCount = scene.objects.size();
        const uint32_t rootId = PrefabSystem::InstantiateLinked(scene, assets, key, spawnPos);
        if (rootId == 0) {
            return;
        }
        std::vector<uint32_t> createdIds;
        for (std::size_t i = beforeCount; i < scene.objects.size(); ++i) {
            createdIds.push_back(scene.objects[i].id);
        }
        selection.SelectSingle(rootId);
        const std::string prefabLabel = std::filesystem::path(assets.ResolveKey(key)).stem().string();
        PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
            "Add Prefab: " + prefabLabel, scene, createdIds, {}, beforeSel, ActiveSelection()));

        for (uint32_t createdId : createdIds) {
            SendObjectToCollab(createdId);
        }
    } catch (const std::exception& e) {
        Log(e.what());
    }
}

void Editor::Shell() {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    auto& prefs = Preferences();

    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("Workspace", nullptr,
                 ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_MenuBar);
    ImGui::PopStyleVar();
    ImGui::BeginDisabled(playing || IsLoading());
    if (ImGui::BeginMenuBar()) {
        // Brand pill with crisp Z icon + ZEAL ENGINE
        const auto p = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        const float pillH = 22.0f;
        const float pillW = 132.0f;
        const float py = p.y + (ImGui::GetFrameHeight() - pillH) * 0.5f;
        draw->AddRectFilled({p.x + 2.0f, py}, {p.x + 2.0f + pillW, py + pillH}, ImGui::GetColorU32(pal.accent),
                            pillH * 0.5f);
        RebelUI::DrawIcon(*draw, RebelUI::Icon::Zeal, {p.x + 16.0f, py + pillH * 0.5f}, 11.0f,
                          IM_COL32(255, 255, 255, 255));
        draw->AddText(BoldFont(), 13.5f, {p.x + 27.0f, py + 4.0f}, IM_COL32(255, 255, 255, 255), "ZEAL ENGINE");
        ImGui::Dummy({pillW + 10.0f, ImGui::GetFrameHeight()});

        if (ImGui::BeginMenu(TR("File", "Archivo"))) {
            if (ImGui::MenuItem(TR("New Project...", "Nuevo proyecto..."))) {
                std::string dialogError;
                const std::optional<std::filesystem::path> chosenPath =
                    Zeal::Platform::ShowSaveFileDialog("New Zeal Project - choose a parent folder and project name",
                                                       {"Zeal Projects (*.zeal)", "*.zeal"}, "zeal", &dialogError);
                if (chosenPath) {
                    const std::filesystem::path name =
                        chosenPath->extension() == ".zeal" ? chosenPath->stem() : chosenPath->filename();
                    RequestNewProject(chosenPath->parent_path() / name);
                } else if (!dialogError.empty()) {
                    Log("Could not open the new project dialog: " + dialogError);
                }
            }
            if (ImGui::MenuItem(TR("Open Project...", "Abrir proyecto..."))) {
                std::string dialogError;
                const std::optional<std::filesystem::path> chosenPath = Zeal::Platform::ShowOpenFileDialog(
                    "Open Zeal Project", {"Zeal Projects (*.zeal)", "*.zeal"}, &dialogError);
                if (chosenPath) {
                    try {
                        RequestProjectChange(*chosenPath);
                    } catch (const std::exception& error) {
                        Log(error.what());
                    }
                } else if (!dialogError.empty()) {
                    Log("Could not open the project picker: " + dialogError);
                }
            }
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "file.save");
            if (ImGui::MenuItem(TR("Browse Scenes", "Ver escenas"))) {
                assetTab = 5;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("New Scene (Starter)", "Nueva escena (Plantilla)"))) {
                if (dirty) {
                    pendingNewScene = true;
                    pendingNewSceneStarter = true;
                    pendingClose = false;
                    pendingPath.clear();
                    confirmSceneChange = true;
                } else
                    ReplaceScene({}, true, true);
            }
            if (ImGui::MenuItem(TR("New Empty Scene", "Nueva escena vacía"))) {
                if (dirty) {
                    pendingNewScene = true;
                    pendingNewSceneStarter = false;
                    pendingClose = false;
                    pendingPath.clear();
                    confirmSceneChange = true;
                } else
                    ReplaceScene({}, true, false);
            }
            if (!prefs.recentScenes.empty() && ImGui::BeginMenu(TR("Recent Scenes", "Escenas recientes"))) {
                for (const std::string& rec : prefs.recentScenes) {
                    const std::filesystem::path recPath = std::filesystem::u8path(rec);
                    const std::string label = recPath.filename().u8string() + "##" + rec;
                    if (ImGui::MenuItem(label.c_str())) {
                        if (std::filesystem::is_regular_file(recPath)) {
                            OpenScene(recPath);
                        } else {
                            Notify("Scene file not found: " + recPath.filename().u8string(), ToastKind::Warning, 3.0f);
                        }
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", rec.c_str());
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "file.build_game");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("Edit", "Editar"))) {
            if (ImGui::BeginMenu(TR("External Code Editor", "Editor de código externo"))) {
                if (!prefs.externalCodeEditor.empty()) {
                    ImGui::TextDisabled(
                        "%s", std::filesystem::u8path(prefs.externalCodeEditor).filename().u8string().c_str());
                }
                if (ImGui::MenuItem(TR("System Default", "Predeterminado del sistema"), nullptr,
                                    prefs.externalCodeEditor.empty()) &&
                    !prefs.externalCodeEditor.empty()) {
                    prefs.externalCodeEditor.clear();
                    if (!prefs.Save())
                        Log("Could not reset the code editor preference.");
                }
                if (ImGui::MenuItem(TR("Choose Application...", "Elegir aplicación..."))) {
                    const std::optional<std::filesystem::path> chosenApp = Zeal::Platform::ShowOpenFileDialog(
                        "Choose a code editor",
#if defined(_WIN32)
                        {"Applications (*.exe)", "*.exe"}
#else
                        {"All Files (*)", "*"}
#endif
                    );
                    if (chosenApp) {
                        prefs.externalCodeEditor = chosenApp->u8string();
                        if (!prefs.Save())
                            Log("Could not save the code editor preference.");
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            const std::string undoLabel =
                CanUndo()
                    ? (std::string(TR("Undo ", "Deshacer ")) +
                       (pendingSnapshot.has_value() ? pendingSnapshot->label : history.UndoName()))
                    : std::string(TR("Undo", "Deshacer"));
            const std::string redoLabel =
                CanRedo() ? (std::string(TR("Redo ", "Rehacer ")) + history.RedoName())
                          : std::string(TR("Redo", "Rehacer"));
            ActionRegistryUI::MenuItem(actions, "edit.undo", undoLabel.c_str());
            ActionRegistryUI::MenuItem(actions, "edit.redo", redoLabel.c_str());
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "edit.copy");
            ActionRegistryUI::MenuItem(actions, "edit.paste");
            ActionRegistryUI::MenuItem(actions, "edit.duplicate");
            ActionRegistryUI::MenuItem(actions, "edit.delete");
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "edit.command_palette");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("View", "Vista"))) {
            bool grid = scene.view.showGrid;
            if (ImGui::MenuItem(TR("Show Grid", "Mostrar rejilla"), nullptr, &grid)) {
                const SceneView beforeView = scene.view;
                scene.view.showGrid = grid;
                PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                    "Toggle Grid", std::nullopt, std::nullopt, beforeView, scene.view, 0ULL));
            }
            bool highlight = scene.view.highlightSelection;
            if (ImGui::MenuItem(TR("Highlight Selection", "Resaltar selección"), nullptr, &highlight)) {
                const SceneView beforeView = scene.view;
                scene.view.highlightSelection = highlight;
                PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                    "Toggle Selection Highlight", std::nullopt, std::nullopt, beforeView, scene.view, 0ULL));
            }
            ImGui::MenuItem(TR("Show Selected Collider", "Mostrar collider seleccionado"), nullptr, &showColliders);
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "view.frame");
            ActionRegistryUI::MenuItem(actions, "view.reset_layout");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("Assets", "Recursos"))) {
            ActionRegistryUI::MenuItem(actions, "assets.refresh");
            ImGui::Separator();
            if (ImGui::MenuItem(TR("All Assets", "Todos los recursos"))) {
                assetTab = 0;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Models", "Ver modelos"))) {
                assetTab = 1;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Textures", "Ver texturas"))) {
                assetTab = 2;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Materials", "Ver materiales"))) {
                assetTab = 3;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Prefabs", "Ver prefabs"))) {
                assetTab = 4;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Scenes", "Ver escenas"))) {
                assetTab = 5;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Scripts", "Ver scripts"))) {
                assetTab = 6;
                ImGui::SetWindowFocus("###Assets");
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("GameObject", "Objeto"))) {
            ActionRegistryUI::MenuItem(actions, "object.create_cube");
            ActionRegistryUI::MenuItem(actions, "object.create_camera");
            ActionRegistryUI::MenuItem(actions, "object.create_player");
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "object.create_dir_light");
            ActionRegistryUI::MenuItem(actions, "object.create_point_light");
            ActionRegistryUI::MenuItem(actions, "object.create_spot_light");
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "object.create_empty");
            ImGui::Separator();
            ActionRegistryUI::MenuItem(actions, "object.drop_to_ground");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("Window", "Ventana"))) {
            for (const std::unique_ptr<EditorPanel>& panel : panels) {
                if (!panel->CanClose()) {
                    continue;
                }
                if (ImGui::MenuItem(panel->Name(), nullptr, panel->open) &&
                    (!panel->open || panel->PrepareClose(*this)))
                    panel->open = !panel->open;
            }
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Open All Panels", "Abrir todos los paneles"))) {
                for (const std::unique_ptr<EditorPanel>& panel : panels) {
                    panel->open = true;
                }
            }
            if (ImGui::MenuItem(TR("Reset Panel Layout", "Restablecer diseño"))) {
                resetLayout = true;
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("Preferences", "Preferencias"))) {
            if (ImGui::MenuItem(TR("Theme & Language...", "Tema e idioma...")))
                showPreferences = true;
            ImGui::Separator();
            if (ImGui::BeginMenu(TR("Language", "Idioma"))) {
                if (ImGui::MenuItem("English", nullptr, prefs.language == EditorLanguage::English)) {
                    prefs.language = EditorLanguage::English;
                    prefs.Save();
                }
                if (ImGui::MenuItem("Español", nullptr, prefs.language == EditorLanguage::Spanish)) {
                    prefs.language = EditorLanguage::Spanish;
                    prefs.Save();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu(TR("Accent Preset", "Color de acento"))) {
                for (int i = 0; i < 6; ++i) {
                    const auto pr = static_cast<ThemePreset>(i);
                    if (ImGui::MenuItem(PresetName(pr), nullptr, prefs.themePreset == pr)) {
                        prefs.ApplyPreset(pr);
                        ApplyEditorTheme();
                        prefs.Save();
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("Help", "Ayuda"))) {
            ImGui::MenuItem("Zeal Engine 3D Editor", nullptr, false, false);
            ImGui::Separator();
            ImGui::MenuItem(TR("WASD + Right Mouse: Navigate", "WASD + Clic derecho: Navegar"), nullptr, false, false);
            ImGui::MenuItem(TR("W / E / R: Gizmo Modes", "W / E / R: Modos de Gizmo"), nullptr, false, false);
            ImGui::MenuItem(TR("F: Frame Selection", "F: Enfocar selección"), nullptr, false, false);
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }
    ImGui::EndDisabled();

    // Sleek layered Toolbar (with Unity-style Play Mode Tint when playing)
    const float toolbarHeight = 42.0f;
    const ImVec4 toolbarBg =
        (playing && prefs.playModeTintEnabled) ? MixColor(pal.bgToolbar, prefs.playModeTint, 0.55f, 1.0f) : pal.bgToolbar;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, toolbarBg);
    ImGui::BeginChild("Toolbar", {0, toolbarHeight}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 winMin = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        const ImU32 sepCol = (playing && prefs.playModeTintEnabled)
                                 ? ImGui::GetColorU32(MixColor(prefs.playModeTint, {1.0f, 1.0f, 1.0f, 1.0f}, 0.25f, 1.0f))
                                 : ImGui::GetColorU32(pal.borderSubtle);
        draw->AddLine({winMin.x, winMin.y + winSize.y - 1.0f}, {winMin.x + winSize.x, winMin.y + winSize.y - 1.0f},
                      sepCol, (playing && prefs.playModeTintEnabled) ? 2.0f : 1.0f);
    }
    ImGui::BeginDisabled(IsLoading());

    // Left group: Scene pill, Save, Undo/Redo
    ImGui::SetCursorPos({10.0f, 7.0f});
    ImGui::BeginDisabled(playing);
    {
        const std::string sceneTag = std::string(sceneName) + (dirty ? " *" : "");
        const float nameW = std::clamp(ImGui::CalcTextSize(sceneTag.c_str()).x + 34.0f, 96.0f, 210.0f);
        const ImVec2 pillPos = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pillPos, {pillPos.x + nameW, pillPos.y + 28.0f}, ImGui::GetColorU32(pal.bgCard),
                            pal.rounding);
        draw->AddRect(pillPos, {pillPos.x + nameW, pillPos.y + 28.0f}, ImGui::GetColorU32(pal.borderSubtle),
                      pal.rounding);
        RebelUI::DrawIcon(*draw, RebelUI::Icon::Scene, {pillPos.x + 14.0f, pillPos.y + 14.0f}, 13.0f,
                          ImGui::GetColorU32(dirty ? pal.warnAmber : pal.textSecondary));
        const ImVec4 clip{pillPos.x + 24.0f, pillPos.y, pillPos.x + nameW - 6.0f, pillPos.y + 28.0f};
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {pillPos.x + 26.0f, pillPos.y + 6.0f},
                      ImGui::GetColorU32(dirty ? pal.warnAmber : pal.textPrimary), sceneTag.c_str(), nullptr, 0.0f,
                      &clip);
        ImGui::Dummy({nameW, 28.0f});
    }
    ImGui::SameLine(0.0f, 8.0f);
    if (RebelUI::Button(TR("Save", "Guardar"), {0.0f, 28.0f}, RebelUI::Kind::Secondary, false, RebelUI::Icon::Save))
        SaveScene();
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::BeginDisabled(!CanUndo());
    const std::string undoTip =
        CanUndo()
            ? (std::string(TR("Undo ", "Deshacer ")) +
               (pendingSnapshot.has_value() ? pendingSnapshot->label : history.UndoName()) + " (Ctrl+Z)")
            : std::string(TR("Undo (Ctrl+Z)", "Deshacer (Ctrl+Z)"));
    if (RebelUI::IconButton("##UndoBtn", RebelUI::Icon::Undo, undoTip.c_str(), {28.0f, 28.0f},
                            RebelUI::Kind::Utility))
        Undo();
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 2.0f);
    ImGui::BeginDisabled(!CanRedo());
    const std::string redoTip =
        CanRedo() ? (std::string(TR("Redo ", "Rehacer ")) + history.RedoName() + " (Ctrl+Y)")
                  : std::string(TR("Redo (Ctrl+Y)", "Rehacer (Ctrl+Y)"));
    if (RebelUI::IconButton("##RedoBtn", RebelUI::Icon::Redo, redoTip.c_str(), {28.0f, 28.0f},
                            RebelUI::Kind::Utility))
        Redo();
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    // Center Transport Capsule: Play / Pause / Stop
    const bool compiling = scriptBuild.valid();
    const float capsuleW = compiling ? 212.0f : 148.0f;
    const float centerX = std::max(360.0f, (ImGui::GetWindowWidth() - capsuleW) * 0.5f);
    {
        const ImVec2 capPos{ImGui::GetWindowPos().x + centerX - 4.0f, ImGui::GetWindowPos().y + 4.0f};
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(capPos, {capPos.x + capsuleW + 8.0f, capPos.y + 34.0f}, ImGui::GetColorU32(pal.bgCard),
                            17.0f);
        draw->AddRect(capPos, {capPos.x + capsuleW + 8.0f, capPos.y + 34.0f}, ImGui::GetColorU32(pal.borderSubtle),
                      17.0f);
    }
    ImGui::SetCursorPos({centerX, 7.0f});
    ImGui::BeginDisabled(compiling);
    if (compiling) {
        RebelUI::Button(TR("Compiling...", "Compilando..."), {106.0f, 28.0f}, RebelUI::Kind::Primary);
    } else if (!playing) {
        if (RebelUI::IconButton("##PlayBtn", RebelUI::Icon::Play, TR("Play Scene", "Ejecutar escena"), {34.0f, 28.0f},
                                RebelUI::Kind::Play)) {
            StartPlay();
        }
    } else {
        if (RebelUI::IconButton("##PlayActiveBtn", RebelUI::Icon::Play, TR("Playing", "En ejecución"), {34.0f, 28.0f},
                                RebelUI::Kind::Play, true)) {
            if (paused)
                paused = false;
        }
    }

    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::BeginDisabled(!playing);
    if (RebelUI::IconButton("##PauseBtn", RebelUI::Icon::Pause,
                            paused ? TR("Resume", "Reanudar") : TR("Pause", "Pausar"), {32.0f, 28.0f},
                            RebelUI::Kind::Toggle, paused)) {
        paused = !paused;
        if (paused)
            ReleasePlayerInput();
    }

    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::Button(">|##StepBtn", {32.0f, 28.0f}, RebelUI::Kind::Secondary)) {
        if (!paused) {
            paused = true;
            ReleasePlayerInput();
        }
        stepOneFrame = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", TR("Step One Frame", "Avanzar un fotograma"));
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::IconButton("##StopBtn", RebelUI::Icon::Stop, TR("Stop", "Detener"), {32.0f, 28.0f},
                            playing ? RebelUI::Kind::Primary : RebelUI::Kind::Utility)) {
        StopPlay();
    }
    ImGui::EndDisabled();

    // Right group Buttons: Collab, Preferences Gear
    const char* collabLabel = "Collab";
    // Calculamos el ancho exacto de cada botón para alinear todo el grupo a la derecha de la ventana.
    const float collabW = ImGui::CalcTextSize(collabLabel).x + 34.0f;
    const float rightTotalW = collabW + 6.0f + 28.0f;
    const float rightStartX = std::max(centerX + capsuleW + 16.0f, ImGui::GetWindowWidth() - rightTotalW - 12.0f);
    ImGui::SetCursorPos({rightStartX, 7.0f});
    // Guardamos la posición en pantalla antes de dibujar el botón para pintar encima el puntito de estado.
    const bool collabActive = peerBridge.IsActive()
                                  ? (peerBridge.IsReady() && (collabServer.IsRunning() || collab.IsConnected()))
                                  : (collabServer.IsRunning() || collab.IsConnected());
    const bool collabPending =
        (peerBridge.IsActive() && !peerBridge.IsReady()) || collab.IsConnecting() || collab.IsReconnecting();
    const ImVec2 collabBtnPos = ImGui::GetCursorScreenPos();
    if (RebelUI::Button(collabLabel, {collabW, 28.0f}, RebelUI::Kind::Secondary, collabActive)) {
        ImGui::OpenPopup("CollabPopup");
    }
    // Puntito de estado a la izquierda del botón (verde = host/conectado, ámbar = conectando, gris = desconectado).
    const ImVec4 dotCol = collabActive ? pal.playGreen : collabPending ? pal.warnAmber : pal.textMuted;
    ImGui::GetWindowDrawList()->AddCircleFilled({collabBtnPos.x + 11.0f, collabBtnPos.y + 14.0f}, 4.0f,
                                                ImGui::GetColorU32(dotCol), 12);
    // Dibuja el contenido del popup si está abierto.
    CollabPopUp();
    ImGui::SameLine(0.0f, 6.0f);
    if (RebelUI::IconButton("##PrefsBtn", RebelUI::Icon::Settings,
                            TR("Preferences (Colors & Language)", "Preferencias (Colores e Idioma)"), {28.0f, 28.0f},
                            RebelUI::Kind::Secondary, showPreferences)) {
        showPreferences = !showPreferences;
    }

    ImGui::EndDisabled();
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // DockSpace
    const float statusBarHeight = 24.0f;
    const auto dock = ImGui::GetID("ZealEditorDockV2");
    if (!ImGui::DockBuilderGetNode(dock) || resetLayout) {
        resetLayout = false;
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(
            dock, {ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - statusBarHeight});
        ImGuiID center = dock, left = 0, right = 0, bottom = 0, console = 0;
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, .18f, &left, &center);
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, .27f, &right, &center);
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, .30f, &bottom, &center);
        ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, .32f, &console, &bottom);
        ImGui::DockBuilderDockWindow("###Hierarchy", left);
        ImGui::DockBuilderDockWindow("###SceneSettings", right);
        ImGui::DockBuilderDockWindow("###Inspector", right);
        ImGui::DockBuilderDockWindow("###Scene", center);
        ImGui::DockBuilderDockWindow("###Assets", bottom);
        ImGui::DockBuilderDockWindow("###Console", console);
        ImGui::DockBuilderFinish(dock);
    }
    ImGui::DockSpace(dock, {0, -statusBarHeight});

    // Sleek Status Bar at the bottom
    ImGui::SetCursorPos({0, ImGui::GetWindowHeight() - statusBarHeight});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgMenu);
    ImGui::BeginChild("StatusBar", {0, statusBarHeight}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        draw->AddLine(p, {p.x + ImGui::GetWindowWidth(), p.y}, ImGui::GetColorU32(pal.borderSubtle), 1.0f);
    }
    ImGui::SetCursorPos({12, 4});
    const float fps = ImGui::GetIO().Framerate;
    const float ms = fps > 0.0f ? ZealConstants::Time::MillisecondsPerSecond / fps : 0.0f;
    const auto& activeScene = playing ? playScene : scene;
    const auto* selObj = activeScene.Find(selection.Active());
    ImGui::TextColored(pal.textPrimary, "FPS: %.1f", fps);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(pal.textMuted, "(%.1f ms)  |  %zu %s  |  %s: %s", ms, activeScene.objects.size(),
                       TR("Objects", "Objetos"), TR("Selected", "Seleccionado"),
                       selObj ? selObj->name.c_str() : TR("None", "Ninguno"));

    // Right status shortcuts: Profiler live toggle + Accent preset + Language quick toggle
    const RenderStats& statusStats = renderer.Stats();
    char profilerBtnBuf[ZealConstants::Buffers::Editor::ProfilerBtnBufCapacity]{};
    std::snprintf(profilerBtnBuf, sizeof(profilerBtnBuf), "Profiler  GPU %.1fms", statusStats.totalGpuMs);
    EditorPanel* profilerPanel = FindPanel("Profiler");
    const bool profilerOpen = (profilerPanel != nullptr && profilerPanel->open);
    const std::string accentText = std::string(TR("Accent: ", "Acento: ")) + PresetName(prefs.themePreset);
    const char* langText = prefs.language == EditorLanguage::Spanish ? "ES / EN" : "EN / ES";
    const float rightStatusW = ImGui::CalcTextSize(profilerBtnBuf).x + ImGui::CalcTextSize(accentText.c_str()).x +
                               ImGui::CalcTextSize(langText).x + 76.0f;
    ImGui::SameLine();
    const float targetX = ImGui::GetWindowWidth() - rightStatusW - 10.0f;
    if (targetX > ImGui::GetCursorPosX() + 12.0f) {
        ImGui::SetCursorPos({targetX, 2.0f});
        if (RebelUI::Button(profilerBtnBuf, {0.0f, 20.0f}, RebelUI::Kind::Toggle, profilerOpen)) {
            if (profilerPanel != nullptr) {
                profilerPanel->open = !profilerPanel->open;
                if (profilerPanel->open) {
                    ImGui::SetWindowFocus("###Profiler");
                }
            }
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::Button(accentText.c_str(), {0.0f, 20.0f}, RebelUI::Kind::Utility)) {
            showPreferences = true;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::Button(langText, {0.0f, 20.0f}, RebelUI::Kind::Utility)) {
            prefs.language =
                (prefs.language == EditorLanguage::English) ? EditorLanguage::Spanish : EditorLanguage::English;
            prefs.Save();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    PreferencesWindow();
    SceneChangeDialog();
    ImGui::End();
}


void Editor::Shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    // Always allow Ctrl+K to toggle the Command Palette
    if (io.KeyCtrl && !io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
        actions.Trigger("edit.command_palette");
        return;
    }
    // Always allow F7 to toggle the live Profiler even during Play Mode
    if (!io.WantTextInput && !commandPaletteOpen && ImGui::IsKeyPressed(ImGuiKey_F7, false)) {
        if (EditorPanel* profPanel = FindPanel("Profiler")) {
            profPanel->open = !profPanel->open;
            if (profPanel->open) {
                ImGui::SetWindowFocus("###Profiler");
            }
        }
        return;
    }
    // Always allow Ctrl+P / Ctrl+Shift+P / Ctrl+Alt+P even while playing
    if (io.KeyCtrl && !io.WantTextInput && !commandPaletteOpen && ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        if (io.KeyAlt && !io.KeyShift) {
            actions.Trigger("play.step");
            return;
        }
        if (io.KeyShift && !io.KeyAlt) {
            actions.Trigger("play.pause");
            return;
        }
        if (!io.KeyShift && !io.KeyAlt) {
            actions.Trigger("play.toggle");
            return;
        }
    }
    const bool blocked = animationFocused || commandPaletteOpen || buildGameDialog.IsOpen() || playing || io.WantTextInput ||
                         ImGui::IsAnyItemActive() || navigating || ImGuizmo::IsUsing();
    ActionRegistryUI::ProcessShortcuts(actions, blocked);
}

void Editor::Frame(float dt) {
    animationCpuMs = 0.f;
    studioGpuMs = 0.f;
    animationFocused = false;
    const std::chrono::steady_clock::time_point frameStart = std::chrono::steady_clock::now();
    float wallFrameMs = dt * ZealConstants::Time::MillisecondsPerSecond;
    if (hasLastFrameStartTime) {
        wallFrameMs = std::chrono::duration<float, std::milli>(frameStart - lastFrameStartTime).count();
    }
    lastFrameStartTime = frameStart;
    hasLastFrameStartTime = true;
    lastSimCpuMs = 0.0f;

    if (pingHighlightTimer > 0.0f) {
        pingHighlightTimer = std::max(0.0f, pingHighlightTimer - dt);
    }
    if (cameraSpeedHudTimer > 0.0f) {
        cameraSpeedHudTimer = std::max(0.0f, cameraSpeedHudTimer - dt);
    }
    TickAutosave(dt);
    if (nativeWindow != nullptr && csgState.activeLeaseGroupId != 0 &&
        glfwGetWindowAttrib(nativeWindow, GLFW_FOCUSED) == GLFW_FALSE) {
        EndCsgGroupEditLease();
    }
    PollCollab();
    PumpScheduledCsgRebuilds(glfwGetTime());
    PollScriptBuild();
    PollScriptWatch(dt);
    PrepareResources();
    ImGuizmo::BeginFrame();
    Shell();
    if (LoadingFrame())
        return;

    if (!playing && previewDayNightInEditor && scene.dayNight.enabled) {
        scene.UpdateDayNight(dt);
    }
    renderer.ApplySceneLighting(RenderScene().lighting);

    for (const std::unique_ptr<EditorPanel>& panel : panels) {
        if (!panel->open) {
            continue;
        }
        const bool disablePanel = playing && panel->DisableDuringPlay();
        if (disablePanel) {
            ImGui::BeginDisabled(true);
        }
        panel->Draw(*this, dt);
        if (disablePanel) {
            ImGui::EndDisabled();
        }
    }

    ActionRegistryUI::DrawCommandPalette(actions, commandPaletteOpen, commandPaletteFilter,
                                         sizeof(commandPaletteFilter));
    buildGameDialog.Draw(assets.Root(), engineRoot, assets, [this](const std::string& msg, bool ok) {
        Log(msg);
        Notify(msg, ok ? ToastKind::Success : ToastKind::Error, ok ? 3.5f : 5.0f);
    });

    Shortcuts();
    for (const std::unique_ptr<EditorPanel>& panel : panels) {
        if (panel->open) {
            panel->Shortcuts(*this);
        }
    }

    if (playing) {
        audioEngine.SyncScene(playScene, assets, paused);
    }

    // Finalize pending Remember() diffs once active widget drags finish
    if (pendingSnapshot.has_value() && !ImGui::IsAnyItemActive()) {
        CommitPendingSnapshot();
    }
    if (!ImGui::IsAnyItemActive() && !ImGuizmo::IsUsing()) {
        history.BreakMergeChain();
    }
    toasts.UpdateAndDraw(dt);

    // Record per-frame CPU, GPU, RAM, and VRAM telemetry for the live Profiler panel
    const std::chrono::steady_clock::time_point frameEnd = std::chrono::steady_clock::now();
    const float cpuActiveMs = std::chrono::duration<float, std::milli>(frameEnd - frameStart).count();
    const RenderStats& rStats = renderer.Stats();

    const Zeal::Platform::MemorySnapshot memSnap = Zeal::Platform::QueryMemorySnapshot();
    vramPollTimer += dt;
    if (vramPollTimer >= 0.10f) {
        vramPollTimer = 0.0f;
        cachedVramStats = renderer.QueryVramStats();
        if (!cachedVramStats.gpuName.empty()) {
            profiler.SetGpuName(cachedVramStats.gpuName);
        }
    }

    constexpr float kBytesToMb = 1.0f / (1024.0f * 1024.0f);
    ProfilerFrameSample sample;
    sample.frameTotalMs = std::max(0.01f, wallFrameMs);
    sample.fps = ZealConstants::Time::MillisecondsPerSecond / sample.frameTotalMs;
    sample.cpuActiveMs = cpuActiveMs;
    sample.simCpuMs = lastSimCpuMs;
    sample.animationCpuMs = animationCpuMs;
    sample.studioGpuMs = studioGpuMs;
    sample.skinMatrices = rStats.skinMatrices;
    sample.activeMorphs = rStats.activeMorphs;
    sample.renderCpuMs = rStats.cpuRenderSubmitMs;
    sample.uiCpuMs = std::max(0.0f, cpuActiveMs - sample.simCpuMs - sample.renderCpuMs);

    sample.gpuTotalMs = rStats.totalGpuMs;
    sample.gpuShadowsMs = rStats.shadowsMs;
    sample.gpuPrepassMs = rStats.prepassMs;
    sample.gpuSsaoMs = rStats.ssaoMs;
    sample.gpuSceneMs = rStats.sceneMs;
    sample.gpuPostFxMs = rStats.postFxMs;

    sample.drawCalls = rStats.drawCalls;
    sample.impostorDraws = rStats.impostorDraws;
    sample.sceneObjects = static_cast<std::uint32_t>(RenderScene().objects.size());
    sample.cullStats = rStats.cullStats;

    sample.ramProcessMb = static_cast<float>(memSnap.processWorkingSetBytes) * kBytesToMb;
    sample.ramPrivateMb = static_cast<float>(memSnap.processPrivateBytes) * kBytesToMb;
    const std::uint64_t sysUsedBytes = memSnap.systemTotalBytes > memSnap.systemAvailableBytes
        ? (memSnap.systemTotalBytes - memSnap.systemAvailableBytes) : 0ull;
    sample.ramSystemUsedMb = static_cast<float>(sysUsedBytes) * kBytesToMb;
    sample.ramSystemTotalMb = static_cast<float>(memSnap.systemTotalBytes) * kBytesToMb;

    sample.vramSupported = cachedVramStats.hardwareSupported;
    sample.vramProcessMb = static_cast<float>(cachedVramStats.processUsedBytes) * kBytesToMb;
    sample.vramUsedMb = static_cast<float>(cachedVramStats.usedBytes) * kBytesToMb;
    sample.vramTotalMb = static_cast<float>(cachedVramStats.totalBytes) * kBytesToMb;
    sample.vramAvailableMb = static_cast<float>(cachedVramStats.availableBytes) * kBytesToMb;
    sample.playMode = playing;

    profiler.PushSample(sample);
}

void Editor::CapturePlayerInput() {
    if (!playing || !playerController || paused)
        return;
    auto& io = ImGui::GetIO();
    restoreKeyboardNav = (io.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    playerCaptured = true;
    rawMouseReady = false;
    navigating = false;
    if (nativeWindow) {
        glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported())
            glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
}

void Editor::ReleasePlayerInput() {
    if (!playerCaptured)
        return;
    playerCaptured = false;
    rawMouseReady = false;
    playerInput = PlayerInput{};
    auto& io = ImGui::GetIO();
    io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
    if (restoreKeyboardNav)
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (nativeWindow) {
        if (glfwRawMouseMotionSupported())
            glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

void Editor::SyncCursorLock() {
    // If the built-in FPS PlayerController owns cursor capture let it manage GLFW cursor mode.
    if (playerCaptured) {
        scriptCursorLocked = false;
        return;
    }

    const bool wantLock = playing && !paused && scriptInput.IsCursorLocked();
    if (wantLock == scriptCursorLocked) {
        return;
    }

    scriptCursorLocked = wantLock;
    inputReader.ResetMouse();

    ImGuiIO& io = ImGui::GetIO();
    if (wantLock) {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
        if (nativeWindow != nullptr) {
            glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            if (glfwRawMouseMotionSupported()) {
                glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
            }
        }
    } else {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        if (nativeWindow != nullptr) {
            if (glfwRawMouseMotionSupported()) {
                glfwSetInputMode(nativeWindow, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
            }
            glfwSetInputMode(nativeWindow, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        }
    }
}

void Editor::UpdateEditSkinPalettes() {
    skinPalettes.clear();
    for (GameObject& object : scene.objects) {
        if (!object.skinnedMesh || !object.skinnedMesh->enabled || object.skinnedMesh->modelAsset.empty())
            continue;
        object.skinnedMesh->morphWeights.clear();
        if (!object.animator || !object.animator->enabled)
            continue;
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
        if (!asset)
            continue;
        AnimatorInstance& preview = animators[object.id];
        if (Animator::PreviewAtTime(object, preview, assets, *asset)) {
            object.skinnedMesh->morphWeights = preview.morphWeights;
            skinPalettes[object.id] = preview.GetSkinMatrices();
        }
    }
}

void Editor::UpdateParticles(const Scene& targetScene, float dt) {
    particleBatches.clear();
    std::unordered_set<uint32_t> aliveEmitters;
    struct SortedBatch {
        float distSq = 0.0f;
        ParticleRenderBatch batch;
    };
    std::vector<SortedBatch> sorted;

    for (const GameObject& object : targetScene.objects) {
        if (!object.particleSystem || !object.particleSystem->enabled || !targetScene.IsVisible(object.id)) {
            continue;
        }
        aliveEmitters.insert(object.id);
        const ParticleSystemComponent& ps = *object.particleSystem;
        ParticleSystemRuntime& rt = particleRuntimes[object.id];
        const float stepDt = playing
            ? (paused ? dt : Time::DeltaTimeFor(ps.timeChannel, object.timeScale))
            : dt;
        const glm::mat4 world = targetScene.WorldMatrix(object.id);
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
            return !a.batch.additiveBlend;
        }
        return a.distSq > b.distSq;
    });
    particleBatches.reserve(sorted.size());
    for (SortedBatch& sb : sorted) {
        particleBatches.push_back(std::move(sb.batch));
    }
}

