#include <utility>
#include "Editor.h"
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
#include <functional>
#include <chrono>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "CollabCommand.h"
#include "Debug.h"
#include "ScriptInspector.h"
#include <ZealTime.h>

#pragma comment(lib, "Comdlg32.lib")
#pragma comment(lib, "Advapi32.lib")

namespace {
std::string SafeName(const char* name) {
    std::string result;
    for (const unsigned char c : std::string(name))
        if (std::isalnum(c) || c == '_' || c == '-' || c == ' ')
            result += static_cast<char>(c);
    while (!result.empty() && result.back() == ' ')
        result.pop_back();
    if (result.empty() || result.size() > 100)
        throw std::runtime_error("Enter a valid name.");
    return result;
}

bool Contains(std::string text, std::string term) {
    auto lower = [](std::string& s) {
        for (char& c : s)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    lower(text);
    lower(term);
    return text.find(term) != std::string::npos;
}

ImFont* DisplayFont() {
    for (auto* font : ImGui::GetIO().Fonts->Fonts)
        if (std::strcmp(font->GetDebugName(), "EditorDisplay") == 0)
            return font;
    return ImGui::GetFont();
}

ImFont* BoldFont() {
    for (auto* font : ImGui::GetIO().Fonts->Fonts)
        if (std::strcmp(font->GetDebugName(), "EditorBold") == 0)
            return font;
    return ImGui::GetFont();
}

void SectionLabel(const char* index, const char* title) {
    const auto pal = ZealUI::BuildPalette();
    auto p = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(p, {p.x + 3, p.y + 20}, ImGui::GetColorU32(pal.accent), 1.5f);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12);
    ImGui::TextColored(pal.accentHover, "%s", index);
    ImGui::SameLine();
    ImGui::PushFont(DisplayFont());
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::Spacing();
}

bool ToolChoice(const char* label, bool active, float width) {
    return RebelUI::Button(label, {width, 26}, RebelUI::Kind::Toggle, active);
}

} // namespace
void ConfigureEditorFonts() {
    auto& io = ImGui::GetIO();
    const ImWchar* latin = io.Fonts->GetGlyphRangesDefault();
    if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf"))
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 15.5f, nullptr, latin);
    else
        io.Fonts->AddFontDefault();
    if (std::filesystem::exists("C:/Windows/Fonts/segoeuib.ttf")) {
        ImFontConfig bold;
        Zeal::Platform::CopyString(bold.Name, "EditorBold");
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeuib.ttf", 15.5f, &bold, latin);
    }
    if (std::filesystem::exists("C:/Windows/Fonts/bahnschrift.ttf")) {
        ImFontConfig display;
        Zeal::Platform::CopyString(display.Name, "EditorDisplay");
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/bahnschrift.ttf", 19.f, &display, latin);
    }
    if (std::filesystem::exists("C:/Windows/Fonts/tahoma.ttf")) {
        ImFontConfig classic;
        Zeal::Platform::CopyString(classic.Name, "BuyClassic");
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/tahoma.ttf", 15.f, &classic, latin);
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
    if (!scene.objects.empty() && !scene.Find(selected)) {
        selected = scene.objects.front().id;
        for (const auto& object : scene.objects)
            if (object.name == "Orange Box" || object.name == "Caja naranja") {
                selected = object.id;
                break;
            }
    }
    camera.LookAt(glm::vec3(0, 1, 0));
    RestoreSceneView();
    const auto name = scenePath.stem().string();
    Zeal::Platform::CopyString(sceneName, name);
    Log("Editor ready. Drag a model from Assets into the Scene view.");
}

void Editor::OpenScript(const std::string& key) {
    const auto file = assets.Path(key);
    if (!std::filesystem::is_regular_file(file)) {
        Log("Script not found: " + key);
        return;
    }
    const std::string& editorPref = ZealUI::Preferences().externalCodeEditor;
    if (!editorPref.empty()) {
        if (!Zeal::Platform::OpenFileWithApplication(file, std::filesystem::u8path(editorPref))) {
            Log("Could not launch the selected editor. Choose another under Edit > External Code Editor.");
        }
        return;
    }
    if (!Zeal::Platform::OpenFileWithApplication(file)) {
        Log("Could not open " + key + " in the code editor.");
    }
}

void Editor::Log(const std::string& text) {
    messages.push_back(text);
    if (messages.size() > 300)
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
    if (ok && selected != 0) {
        collabServer.SetHostSelectionLock(selected);
        lastSentLockId = selected;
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

    if (selected != 0) {
        collabServer.SetHostSelectionLock(selected);
        lastSentLockId = selected;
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
    const uint32_t desired = (playing || selected == 0 || IsObjectLockedByOther(selected)) ? 0u : selected;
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
    if (nowSeconds - lastPresenceSentAt < 0.05)
        return; // Cap at ~20 Hz

    const glm::vec3 camPos = camera.position;
    const glm::vec3 camFwd = camera.Forward();
    bool hasPtr = false;
    glm::vec3 ptrPos(0.0f);

    if (viewportHovered && !navigating && !ImGuizmo::IsUsing() && sceneSize.x > 1.0f && sceneSize.y > 1.0f) {
        const auto& io = ImGui::GetIO();
        const int px = static_cast<int>((io.MousePos.x - sceneOrigin.x) / sceneSize.x * renderer.Width());
        const int py =
            renderer.Height() - 1 - static_cast<int>((io.MousePos.y - sceneOrigin.y) / sceneSize.y * renderer.Height());
        if (const auto hit = renderer.SurfacePoint(px, py, camera)) {
            hasPtr = true;
            ptrPos = *hit;
        } else {
            const glm::vec3 groundPt = PlacementPoint(io.MousePos);
            if (glm::length(groundPt - camPos) < 120.0f) {
                hasPtr = true;
                ptrPos = groundPt;
            }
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
    p.hasPointer = hasPtr;
    p.pointerPos = ptrPos;

    if (collabServer.IsRunning()) {
        collabServer.BroadcastHostPresence(p);
    } else if (collab.IsConnected()) {
        collab.SendPresence(p);
    }
}

void Editor::DrawCollabOverlays(double nowSeconds) {
    if (playing || !IsInCollabSession() || sceneSize.x < 1.0f || sceneSize.y < 1.0f)
        return;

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
        const ImU32 wireCol =
            IM_COL32(static_cast<int>(owner.color.x * 255.0f), static_cast<int>(owner.color.y * 255.0f),
                     static_cast<int>(owner.color.z * 255.0f), 235);
        static constexpr int edges[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7},
                                             {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto& e : edges) {
            drawLine3D(corners[e[0]], corners[e[1]], wireCol, 2.2f);
        }

        ImVec2 labelScreen{};
        if (project(topCenter + glm::vec3(0.0f, 0.2f, 0.0f), labelScreen)) {
            drawTag(labelScreen, owner.name, owner.color, 1.0f);
        }
    }

    // 2. Remote Peer Cameras & 3D Pointers
    for (const auto& [peerId, presence] : CollabPresences()) {
        if (peerId == 0 || peerId == localId)
            continue;
        const double age = nowSeconds - presence.lastSeenTime;
        if (age > 15.0)
            continue;
        const float connAlpha = age < 10.0 ? 1.0f : static_cast<float>(std::clamp((15.0 - age) / 5.0, 0.0, 1.0));
        if (connAlpha <= 0.01f)
            continue;

        const CollabPeerInfo peer = findPeer(peerId);
        const ImU32 camCol = IM_COL32(static_cast<int>(peer.color.x * 255.0f), static_cast<int>(peer.color.y * 255.0f),
                                      static_cast<int>(peer.color.z * 255.0f), static_cast<int>(235.0f * connAlpha));

        if (showCollabCameras) {
            const glm::vec3 fwd = glm::normalize(presence.camForward);
            const glm::vec3 worldUp =
                std::abs(fwd.y) > 0.96f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::vec3 right = glm::normalize(glm::cross(fwd, worldUp));
            const glm::vec3 up = glm::normalize(glm::cross(right, fwd));

            const float distToMe = glm::length(presence.camPos - camera.position);
            const float s = std::clamp(distToMe * 0.09f, 0.35f, 1.8f);
            const glm::vec3 apex = presence.camPos;
            const glm::vec3 farCenter = apex + fwd * (s * 1.15f);
            const float hw = s * 0.58f;
            const float hh = s * 0.36f;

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
            const glm::vec3 upTip = farCenter + up * (hh + s * 0.24f);
            drawLine3D(fTL + right * (hw * 0.45f), upTip, camCol, 1.8f);
            drawLine3D(fTR - right * (hw * 0.45f), upTip, camCol, 1.8f);

            ImVec2 camScreen{};
            if (project(apex, camScreen)) {
                draw->AddCircleFilled(camScreen, 4.5f, camCol, 14);
                if (showCollabNames) {
                    drawTag({camScreen.x, camScreen.y - 6.0f}, peer.name, peer.color, connAlpha);
                }
            }
        }

        if (showCollabPointers && presence.hasPointer) {
            const double ptrAge = nowSeconds - presence.lastPointerTime;
            if (ptrAge < 4.0) {
                const float ptrAlpha =
                    connAlpha * (ptrAge < 2.5 ? 1.0f : static_cast<float>(std::clamp((4.0 - ptrAge) / 1.5, 0.0, 1.0)));
                const ImU32 ptrCol =
                    IM_COL32(static_cast<int>(peer.color.x * 255.0f), static_cast<int>(peer.color.y * 255.0f),
                             static_cast<int>(peer.color.z * 255.0f), static_cast<int>(245.0f * ptrAlpha));
                const glm::vec3 pinTop = presence.pointerPos + glm::vec3(0.0f, 0.45f, 0.0f);
                drawLine3D(presence.pointerPos, pinTop, ptrCol, 2.0f);

                ImVec2 ptScreen{};
                if (project(presence.pointerPos, ptScreen)) {
                    draw->AddCircleFilled(ptScreen, 4.5f, ptrCol, 16);
                    draw->AddCircle(ptScreen, 8.5f, ptrCol, 16, 1.5f);
                }
                if (showCollabNames) {
                    ImVec2 topScreen{};
                    if (project(pinTop, topScreen)) {
                        drawTag(topScreen, peer.name, peer.color, ptrAlpha);
                    }
                }
            }
        }
    }

    draw->PopClipRect();
}

void Editor::PollCollab() {
    const double nowSeconds = glfwGetTime();

    std::vector<std::string> serverLogs;
    bool serverModified = false;
    collabServer.Poll(scene, !playing, nowSeconds, serverModified, serverLogs);
    for (const std::string& msg : serverLogs) {
        Log(msg);
    }
    if (serverModified) {
        dirty = true;
        if (selected && !scene.Find(selected))
            selected = 0;
    }

    std::vector<CollabMessage> incoming;
    std::vector<std::string> logs;
    collab.Poll(nowSeconds, incoming, logs);

    for (const std::string& msg : logs) {
        Log(msg);
    }

    if (!playing) {
        for (const CollabMessage& msg : incoming) {
            if (msg.kind == CollabMessageKind::SceneSnapshot) {
                scene = msg.scene;
                if (selected && !scene.Find(selected)) {
                    selected = scene.objects.empty() ? 0 : scene.objects.front().id;
                }
                dirty = true;
                Log("Collab: synced scene snapshot (" + std::to_string(scene.objects.size()) + " objects).");
            } else if (ApplyCollabMessage(scene, msg)) {
                dirty = true;
                if (msg.kind == CollabMessageKind::DeleteObject && selected && !scene.Find(selected)) {
                    selected = 0;
                }
            }
        }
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

            // Presence view toggles (Feature #3)
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::Checkbox(TR("Cameras", "Cámaras"), &showCollabCameras);
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::Checkbox(TR("Pointers", "Punteros"), &showCollabPointers);
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::Checkbox(TR("Names", "Nombres"), &showCollabNames);
            ImGui::Spacing();
        }

        if (hosting) {
            if (RebelUI::Button(TR("Sync Scene to All", "Sincronizar escena"), {panelW, 28.0f},
                                RebelUI::Kind::Secondary)) {
                SendSceneSnapshotToCollab();
                Log("Collab Host pushed full scene snapshot to clients.");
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
        ImGui::Spacing();

        // Mode switcher: IP / VPN  |  Session Code (PeerJS)
        const float halfW = (panelW - 6.0f) * 0.5f;
        if (RebelUI::Button("IP / VPN", {halfW, 26.0f}, RebelUI::Kind::Toggle, collabMode == 0)) {
            collabMode = 0;
            collabError.clear();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Session Code", "Código sesión"), {halfW, 26.0f}, RebelUI::Kind::Toggle,
                            collabMode == 1)) {
            collabMode = 1;
            collabError.clear();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (collabMode == 0) {
            // IP / VPN Direct TCP Mode
            ImGui::SetNextItemWidth(170.0f);
            ImGui::InputInt(TR("Port", "Puerto"), &collabPort, 1, 100);
            collabPort = std::clamp(collabPort, 1, 65535);

            ImGui::Spacing();
            ImGui::PushFont(BoldFont());
            ImGui::TextUnformatted(TR("Host", "Anfitrión (Host)"));
            ImGui::PopFont();
            ImGui::TextDisabled("%s",
                                TR("Others connect to your open scene.", "Los demás se conectan a tu escena abierta."));
            if (RebelUI::Button(TR("Start Host", "Iniciar Host"), {panelW, 28.0f}, RebelUI::Kind::Primary)) {
                HostCollab(static_cast<std::uint16_t>(collabPort));
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushFont(BoldFont());
            ImGui::TextUnformatted(TR("Client", "Cliente"));
            ImGui::PopFont();
            ImGui::SetNextItemWidth(170.0f);
            ImGui::InputText(TR("Host Address", "IP del Host"), collabHost, sizeof(collabHost));
            if (RebelUI::Button(TR("Join", "Entrar"), {panelW, 28.0f}, RebelUI::Kind::Secondary)) {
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
                HostCollabByCode();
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
                JoinCollabByCode(collabJoinCode);
            }

            ImGui::Spacing();
            if (ImGui::TreeNode(TR("Advanced (Signaling / TURN)", "Avanzado (Signaling / TURN)"))) {
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("Signaling", "Servidor"), peerSignalHost, sizeof(peerSignalHost));
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputInt(TR("Sig. Port", "Puerto"), &peerSettings.signalingPort);
                peerSettings.signalingPort = std::clamp(peerSettings.signalingPort, 1, 65535);
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("Path", "Ruta"), peerSignalPath, sizeof(peerSignalPath));
                ImGui::Checkbox("TLS", &peerSettings.secure);
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText("STUN", peerStunUrl, sizeof(peerStunUrl));
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText("TURN URL", peerTurnUrl, sizeof(peerTurnUrl));
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("TURN User", "Usuario"), peerTurnUser, sizeof(peerTurnUser));
                ImGui::SetNextItemWidth(160.0f);
                ImGui::InputText(TR("TURN Pass", "Clave"), peerTurnCred, sizeof(peerTurnCred),
                                 ImGuiInputTextFlags_Password);
                ImGui::Checkbox(TR("Relay only", "Solo relay"), &peerSettings.relayOnly);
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
        if (ImGui::SliderFloat("##SurfaceLift", &prefs.surfaceLift, -0.025f, 0.055f, "%.3f")) {
            changed = true;
        }

        RebelUI::PropertyLabel(TR("Corner Rounding", "Redondeo"));
        if (ImGui::SliderFloat("##Rounding", &prefs.rounding, 2.0f, 8.0f, "%.0f px")) {
            changed = true;
        }
        ImGui::EndTable();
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
    selected = 0;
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
    selected = cube("Orange Box", {2.4f, .75f, 1.8f}, {1.5f, 1.5f, 1.5f}, {.92f, .42f, .13f, 1});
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
    undo.clear();
    redo.clear();
    dirty = false;
    if (scene.objects.size() > 4)
        selected = scene.objects[4].id;
}

void Editor::Remember() {
    undo.push_back({scene, selected});
    if (undo.size() > 100)
        undo.erase(undo.begin());
    redo.clear();
    dirty = true;
}

void Editor::Undo() {
    if (undo.empty())
        return;
    const Scene previous = scene;
    redo.push_back({scene, selected});
    scene = std::move(undo.back().scene);
    selected = undo.back().selected;
    undo.pop_back();
    dirty = true;
    preloadNeeded = interactiveLoading;
    loadCancelled = false;
    scene.SetIdNamespace(IsInCollabSession() ? CollabLocalPeerId() : 0u);
    PreserveLockedObjectsAndSyncDiff(previous);
}

void Editor::Redo() {
    if (redo.empty())
        return;
    const Scene previous = scene;
    undo.push_back({scene, selected});
    scene = std::move(redo.back().scene);
    selected = redo.back().selected;
    redo.pop_back();
    dirty = true;
    preloadNeeded = interactiveLoading;
    loadCancelled = false;
    scene.SetIdNamespace(IsInCollabSession() ? CollabLocalPeerId() : 0u);
    PreserveLockedObjectsAndSyncDiff(previous);
}

uint32_t Editor::AddMesh(const std::string& key, const glm::vec3& point) {
    std::string ext = std::filesystem::path(key).extension().string();
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".glb" || ext == ".gltf") {
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(key);
        GameObject o;
        o.mesh.clear();
        o.name = std::filesystem::path(key).stem().string();
        o.skinnedMesh = SkinnedMeshRendererComponent{};
        o.skinnedMesh->modelAsset = key;
        o.skinnedMesh->texture = assets.MatchingTexture(key);
        if (asset) {
            if (!asset->clips.empty()) {
                o.animator = AnimatorComponent{};
                o.animator->clipName = asset->clips.front().name;
                o.animator->loop = true;
                o.animator->playing = true;
            }
            const auto extent = asset->boundsMax - asset->boundsMin;
            const float size = std::max({extent.x, extent.y, extent.z, 0.001f});
            const float scale = 2.0f / size;
            o.transform.scale = glm::vec3(scale);
            const auto center = (asset->boundsMin + asset->boundsMax) * 0.5f;
            o.transform.position = point - glm::vec3(center.x, asset->boundsMin.y, center.z) * scale;
        } else {
            o.transform.position = point;
        }
        selected = scene.Add(std::move(o));
        SendObjectToCollab(selected);
        return selected;
    }

    const Model& model = assets.GetModel(key);
    GameObject o;
    o.mesh = key;
    o.collider = ColliderComponent{};
    o.collider->type = key == "builtin:cube" ? ColliderType::Box : ColliderType::Mesh;
    o.name = key == "builtin:cube" ? "Cube" : std::filesystem::path(key).stem().string();
    o.texture = assets.MatchingTexture(key);
    const auto extent = model.Max() - model.Min();
    const float size = std::max({extent.x, extent.y, extent.z, .001f});
    const float scale = key == "builtin:cube" ? 1.f : 2.f / size;
    o.transform.scale = glm::vec3(scale);
    const auto center = (model.Min() + model.Max()) * .5f;
    o.transform.position = point - glm::vec3(center.x, model.Min().y, center.z) * scale;
    selected = scene.Add(std::move(o));
    SendObjectToCollab(selected);
    return selected;
}

uint32_t Editor::CreatePlayer() {
    if (scene.objects.size() >= 10000) {
        Log("Object limit reached.");
        return 0;
    }
    Remember();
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
    for (auto& object : scene.objects) {
        if (object.camera && object.camera->main && !IsObjectLockedByOther(object.id)) {
            object.camera->main = false;
            updatedCameras.push_back(object.id);
        }
    }
    selected = scene.Add(std::move(player));
    for (uint32_t camId : updatedCameras)
        SendObjectToCollab(camId);
    SendObjectToCollab(selected);
    return selected;
}

void Editor::DuplicateSelection() {
    const auto* object = scene.Find(selected);
    if (!object)
        return;
    if (IsObjectLockedByOther(selected)) {
        const auto owner = CollabLockOwnerInfo(selected);
        Log("Cannot duplicate: locked by " + (owner ? owner->name : std::string("another user")) + ".");
        return;
    }
    std::vector<GameObject> copies{*object};
    std::unordered_set<uint32_t> collected{selected};
    for (size_t i = 0; i < copies.size(); ++i)
        for (const auto& child : scene.objects)
            if (child.parent == copies[i].id && collected.insert(child.id).second)
                copies.push_back(child);
    if (scene.objects.size() + copies.size() > 10000) {
        Log("Object limit reached.");
        return;
    }
    Remember();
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
    selected = root;
    for (uint32_t createdId : createdIds)
        SendObjectToCollab(createdId);
}

void Editor::SelectSingle(uint32_t id) {
    selected = id;
    multiSelection.clear();
    if (id != 0) {
        multiSelection.push_back(id);
    }
}

void Editor::ToggleSelection(uint32_t id) {
    if (id == 0) {
        return;
    }

    // Ensure the primary selected object is tracked before toggling a second one
    if (selected != 0 && std::find(multiSelection.begin(), multiSelection.end(), selected) == multiSelection.end()) {
        multiSelection.push_back(selected);
    }

    const auto it = std::find(multiSelection.begin(), multiSelection.end(), id);
    if (it != multiSelection.end()) {
        multiSelection.erase(it);
        selected = multiSelection.empty() ? 0 : multiSelection.back();
    } else {
        multiSelection.push_back(id);
        selected = id;
    }
}

bool Editor::IsSelected(uint32_t id) const {
    if (id == 0) {
        return false;
    }
    if (selected == id) {
        return true;
    }
    return std::find(multiSelection.begin(), multiSelection.end(), id) != multiSelection.end();
}

std::vector<uint32_t> Editor::ActiveSelection() const {
    std::vector<uint32_t> result;
    for (std::size_t i = 0; i < multiSelection.size(); i++) {
        const uint32_t id = multiSelection[i];
        if (scene.Find(id) != nullptr && std::find(result.begin(), result.end(), id) == result.end()) {
            result.push_back(id);
        }
    }
    if (selected != 0 && scene.Find(selected) != nullptr &&
        std::find(result.begin(), result.end(), selected) == result.end()) {
        result.push_back(selected);
    }
    return result;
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
    if (scene.objects.size() + clipboard.size() > 10000) {
        Log("Object limit reached.");
        return;
    }

    Remember();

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

    multiSelection = pastedRoots;
    selected = pastedRoots.empty() ? 0 : pastedRoots.back();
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

    Remember();
    for (std::size_t i = 0; i < removable.size(); i++) {
        if (scene.Find(removable[i]) != nullptr) {
            scene.Remove(removable[i]);
            SendDeleteToCollab(removable[i]);
        }
    }
    SelectSingle(0);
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
    const auto* object = scene.Find(selected);
    if (!object)
        return;
    const auto world = scene.WorldMatrix(selected);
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
            std::filesystem::remove_all(file.parent_path());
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
        Log(e.what());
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
            if (!loadedSources || *loadedSources != buildingSources) {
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
            Log(error.what());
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
    scriptRunner.Clear();
    animators.clear();
    skinPalettes.clear();
    particleRuntimes.clear();
    particleBatches.clear();

    physicsAccumulator = 0.0f;
    physicsWorld.BuildFromScene(playScene);
    Physics::SetActiveWorld(&physicsWorld);

    for (const GameObject& object : playScene.objects) {
        if (object.skinnedMesh && object.skinnedMesh->enabled && !object.skinnedMesh->modelAsset.empty() &&
            object.animator && object.animator->enabled) {
            const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
            if (asset) {
                AnimatorInstance inst;
                const std::string clip = !object.animator->clipName.empty()
                                             ? object.animator->clipName
                                             : (!asset->clips.empty() ? asset->clips.front().name : std::string{});
                if (!clip.empty()) {
                    if (object.animator->playing) {
                        inst.Play(clip.c_str(), object.animator->loop, object.animator->speed);
                        if (object.animator->currentTime > 0.0f) {
                            inst.EvaluateAtTime(*asset, clip.c_str(), object.animator->currentTime,
                                                object.animator->loop);
                            inst.Play(clip.c_str(), object.animator->loop, object.animator->speed);
                        }
                    } else {
                        inst.EvaluateAtTime(*asset, clip.c_str(), object.animator->currentTime, object.animator->loop);
                    }
                    skinPalettes[object.id] = inst.GetSkinMatrices();
                }
                animators.emplace(object.id, std::move(inst));
            }
        }
    }

    for (const GameObject& object : playScene.objects) {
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
    editor->Log(std::string("Scene loaded in Play: ") + SceneManager::GetActiveSceneName());
}

void Editor::EnterPlay() {
    playScene = scene;
    editCamera = camera;
    playing = true;
    paused = false;
    scriptInput.Reset();
    SceneManager::Bind(&playScene, assets.Root(), &Editor::OnPlaySceneLoaded, this);
    SceneManager::SetActiveSceneName(scenePath.stem().string().c_str());
    SetupPlaySceneObjects();

    const GameObject* chosen = playScene.Find(playCameraId);
    if (chosen && chosen->player && chosen->player->enabled) {
        if (interactiveLoading) {
            physicsProgress = std::make_shared<PhysicsBuildProgress>();
            pendingPlayer = std::async(std::launch::async, [snapshot = playScene, root = assets.Root(), id = chosen->id,
                                                            progress = physicsProgress] {
                return std::make_unique<PlayerController>(snapshot, root, id, progress);
            });
            return;
        }
        try {
            playerController = std::make_unique<PlayerController>(playScene, assets.Root(), chosen->id);
            FinishPlayer();
        } catch (const std::exception& e) {
            playing = false;
            playScene = Scene{};
            camera = editCamera;
            Log(e.what());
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
    playScene = Scene{};
}

void Editor::TickPlay(float dt) {
    if (!playing || pendingPlayer.valid())
        return;
    if (paused && !stepOneFrame)
        return;

    // Step by a deterministic fixed timestep when frame-stepping while paused
    const float stepDt = stepOneFrame ? Time::FixedDeltaTime() : dt;
    stepOneFrame = false;

    // Complete any pending async scene transition on the main-thread frame boundary
    SceneManager::Pump();

    {
        const ScopedScriptInput input(scriptInput);
        scriptRunner.Step(stepDt);
    }

    // Step Jolt PhysicsWorld  fixed capped at 8 substeps to prevent spiral of death
    const float fixedStep = Time::FixedDeltaTime();
    if (fixedStep > 0.0f && stepDt > 0.0f) {
        physicsAccumulator += stepDt;
        int steps = 0;
        while (physicsAccumulator >= fixedStep && steps < 8) {
            physicsWorld.Step(playScene, fixedStep, &scriptRunner);
            physicsAccumulator -= fixedStep;
            steps++;
        }
    }

    playScene.UpdateDayNight(stepDt);

    // Advance skeletal animations during Play Mode
    for (GameObject& object : playScene.objects) {
        if (!object.skinnedMesh || !object.skinnedMesh->enabled || object.skinnedMesh->modelAsset.empty())
            continue;
        if (!object.animator || !object.animator->enabled)
            continue;
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
        if (!asset)
            continue;

        AnimatorInstance& inst = animators[object.id];
        if (!object.animator->clipName.empty() && inst.CurrentClip() != object.animator->clipName &&
            object.animator->playing) {
            inst.Play(object.animator->clipName.c_str(), object.animator->loop, object.animator->speed);
        }
        if (object.animator->playing) {
            inst.Update(*asset, object.animator->timeChannel, 1.0f);
            object.animator->currentTime = inst.CurrentTime();
        } else if (!object.animator->clipName.empty()) {
            inst.EvaluateAtTime(*asset, object.animator->clipName.c_str(), object.animator->currentTime,
                                object.animator->loop);
        }
        skinPalettes[object.id] = inst.GetSkinMatrices();
    }
    if (playerController) {
        playerController->Update(stepDt, playerInput);
        playerInput.jumpPressed = false;
        camera.position = playerController->Eye();
    }
    if (const auto* object = playScene.Find(playCameraId)) {
        const auto current = playScene.WorldMatrix(object->id);
        Transform world;
        world.position = playerController ? playerController->Feet() : camera.position;
        world.rotation = DirectionToRotation(playerController ? glm::vec3(camera.Forward().x, 0, camera.Forward().z)
                                                              : camera.Forward());
        world.scale = {glm::length(glm::vec3(current[0])), glm::length(glm::vec3(current[1])),
                       glm::length(glm::vec3(current[2]))};
        playScene.SetWorldMatrix(object->id, world.Matrix());
    }
}

void Editor::ToggleFlashlight() {
    auto& target = playing ? playScene : scene;
    bool available = false;
    for (auto& object : target.objects)
        if (object.light && object.light->type == LightType::Spot && object.light->followCamera) {
            available = true;
            break;
        }
    if (!available)
        return;
    if (!playing)
        Remember();
    for (auto& object : target.objects)
        if (object.light && object.light->type == LightType::Spot && object.light->followCamera)
            object.light->enabled = !object.light->enabled;
}

uint32_t Editor::CreateLight(LightType type) {
    if (scene.objects.size() >= 10000) {
        Log("Object limit reached.");
        return 0;
    }
    Remember();
    GameObject object;
    object.mesh.clear();
    object.light = LightComponent{};
    object.light->type = type;
    object.name = type == LightType::Directional ? "Directional Light"
                  : type == LightType::Point     ? "Point Light"
                                                 : "Spot Light";
    object.transform.position = camera.position + camera.Forward() * 3.f;
    object.transform.rotation = DirectionToRotation(camera.Forward());
    selected = scene.Add(std::move(object));
    SendObjectToCollab(selected);
    return selected;
}

void Editor::SaveScene() {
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
        assets.Scan();
        CaptureActiveSceneThumbnail();
        Log("Scene saved: " + scenePath.filename().string());
    } catch (const std::exception& e) {
        Log(e.what());
    }
}

void Editor::OpenScene(const std::filesystem::path& path) {
    if (dirty) {
        pendingPath = path;
        pendingNewScene = false;
        pendingClose = false;
        confirmSceneChange = true;
        return;
    }
    ReplaceScene(path, false);
}

void Editor::ReplaceScene(const std::filesystem::path& path, bool empty) {
    try {
        auto loaded = empty ? Scene{} : Scene::Load(path);
        Remember();
        scene = std::move(loaded);
        selected = 0;
        sceneThumbCaptured = false;
        preloadNeeded = interactiveLoading;
        loadCancelled = false;
        if (empty) {
            Zeal::Platform::CopyString(sceneName, "Untitled");
            dirty = true;
        } else {
            scenePath = path;
            const auto name = path.stem().string();
            Zeal::Platform::CopyString(sceneName, name);
            RestoreSceneView();
            if (!scene.objects.empty())
                selected = scene.objects.front().id;
            dirty = false;
            Log("Scene opened: " + path.filename().string());
        }
        SendSceneSnapshotToCollab();
    } catch (const std::exception& e) {
        Log(e.what());
    }
}

void Editor::RequestClose() {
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
    pendingProject = Project::Open(file);
    pendingProjectFolder.clear();
    pendingClose = false;
    projectChangeApproved = !dirty;
    confirmSceneChange = dirty;
}

void Editor::RequestNewProject(const std::filesystem::path& folder) {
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
        ReplaceScene(pendingPath, pendingNewScene);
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
    const auto* o = scene.Find(selected);
    if (!o)
        return;
    try {
        const auto path = assets.Root() / "Assets/Prefabs" / (SafeName(prefabName) + ".prefab");
        scene.SavePrefabSubtree(o->id, path);
        assets.Scan();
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

        Remember();

        selected = scene.InstantiatePrefab(prefab, spawnPos);

        if (prefab.objects.size() > 1) {
            SendSceneSnapshotToCollab();
        } else {
            SendObjectToCollab(selected);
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
                const auto selection =
                    Zeal::Platform::ShowSaveFileDialog("New Zeal Project - choose a parent folder and project name",
                                                       {"Zeal Projects (*.zeal)", "*.zeal"}, "zeal", &dialogError);
                if (selection) {
                    const std::filesystem::path name =
                        selection->extension() == ".zeal" ? selection->stem() : selection->filename();
                    RequestNewProject(selection->parent_path() / name);
                } else if (!dialogError.empty()) {
                    Log("Could not open the new project dialog: " + dialogError);
                }
            }
            if (ImGui::MenuItem(TR("Open Project...", "Abrir proyecto..."))) {
                std::string dialogError;
                const auto selection = Zeal::Platform::ShowOpenFileDialog(
                    "Open Zeal Project", {"Zeal Projects (*.zeal)", "*.zeal"}, &dialogError);
                if (selection) {
                    try {
                        RequestProjectChange(*selection);
                    } catch (const std::exception& error) {
                        Log(error.what());
                    }
                } else if (!dialogError.empty()) {
                    Log("Could not open the project picker: " + dialogError);
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Save Scene", "Guardar escena"), "Ctrl+S"))
                SaveScene();
            if (ImGui::MenuItem(TR("Browse Scenes", "Ver escenas"))) {
                assetTab = 4;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("New Scene", "Nueva escena"))) {
                if (dirty) {
                    pendingNewScene = true;
                    pendingClose = false;
                    pendingPath.clear();
                    confirmSceneChange = true;
                } else
                    ReplaceScene({}, true);
            }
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
                    const auto selection = Zeal::Platform::ShowOpenFileDialog("Choose a code editor",
#if defined(_WIN32)
                                                                              {"Applications (*.exe)", "*.exe"}
#else
                                                                              {"All Files (*)", "*"}
#endif
                    );
                    if (selection) {
                        prefs.externalCodeEditor = selection->u8string();
                        if (!prefs.Save())
                            Log("Could not save the code editor preference.");
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Undo", "Deshacer"), "Ctrl+Z", false, !undo.empty()))
                Undo();
            if (ImGui::MenuItem(TR("Redo", "Rehacer"), "Ctrl+Y", false, !redo.empty()))
                Redo();
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Duplicate", "Duplicar"), "Ctrl+D", false, selected != 0))
                DuplicateSelection();
            if (ImGui::MenuItem(TR("Delete", "Eliminar"), "Del", false, selected != 0))
                DeleteSelection();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("View", "Vista"))) {
            bool grid = scene.view.showGrid;
            if (ImGui::MenuItem(TR("Show Grid", "Mostrar rejilla"), nullptr, &grid)) {
                Remember();
                scene.view.showGrid = grid;
            }
            bool highlight = scene.view.highlightSelection;
            if (ImGui::MenuItem(TR("Highlight Selection", "Resaltar selección"), nullptr, &highlight)) {
                Remember();
                scene.view.highlightSelection = highlight;
            }
            ImGui::MenuItem(TR("Show Selected Collider", "Mostrar collider seleccionado"), nullptr, &showColliders);
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Frame Selection", "Enfocar selección"), "F"))
                FocusSelection();
            if (ImGui::MenuItem(TR("Reset Panel Layout", "Restablecer diseño")))
                resetLayout = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("Assets", "Recursos"))) {
            if (ImGui::MenuItem(TR("Refresh Assets", "Actualizar recursos"))) {
                assets.Scan();
                ClearThumbnails();
            }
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
            if (ImGui::MenuItem(TR("Browse Prefabs", "Ver prefabs"))) {
                assetTab = 3;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Scenes", "Ver escenas"))) {
                assetTab = 4;
                ImGui::SetWindowFocus("###Assets");
            }
            if (ImGui::MenuItem(TR("Browse Scripts", "Ver scripts"))) {
                assetTab = 5;
                ImGui::SetWindowFocus("###Assets");
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(TR("GameObject", "Objeto"))) {
            if (ImGui::MenuItem(TR("Create Cube", "Crear cubo"))) {
                Remember();
                AddMesh("builtin:cube", {0, 0, 0});
            }
            if (ImGui::MenuItem(TR("Create Player FPS", "Crear jugador FPS")))
                CreatePlayer();
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Create Directional Light", "Crear luz direccional")))
                CreateLight(LightType::Directional);
            if (ImGui::MenuItem(TR("Create Point Light", "Crear luz puntual")))
                CreateLight(LightType::Point);
            if (ImGui::MenuItem(TR("Create Spot Light", "Crear foco (Spot)")))
                CreateLight(LightType::Spot);
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Create Empty Object", "Crear objeto vacío"))) {
                Remember();
                GameObject o;
                o.name = "Empty Object";
                o.mesh.clear();
                selected = scene.Add(o);
                SendObjectToCollab(selected);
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

    // Sleek layered Toolbar
    const float toolbarHeight = 42.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgToolbar);
    ImGui::BeginChild("Toolbar", {0, toolbarHeight}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 winMin = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        draw->AddLine({winMin.x, winMin.y + winSize.y - 1.0f}, {winMin.x + winSize.x, winMin.y + winSize.y - 1.0f},
                      ImGui::GetColorU32(pal.borderSubtle), 1.0f);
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
    ImGui::BeginDisabled(undo.empty());
    if (RebelUI::IconButton("##UndoBtn", RebelUI::Icon::Undo, TR("Undo (Ctrl+Z)", "Deshacer (Ctrl+Z)"), {28.0f, 28.0f},
                            RebelUI::Kind::Utility))
        Undo();
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 2.0f);
    ImGui::BeginDisabled(redo.empty());
    if (RebelUI::IconButton("##RedoBtn", RebelUI::Icon::Redo, TR("Redo (Ctrl+Y)", "Rehacer (Ctrl+Y)"), {28.0f, 28.0f},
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

    // Right group Buttons Collab, Flashlight, Preferences Gear
    const char* collabLabel = "Collab";
    const char* flashLabel = TR("Flashlight", "Linterna");
    // Calculamos el ancho exacto de cada botón para alinear todo el grupo a la derecha de la ventana.
    const float collabW = ImGui::CalcTextSize(collabLabel).x + 34.0f;
    const float flashW = ImGui::CalcTextSize(flashLabel).x + 36.0f;
    const float rightTotalW = collabW + 6.0f + flashW + 6.0f + 28.0f;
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
    ImGui::BeginDisabled(playing);
    if (RebelUI::Button(flashLabel, {flashW, 28.0f}, RebelUI::Kind::Secondary, false, RebelUI::Icon::Flashlight))
        ToggleFlashlight();
    ImGui::EndDisabled();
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
    const float ms = fps > 0.0f ? 1000.0f / fps : 0.0f;
    const auto& activeScene = playing ? playScene : scene;
    const auto* selObj = activeScene.Find(selected);
    ImGui::TextColored(pal.textPrimary, "FPS: %.1f", fps);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(pal.textMuted, "(%.1f ms)  |  %zu %s  |  %s: %s", ms, activeScene.objects.size(),
                       TR("Objects", "Objetos"), TR("Selected", "Seleccionado"),
                       selObj ? selObj->name.c_str() : TR("None", "Ninguno"));

    // Right status shortcuts: Accent preset + Language quick toggle
    const std::string accentText = std::string(TR("Accent: ", "Acento: ")) + PresetName(prefs.themePreset);
    const char* langText = prefs.language == EditorLanguage::Spanish ? "ES / EN" : "EN / ES";
    const float rightStatusW = ImGui::CalcTextSize(accentText.c_str()).x + ImGui::CalcTextSize(langText).x + 48.0f;
    ImGui::SameLine();
    const float targetX = ImGui::GetWindowWidth() - rightStatusW - 10.0f;
    if (targetX > ImGui::GetCursorPosX() + 12.0f) {
        ImGui::SetCursorPos({targetX, 2.0f});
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

void Editor::Hierarchy() {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Hierarchy", "Jerarquía", "Hierarchy");
    ImGui::Begin(title.c_str());

    // Search + Create on one crisp row
    const char* createLabel = TR("Create", "Crear");
    const float createW = ImGui::CalcTextSize(createLabel).x + 32.0f;
    const float searchW = std::max(60.0f, ImGui::GetContentRegionAvail().x - createW - 6.0f);
    const ImVec2 searchPos = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemWidth(searchW);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {24.0f, 5.0f});
    ImGui::InputTextWithHint("##HierarchyFilter", TR("Search objects...", "Buscar objetos..."), hierarchyFilter,
                             sizeof(hierarchyFilter));
    ImGui::PopStyleVar();
    RebelUI::DrawIcon(*ImGui::GetWindowDrawList(), RebelUI::Icon::Search,
                      {searchPos.x + 12.0f, searchPos.y + ImGui::GetFrameHeight() * 0.5f}, 12.0f,
                      ImGui::GetColorU32(pal.textMuted));

    ImGui::SameLine(0.0f, 6.0f);
    if (RebelUI::Button(createLabel, {createW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary, false,
                        RebelUI::Icon::Plus)) {
        ImGui::OpenPopup("CrearObjeto");
    }
    if (ImGui::BeginPopup("CrearObjeto")) {
        if (ImGui::MenuItem(TR("Cube", "Cubo"))) {
            Remember();
            AddMesh("builtin:cube", {0, 0, 0});
        }
        if (ImGui::MenuItem(TR("Player FPS", "Jugador FPS")))
            CreatePlayer();
        ImGui::Separator();
        if (ImGui::MenuItem(TR("Directional Light", "Luz direccional")))
            CreateLight(LightType::Directional);
        if (ImGui::MenuItem(TR("Point Light", "Luz puntual")))
            CreateLight(LightType::Point);
        if (ImGui::MenuItem(TR("Spot Light", "Foco (Spot)")))
            CreateLight(LightType::Spot);
        ImGui::Separator();
        if (ImGui::MenuItem(TR("Empty Object", "Objeto vacío"))) {
            Remember();
            GameObject o;
            o.name = "Empty Object";
            o.mesh.clear();
            selected = scene.Add(o);
            SendObjectToCollab(selected);
        }
        ImGui::EndPopup();
    }
    ImGui::Spacing();

    ImGui::BeginChild("ObjectList", {0, 0});
    uint32_t duplicate = 0, remove = 0, reparent = 0, newParent = 0;
    const float rowH = 26.0f;

    std::function<void(uint32_t, int)> draw = [&](uint32_t parent, int depth) {
        for (auto& object : scene.objects) {
            const bool searching = hierarchyFilter[0] != 0;
            if (searching ? !Contains(object.name, hierarchyFilter) : object.parent != parent)
                continue;
            const bool hasChildren =
                !searching && std::any_of(scene.objects.begin(), scene.objects.end(), [&](const GameObject& child) {
                    return child.parent == object.id;
                });
            const bool isSelected = IsSelected(object.id);

            ImGui::PushID(static_cast<int>(object.id));
            auto* storage = ImGui::GetStateStorage();
            const ImGuiID openKey = ImGui::GetID("##TreeOpen");
            bool isOpen = storage->GetBool(openKey, true);

            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowW = ImGui::GetContentRegionAvail().x;
            const ImVec2 rowMax{rowMin.x + rowW, rowMin.y + rowH};
            auto* drawList = ImGui::GetWindowDrawList();

            const float eyeAreaW = 28.0f;
            const float indent = depth * 14.0f;
            const auto lockOwner =
                (!playing && IsObjectLockedByOther(object.id)) ? CollabLockOwnerInfo(object.id) : std::nullopt;
            float lockBadgeW = 0.0f;
            if (lockOwner) {
                const ImVec2 ownerSz = ImGui::CalcTextSize(lockOwner->name.c_str());
                lockBadgeW = std::min(92.0f, ownerSz.x + 20.0f) + 4.0f;
            }

            // Main row interactive hitbox exclud right-side eye icon
            ImGui::SetCursorScreenPos(rowMin);
            ImGui::InvisibleButton("##RowHit", {std::max(20.0f, rowW - eyeAreaW), rowH});
            const bool rowHovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(0)) {
                // Clicking arrow toggles expand/collapse
                if (hasChildren && ImGui::GetIO().MousePos.x < rowMin.x + indent + 20.0f) {
                    isOpen = !isOpen;
                    storage->SetBool(openKey, isOpen);
                } else {
                    if (ImGui::GetIO().KeyCtrl) {
                        ToggleSelection(object.id);
                    } else {
                        SelectSingle(object.id);
                    }
                    if (ImGui::IsMouseDoubleClicked(0))
                        FocusSelection();
                }
            }
            if (rowHovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                if (lockOwner) {
                    ImGui::SetTooltip("%s\n%s %s", object.name.c_str(), TR("Locked by", "Bloqueado por"),
                                      lockOwner->name.c_str());
                } else {
                    ImGui::SetTooltip("%s\n%s", object.name.c_str(),
                                      TR("Double-click to frame. Drag to reparent.",
                                         "Doble clic para enfocar. Arrastra para emparentar."));
                }
            }

            // Drag & Drop for reparenting (disabled if locked by another peer)
            if (!lockOwner && ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("ENGINE_OBJECT", &object.id, sizeof(object.id));
                ImGui::TextUnformatted(object.name.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const auto* payload = ImGui::AcceptDragDropPayload("ENGINE_OBJECT")) {
                    reparent = *static_cast<const uint32_t*>(payload->Data);
                    newParent = object.id;
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::BeginPopupContextItem("##ObjCtx")) {
                selected = object.id;
                if (ImGui::MenuItem(TR("Frame Selection", "Enfocar selección")))
                    FocusSelection();
                ImGui::BeginDisabled(lockOwner.has_value());
                if (ImGui::MenuItem(TR("Duplicate", "Duplicar")))
                    duplicate = object.id;
                if (ImGui::MenuItem(TR("Delete Object and Children", "Eliminar objeto e hijos")))
                    remove = object.id;
                if (object.parent && ImGui::MenuItem(TR("Move to Root", "Mover a la raíz"))) {
                    reparent = object.id;
                    newParent = 0;
                }
                ImGui::EndDisabled();
                ImGui::EndPopup();
            }

            // Row background + crimson left selection indicator
            if (isSelected) {
                drawList->AddRectFilled(rowMin, rowMax,
                                        ImGui::GetColorU32(rowHovered ? pal.accentSoftHover : pal.accentSoft), 4.0f);
                drawList->AddRectFilled(rowMin, {rowMin.x + 3.0f, rowMax.y}, ImGui::GetColorU32(pal.accent), 2.0f);
            } else if (rowHovered) {
                drawList->AddRectFilled(rowMin, rowMax, ImGui::GetColorU32(pal.bgCardHeader), 4.0f);
            }

            // Expand/Collapse caret
            const float cy = rowMin.y + rowH * 0.5f;
            if (hasChildren) {
                const float ax = rowMin.x + indent + 10.0f;
                const ImU32 caretCol = ImGui::GetColorU32(pal.textMuted);
                if (isOpen) {
                    drawList->AddTriangleFilled({ax - 3.5f, cy - 2.0f}, {ax + 3.5f, cy - 2.0f}, {ax, cy + 2.5f},
                                                caretCol);
                } else {
                    drawList->AddTriangleFilled({ax - 2.0f, cy - 3.5f}, {ax + 2.5f, cy}, {ax - 2.0f, cy + 3.5f},
                                                caretCol);
                }
            }

            // Object type icon
            RebelUI::Icon objIcon = RebelUI::Icon::Cube;
            ImVec4 iconTint = pal.textSecondary;
            if (object.player) {
                objIcon = RebelUI::Icon::Player;
                iconTint = {0.42f, 0.85f, 0.65f, 1.0f};
            } else if (object.camera) {
                objIcon = RebelUI::Icon::Camera;
                iconTint = {0.42f, 0.76f, 0.96f, 1.0f};
            } else if (object.light) {
                objIcon = RebelUI::Icon::Light;
                iconTint = {0.98f, 0.82f, 0.36f, 1.0f};
            } else if (object.mesh.empty()) {
                objIcon = RebelUI::Icon::Empty;
                iconTint = pal.textMuted;
            }
            if (!object.visible)
                iconTint.w *= 0.45f;

            const float iconX = rowMin.x + indent + 24.0f;
            RebelUI::DrawIcon(*drawList, objIcon, {iconX, cy}, 13.0f, ImGui::GetColorU32(iconTint));

            // Object name (clipped cleanly before lock badge & eye button)
            ImVec4 textCol = isSelected       ? ImVec4{1.0f, 1.0f, 1.0f, 1.0f}
                             : object.visible ? pal.textPrimary
                                              : pal.textMuted;
            const ImVec2 nameSize = ImGui::CalcTextSize(object.name.c_str());
            const ImVec4 textClip{iconX + 12.0f, rowMin.y, rowMax.x - eyeAreaW - lockBadgeW - 4.0f, rowMax.y};
            drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {iconX + 13.0f, cy - nameSize.y * 0.5f},
                              ImGui::GetColorU32(textCol), object.name.c_str(), nullptr, 0.0f, &textClip);

            // Collab remote lock badge pill (if locked by another peer)
            if (lockOwner) {
                const float badgeW = lockBadgeW - 4.0f;
                const float badgeH = 18.0f;
                const ImVec2 bMin{rowMax.x - eyeAreaW - badgeW - 2.0f, cy - badgeH * 0.5f};
                const ImVec2 bMax{bMin.x + badgeW, bMin.y + badgeH};
                const ImU32 peerCol = IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f),
                                               static_cast<int>(lockOwner->color.y * 255.0f),
                                               static_cast<int>(lockOwner->color.z * 255.0f), 255);
                const ImU32 pillBg = IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f),
                                              static_cast<int>(lockOwner->color.y * 255.0f),
                                              static_cast<int>(lockOwner->color.z * 255.0f), 42);
                drawList->AddRectFilled(bMin, bMax, pillBg, 4.0f);
                drawList->AddRect(bMin, bMax, peerCol, 4.0f, 0, 1.0f);
                drawList->AddCircleFilled({bMin.x + 7.5f, cy}, 3.0f, peerCol, 10);
                const ImVec4 bClip{bMin.x + 13.0f, bMin.y, bMax.x - 4.0f, bMax.y};
                const float fontSz = ImGui::GetFontSize() * 0.85f;
                drawList->AddText(ImGui::GetFont(), fontSz, {bMin.x + 13.5f, cy - fontSz * 0.5f},
                                  IM_COL32(238, 242, 248, 240), lockOwner->name.c_str(), nullptr, 0.0f, &bClip);
            }

            // Right-aligned visibility Eye icon button
            ImGui::SetCursorScreenPos({rowMax.x - eyeAreaW + 2.0f, rowMin.y + 2.0f});
            ImGui::BeginDisabled(lockOwner.has_value());
            ImGui::PushStyleColor(ImGuiCol_Text, object.visible ? pal.textSecondary : pal.textMuted);
            if (RebelUI::IconButton("##Vis", object.visible ? RebelUI::Icon::Eye : RebelUI::Icon::EyeOff,
                                    object.visible ? TR("Hide object", "Ocultar objeto")
                                                   : TR("Show object", "Mostrar objeto"),
                                    {22.0f, 22.0f}, RebelUI::Kind::Utility)) {
                Remember();
                object.visible = !object.visible;
                SendObjectToCollab(object.id);
            }
            ImGui::PopStyleColor();
            ImGui::EndDisabled();

            ImGui::SetCursorScreenPos({rowMin.x, rowMax.y});
            ImGui::Dummy({0.0f, 1.0f});
            if (hasChildren && isOpen) {
                draw(object.id, depth + 1);
            }
            ImGui::PopID();
        }
    };
    draw(0, 0);
    ImGui::EndChild();

    if (duplicate) {
        selected = duplicate;
        DuplicateSelection();
    }
    if (remove) {
        selected = remove;
        DeleteSelection();
    }
    if (reparent) {
        if (IsObjectLockedByOther(reparent)) {
            const auto owner = CollabLockOwnerInfo(reparent);
            Log("Collab: cannot reparent — locked by " + (owner ? owner->name : std::string("another user")) + ".");
        } else {
            Scene candidate = scene;
            if (candidate.SetParent(reparent, newParent)) {
                Remember();
                scene = std::move(candidate);
                SendObjectToCollab(reparent);
            } else
                Log("Cannot keep the world transform under this parent.");
        }
    }
    ImGui::End();
}

void Editor::Inspector() {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Inspector", "Inspector", "Inspector");
    ImGui::Begin(title.c_str());

    auto* object = (playing ? playScene : scene).Find(selected);
    if (!object) {
        ImGui::Spacing();
        ImGui::TextColored(pal.textMuted, "%s",
                           TR("Select an object in the Scene view or Hierarchy.",
                              "Selecciona un objeto en la vista de Escena o Jerarquía."));
        ImGui::End();
        return;
    }

    const uint32_t inspectedId = object->id;
    const auto lockOwner =
        (!playing && IsObjectLockedByOther(inspectedId)) ? CollabLockOwnerInfo(inspectedId) : std::nullopt;
    const bool lockedByOther = lockOwner.has_value();
    const bool trackCollabDiff = !playing && !lockedByOther && IsInCollabSession();
    const std::string beforeObjectJson = trackCollabDiff ? Scene::EncodeObjectJson(*object) : std::string();
    bool transformSent = false;

    if (lockedByOther) {
        const ImVec2 bMin = ImGui::GetCursorScreenPos();
        const float bW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
        const float bH = 26.0f;
        const ImVec2 bMax{bMin.x + bW, bMin.y + bH};
        auto* dl = ImGui::GetWindowDrawList();
        const ImU32 peerCol =
            IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f), static_cast<int>(lockOwner->color.y * 255.0f),
                     static_cast<int>(lockOwner->color.z * 255.0f), 255);
        const ImU32 bannerBg =
            IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f), static_cast<int>(lockOwner->color.y * 255.0f),
                     static_cast<int>(lockOwner->color.z * 255.0f), 46);
        dl->AddRectFilled(bMin, bMax, bannerBg, 5.0f);
        dl->AddRect(bMin, bMax, peerCol, 5.0f, 0, 1.1f);
        dl->AddCircleFilled({bMin.x + 12.0f, bMin.y + bH * 0.5f}, 4.0f, peerCol, 12);
        const std::string msg =
            std::string(TR("Locked by ", "Bloqueado por ")) + lockOwner->name + TR(" — read only", " — solo lectura");
        dl->AddText({bMin.x + 22.0f, bMin.y + (bH - ImGui::GetTextLineHeight()) * 0.5f}, IM_COL32(244, 246, 250, 255),
                    msg.c_str());
        ImGui::Dummy({bW, bH});
        ImGui::Spacing();
    }

    ImGui::BeginDisabled(lockedByOther);

    // Fixed Object Header: Visibility Checkbox + Name Input + Duplicate & Delete icon buttons
    {
        bool visible = object->visible;
        if (ImGui::Checkbox("##ObjVisible", &visible)) {
            Remember();
            object->visible = visible;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Toggle object visibility", "Alternar visibilidad del objeto"));
        }
        ImGui::SameLine(0.0f, 6.0f);

        char name[128];
        Zeal::Platform::CopyString(name, object->name);
        const float actionBtnsW = 28.0f * 2.0f + 4.0f + 6.0f;
        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x - actionBtnsW));
        const bool renamed = ImGui::InputText("##ObjectName", name, sizeof(name));
        if (ImGui::IsItemActivated())
            Remember();
        if (renamed)
            object->name = name;

        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::IconButton("##DupObj", RebelUI::Icon::Duplicate, TR("Duplicate (Ctrl+D)", "Duplicar (Ctrl+D)"),
                                {28.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
            ImGui::EndDisabled();
            DuplicateSelection();
            ImGui::End();
            return;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::IconButton("##DelObj", RebelUI::Icon::Trash, TR("Delete (Del)", "Eliminar (Supr)"),
                                {28.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Destructive)) {
            ImGui::EndDisabled();
            DeleteSelection();
            ImGui::End();
            return;
        }
    }

    // Editable Tag row used by ScriptGameObject::FindWithTag / CompareTag
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textMuted, "%s", TR("Tag", "Etiqueta"));
        ImGui::SameLine(0.0f, 8.0f);

        char tagBuf[64];
        Zeal::Platform::CopyString(tagBuf, object->tag);
        ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x));
        const bool tagEdited =
            ImGui::InputTextWithHint("##ObjectTag", TR("Untagged", "Sin etiqueta"), tagBuf, sizeof(tagBuf));
        if (ImGui::IsItemActivated())
            Remember();
        if (tagEdited)
            object->tag = tagBuf;
    }

    ImGui::Spacing();

    // Transform Component Card
    {
        const char* trTitle =
            object->parent ? TR("Local Transform", "Transformación local") : TR("Transform", "Transformación");
        const auto card =
            RebelUI::BeginComponentCard("Transform", trTitle, RebelUI::Icon::Transform, nullptr, true, true, false);
        if (card.resetClicked) {
            Remember();
            object->transform = Transform{};
            SendTransformToCollab(object->id, object->transform);
            transformSent = true;
        }
        if (card.open) {
            if (ImGui::BeginTable("##TransformProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                glm::vec3 newPosition = object->transform.position;
                bool posActivated = false;
                const bool posChanged = RebelUI::DrawVec3Row(TR("Position", "Posición"), newPosition, 0.0f, 0.05f, 0.0f,
                                                             0.0f, "%.3f", &posActivated);
                if (posActivated)
                    Remember();
                if (posChanged) {
                    SetTransformCommand command{};
                    command.objectId = object->id;
                    command.localTransform = object->transform;
                    command.localTransform.position = newPosition;
                    ApplySetTransform(scene, command);
                    SendTransformToCollab(object->id, object->transform);
                    transformSent = true;
                }
                glm::vec3 newRotation = object->transform.rotation;
                bool rotActivated = false;
                const bool rotChanged = RebelUI::DrawVec3Row(TR("Rotation", "Rotación"), newRotation, 0.0f, 0.5f, 0.0f,
                                                             0.0f, "%.2f", &rotActivated);
                if (rotActivated)
                    Remember();
                if (rotChanged) {
                    SetLocalRotation(object->transform, newRotation);
                    SendTransformToCollab(object->id, object->transform);
                    transformSent = true;
                }
                glm::vec3 newScale = object->transform.scale;
                bool scaleActivated = false;
                const bool scaleChanged = RebelUI::DrawVec3Row(TR("Scale", "Escala"), newScale, 1.0f, 0.05f,
                                                               MinimumScale, 10000.f, "%.3f", &scaleActivated);
                if (scaleActivated)
                    Remember();
                if (scaleChanged) {
                    SetLocalScale(object->transform, glm::max(newScale, glm::vec3(MinimumScale)));
                    SendTransformToCollab(object->id, object->transform);
                    transformSent = true;
                }
                ImGui::EndTable();
            }
            RebelUI::EndComponentCard();
        }
    }

    if (object->light)
        LightInspector(*object);
    if (object->camera)
        CameraInspector(*object);

    // Mesh Renderer Component Card (with visual Mesh & Texture slots + Drag & Drop!)
    if (!object->mesh.empty()) {
        bool meshVisible = object->meshVisible;
        const auto card = RebelUI::BeginComponentCard("MeshRenderer", TR("Mesh Renderer", "Renderizador de Malla"),
                                                      RebelUI::Icon::Mesh, &meshVisible, true, true, true);
        if (card.toggledEnabled) {
            Remember();
            object->meshVisible = meshVisible;
        }
        if (card.resetClicked) {
            Remember();
            object->color = {1.0f, 1.0f, 1.0f, 1.0f};
            object->emission = 0.0f;
            object->alphaCutoff = 0.0f;
            object->doubleSided = false;
            object->texture.clear();
        }
        if (card.open) {
            if (ImGui::BeginTable("##MeshProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Render Mesh", "Renderizar"));
                bool rm = object->meshVisible;
                if (RebelUI::ToggleSwitch("##RenderMeshToggle", &rm)) {
                    Remember();
                    object->meshVisible = rm;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Hide the mesh while keeping its collider active.",
                                               "Oculta la malla manteniendo activo su collider."));
                }

                RebelUI::PropertyLabel(TR("Double-Sided", "Doble cara"));
                bool ds = object->doubleSided;
                if (RebelUI::ToggleSwitch("##DoubleSidedToggle", &ds)) {
                    Remember();
                    object->doubleSided = ds;
                }

                RebelUI::PropertyLabel(TR("Color", "Color"));
                glm::vec4 color = object->color;
                const bool colorChanged =
                    ImGui::ColorEdit3("##MeshColor", glm::value_ptr(color), ImGuiColorEditFlags_NoInputs);
                if (ImGui::IsItemActivated())
                    Remember();
                if (colorChanged)
                    object->color = color;
                ImGui::SameLine();
                ImGui::TextColored(pal.textMuted, "#%02X%02X%02X", static_cast<int>(object->color.x * 255.0f),
                                   static_cast<int>(object->color.y * 255.0f),
                                   static_cast<int>(object->color.z * 255.0f));

                RebelUI::PropertyLabel(TR("Emission", "Emisión"));
                float emission = object->emission;
                const bool emissionChanged = ImGui::SliderFloat("##Emission", &emission, 0.0f, 10.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (emissionChanged && std::isfinite(emission))
                    object->emission = std::clamp(emission, 0.0f, 100.0f);

                RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
                float cutoff = object->alphaCutoff;
                const bool cutoffChanged = ImGui::SliderFloat("##AlphaCutoff", &cutoff, 0.0f, 1.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (cutoffChanged)
                    object->alphaCutoff = cutoff;

                // Mesh Slot with Drag & Drop + Picker
                RebelUI::PropertyLabel(TR("Mesh", "Malla"));
                {
                    const std::string meshName = object->mesh == "builtin:cube"
                                                     ? std::string(TR("Cube (Built-in)", "Cubo (Integrado)"))
                                                     : std::filesystem::path(object->mesh).filename().string();
                    const float pickW = 28.0f;
                    const float slotW = std::max(60.0f, ImGui::GetContentRegionAvail().x - pickW - 4.0f);
                    if (RebelUI::Button((meshName + "##MeshSlot").c_str(), {slotW, ImGui::GetFrameHeight()},
                                        RebelUI::Kind::Secondary)) {
                        assetPickerFilter[0] = 0;
                        ImGui::OpenPopup("##MeshPickerPopup");
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s\n%s", object->mesh.c_str(),
                                          TR("Click to choose or drag a model here.",
                                             "Haz clic para elegir o arrastra un modelo aquí."));
                    if (ImGui::BeginDragDropTarget()) {
                        if (const auto* payload = ImGui::AcceptDragDropPayload("ENGINE_MESH")) {
                            Remember();
                            object->mesh = static_cast<const char*>(payload->Data);
                        }
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::SameLine(0.0f, 4.0f);
                    if (RebelUI::IconButton("##PickMeshBtn", RebelUI::Icon::Folder, TR("Choose Mesh", "Elegir malla"),
                                            {pickW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
                        assetPickerFilter[0] = 0;
                        ImGui::OpenPopup("##MeshPickerPopup");
                    }
                    if (ImGui::BeginPopup("##MeshPickerPopup")) {
                        ImGui::SetNextItemWidth(200.0f);
                        ImGui::InputTextWithHint("##MeshSearch", TR("Search meshes...", "Buscar mallas..."),
                                                 assetPickerFilter, sizeof(assetPickerFilter));
                        ImGui::Separator();
                        for (const auto& entry : assets.Entries()) {
                            if (entry.kind != AssetKind::Mesh)
                                continue;
                            if (assetPickerFilter[0] && !Contains(entry.label, assetPickerFilter))
                                continue;
                            if (ImGui::Selectable(entry.label.c_str(), object->mesh == entry.key)) {
                                Remember();
                                object->mesh = entry.key;
                                ImGui::CloseCurrentPopup();
                            }
                        }
                        ImGui::EndPopup();
                    }
                }

                if (object->mesh != "builtin:cube") {
                    RebelUI::PropertyLabel(TR("Normals", "Normales"));
                    try {
                        int normals = assets.GetNormalsMode(object->mesh) == NormalsMode::Smooth ? 1 : 0;
                        const char* items = Preferences().language == EditorLanguage::Spanish
                                                ? "Usar normales OBJ\0Recalcular suaves\0"
                                                : "Use OBJ normals\0Recalculate smooth\0";
                        if (ImGui::Combo("##Normales", &normals, items)) {
                            assets.SetNormalsMode(object->mesh,
                                                  normals == 1 ? NormalsMode::Smooth : NormalsMode::Preserve);
                            Log("Updated normals for all instances of " +
                                std::filesystem::path(object->mesh).stem().string() + ".");
                        }
                    } catch (const std::exception& e) {
                        ImGui::TextWrapped("%s", e.what());
                    }
                }

                // Visual Texture Slot (48x48 preview + name + clear button + Drag & Drop + Picker)
                RebelUI::PropertyLabel(TR("Texture", "Textura"));
                {
                    const float thumbSz = 48.0f;
                    const ImVec2 slotPos = ImGui::GetCursorScreenPos();
                    auto* draw = ImGui::GetWindowDrawList();
                    const ImVec2 slotMax{slotPos.x + thumbSz, slotPos.y + thumbSz};

                    // Preview box
                    if (!object->texture.empty()) {
                        RebelUI::DrawCheckerboard(*draw, slotPos, slotMax, 8.0f, 4.0f);
                        const GLuint texId = assets.GetTexture(object->texture, false);
                        if (texId) {
                            draw->AddImageRounded(static_cast<ImTextureID>(texId), slotPos, slotMax, {0, 0}, {1, 1},
                                                  IM_COL32_WHITE, 4.0f);
                        }
                    } else {
                        draw->AddRectFilled(slotPos, slotMax, ImGui::GetColorU32(pal.bgInput), 4.0f);
                        RebelUI::DrawIcon(*draw, RebelUI::Icon::Texture,
                                          {slotPos.x + thumbSz * 0.5f, slotPos.y + thumbSz * 0.5f}, 18.0f,
                                          ImGui::GetColorU32(pal.textMuted));
                    }
                    draw->AddRect(slotPos, slotMax, ImGui::GetColorU32(pal.borderStrong), 4.0f);

                    ImGui::InvisibleButton("##TexSlotHit", {thumbSz, thumbSz});
                    if (ImGui::IsItemClicked(0)) {
                        assetPickerFilter[0] = 0;
                        ImGui::OpenPopup("##TexturePickerPopup");
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s\n%s",
                                          object->texture.empty()
                                              ? TR("Solid Color (No Texture)", "Color sólido (Sin textura)")
                                              : object->texture.c_str(),
                                          TR("Click to choose or drag a texture here.",
                                             "Haz clic para elegir o arrastra una textura aquí."));
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const auto* payload = ImGui::AcceptDragDropPayload("ENGINE_TEXTURE")) {
                            Remember();
                            object->texture = static_cast<const char*>(payload->Data);
                        }
                        ImGui::EndDragDropTarget();
                    }

                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::BeginGroup();
                    const std::string texLabel = object->texture.empty()
                                                     ? std::string(TR("Solid Color", "Color sólido"))
                                                     : std::filesystem::path(object->texture).filename().string();
                    ImGui::TextColored(object->texture.empty() ? pal.textMuted : pal.textPrimary, "%s",
                                       texLabel.c_str());
                    if (RebelUI::SmallButton(TR("Select...", "Elegir..."))) {
                        assetPickerFilter[0] = 0;
                        ImGui::OpenPopup("##TexturePickerPopup");
                    }
                    if (!object->texture.empty()) {
                        ImGui::SameLine(0.0f, 4.0f);
                        if (RebelUI::IconButton("##ClearTex", RebelUI::Icon::Close,
                                                TR("Remove texture", "Quitar textura"), {22.0f, 22.0f},
                                                RebelUI::Kind::Destructive)) {
                            Remember();
                            object->texture.clear();
                        }
                    }
                    ImGui::EndGroup();

                    if (ImGui::BeginPopup("##TexturePickerPopup")) {
                        ImGui::SetNextItemWidth(220.0f);
                        ImGui::InputTextWithHint("##TexSearch", TR("Search textures...", "Buscar texturas..."),
                                                 assetPickerFilter, sizeof(assetPickerFilter));
                        ImGui::Separator();
                        if (ImGui::Selectable(TR("None (Solid Color)", "Ninguna (Color sólido)"),
                                              object->texture.empty())) {
                            Remember();
                            object->texture.clear();
                            ImGui::CloseCurrentPopup();
                        }
                        int pickerBudget = 2;
                        for (const auto& entry : assets.Entries()) {
                            if (entry.kind != AssetKind::Texture)
                                continue;
                            if (assetPickerFilter[0] && !Contains(entry.label, assetPickerFilter))
                                continue;
                            ImGui::PushID(entry.key.c_str());
                            const auto* th = GetThumbnail(entry, pickerBudget);
                            if (th && th->texture) {
                                ImGui::Image(static_cast<ImTextureID>(th->texture), {18.0f, 18.0f});
                                ImGui::SameLine(0.0f, 6.0f);
                            }
                            if (ImGui::Selectable(entry.label.c_str(), object->texture == entry.key)) {
                                Remember();
                                object->texture = entry.key;
                                ImGui::CloseCurrentPopup();
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndPopup();
                    }
                }
                ImGui::EndTable();
            }
            RebelUI::EndComponentCard();
        }
        if (card.removeClicked) {
            Remember();
            object->mesh.clear();
            object->texture.clear();
        }
    }


    if (!object->mesh.empty())
        MaterialsInspector(*object);
    if (object->skinnedMesh)
        SkinnedMeshInspector(*object);
    if (object->animator)
        AnimatorInspector(*object);
    if (object->decal)
    {
        DecalInspector(*object);
    }
    if (object->lightProbeGroup)
    {
        LightProbeGroupInspector(*object);
    }
    if (object->particleSystem)
    {
        ParticleSystemInspector(*object);
    }
    if (object->collider)
        ColliderInspector(*object);
    if (object->rigidBody)
        RigidBodyInspector(*object);
    if (object->player)
        PlayerInspector(*object);

    // Scripts
    for (size_t index = 0; index < object->scripts.size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        const std::string& scriptName = object->scripts[index];
        const auto card = RebelUI::BeginComponentCard(scriptName.c_str(), scriptName.c_str(), RebelUI::Icon::Script,
                                                      nullptr, true, false, true);
        if (card.open) {
            if (RebelUI::Button(TR("Open Script", "Abrir script"), {0.0f, 24.0f}, RebelUI::Kind::Utility, false,
                                RebelUI::Icon::Script)) {
                const auto& entries = assets.Entries();
                const auto item = std::find_if(entries.begin(), entries.end(), [&](const AssetEntry& e) {
                    return e.kind == AssetKind::Script && e.label == scriptName;
                });
                if (item != entries.end())
                    OpenScript(item->key);
                else
                    Log("Source file not found for " + scriptName + " in Scripts.");
            }
            if (!playing) {
                const auto& types = liveScripts.Types();
                const auto type = types.find(scriptName);
                if (type != types.end()) {
                    ImGui::Spacing();
                    auto preview = type->second(ScriptGameObject(scene, object->id));
                    ScriptInspectorFields inspector(scene, assets, *object, scriptName, [this]() {
                        Remember();
                    });
                    preview->SerializeFields(inspector);
                }
            }
            RebelUI::EndComponentCard();
        }
        if (card.removeClicked) {
            Remember();
            object->scriptFields.erase(scriptName);
            object->scriptObjects.erase(scriptName);
            object->scriptFloats.erase(scriptName);
            object->scripts.erase(object->scripts.begin() + index);
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }

    // Save as Prefab card
    {
        const auto card = RebelUI::BeginComponentCard("PrefabCard", TR("Prefab", "Prefab"), RebelUI::Icon::Prefab,
                                                      nullptr, false, false, false);
        if (card.open) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##PrefabNombre", prefabName, sizeof(prefabName));
            if (RebelUI::Button(TR("Save Prefab", "Guardar prefab"), {ImGui::GetContentRegionAvail().x, 26.0f},
                                RebelUI::Kind::Secondary, false, RebelUI::Icon::Save)) {
                SavePrefab();
            }
            ImGui::TextDisabled("%s", TR("Drag the prefab from Content Browser to instantiate.",
                                         "Arrastra el prefab desde el Navegador de Contenido."));
            RebelUI::EndComponentCard();
        }
    }

    // Prominent + Add Component button
    ImGui::Spacing();
    if (RebelUI::Button(TR("Add Component", "Añadir componente"), {ImGui::GetContentRegionAvail().x, 30.0f},
                        RebelUI::Kind::Secondary, false, RebelUI::Icon::Plus)) {
        addComponentFilter[0] = 0;
        ImGui::OpenPopup("AddComponent");
    }

    bool createScript = false;
    if (ImGui::BeginPopup("AddComponent")) {
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputTextWithHint("##AddCompSearch", TR("Search components...", "Buscar componentes..."),
                                 addComponentFilter, sizeof(addComponentFilter));
        ImGui::Separator();

        auto matches = [&](const char* label) {
            return addComponentFilter[0] == 0 || Contains(label, addComponentFilter);
        };

        ImGui::TextDisabled("%s", TR("Components", "Componentes"));
        if (!object->light && matches("Light Luz") && ImGui::MenuItem(TR("Light", "Luz"))) {
            Remember();
            object->light = LightComponent{};
        }
        if (!object->collider && matches("Collider Colision") && ImGui::MenuItem(TR("Collider", "Collider"))) {
            Remember();
            object->collider = ColliderComponent{};
            object->collider->type =
                (object->mesh == "builtin:cube" || object->mesh.empty()) ? ColliderType::Box : ColliderType::Mesh;
        }
        if (!object->rigidBody && matches("RigidBody Cuerpo Rigido Fisica") &&
            ImGui::MenuItem(TR("RigidBody", "RigidBody"))) {
            Remember();
            object->rigidBody = RigidBodyComponent{};
        }
        if (!object->camera && matches("Camera Camara") && ImGui::MenuItem(TR("Camera", "Cámara"))) {
            Remember();
            object->camera = CameraComponent{};
            object->camera->main = false;
        }
        if (object->camera && !object->player && matches("Player FPS Jugador") &&
            ImGui::MenuItem(TR("Player FPS", "Jugador FPS"))) {
            Remember();
            object->player = PlayerComponent{};
            object->camera->fov = 74;
        }
        if (object->mesh.empty() && matches("Mesh Renderer Cube Malla") &&
            ImGui::MenuItem(TR("Mesh Renderer (Cube)", "Malla (Cubo)"))) {
            Remember();
            object->mesh = "builtin:cube";
        }
        if (!object->skinnedMesh && matches("Skinned Mesh glTF GLB Esqueleto") &&
            ImGui::MenuItem(TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"))) {
            Remember();
            object->skinnedMesh = SkinnedMeshRendererComponent{};
        }
        if (!object->animator && matches("Animator Animacion Clips") && ImGui::MenuItem(TR("Animator", "Animador"))) {
            Remember();
            object->animator = AnimatorComponent{};
        }
        if (!object->decal && matches("Decal Calcomania Proyectado") && ImGui::MenuItem(TR("Decal (Projected)", "Decal (Proyectado)"))) {
            Remember();
            object->decal = DecalComponent{};
            object->mesh.clear();
        }

        if (!object->lightProbeGroup && matches("Light Probe Group SH Sonda Luz") && ImGui::MenuItem(TR("Light Probe Group", "Grupo Light Probes"))) {
            Remember();
            object->lightProbeGroup = LightProbeGroupComponent{};
            object->mesh.clear();
        }
        if (!object->particleSystem && matches("Particle System Particulas Emisor Chispas Humo") && ImGui::MenuItem(TR("Particle System", "Sistema de Partículas"))) {
            Remember();
            object->particleSystem = ParticleSystemComponent{};
            object->mesh.clear();
        }

        ImGui::Separator();
        ImGui::TextDisabled("%s", TR("Scripts", "Scripts"));
        for (const AssetEntry& entry : assets.Entries()) {
            if (entry.kind != AssetKind::Script)
                continue;
            const std::string& scriptName = entry.label;
            if (!matches(scriptName.c_str()))
                continue;
            const bool alreadyAssigned =
                std::find(object->scripts.begin(), object->scripts.end(), scriptName) != object->scripts.end();
            if (alreadyAssigned)
                continue;
            if (ImGui::MenuItem(scriptName.c_str())) {
                Remember();
                object->scripts.push_back(scriptName);
            }
        }
        if (ImGui::MenuItem(TR("+ New C++ Script...", "+ Nuevo script C++..."))) {
            createScript = true;
        }
        ImGui::EndPopup();
    }

    if (createScript) {
        newScriptName[0] = 0;
        ImGui::OpenPopup("New C++ Script");
    }
    if (ImGui::BeginPopupModal("New C++ Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText(TR("Name", "Nombre"), newScriptName, sizeof(newScriptName));
        ImGui::TextDisabled(
            "%s", TR("Save your script. Play compiles your changes.", "Guarda tu script. Play compila los cambios."));
        ImGui::Spacing();
        if (RebelUI::Button(TR("Create, Attach and Open", "Crear, adjuntar y abrir"), {}, RebelUI::Kind::Primary)) {
            try {
                CreateScriptSource(assets.Root(), newScriptName);
                Remember();
                object->scripts.emplace_back(newScriptName);
                Log(std::string("Created script at Scripts/Script_") + newScriptName + ".cpp");
                ImGui::CloseCurrentPopup();
                assets.Scan();
                OpenScript(std::string("Scripts/Script_") + newScriptName + ".cpp");
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }
        ImGui::SameLine();
        if (RebelUI::Button(TR("Cancel", "Cancelar"), {}, RebelUI::Kind::Secondary))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::EndDisabled();

    if (trackCollabDiff && !transformSent) {
        if (const GameObject* updated = scene.Find(inspectedId)) {
            if (Scene::EncodeObjectJson(*updated) != beforeObjectJson) {
                SendObjectToCollab(inspectedId);
            }
        }
    }
    ImGui::End();
}

void Editor::Assets() {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    auto& prefs = Preferences();
    const std::string title = PanelTitle("Content Browser", "Navegador de Contenido", "Assets");

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin(title.c_str());
    ImGui::PopStyleVar();

    const auto& entries = assets.Entries();
    int counts[6] = {0, 0, 0, 0, 0, 0};
    for (const auto& e : entries) {
        ++counts[0];
        const int idx = static_cast<int>(e.kind) + 1;
        if (idx >= 1 && idx <= 5)
            ++counts[idx];
    }

    const float sidebarW = std::min(150.0f, std::max(116.0f, ImGui::GetContentRegionAvail().x * 0.22f));

    // Left Category Sidebar
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgToolbar);
    ImGui::BeginChild("##AssetSidebar", {sidebarW, 0.0f}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 wPos = ImGui::GetWindowPos();
        const ImVec2 wSz = ImGui::GetWindowSize();
        draw->AddLine({wPos.x + wSz.x - 1.0f, wPos.y}, {wPos.x + wSz.x - 1.0f, wPos.y + wSz.y},
                      ImGui::GetColorU32(pal.borderSubtle), 1.0f);

        struct CatDef {
            const char* en;
            const char* es;
            RebelUI::Icon icon;
        };
        const CatDef cats[6] = {
            {"All Assets", "Todos", RebelUI::Icon::AllAssets}, {"Models", "Modelos", RebelUI::Icon::Cube},
            {"Textures", "Texturas", RebelUI::Icon::Texture},  {"Prefabs", "Prefabs", RebelUI::Icon::Prefab},
            {"Scenes", "Escenas", RebelUI::Icon::Scene},       {"Scripts", "Scripts", RebelUI::Icon::Script}};

        ImGui::SetCursorPos({6.0f, 8.0f});
        for (int i = 0; i < 6; ++i) {
            ImGui::SetCursorPosX(6.0f);
            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowW = sidebarW - 13.0f;
            const float rowH = 28.0f;
            const bool active = (assetTab == i);

            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##CatRow", {rowW, rowH})) {
                assetTab = i;
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();

            if (active) {
                draw->AddRectFilled(rowMin, {rowMin.x + rowW, rowMin.y + rowH},
                                    ImGui::GetColorU32(hovered ? pal.accentSoftHover : pal.accentSoft), 4.0f);
                draw->AddRectFilled(rowMin, {rowMin.x + 3.0f, rowMin.y + rowH}, ImGui::GetColorU32(pal.accent), 2.0f);
            } else if (hovered) {
                draw->AddRectFilled(rowMin, {rowMin.x + rowW, rowMin.y + rowH}, ImGui::GetColorU32(pal.bgCardHeader),
                                    4.0f);
            }

            const float cy = rowMin.y + rowH * 0.5f;
            const ImU32 iconCol = ImGui::GetColorU32(active ? pal.accentHover : pal.textSecondary);
            RebelUI::DrawIcon(*draw, cats[i].icon, {rowMin.x + 15.0f, cy}, 13.0f, iconCol);

            const char* label = TR(cats[i].en, cats[i].es);
            const ImVec2 textSz = ImGui::CalcTextSize(label);
            draw->AddText({rowMin.x + 28.0f, cy - textSz.y * 0.5f},
                          ImGui::GetColorU32(active ? ImVec4{1, 1, 1, 1} : pal.textPrimary), label);

            char countBuf[16];
            std::snprintf(countBuf, sizeof(countBuf), "%d", counts[i]);
            const ImVec2 cntSz = ImGui::CalcTextSize(countBuf);
            draw->AddText({rowMin.x + rowW - cntSz.x - 7.0f, cy - cntSz.y * 0.5f},
                          ImGui::GetColorU32(active ? pal.textSecondary : pal.textMuted), countBuf);

            if (i + 1 < 6)
                ImGui::Dummy({0.0f, 2.0f});
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, 0.0f);

    // Right Content Area
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
    ImGui::BeginChild("##AssetMain", {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    // Top bar: Search + Refresh + Thumbnail Size Slider
    {
        const float sliderGroupW = 195.0f;
        const float refreshW = 28.0f;
        const float avail = ImGui::GetContentRegionAvail().x;
        const bool showSlider = avail > 340.0f;
        const float searchW = std::max(80.0f, avail - refreshW - 8.0f - (showSlider ? sliderGroupW + 8.0f : 0.0f));

        const ImVec2 searchPos = ImGui::GetCursorScreenPos();
        ImGui::SetNextItemWidth(searchW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {24.0f, 5.0f});
        ImGui::InputTextWithHint("##Buscar", TR("Search assets...", "Buscar recursos..."), filter, sizeof(filter));
        ImGui::PopStyleVar();
        RebelUI::DrawIcon(*ImGui::GetWindowDrawList(), RebelUI::Icon::Search,
                          {searchPos.x + 12.0f, searchPos.y + ImGui::GetFrameHeight() * 0.5f}, 12.0f,
                          ImGui::GetColorU32(pal.textMuted));

        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::IconButton("##RefreshAssets", RebelUI::Icon::Refresh,
                                TR("Refresh assets & rebuild thumbnails", "Actualizar recursos y miniaturas"),
                                {refreshW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
            assets.Scan();
            ClearThumbnails();
        }

        if (showSlider) {
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(pal.textMuted, "%s", TR("Size:", "Tamaño:"));
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::SetNextItemWidth(118.0f);
            if (ImGui::SliderFloat("##ThumbSize", &prefs.thumbnailSize, 68.0f, 156.0f, "%.0f px")) {
                prefs.Save();
            }
        }
    }

    ImGui::BeginDisabled(playing && assetTab != 5);
    if (assetTab == 4) {
        ImGui::Spacing();
        ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x - 104.0f));
        ImGui::InputText("##EscenaNombre", sceneName, sizeof(sceneName));
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Save", "Guardar"), {96.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Save)) {
            SaveScene();
        }
    }
    ImGui::Spacing();

    // Responsive Thumbnail Card Grid
    const float thumbBox = prefs.thumbnailSize;
    const float cardWidth = thumbBox + 14.0f;
    const float labelHeight = 26.0f;
    const float cardHeight = thumbBox + labelHeight + 10.0f;
    const float cellGap = 10.0f;
    const float availWidth = ImGui::GetContentRegionAvail().x;
    const int cols = std::max(1, static_cast<int>((availWidth + cellGap) / (cardWidth + cellGap)));

    int thumbBudget = 2; // Progressive generation: max 2 new thumbnails per frame so UI stays silky smooth.

    if (ImGui::BeginTable("AssetCardGrid", cols, ImGuiTableFlags_ScrollY, ImGui::GetContentRegionAvail())) {
        for (const auto& e : entries) {
            if (assetTab != 0 && (static_cast<int>(e.kind) + 1) != assetTab)
                continue;
            if (filter[0] != 0 && !Contains(e.label, filter) && !Contains(e.key, filter))
                continue;

            ImGui::TableNextColumn();
            ImGui::PushID(e.key.c_str());

            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 pMax{p.x + cardWidth, p.y + cardHeight};
            const bool isSelected = (selectedAssetKey == e.key);
            auto* draw = ImGui::GetWindowDrawList();

            // Hitbox button
            ImGui::InvisibleButton("##CardItem", {cardWidth, cardHeight});
            const bool hovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(0)) {
                selectedAssetKey = e.key;
            }

            // Card container
            const ImU32 cardBg = ImGui::GetColorU32(isSelected ? pal.accentSoft
                                                    : hovered  ? pal.bgCardHeader
                                                               : pal.bgCard);
            const ImU32 cardBorder = ImGui::GetColorU32(isSelected ? pal.accent
                                                        : hovered  ? pal.borderStrong
                                                                   : pal.borderSubtle);
            const float borderThickness = isSelected ? 1.6f : 1.0f;
            draw->AddRectFilled(p, pMax, cardBg, pal.rounding + 1.0f);
            draw->AddRect(p, pMax, cardBorder, pal.rounding + 1.0f, 0, borderThickness);

            // Thumbnail studio frame
            const ImVec2 prevMin{p.x + 7.0f, p.y + 7.0f};
            const ImVec2 prevMax{p.x + cardWidth - 7.0f, p.y + 7.0f + thumbBox};
            const float prevW = prevMax.x - prevMin.x;
            const float prevH = prevMax.y - prevMin.y;

            // Type accent strip color
            ImU32 typeStrip = IM_COL32(235, 130, 52, 230); // Mesh orange
            RebelUI::Icon fallbackIcon = RebelUI::Icon::Cube;
            if (e.kind == AssetKind::Texture) {
                typeStrip = IM_COL32(72, 152, 232, 230);
                fallbackIcon = RebelUI::Icon::Texture;
            } else if (e.kind == AssetKind::Prefab) {
                typeStrip = IM_COL32(48, 185, 135, 230);
                fallbackIcon = RebelUI::Icon::Prefab;
            } else if (e.kind == AssetKind::Scene) {
                typeStrip = ImGui::GetColorU32(pal.accent);
                fallbackIcon = RebelUI::Icon::Scene;
            } else if (e.kind == AssetKind::Script) {
                typeStrip = IM_COL32(82, 204, 230, 230);
                fallbackIcon = RebelUI::Icon::Script;
            }

            // Studio gradient backdrop (or checkerboard for textures)
            if (e.kind == AssetKind::Texture) {
                RebelUI::DrawCheckerboard(*draw, prevMin, prevMax, 8.0f, pal.rounding - 1.0f);
            } else {
                const ImU32 gradTop = IM_COL32(28, 32, 40, 255);
                const ImU32 gradBot = IM_COL32(14, 16, 21, 255);
                draw->AddRectFilledMultiColor(prevMin, prevMax, gradTop, gradTop, gradBot, gradBot);
            }

            // Render actual cached thumbnail if available (2D texture, 3D mesh/prefab, or captured scene)
            const ThumbnailEntry* thumb = GetThumbnail(e, thumbBudget);
            if (thumb && thumb->texture) {
                const float pad = (e.kind == AssetKind::Texture || e.kind == AssetKind::Scene) ? 2.0f : 4.0f;
                const float maxW = prevW - pad * 2.0f;
                const float maxH = prevH - pad * 2.0f;
                float drawW = maxW;
                float drawH = maxH;
                if (thumb->aspect > 1.0f) {
                    drawH = maxW / thumb->aspect;
                    if (drawH > maxH) {
                        drawH = maxH;
                        drawW = maxH * thumb->aspect;
                    }
                } else if (thumb->aspect > 0.0f) {
                    drawW = maxH * thumb->aspect;
                    if (drawW > maxW) {
                        drawW = maxW;
                        drawH = maxW / thumb->aspect;
                    }
                }
                const ImVec2 imgMin{prevMin.x + (prevW - drawW) * 0.5f, prevMin.y + (prevH - drawH) * 0.5f};
                const ImVec2 imgMax{imgMin.x + drawW, imgMin.y + drawH};
                const ImVec2 uv0 = thumb->flipY ? ImVec2{0.0f, 1.0f} : ImVec2{0.0f, 0.0f};
                const ImVec2 uv1 = thumb->flipY ? ImVec2{1.0f, 0.0f} : ImVec2{1.0f, 1.0f};
                draw->AddImageRounded(static_cast<ImTextureID>(thumb->texture), imgMin, imgMax, uv0, uv1,
                                      IM_COL32_WHITE, 3.0f);
            } else {
                const float cx = (prevMin.x + prevMax.x) * 0.5f;
                const float cy = (prevMin.y + prevMax.y) * 0.5f;
                RebelUI::DrawIcon(*draw, fallbackIcon, {cx, cy - (e.kind == AssetKind::Script ? 7.0f : 0.0f)},
                                  std::min(34.0f, thumbBox * 0.36f), typeStrip);
                if (e.kind == AssetKind::Script) {
                    const ImVec2 tagSz = ImGui::CalcTextSize("C++");
                    draw->AddText({cx - tagSz.x * 0.5f, cy + 12.0f}, ImGui::GetColorU32(pal.textSecondary), "C++");
                }
            }

            // Crisp type accent strip along bottom of thumbnail preview
            draw->AddRectFilled({prevMin.x, prevMax.y - 2.5f}, prevMax, typeStrip, 1.0f);
            draw->AddRect(prevMin, prevMax, ImGui::GetColorU32(pal.borderSubtle), pal.rounding - 1.0f);

            // Clean wrapped label (up to 2 lines, never truncated at 9 chars)
            const ImVec2 labelMin{p.x + 6.0f, prevMax.y + 5.0f};
            const ImVec2 labelMax{p.x + cardWidth - 6.0f, pMax.y - 4.0f};
            const float labelWrapW = labelMax.x - labelMin.x;
            const ImVec4 labelClip{labelMin.x, labelMin.y, labelMax.x, labelMax.y};
            const ImVec2 singleSz = ImGui::CalcTextSize(e.label.c_str());
            const float textX = singleSz.x < labelWrapW ? (labelMin.x + (labelWrapW - singleSz.x) * 0.5f) : labelMin.x;
            const float textY =
                singleSz.x < labelWrapW
                    ? (labelMin.y + std::max(0.0f, (labelMax.y - labelMin.y - singleSz.y * 0.92f) * 0.45f))
                    : labelMin.y;
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.92f, {textX, textY},
                          ImGui::GetColorU32(isSelected ? ImVec4{1, 1, 1, 1} : pal.textPrimary), e.label.c_str(),
                          nullptr, labelWrapW, &labelClip);

            if (hovered) {
                ImGui::SetTooltip("%s\n%s", e.key.c_str(),
                                  TR("Double-click to open/add. Drag into Scene or Inspector.",
                                     "Doble clic para abrir/añadir. Arrastra a la Escena o Inspector."));
            }

            auto activateAsset = [&]() {
                if (e.kind == AssetKind::Script)
                    OpenScript(e.key);
                else if (e.kind == AssetKind::Scene)
                    OpenScene(assets.Path(e.key));
                else if (e.kind == AssetKind::Mesh) {
                    Remember();
                    AddMesh(e.key, {0, 0, 0});
                } else if (e.kind == AssetKind::Prefab)
                    AddPrefab(e.key, {0, 0, 0});
                else if (e.kind == AssetKind::Texture && scene.Find(selected)) {
                    if (IsObjectLockedByOther(selected)) {
                        const auto owner = CollabLockOwnerInfo(selected);
                        Log("Collab: cannot assign texture — locked by " +
                            (owner ? owner->name : std::string("another user")) + ".");
                    } else {
                        Remember();
                        scene.Find(selected)->texture = e.key;
                        SendObjectToCollab(selected);
                    }
                }
            };

            if (hovered && ImGui::IsMouseDoubleClicked(0)) {
                activateAsset();
            }

            // Context menu (right-click)
            if (ImGui::BeginPopupContextItem("##AssetCtx")) {
                selectedAssetKey = e.key;
                const char* actionText = e.kind == AssetKind::Mesh     ? TR("Add to Scene", "Añadir a la escena")
                                         : e.kind == AssetKind::Prefab ? TR("Instantiate Prefab", "Instanciar prefab")
                                         : e.kind == AssetKind::Texture
                                             ? TR("Apply to Selected Object", "Aplicar al objeto seleccionado")
                                         : e.kind == AssetKind::Scene ? TR("Open Scene", "Abrir escena")
                                                                      : TR("Open Script", "Abrir script");
                if (ImGui::MenuItem(actionText))
                    activateAsset();
                if (e.key != "builtin:cube" &&
                    ImGui::MenuItem(TR("Show in File Manager", "Mostrar en el explorador"))) {
                    Zeal::Platform::RevealInFileManager(assets.Path(e.key));
                }
                ImGui::Separator();
                if (ImGui::MenuItem(TR("Refresh Assets", "Actualizar recursos"))) {
                    assets.Scan();
                    ClearThumbnails();
                }
                ImGui::EndPopup();
            }

            // Drag & Drop with visual thumbnail preview
            if (ImGui::BeginDragDropSource()) {
                const char* payload = e.kind == AssetKind::Mesh      ? "ENGINE_MESH"
                                      : e.kind == AssetKind::Texture ? "ENGINE_TEXTURE"
                                      : e.kind == AssetKind::Prefab  ? "ENGINE_PREFAB"
                                                                     : "ENGINE_SCENE";
                ImGui::SetDragDropPayload(payload, e.key.c_str(), e.key.size() + 1);
                if (thumb && thumb->texture) {
                    const ImVec2 uv0 = thumb->flipY ? ImVec2{0, 1} : ImVec2{0, 0};
                    const ImVec2 uv1 = thumb->flipY ? ImVec2{1, 0} : ImVec2{1, 1};
                    ImGui::Image(static_cast<ImTextureID>(thumb->texture), {36.0f, 36.0f}, uv0, uv1);
                    ImGui::SameLine(0.0f, 8.0f);
                }
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(e.label.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    ImGui::End();
}

void Editor::Console() {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Console", "Consola", "Console");
    ImGui::Begin(title.c_str());

    // Classify messages using the prefixes written by EditorDebugLogHandler
    auto classify = [](const std::string& text) -> int {
        if (text.rfind("[Error] ", 0) == 0)
            return 2;
        if (text.rfind("[Warning] ", 0) == 0)
            return 1;
        return 0;
    };

    std::size_t infoCount = 0;
    std::size_t warnCount = assets.messages.size();
    std::size_t errorCount = 0;
    for (std::size_t i = 0; i < messages.size(); i++) {
        const int sev = classify(messages[i]);
        if (sev == 2)
            errorCount++;
        else if (sev == 1)
            warnCount++;
        else
            infoCount++;
    }

    // Filter toggle buttons: INFO / WARN / ERROR
    const std::string infoLabel = "INFO (" + std::to_string(infoCount) + ")##FilterInfo";
    const std::string warnLabel = "WARN (" + std::to_string(warnCount) + ")##FilterWarn";
    const std::string errorLabel = "ERROR (" + std::to_string(errorCount) + ")##FilterError";

    if (RebelUI::Button(infoLabel.c_str(), {0.0f, 24.0f},
                        consoleShowInfo ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility)) {
        consoleShowInfo = !consoleShowInfo;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::Button(warnLabel.c_str(), {0.0f, 24.0f},
                        consoleShowWarn ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility)) {
        consoleShowWarn = !consoleShowWarn;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (RebelUI::Button(errorLabel.c_str(), {0.0f, 24.0f},
                        consoleShowError ? RebelUI::Kind::Destructive : RebelUI::Kind::Utility)) {
        consoleShowError = !consoleShowError;
    }

    ImGui::SameLine();
    const float clearW = 68.0f;
    const float targetX = ImGui::GetWindowWidth() - clearW - 10.0f;
    if (targetX > ImGui::GetCursorPosX() + 8.0f)
        ImGui::SetCursorPosX(targetX);
    if (RebelUI::Button(TR("Clear", "Limpiar"), {clearW, 24.0f}, RebelUI::Kind::Secondary)) {
        messages.clear();
        assets.messages.clear();
    }
    ImGui::Separator();

    ImGui::BeginChild("##ConsoleScroll", {0.0f, 0.0f});
    auto drawBadgeRow = [&](const char* tag, ImVec4 badgeCol, const std::string& text) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 tSz = ImGui::CalcTextSize(tag);
        const float bw = tSz.x + 10.0f;
        const float bh = tSz.y + 4.0f;
        draw->AddRectFilled(p, {p.x + bw, p.y + bh}, ImGui::GetColorU32({badgeCol.x, badgeCol.y, badgeCol.z, 0.22f}),
                            3.0f);
        draw->AddRect(p, {p.x + bw, p.y + bh}, ImGui::GetColorU32({badgeCol.x, badgeCol.y, badgeCol.z, 0.55f}), 3.0f);
        draw->AddText({p.x + 5.0f, p.y + 2.0f}, ImGui::GetColorU32(badgeCol), tag);
        ImGui::Dummy({bw, bh});
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextWrapped("%s", text.c_str());
    };

    const ImVec4 errorRed(0.92f, 0.28f, 0.30f, 1.0f);
    for (std::size_t i = 0; i < messages.size(); i++) {
        const int sev = classify(messages[i]);
        if (sev == 2 && consoleShowError) {
            drawBadgeRow("ERROR", errorRed, messages[i].substr(8));
        } else if (sev == 1 && consoleShowWarn) {
            drawBadgeRow("WARN", pal.warnAmber, messages[i].substr(10));
        } else if (sev == 0 && consoleShowInfo) {
            drawBadgeRow("INFO", pal.infoBlue, messages[i]);
        }
    }
    if (consoleShowWarn) {
        for (std::size_t i = 0; i < assets.messages.size(); i++) {
            drawBadgeRow("WARN", pal.warnAmber, assets.messages[i]);
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

glm::vec3 Editor::PlacementPoint(const ImVec2& mouse) const {
    const float x = (mouse.x - sceneOrigin.x) / std::max(sceneSize.x, 1.f) * 2.f - 1.f;
    const float y = 1.f - (mouse.y - sceneOrigin.y) / std::max(sceneSize.y, 1.f) * 2.f;
    const int px = static_cast<int>((mouse.x - sceneOrigin.x) / std::max(sceneSize.x, 1.f) * renderer.Width());
    const int py = renderer.Height() - 1 -
                   static_cast<int>((mouse.y - sceneOrigin.y) / std::max(sceneSize.y, 1.f) * renderer.Height());
    if (const auto point = renderer.SurfacePoint(px, py, camera))
        return *point;
    const auto inverse = glm::inverse(camera.Projection(sceneSize.x / std::max(sceneSize.y, 1.f)) * camera.View());
    auto nearPoint = inverse * glm::vec4(x, y, -1, 1);
    nearPoint /= nearPoint.w;
    auto farPoint = inverse * glm::vec4(x, y, 1, 1);
    farPoint /= farPoint.w;
    const auto direction = glm::normalize(glm::vec3(farPoint - nearPoint));
    if (std::abs(direction.y) > .0001f) {
        const float t = -nearPoint.y / direction.y;
        if (t > 0 && t < 500.f)
            return glm::vec3(nearPoint) + direction * t;
    }
    return camera.position + camera.Forward() * 5.f;
}

void Editor::Viewport(float dt) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    // A scene accepted is prepared on the next frame.
    if (IsLoading())
        return;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    const std::string title = PanelTitle("Scene", "Escena", "Scene");
    ImGui::Begin(title.c_str());
    ImGui::PopStyleVar();

    sceneOrigin = ImGui::GetCursorScreenPos();
    sceneSize = ImGui::GetContentRegionAvail();

    if (sceneSize.x < 1 || sceneSize.y < 1) {
        scriptInput.Reset();
        inputReader.ResetMouse();
        SyncCursorLock();
        ImGui::End();
        return;
    }
    const bool windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    auto& io = ImGui::GetIO();
    if (playing && playerController) {
        if (playerCaptured && (ImGui::IsKeyPressed(ImGuiKey_Escape) || paused ||
                               nativeWindow && !glfwGetWindowAttrib(nativeWindow, GLFW_FOCUSED)))
            ReleasePlayerInput();
        if (!paused && !playerCaptured && windowHovered && ImGui::IsMouseClicked(0))
            CapturePlayerInput();
        playerInput = PlayerInput{};
        playerInput.yaw = camera.yaw;
        if (playerCaptured && !paused) {
            if (nativeWindow) {
                double x = 0, y = 0;
                glfwGetCursorPos(nativeWindow, &x, &y);
                if (rawMouseReady) {
                    const float sensitivity = playerController->Settings().sensitivity;
                    camera.yaw += static_cast<float>(x - lastMouseX) * sensitivity;
                    camera.pitch =
                        std::clamp(camera.pitch - static_cast<float>(y - lastMouseY) * sensitivity, -89.f, 89.f);
                }
                lastMouseX = x;
                lastMouseY = y;
                rawMouseReady = true;
            }
            playerInput.yaw = camera.yaw;
            playerInput.move.x =
                (ImGui::IsKeyDown(ImGuiKey_D) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.f : 0.f);
            playerInput.move.y =
                (ImGui::IsKeyDown(ImGuiKey_W) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.f : 0.f);
            playerInput.jumpPressed = ImGui::IsKeyPressed(ImGuiKey_Space, false);
            playerInput.crouch = io.KeyCtrl;
            playerInput.walk = io.KeyShift;
            if (ImGui::IsKeyPressed(ImGuiKey_F))
                ToggleFlashlight();
            if (ImGui::IsKeyPressed(ImGuiKey_R))
                playerController->Respawn();
        }
    } else {
        if (!ImGui::IsMouseDown(1))
            navigating = false;
        if (windowHovered && ImGui::IsMouseClicked(1))
            navigating = true;
        if (navigating) {
            camera.yaw += io.MouseDelta.x * .20f;
            camera.pitch = std::clamp(camera.pitch - io.MouseDelta.y * .20f, -89.f, 89.f);
            const auto forward = camera.Forward(), right = glm::normalize(glm::cross(forward, glm::vec3(0, 1, 0)));
            glm::vec3 movement(0);
            if (ImGui::IsKeyDown(ImGuiKey_W))
                movement += forward;
            if (ImGui::IsKeyDown(ImGuiKey_S))
                movement -= forward;
            if (ImGui::IsKeyDown(ImGuiKey_D))
                movement += right;
            if (ImGui::IsKeyDown(ImGuiKey_A))
                movement -= right;
            if (ImGui::IsKeyDown(ImGuiKey_E))
                movement.y += 1;
            if (ImGui::IsKeyDown(ImGuiKey_Q))
                movement.y -= 1;
            if (glm::length(movement) > .001f)
                camera.position += glm::normalize(movement) * camera.speed * (io.KeyShift ? 3.f : 1.f) * dt;
        }
        if (windowHovered && !navigating && ImGui::IsMouseDragging(2)) {
            const auto right = glm::normalize(glm::cross(camera.Forward(), glm::vec3(0, 1, 0)));
            camera.position -= right * io.MouseDelta.x * .015f;
            camera.position += glm::vec3(0, 1, 0) * io.MouseDelta.y * .015f;
        }
        if (windowHovered && io.MouseWheel != 0 && !ImGui::IsAnyItemActive())
            camera.position += camera.Forward() * io.MouseWheel * std::max(1.f, camera.speed * .3f);
        if (playing && windowHovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))
            ToggleFlashlight();
    }

    // Allow Escape or losing window focus to release a script-requested cursor lock.
    if (scriptCursorLocked && (ImGui::IsKeyPressed(ImGuiKey_Escape) || paused ||
                               (nativeWindow != nullptr && !glfwGetWindowAttrib(nativeWindow, GLFW_FOCUSED)))) {
        scriptInput.SetCursorLocked(false);
        SyncCursorLock();
    }

    const bool cursorCaptured = playerCaptured || scriptCursorLocked;
    const bool viewportFocused = cursorCaptured || ImGui::IsWindowFocused();
    const bool gameReceivesInput =
        playing && !paused && !pendingPlayer.valid() && viewportFocused && !io.AppFocusLost && !io.WantTextInput &&
        !navigating && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

    if (gameReceivesInput) {
        const ImVec2 sceneEnd(sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y);
        const bool mouseInScene = windowHovered && ImGui::IsMouseHoveringRect(sceneOrigin, sceneEnd);
        const Vector2 viewportOrigin(sceneOrigin.x, sceneOrigin.y);
        scriptInput.Advance(inputReader.Sample(cursorCaptured || mouseInScene, viewportOrigin));
    } else {
        scriptInput.Reset();
        inputReader.ResetMouse();
    }

    TickPlay(dt);
    SyncCursorLock();
    if (!playing) {
        UpdateEditSkinPalettes();
    }
    const Scene& visibleScene = RenderScene();
    UpdateParticles(visibleScene, dt);
    renderer.Resize(static_cast<int>(sceneSize.x), static_cast<int>(sceneSize.y));
    renderer.Draw(visibleScene, assets, camera, playing ? 0 : selected, playing ? false : scene.view.showGrid,
                  &skinPalettes, &particleBatches);
    if (!paused) {
        Debug::TickDraw(dt);
    }
    if (!playing && !sceneThumbCaptured && !scenePath.empty()) {
        CaptureActiveSceneThumbnail();
    }
    ImGui::Image(static_cast<ImTextureID>(renderer.ColorTexture()), sceneSize, {0, 1}, {1, 0});

    // Attach Drag & Drop and hover detection directly to the 3D scene image!
    const bool imageHovered = ImGui::IsItemHovered();
    if (!playing && ImGui::BeginDragDropTarget()) {
        if (const auto* p = ImGui::AcceptDragDropPayload("ENGINE_MESH")) {
            Remember();
            AddMesh(static_cast<const char*>(p->Data), PlacementPoint(io.MousePos));
        }
        if (const auto* p = ImGui::AcceptDragDropPayload("ENGINE_PREFAB"))
            AddPrefab(static_cast<const char*>(p->Data), PlacementPoint(io.MousePos));
        if (const auto* p = ImGui::AcceptDragDropPayload("ENGINE_TEXTURE")) {
            if (auto* obj = scene.Find(selected)) {
                if (IsObjectLockedByOther(obj->id)) {
                    const auto owner = CollabLockOwnerInfo(obj->id);
                    Log("Collab: cannot assign texture — locked by " +
                        (owner ? owner->name : std::string("another user")) + ".");
                } else {
                    Remember();
                    obj->texture = static_cast<const char*>(p->Data);
                    SendObjectToCollab(obj->id);
                }
            }
        }
        if (const auto* p = ImGui::AcceptDragDropPayload("ENGINE_SCENE"))
            OpenScene(assets.Path(static_cast<const char*>(p->Data)));
        ImGui::EndDragDropTarget();
    }

    // Sleek Floating Top-Left Gizmo & View Toolbar Pill (matching mockup!)
    bool hudHovered = false;
    if (!playing) {
        const float hudWidth = snap ? 260.0f : 206.0f;
        const float hudHeight = 36.0f;
        const ImVec2 hudPos{sceneOrigin.x + 12.0f, sceneOrigin.y + 12.0f};
        ImGui::SetCursorScreenPos(hudPos);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, {pal.bgToolbar.x, pal.bgToolbar.y, pal.bgToolbar.z, 0.90f});
        ImGui::PushStyleColor(ImGuiCol_Border, pal.borderStrong);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6.0f, 4.0f});

        if (ImGui::BeginChild("##ViewportHUD", {hudWidth, hudHeight}, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar)) {
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
                hudHovered = true;
            const ImVec2 btnSz{28.0f, 26.0f};
            if (RebelUI::IconButton("##HudMove", RebelUI::Icon::Move, TR("Move [W]", "Mover [W]"), btnSz,
                                    operation == ImGuizmo::TRANSLATE ? RebelUI::Kind::Primary
                                                                     : RebelUI::Kind::Utility)) {
                operation = ImGuizmo::TRANSLATE;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudRot", RebelUI::Icon::Rotate, TR("Rotate [E]", "Rotar [E]"), btnSz,
                                    operation == ImGuizmo::ROTATE ? RebelUI::Kind::Primary : RebelUI::Kind::Utility)) {
                operation = ImGuizmo::ROTATE;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudScale", RebelUI::Icon::Scale, TR("Scale [R]", "Escalar [R]"), btnSz,
                                    operation == ImGuizmo::SCALE ? RebelUI::Kind::Primary : RebelUI::Kind::Utility)) {
                operation = ImGuizmo::SCALE;
            }

            // Vertical divider
            ImGui::SameLine(0.0f, 6.0f);
            {
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddLine({sp.x, sp.y + 3.0f}, {sp.x, sp.y + 23.0f},
                                                    ImGui::GetColorU32(pal.borderStrong));
                ImGui::Dummy({1.0f, 26.0f});
            }
            ImGui::SameLine(0.0f, 6.0f);

            if (RebelUI::IconButton("##HudSpace", local ? RebelUI::Icon::Local : RebelUI::Icon::World,
                                    local ? TR("Space: Local (click for World)", "Espacio: Local (clic para Mundo)")
                                          : TR("Space: World (click for Local)", "Espacio: Mundo (clic para Local)"),
                                    btnSz, RebelUI::Kind::Utility, local)) {
                local = !local;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudSnap", RebelUI::Icon::Snap, TR("Toggle Snapping", "Alternar ajuste (Snap)"),
                                    btnSz, RebelUI::Kind::Utility, snap)) {
                snap = !snap;
            }
            if (snap) {
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(44.0f);
                ImGui::DragFloat("##HUD_Snap", &snapValue, 0.1f, 0.1f, 100.0f, "%.1f");
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudGrid", RebelUI::Icon::Grid, TR("Toggle Grid", "Alternar rejilla"), btnSz,
                                    RebelUI::Kind::Utility, scene.view.showGrid)) {
                Remember();
                scene.view.showGrid = !scene.view.showGrid;
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
    }

    if (playing && playerController) {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 center(sceneOrigin.x + sceneSize.x * .5f, sceneOrigin.y + sceneSize.y * .5f);
        draw->AddLine({center.x - 5, center.y}, {center.x + 5, center.y}, IM_COL32(240, 245, 240, 220));
        draw->AddLine({center.x, center.y - 5}, {center.x, center.y + 5}, IM_COL32(240, 245, 240, 220));
        const std::string status =
            std::string(playerCaptured ? "FPS" : TR("Click to control", "Clic para controlar")) + "  |  " +
            (playerController->Grounded() ? TR("Ground", "Suelo") : TR("Airborne", "Aire")) + "  |  " +
            (playerController->Crouched() ? TR("Crouched", "Agachado") : TR("Standing", "De pie"));
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 12}, IM_COL32(245, 245, 235, 255), status.c_str());
    }

    const bool hovered = imageHovered && !hudHovered;
    auto* object = scene.Find(selected);
    if (object && !navigating && !playing && !IsObjectLockedByOther(object->id)) {
        const auto view = camera.View(), projection = camera.Projection(sceneSize.x / sceneSize.y);
        auto matrix = scene.WorldMatrix(object->id);
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(sceneOrigin.x, sceneOrigin.y, sceneSize.x, sceneSize.y);
        const float amount = operation == ImGuizmo::ROTATE ? 15.f : snapValue;
        const float steps[] = {amount, amount, amount};
        const bool changed = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation,
                                                  local ? ImGuizmo::LOCAL : ImGuizmo::WORLD, glm::value_ptr(matrix),
                                                  nullptr, snap ? steps : nullptr);
        const bool usingGizmo = ImGuizmo::IsUsing();
        if (usingGizmo && !gizmoWasUsing)
            Remember();
        if (changed) {
            const std::optional<Transform> localTransform = scene.LocalTransformFromWorld(*object, matrix);

            if (localTransform) {
                SetTransformCommand command{};
                command.objectId = object->id;
                command.localTransform = *localTransform;
                ApplySetTransform(scene, command);
                SendTransformToCollab(object->id, object->transform);
            } else {
                Log("Cannot apply this transform under the current parent.");
            }
        }
        gizmoWasUsing = usingGizmo;
    } else
        gizmoWasUsing = false;

    uint32_t helperHit = 0;

    if (!playing && scene.view.showHelpers) {
        const auto vp = camera.Projection(sceneSize.x / sceneSize.y) * camera.View();
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(sceneOrigin, {sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y}, true);
        for (const auto& helper : scene.objects) {
            if ((!helper.light && !helper.camera) || !scene.IsVisible(helper.id))
                continue;
            const auto clip = vp * scene.WorldMatrix(helper.id) * glm::vec4(0, 0, 0, 1);
            if (clip.w <= 0)
                continue;
            const auto ndc = glm::vec3(clip) / clip.w;
            if (std::abs(ndc.x) > 1 || std::abs(ndc.y) > 1 || ndc.z < -1 || ndc.z > 1)
                continue;
            const ImVec2 point(sceneOrigin.x + (ndc.x + 1) * .5f * sceneSize.x,
                               sceneOrigin.y + (1 - ndc.y) * .5f * sceneSize.y);
            const bool light = helper.light.has_value();
            const ImU32 color = light ? IM_COL32(255, 209, 99, 255) : IM_COL32(107, 193, 241, 255);
            draw->AddCircleFilled(point, 11, IM_COL32(18, 21, 28, 225));
            draw->AddCircle(point, 11, color, 18, 1.2f);
            RebelUI::DrawIcon(*draw, light ? RebelUI::Icon::Light : RebelUI::Icon::Camera, point, 12.0f, color);
            const float dx = io.MousePos.x - point.x, dy = io.MousePos.y - point.y;
            if (hovered && dx * dx + dy * dy < 144.f)
                helperHit = helper.id;
        }
        draw->PopClipRect();
    }

    if (!playing && showColliders)
        DrawCollisionHelpers();
    if (!playing)
        DrawCollabOverlays(glfwGetTime());

    if (!playing && hovered && ImGui::IsMouseClicked(0) && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()) {
        const int x = static_cast<int>((io.MousePos.x - sceneOrigin.x) / sceneSize.x * renderer.Width());
        const int y =
            renderer.Height() - 1 - static_cast<int>((io.MousePos.y - sceneOrigin.y) / sceneSize.y * renderer.Height());
        const uint32_t picked = helperHit ? helperHit : renderer.Pick(x, y);
        if (picked != 0 && IsObjectLockedByOther(picked)) {
            const auto owner = CollabLockOwnerInfo(picked);
            Log("Collab: object is locked by " + (owner ? owner->name : std::string("another user")) + ".");
        } else {
            if (io.KeyCtrl && picked != 0) {
                ToggleSelection(picked);
            } else {
                SelectSingle(picked);
            }
        }
    }

    PublishCollabPresence(glfwGetTime(), hovered);

    if (!playing && hovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))
        FocusSelection();
    if (!playing) {
        const char* hint = TR("RMB + WASD: Navigate  |  F: Frame", "Clic der. + WASD: Navegar  |  F: Enfocar");
        const ImVec2 hSz = ImGui::CalcTextSize(hint);
        const ImVec2 pillMin{sceneOrigin.x + 12.0f, sceneOrigin.y + sceneSize.y - 30.0f};
        const ImVec2 pillMax{pillMin.x + hSz.x + 18.0f, pillMin.y + 22.0f};
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pillMin, pillMax, ImGui::GetColorU32({pal.bgMenu.x, pal.bgMenu.y, pal.bgMenu.z, 0.78f}),
                            5.0f);
        draw->AddText({pillMin.x + 9.0f, pillMin.y + 3.0f}, ImGui::GetColorU32(pal.textSecondary), hint);
    }
    ImGui::End();
}

void Editor::Shortcuts() {
    const auto& io = ImGui::GetIO();
    if (playing || io.WantTextInput || ImGui::IsAnyItemActive() || navigating || ImGuizmo::IsUsing())
        return;
    if (io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_S))
            SaveScene();
        if (ImGui::IsKeyPressed(ImGuiKey_Z))
            Undo();
        if (ImGui::IsKeyPressed(ImGuiKey_Y))
            Redo();
        if (ImGui::IsKeyPressed(ImGuiKey_D))
            DuplicateSelection();
        if (ImGui::IsKeyPressed(ImGuiKey_C))
            CopySelection();
        if (ImGui::IsKeyPressed(ImGuiKey_V))
            PasteSelection();

    } else {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete))
            DeleteSelection();
        if (ImGui::IsKeyPressed(ImGuiKey_W))
            operation = ImGuizmo::TRANSLATE;
        if (ImGui::IsKeyPressed(ImGuiKey_E))
            operation = ImGuizmo::ROTATE;
        if (ImGui::IsKeyPressed(ImGuiKey_R))
            operation = ImGuizmo::SCALE;
    }
}

void Editor::Frame(float dt) {
    PollCollab();
    PollScriptBuild();
    PollScriptWatch(dt);
    PrepareResources();
    ImGuizmo::BeginFrame();
    Shell();
    if (LoadingFrame())
        return;
    ImGui::BeginDisabled(playing);
    Hierarchy();
    Inspector();
    SceneSettingsPanel();
    ImGui::EndDisabled();
    Assets();
    Console();
    Viewport(dt);
    Shortcuts();
}

void Editor::SceneSettingsPanel() {
    using namespace ZealUI;
    const std::string title = PanelTitle("Scene Settings", "Ajustes de Escena", "SceneSettings");
    ImGui::Begin(title.c_str());
    SceneSettings();
    ImGui::End();
}

void Editor::SceneSettings() {
    using namespace ZealUI;
    Scene& settings = playing ? playScene : scene;
    const bool trackSceneDiff = !playing && IsInCollabSession();
    const SceneLighting beforeLighting = settings.lighting;
    const DayNightCycle beforeDayNight = settings.dayNight;

    // Lighting Card
    {
        const auto card = RebelUI::BeginComponentCard("SceneLighting", TR("Lighting", "Iluminación"),
                                                      RebelUI::Icon::Light, nullptr, true, false, false);
        if (card.open) {
            if (ImGui::BeginTable("##LightingProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Ambient Color", "Color ambiente"));
                auto color = settings.lighting.ambientColor;
                const bool changed =
                    ImGui::ColorEdit3("##AmbientCol", glm::value_ptr(color), ImGuiColorEditFlags_NoInputs);
                if (ImGui::IsItemActivated())
                    Remember();
                if (changed)
                    settings.lighting.ambientColor = color;

                RebelUI::PropertyLabel(TR("Intensity", "Intensidad"));
                float intensity = settings.lighting.ambientIntensity;
                const bool valueChanged = ImGui::SliderFloat("##IntensidadAmbiente", &intensity, 0.0f, 4.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (valueChanged && std::isfinite(intensity))
                    settings.lighting.ambientIntensity = std::clamp(intensity, 0.0f, 10.0f);

                RebelUI::PropertyLabel(TR("Background", "Fondo"));
                auto bg = settings.lighting.background;
                const bool bgChanged =
                    ImGui::ColorEdit3("##SceneBgCol", glm::value_ptr(bg), ImGuiColorEditFlags_NoInputs);
                if (ImGui::IsItemActivated())
                    Remember();
                if (bgChanged)
                    settings.lighting.background = bg;

                ImGui::EndTable();
            }
            RebelUI::EndComponentCard();
        }
    }

    // Day/Night Cycle Card
    {
        bool cycle = settings.dayNight.enabled;
        const auto card = RebelUI::BeginComponentCard("DayNightCard", TR("Day / Night Cycle", "Ciclo Día / Noche"),
                                                      RebelUI::Icon::World, &cycle, true, false, false);
        if (card.toggledEnabled) {
            Scene candidate = settings;
            candidate.dayNight.enabled = cycle;
            try {
                candidate.ValidateHierarchy();
                candidate.UpdateDayNight(0);
                Remember();
                settings = std::move(candidate);
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }
        if (card.open) {
            if (settings.dayNight.enabled) {
                if (ImGui::BeginTable("##CycleProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                    ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                    RebelUI::PropertyLabel(TR("Sun Angle", "Ángulo solar"));
                    float angle = settings.dayNight.angle;
                    const bool moved = ImGui::SliderFloat("##Hora", &angle, 0.0f, 360.0f, "%.0f deg");
                    if (ImGui::IsItemActivated())
                        Remember();
                    if (moved && std::isfinite(angle)) {
                        settings.dayNight.angle = angle;
                        settings.UpdateDayNight(0);
                    }

                    RebelUI::PropertyLabel(TR("Duration", "Duración"));
                    float duration = settings.dayNight.duration;
                    const bool durationChanged =
                        ImGui::DragFloat("##CycleDur", &duration, 0.5f, 0.1f, 10000.0f, "%.1f s");
                    if (ImGui::IsItemActivated())
                        Remember();
                    if (durationChanged && std::isfinite(duration))
                        settings.dayNight.duration = std::clamp(duration, 0.1f, 10000.0f);

                    ImGui::EndTable();
                }
                ImGui::Spacing();
                const float btnW = (ImGui::GetContentRegionAvail().x - 12.0f) / 3.0f;
                if (RebelUI::Button(TR("Day", "Día"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                    Remember();
                    settings.dayNight.angle = 0;
                    settings.UpdateDayNight(0);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Sunset", "Atardecer"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                    Remember();
                    settings.dayNight.angle = 80;
                    settings.UpdateDayNight(0);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Night", "Noche"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                    Remember();
                    settings.dayNight.angle = 180;
                    settings.UpdateDayNight(0);
                }
                ImGui::Spacing();
                ImGui::TextDisabled("%s", TR("Play animates the cycle. Stop restores the scene.",
                                             "Play anima el ciclo. Stop restaura la escena."));
            } else {
                ImGui::TextDisabled("%s", TR("Enable the checkbox above to animate sun & moon.",
                                             "Activa la casilla superior para animar sol y luna."));
            }
            RebelUI::EndComponentCard();
        }
    }

    // Scene Save / Quick Info Card
    {
        const auto card = RebelUI::BeginComponentCard("SceneInfoCard", TR("Scene File", "Archivo de Escena"),
                                                      RebelUI::Icon::Scene, nullptr, true, false, false);
        if (card.open) {
            if (ImGui::BeginTable("##SceneFileProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Scene Name", "Nombre"));
                ImGui::InputText("##SceneSettingsName", sceneName, sizeof(sceneName));

                RebelUI::PropertyLabel(TR("Grid", "Rejilla"));
                bool grid = settings.view.showGrid;
                if (RebelUI::ToggleSwitch("##SceneGridToggle", &grid)) {
                    Remember();
                    settings.view.showGrid = grid;
                }

                RebelUI::PropertyLabel(TR("Wire Selection", "Borde selección"));
                bool hi = settings.view.highlightSelection;
                if (RebelUI::ToggleSwitch("##SceneHiToggle", &hi)) {
                    Remember();
                    settings.view.highlightSelection = hi;
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            if (RebelUI::Button(TR("Save Scene", "Guardar escena"), {ImGui::GetContentRegionAvail().x, 26.0f},
                                RebelUI::Kind::Secondary, false, RebelUI::Icon::Save)) {
                SaveScene();
            }
            RebelUI::EndComponentCard();
        }
    }

    // Render Pipeline (HDR/Bloom/FXAA/CSM/SSAO) + GPU Profiler Card
    {
        const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
            "RenderPipelineCard", TR("Render Pipeline & GPU Profiler", "Pipeline Render y Profiler GPU"),
            RebelUI::Icon::Light, nullptr, false, false, true);
        if (card.open) {
            if (ImGui::BeginTable("##RenderPipeProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Shadows (CSM)", "Sombras (CSM)"));
                RebelUI::ToggleSwitch("##PipeShadows", &renderer.shadowsEnabled);
                RebelUI::PropertyLabel("SSAO");
                RebelUI::ToggleSwitch("##PipeSSAO", &renderer.ssaoEnabled);
                RebelUI::PropertyLabel("Skybox");
                RebelUI::ToggleSwitch("##PipeSky", &renderer.skyboxEnabled);
                RebelUI::PropertyLabel("Bloom (HDR)");
                RebelUI::ToggleSwitch("##PipeBloom", &renderer.bloomEnabled);
                RebelUI::PropertyLabel("FXAA");
                RebelUI::ToggleSwitch("##PipeFXAA", &renderer.fxaaEnabled);

                RebelUI::PropertyLabel(TR("Exposure", "Exposición"));
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::SliderFloat("##PipeExposure", &renderer.exposure, 0.2f, 3.0f, "%.2f");
                if (renderer.bloomEnabled) {
                    RebelUI::PropertyLabel("Bloom Thresh");
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::SliderFloat("##PipeBloomTh", &renderer.bloomThreshold, 0.2f, 4.0f, "%.2f");
                    RebelUI::PropertyLabel("Bloom Int.");
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::SliderFloat("##PipeBloomInt", &renderer.bloomIntensity, 0.0f, 2.0f, "%.2f");
                }
                ImGui::EndTable();
            }
            ImGui::Separator();
            const RenderStats& st = renderer.Stats();
            ImGui::Text("GPU Total: %.2f ms  |  Draw Calls: %u", st.totalGpuMs, st.drawCalls);
            ImGui::TextDisabled("Shadows: %.2f ms | PrePass: %.2f ms | SSAO: %.2f ms", st.shadowsMs, st.prepassMs, st.ssaoMs);
            ImGui::TextDisabled("Scene:   %.2f ms | PostFX:  %.2f ms", st.sceneMs, st.postFxMs);
            RebelUI::EndComponentCard();
        }
    }

    if (trackSceneDiff) {
        const bool lightingChanged = beforeLighting.position != settings.lighting.position ||
                                     beforeLighting.background != settings.lighting.background ||
                                     beforeLighting.ambientColor != settings.lighting.ambientColor ||
                                     beforeLighting.ambientIntensity != settings.lighting.ambientIntensity ||
                                     beforeDayNight.enabled != settings.dayNight.enabled ||
                                     beforeDayNight.angle != settings.dayNight.angle ||
                                     beforeDayNight.duration != settings.dayNight.duration;
        if (lightingChanged) {
            SendSceneSnapshotToCollab();
        }
    }
}

void Editor::LightInspector(GameObject& object) {
    using namespace ZealUI;
    auto& light = *object.light;
    bool enabled = light.enabled;
    const auto card =
        RebelUI::BeginComponentCard("Light", TR("Light", "Luz"), RebelUI::Icon::Light, &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        light.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        light = LightComponent{};
    }
    if (card.open) {
        if (ImGui::BeginTable("##LightProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 96.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Type", "Tipo"));
            int type = light.type == LightType::Directional ? 0 : light.type == LightType::Point ? 1 : 2;
            const char* typeItems = Preferences().language == EditorLanguage::Spanish
                                        ? "Direccional\0Puntual\0Foco (Spot)\0"
                                        : "Directional\0Point\0Spot\0";
            if (ImGui::Combo("##LightType", &type, typeItems)) {
                Remember();
                light.type = type == 0 ? LightType::Directional : type == 1 ? LightType::Point : LightType::Spot;
                if (light.type != LightType::Directional &&
                    (object.id == scene.dayNight.sun || object.id == scene.dayNight.moon)) {
                    scene.dayNight.enabled = false;
                }
            }

            RebelUI::PropertyLabel(TR("Color", "Color"));
            auto color = light.color;
            const bool changed = ImGui::ColorEdit3("##LightColor", glm::value_ptr(color), ImGuiColorEditFlags_NoInputs);
            if (ImGui::IsItemActivated())
                Remember();
            if (changed)
                light.color = color;

            auto field = [&](const char* label, const char* id, float& destination, float low, float high,
                             float speed) {
                RebelUI::PropertyLabel(label);
                float value = destination;
                const bool edited = ImGui::DragFloat(id, &value, speed, low, high, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (edited && std::isfinite(value))
                    destination = std::clamp(value, low, high);
            };
            field(TR("Intensity", "Intensidad"), "##Intensidad", light.intensity, 0.0f, 100.0f, 0.05f);
            if (light.type != LightType::Directional) {
                field(TR("Range", "Alcance"), "##Alcance", light.range, 0.01f, 10000.0f, 0.1f);
            }
            if (light.type == LightType::Spot) {
                field(TR("Inner Cone", "Cono interno"), "##Interior", light.innerAngle, 0.1f,
                      std::min(light.outerAngle, 89.8f), 0.1f);
                field(TR("Outer Cone", "Cono externo"), "##Exterior", light.outerAngle, light.innerAngle, 89.9f, 0.1f);
                RebelUI::PropertyLabel(TR("Follow Cam", "Seguir cámara"));
                bool follow = light.followCamera;
                if (RebelUI::ToggleSwitch("##FollowCam", &follow)) {
                    Remember();
                    light.followCamera = follow;
                }
            }
            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.light.reset();
    }
}

void Editor::CameraInspector(GameObject& object) {
    using namespace ZealUI;
    auto& component = *object.camera;
    bool enabled = component.enabled;
    const auto card = RebelUI::BeginComponentCard("Camera", TR("Camera", "Cámara"), RebelUI::Icon::Camera, &enabled,
                                                  true, true, true);
    if (card.toggledEnabled) {
        Remember();
        component.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        component = CameraComponent{};
    }
    if (card.open) {
        if (ImGui::BeginTable("##CameraProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 96.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Main Camera", "Cámara principal"));
            bool main = component.main;
            if (RebelUI::ToggleSwitch("##MainCam", &main)) {
                Remember();
                if (main)
                    for (auto& other : scene.objects)
                        if (other.camera)
                            other.camera->main = false;
                component.main = main;
            }

            RebelUI::PropertyLabel(TR("Field of View", "Campo visión"));
            float fov = component.fov;
            const bool changed = ImGui::SliderFloat("##CamFOV", &fov, 10.0f, 120.0f, "%.0f deg");
            if (ImGui::IsItemActivated())
                Remember();
            if (changed && std::isfinite(fov))
                component.fov = fov;

            RebelUI::PropertyLabel(TR("Move Speed", "Velocidad"));
            float speed = component.moveSpeed;
            const bool edited = ImGui::DragFloat("##CamSpeed", &speed, 0.1f, 0.01f, 1000.0f, "%.2f");
            if (ImGui::IsItemActivated())
                Remember();
            if (edited && std::isfinite(speed))
                component.moveSpeed = std::clamp(speed, 0.01f, 1000.0f);


            RebelUI::PropertyLabel(TR("Near Plane", "Plano cercano"));
            float nearP = component.nearPlane;
            const float maxNear = std::max(0.02f, component.farPlane - 0.1f);
            const bool nearEdited = ImGui::DragFloat("##CamNear", &nearP, 0.01f, 0.01f, maxNear, "%.2f");
            if (ImGui::IsItemActivated())
                Remember();
            if (nearEdited && std::isfinite(nearP)) {
                component.nearPlane = std::clamp(nearP, 0.01f, maxNear);
            }

            RebelUI::PropertyLabel(TR("Far Plane", "Plano lejano"));
            float farP = component.farPlane;
            const float minFar = component.nearPlane + 0.1f;
            const bool farEdited = ImGui::DragFloat("##CamFar", &farP, 1.0f, minFar, 10000.0f, "%.1f");
            if (ImGui::IsItemActivated())
                Remember();
            if (farEdited && std::isfinite(farP)) {
                component.farPlane = std::clamp(farP, minFar, 10000.0f);
            }

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.camera.reset();
    }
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

void Editor::ColliderInspector(GameObject& object) {
    using namespace ZealUI;
    auto& c = *object.collider;
    bool enabled = c.enabled;
    const auto card = RebelUI::BeginComponentCard("Collider", TR("Collider", "Colisionador"), RebelUI::Icon::Collider,
                                                  &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        c.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        c = ColliderComponent{};
    }
    if (card.open) {
        if (ImGui::BeginTable("##ColliderProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 92.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Shape", "Forma"));
            int type = static_cast<int>(c.type);
            const char* shapes =
                Preferences().language == EditorLanguage::Spanish
                    ? "Caja (Box)\0Esfera (Sphere)\0Cápsula (Capsule)\0Envolvente (Convex)\0Malla estática (Mesh)\0"
                    : "Box\0Sphere\0Capsule\0Convex Hull\0Static Mesh\0";
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##ColShape", &type, shapes)) {
                Remember();
                c.type = static_cast<ColliderType>(type);
            }

            RebelUI::PropertyLabel(TR("Is Trigger", "Es Trigger"));
            bool isTrigger = c.isTrigger;
            if (RebelUI::ToggleSwitch("##ColTrigger", &isTrigger)) {
                Remember();
                c.isTrigger = isTrigger;
            }

            RebelUI::PropertyLabel(TR("Layer", "Capa"));
            int layer = static_cast<int>(c.layer);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragInt("##ColLayer", &layer, 0.1f, 0, 31)) {
                if (ImGui::IsItemActivated())
                    Remember();
                c.layer = static_cast<std::uint32_t>(std::clamp(layer, 0, 31));
            }

            auto editedCenter = c.center;
            bool centerActivated = false;
            const bool centerChanged = RebelUI::DrawVec3Row(TR("Center", "Centro"), editedCenter, 0.0f, 0.02f, 0.0f,
                                                            0.0f, "%.2f", &centerActivated);
            if (centerActivated)
                Remember();
            if (centerChanged) {
                if (std::isfinite(editedCenter.x) && std::isfinite(editedCenter.y) && std::isfinite(editedCenter.z)) {
                    c.center = editedCenter;
                }
            }

            if (c.type == ColliderType::Box) {
                RebelUI::PropertyLabel(TR("Fit to Mesh", "Ajustar malla"));
                bool automatic = c.useMeshBounds;
                if (RebelUI::ToggleSwitch("##FitMesh", &automatic)) {
                    Remember();
                    c.useMeshBounds = automatic;
                }

                if (!c.useMeshBounds) {
                    auto editedSize = c.size;
                    bool sizeActivated = false;
                    const bool sizeChanged = RebelUI::DrawVec3Row(TR("Size", "Tamaño"), editedSize, 1.0f, 0.02f, 0.001f,
                                                                  10000.0f, "%.2f", &sizeActivated);
                    if (sizeActivated)
                        Remember();
                    if (sizeChanged) {
                        if (std::isfinite(editedSize.x) && std::isfinite(editedSize.y) && std::isfinite(editedSize.z)) {
                            c.size = glm::clamp(editedSize, glm::vec3(0.001f), glm::vec3(10000.0f));
                        }
                    }
                }
            } else if (c.type == ColliderType::Sphere) {
                RebelUI::PropertyLabel(TR("Radius", "Radio"));
                float r = c.radius;
                ImGui::SetNextItemWidth(-1.0f);
                const bool edited = ImGui::DragFloat("##ColRadius", &r, 0.02f, 0.01f, 1000.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (edited && std::isfinite(r))
                    c.radius = std::clamp(r, 0.01f, 1000.0f);
            } else if (c.type == ColliderType::Capsule) {
                RebelUI::PropertyLabel(TR("Radius", "Radio"));
                float r = c.radius;
                ImGui::SetNextItemWidth(-1.0f);
                const bool rEdited = ImGui::DragFloat("##ColCapRadius", &r, 0.02f, 0.01f, 1000.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (rEdited && std::isfinite(r))
                    c.radius = std::clamp(r, 0.01f, 1000.0f);

                RebelUI::PropertyLabel(TR("Height", "Altura"));
                float h = c.height;
                const float minH = std::max(0.02f, c.radius * 2.0f + 0.02f);
                ImGui::SetNextItemWidth(-1.0f);
                const bool hEdited = ImGui::DragFloat("##ColCapHeight", &h, 0.02f, minH, 1000.0f, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (hEdited && std::isfinite(h))
                    c.height = std::clamp(h, minH, 1000.0f);
            }
            ImGui::EndTable();
        }
        if (c.type == ColliderType::Mesh) {
            ImGui::TextDisabled("%s", TR("Uses mesh triangles for static ramps and uneven surfaces.",
                                         "Usa triángulos de malla para rampas y superficies estáticas."));
        } else if (c.type == ColliderType::ConvexHull) {
            ImGui::TextDisabled("%s", TR("Generates a convex hull from the object mesh (supports Dynamic).",
                                         "Genera una envolvente convexa desde la malla (soporta Dynamic)."));
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.collider.reset();
    }
}

void Editor::RigidBodyInspector(GameObject& object) {
    using namespace ZealUI;
    auto& rb = *object.rigidBody;
    bool enabled = rb.enabled;
    const auto card = RebelUI::BeginComponentCard("RigidBody", TR("RigidBody", "RigidBody"), RebelUI::Icon::Cube,
                                                  &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        rb.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        rb = RigidBodyComponent{};
    }
    if (card.open) {
        if (ImGui::BeginTable("##RigidBodyProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Body Type", "Tipo cuerpo"));
            const char* types[] = {"Static", "Kinematic", "Dynamic"};
            int typeIndex = static_cast<int>(rb.bodyType);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##RBType", &typeIndex, types, 3)) {
                Remember();
                rb.bodyType = static_cast<BodyType>(typeIndex);
            }

            auto dragFloat = [&](const char* label, const char* id, float& dest, float speed, float low, float high) {
                RebelUI::PropertyLabel(label);
                float val = dest;
                ImGui::SetNextItemWidth(-1.0f);
                const bool edited = ImGui::DragFloat(id, &val, speed, low, high, "%.2f");
                if (ImGui::IsItemActivated())
                    Remember();
                if (edited && std::isfinite(val))
                    dest = std::clamp(val, low, high);
            };

            dragFloat(TR("Friction", "Fricción"), "##RBFriction", rb.friction, 0.02f, 0.0f, 10.0f);
            dragFloat(TR("Restitution", "Rebote"), "##RBRestitution", rb.restitution, 0.02f, 0.0f, 1.0f);

            if (rb.bodyType == BodyType::Dynamic) {
                dragFloat(TR("Mass", "Masa"), "##RBMass", rb.mass, 0.1f, 0.01f, 100000.0f);
                dragFloat(TR("Linear Damp", "Freno lin."), "##RBLinDamp", rb.linearDamping, 0.01f, 0.0f, 100.0f);
                dragFloat(TR("Angular Damp", "Freno ang."), "##RBAngDamp", rb.angularDamping, 0.01f, 0.0f, 100.0f);

                RebelUI::PropertyLabel(TR("Use Gravity", "Usar gravedad"));
                bool useG = rb.useGravity;
                if (RebelUI::ToggleSwitch("##RBUseGrav", &useG)) {
                    Remember();
                    rb.useGravity = useG;
                }

                if (rb.useGravity) {
                    dragFloat(TR("Gravity Scale", "Escala grav."), "##RBGravScale", rb.gravityScale, 0.05f, -10.0f,
                              10.0f);
                }

                RebelUI::PropertyLabel(TR("CCD (Fast)", "CCD (Rápido)"));
                bool ccd = rb.continuousCollision;
                if (RebelUI::ToggleSwitch("##RBCCD", &ccd)) {
                    Remember();
                    rb.continuousCollision = ccd;
                }

                RebelUI::PropertyLabel(TR("Freeze Pos", "Bloq. Pos"));
                bool fpx = rb.freezePosX, fpy = rb.freezePosY, fpz = rb.freezePosZ;
                if (ImGui::Checkbox("X##FPX", &fpx)) {
                    Remember();
                    rb.freezePosX = fpx;
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Checkbox("Y##FPY", &fpy)) {
                    Remember();
                    rb.freezePosY = fpy;
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Checkbox("Z##FPZ", &fpz)) {
                    Remember();
                    rb.freezePosZ = fpz;
                }

                RebelUI::PropertyLabel(TR("Freeze Rot", "Bloq. Rot"));
                bool frx = rb.freezeRotX, fry = rb.freezeRotY, frz = rb.freezeRotZ;
                if (ImGui::Checkbox("X##FRX", &frx)) {
                    Remember();
                    rb.freezeRotX = frx;
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Checkbox("Y##FRY", &fry)) {
                    Remember();
                    rb.freezeRotY = fry;
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Checkbox("Z##FRZ", &frz)) {
                    Remember();
                    rb.freezeRotZ = frz;
                }
            }

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.rigidBody.reset();
    }
}


void Editor::UpdateEditSkinPalettes() {
    skinPalettes.clear();
    for (const GameObject& object : scene.objects) {
        if (!object.skinnedMesh || !object.skinnedMesh->enabled || object.skinnedMesh->modelAsset.empty())
            continue;
        if (!object.animator || !object.animator->enabled)
            continue;
        const SkinnedModelAsset* asset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
        if (!asset || asset->clips.empty())
            continue;
        const std::string clip =
            !object.animator->clipName.empty() ? object.animator->clipName : asset->clips.front().name;
        AnimatorInstance preview;
        if (preview.EvaluateAtTime(*asset, clip.c_str(), object.animator->currentTime, object.animator->loop)) {
            skinPalettes[object.id] = preview.GetSkinMatrices();
        }
    }
}


void Editor::MaterialsInspector(GameObject& object) {
    using namespace ZealUI;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "Materials", TR("Materials (.zealmat)", "Materiales (.zealmat)"), RebelUI::Icon::Cube, nullptr, false, false, true);
    if (!card.open) {
        return;
    }

    const GpuMesh* gpuMesh = assets.GetGpuMesh(object.mesh);
    const std::size_t slotCount = (gpuMesh && !gpuMesh->MaterialNames().empty()) ? gpuMesh->MaterialNames().size() : 1;
    if (object.materials.size() < slotCount) {
        object.materials.resize(slotCount);
    }

    for (std::size_t slot = 0; slot < slotCount; ++slot) {
        ImGui::PushID(static_cast<int>(slot));
        const std::string slotLabel = (gpuMesh && slot < gpuMesh->MaterialNames().size())
            ? ("Slot " + std::to_string(slot) + ": " + gpuMesh->MaterialNames()[slot])
            : ("Slot " + std::to_string(slot));
        ImGui::TextDisabled("%s", slotLabel.c_str());

        std::string& matKey = object.materials[slot];
        const std::string preview = matKey.empty()
            ? std::string(TR("(Default PBR)", "(PBR por defecto)"))
            : std::filesystem::path(matKey).filename().string();

        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 62.0f);
        if (ImGui::BeginCombo("##MatSelect", preview.c_str())) {
            if (ImGui::Selectable(TR("(Default PBR)", "(PBR por defecto)"), matKey.empty())) {
                Remember();
                matKey.clear();
            }
            for (const AssetEntry& entry : assets.Entries()) {
                if (entry.kind != AssetKind::Material) continue;
                const bool isSelected = (matKey == entry.key);
                if (ImGui::Selectable(entry.key.c_str(), isSelected)) {
                    Remember();
                    matKey = entry.key;
                }
                if (isSelected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (RebelUI::Button("+ New", { 56.0f, 0.0f }, RebelUI::Kind::Secondary)) {
            const std::string baseName = SafeName(object.name.empty() ? "Material" : object.name.c_str()) + "_Slot" + std::to_string(slot);
            const std::string relPath = "Assets/Materials/" + baseName + ".zealmat";
            try {
                MaterialAsset fresh;
                fresh.name = baseName;
                fresh.albedoColor = object.color;
                fresh.albedoMap = object.texture;
                fresh.doubleSided = object.doubleSided;
                fresh.Save(assets.Root() / relPath);
                assets.Scan();
                Remember();
                matKey = relPath;
                Log("Created material: " + relPath);
            }
            catch (const std::exception& e) {
                Log(e.what());
            }
        }

        // Inline live editor for the assigned .zealmat asset
        const MaterialAsset* loaded = matKey.empty() ? nullptr : assets.GetMaterial(matKey);
        if (loaded && ImGui::BeginTable("##MatProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);
            MaterialAsset edited = *loaded;
            bool changed = false;

            const char* shaders[] = { "StandardPBR", "StylizedToon", "Unlit", "Custom" };
            int shaderIdx = static_cast<int>(edited.shader);
            RebelUI::PropertyLabel(TR("Shader", "Shader"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##MatShader", &shaderIdx, shaders, 4)) {
                edited.shader = static_cast<MaterialShader>(shaderIdx);
                changed = true;
            }

            const char* queues[] = { "Opaque", "AlphaCutout", "Transparent" };
            int queueIdx = static_cast<int>(edited.queue);
            RebelUI::PropertyLabel(TR("Queue", "Cola"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##MatQueue", &queueIdx, queues, 3)) {
                edited.queue = static_cast<RenderQueue>(queueIdx);
                changed = true;
            }

            RebelUI::PropertyLabel(TR("Albedo", "Albedo"));
            if (ImGui::ColorEdit4("##MatAlbedo", &edited.albedoColor.x, ImGuiColorEditFlags_NoInputs)) {
                changed = true;
            }

            const std::function<void(const char*, const char*, std::string&)> texCombo =
                [&](const char* label, const char* id, std::string& texKey) {
                RebelUI::PropertyLabel(label);
                ImGui::SetNextItemWidth(-1.0f);
                const std::string p = texKey.empty() ? std::string("(None)") : std::filesystem::path(texKey).filename().string();
                if (ImGui::BeginCombo(id, p.c_str())) {
                    if (ImGui::Selectable("(None)", texKey.empty())) { texKey.clear(); changed = true; }
                    for (const AssetEntry& e : assets.Entries()) {
                        if (e.kind != AssetKind::Texture) continue;
                        if (ImGui::Selectable(e.key.c_str(), texKey == e.key)) { texKey = e.key; changed = true; }
                    }
                    ImGui::EndCombo();
                }
                };

            texCombo("Albedo Map", "##MatAlbedoMap", edited.albedoMap);
            if (edited.shader != MaterialShader::Unlit) {
                texCombo("Normal Map", "##MatNormalMap", edited.normalMap);
            }
            if (edited.shader == MaterialShader::StandardPBR || edited.shader == MaterialShader::Custom) {
                texCombo("Metal/Rough", "##MatMRMap", edited.metallicRoughnessMap);
                texCombo("AO Map", "##MatAOMap", edited.aoMap);
                RebelUI::PropertyLabel(TR("Metallic", "Metálico"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatMetallic", &edited.metallic, 0.0f, 1.0f, "%.2f");
                RebelUI::PropertyLabel(TR("Roughness", "Rugosidad"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatRoughness", &edited.roughness, 0.04f, 1.0f, "%.2f");
            }
            if (edited.shader == MaterialShader::StylizedToon) {
                RebelUI::PropertyLabel(TR("Toon Steps", "Bandas Toon"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderInt("##MatToonSteps", &edited.toonSteps, 1, 12);
                RebelUI::PropertyLabel(TR("Smoothness", "Suavizado"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatToonSmooth", &edited.toonSmoothness, 0.001f, 0.5f, "%.3f");
                RebelUI::PropertyLabel(TR("Rim Color", "Color Borde"));
                changed |= ImGui::ColorEdit3("##MatRimColor", &edited.rimColor.x, ImGuiColorEditFlags_NoInputs);
                RebelUI::PropertyLabel(TR("Rim Strength", "Fuerza Borde"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatRimStr", &edited.rimStrength, 0.0f, 2.0f, "%.2f");
            }
            if (edited.shader == MaterialShader::Custom) {
                char fragBuf[256]{};
                Zeal::Platform::CopyString(fragBuf, edited.customFragmentShader);
                RebelUI::PropertyLabel("Frag Shader");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText("##MatCustomFrag", fragBuf, sizeof(fragBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                    edited.customFragmentShader = fragBuf;
                    changed = true;
                }
                char vertBuf[256]{};
                Zeal::Platform::CopyString(vertBuf, edited.customVertexShader);
                RebelUI::PropertyLabel("Vert Shader");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText("##MatCustomVert", vertBuf, sizeof(vertBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                    edited.customVertexShader = vertBuf;
                    changed = true;
                }
            }

            RebelUI::PropertyLabel(TR("Emissive", "Emisivo"));
            changed |= ImGui::ColorEdit3("##MatEmissive", &edited.emissiveColor.x, ImGuiColorEditFlags_NoInputs);
            RebelUI::PropertyLabel(TR("Emissive Int.", "Int. Emisiva"));
            ImGui::SetNextItemWidth(-1.0f);
            changed |= ImGui::DragFloat("##MatEmissiveInt", &edited.emissiveIntensity, 0.1f, 0.0f, 50.0f, "%.2f");
            if (edited.queue == RenderQueue::AlphaCutout) {
                RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
                ImGui::SetNextItemWidth(-1.0f);
                changed |= ImGui::SliderFloat("##MatCutoff", &edited.alphaCutoff, 0.0f, 1.0f, "%.2f");
            }
            RebelUI::PropertyLabel(TR("Double Sided", "Doble cara"));
            if (RebelUI::ToggleSwitch("##MatDouble", &edited.doubleSided)) {
                changed = true;
            }

            if (changed) {
                try {
                    edited.Save(assets.Path(matKey));
                    assets.ReloadMaterial(matKey);
                }
                catch (const std::exception& e) {
                    Log(e.what());
                }
            }
            ImGui::EndTable();
        }
        if (slot + 1 < slotCount) {
            ImGui::Separator();
        }
        ImGui::PopID();
    }
    RebelUI::EndComponentCard();
}



void Editor::SkinnedMeshInspector(GameObject& object) {
    using namespace ZealUI;
    auto& sm = *object.skinnedMesh;
    bool enabled = sm.enabled;
    const auto card = RebelUI::BeginComponentCard("SkinnedMesh", TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"),
                                                  RebelUI::Icon::Cube, &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        sm.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        sm = SkinnedMeshRendererComponent{};
    }
    if (card.open) {
        if (ImGui::BeginTable("##SkinnedMeshProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("glTF Asset", "Asset glTF"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string preview = sm.modelAsset.empty()
                                            ? std::string(TR("(None)", "(Ninguno)"))
                                            : std::filesystem::path(sm.modelAsset).filename().string();
            if (ImGui::BeginCombo("##SkinnedAsset", preview.c_str())) {
                if (ImGui::Selectable(TR("(None)", "(Ninguno)"), sm.modelAsset.empty())) {
                    Remember();
                    sm.modelAsset.clear();
                }
                for (const AssetEntry& entry : assets.Entries()) {
                    if (entry.kind != AssetKind::Mesh)
                        continue;
                    std::string ext = std::filesystem::path(entry.key).extension().string();
                    for (char& c : ext)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (ext != ".glb" && ext != ".gltf")
                        continue;
                    const bool isSelected = (sm.modelAsset == entry.key);
                    if (ImGui::Selectable(entry.key.c_str(), isSelected)) {
                        Remember();
                        sm.modelAsset = entry.key;
                        if (sm.texture.empty())
                            sm.texture = assets.MatchingTexture(entry.key);
                    }
                    if (isSelected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            RebelUI::PropertyLabel(TR("Texture", "Textura"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string texPreview = sm.texture.empty() ? std::string(TR("(None)", "(Ninguna)"))
                                                              : std::filesystem::path(sm.texture).filename().string();
            if (ImGui::BeginCombo("##SkinnedTexture", texPreview.c_str())) {
                if (ImGui::Selectable(TR("(None)", "(Ninguna)"), sm.texture.empty())) {
                    Remember();
                    sm.texture.clear();
                }
                for (const AssetEntry& entry : assets.Entries()) {
                    if (entry.kind != AssetKind::Texture)
                        continue;
                    const bool isSelected = (sm.texture == entry.key);
                    if (ImGui::Selectable(entry.key.c_str(), isSelected)) {
                        Remember();
                        sm.texture = entry.key;
                    }
                    if (isSelected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            RebelUI::PropertyLabel(TR("Color", "Color"));
            glm::vec4 col = sm.color;
            ImGui::SetNextItemWidth(-1.0f);
            const bool edited = ImGui::ColorEdit4("##SkinnedColor", &col.x, ImGuiColorEditFlags_NoInputs);
            if (ImGui::IsItemActivated())
                Remember();
            if (edited)
                sm.color = col;

            if (!sm.modelAsset.empty()) {
                if (const SkinnedModelAsset* asset = assets.GetSkinnedAsset(sm.modelAsset)) {
                    RebelUI::PropertyLabel(TR("Info", "Info"));
                    ImGui::TextDisabled("%zu %s, %zu %s", asset->skeleton.bones.size(), TR("bones", "huesos"),
                                        asset->clips.size(), TR("clips", "clips"));
                }
            }

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.skinnedMesh.reset();
    }
}

void Editor::UpdateParticles(const Scene& targetScene, float dt) {
    particleBatches.clear();
    for (const GameObject& object : targetScene.objects) {
        if (!object.particleSystem || !object.particleSystem->enabled || !targetScene.IsVisible(object.id)) {
            continue;
        }
        const ParticleSystemComponent& ps = *object.particleSystem;
        ParticleSystemRuntime& rt = particleRuntimes[object.id];
        const float stepDt = playing ? (paused ? 0.0f : Time::DeltaTimeFor(ps.timeChannel, 1.0f)) : dt;
        rt.Update(ps, targetScene.WorldMatrix(object.id), stepDt);

        if (rt.ActiveCount() > 0) {
            ParticleRenderBatch batch;
            batch.texture = ps.texture;
            batch.additiveBlend = ps.additiveBlend;
            rt.BuildInstances(ps, camera.position, batch.instances);
            if (!batch.instances.empty()) {
                particleBatches.push_back(std::move(batch));
            }
        }
    }
}

void Editor::ParticleSystemInspector(GameObject& object) {
    using namespace ZealUI;
    ParticleSystemComponent& ps = *object.particleSystem;
    bool enabled = ps.enabled;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "ParticleSystem", TR("Particle System", "Sistema de Partículas"), RebelUI::Icon::Light, &enabled, true, true, true);
    if (card.toggledEnabled) { Remember(); ps.enabled = enabled; }
    if (card.resetClicked) { Remember(); ps = ParticleSystemComponent{}; particleRuntimes[object.id].Reset(); }
    if (card.open) {
        if (ImGui::BeginTable("##PSProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Playing", "Reproducir"));
            if (RebelUI::ToggleSwitch("##PSPlaying", &ps.playing)) Remember();
            RebelUI::PropertyLabel(TR("Loop", "Bucle"));
            if (RebelUI::ToggleSwitch("##PSLoop", &ps.loop)) Remember();

            RebelUI::PropertyLabel(TR("Rate / sec", "Tasa / seg"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat("##PSRate", &ps.emissionRate, 1.0f, 0.0f, 2000.0f, "%.1f")) Remember();

            RebelUI::PropertyLabel(TR("Max Particles", "Máx. partíc."));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragInt("##PSMax", &ps.maxParticles, 8.0f, 1, 10000)) Remember();

            const char* shapes[] = { "Point", "Sphere", "Cone", "Box" };
            int shapeIdx = static_cast<int>(ps.shape);
            RebelUI::PropertyLabel(TR("Shape", "Forma"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##PSShape", &shapeIdx, shapes, 4)) {
                Remember();
                ps.shape = static_cast<EmitterShape>(shapeIdx);
            }
            if (ps.shape == EmitterShape::Sphere || ps.shape == EmitterShape::Cone) {
                RebelUI::PropertyLabel(TR("Radius", "Radio"));
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::DragFloat("##PSRadius", &ps.shapeRadius, 0.05f, 0.0f, 50.0f, "%.2f")) Remember();
            }
            if (ps.shape == EmitterShape::Cone) {
                RebelUI::PropertyLabel(TR("Cone Angle", "Ángulo cono"));
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::SliderFloat("##PSAngle", &ps.shapeAngleDegrees, 0.0f, 89.0f, "%.1f deg")) Remember();
            }
            if (ps.shape == EmitterShape::Box) {
                RebelUI::PropertyLabel(TR("Box Size", "Tamaño caja"));
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::DragFloat3("##PSBox", &ps.shapeBoxExtents.x, 0.05f, 0.01f, 50.0f, "%.2f")) Remember();
            }

            RebelUI::PropertyLabel(TR("Lifetime", "Vida (s)"));
            ImGui::SetNextItemWidth(-1.0f);
            float lifeRange[2] = { ps.startLifetimeMin, ps.startLifetimeMax };
            if (ImGui::DragFloat2("##PSLife", lifeRange, 0.05f, 0.05f, 30.0f, "%.2f")) {
                Remember();
                ps.startLifetimeMin = lifeRange[0];
                ps.startLifetimeMax = std::max(lifeRange[1], lifeRange[0]);
            }

            RebelUI::PropertyLabel(TR("Speed", "Velocidad"));
            ImGui::SetNextItemWidth(-1.0f);
            float speedRange[2] = { ps.startSpeedMin, ps.startSpeedMax };
            if (ImGui::DragFloat2("##PSSpeed", speedRange, 0.1f, 0.0f, 100.0f, "%.2f")) {
                Remember();
                ps.startSpeedMin = speedRange[0];
                ps.startSpeedMax = std::max(speedRange[1], speedRange[0]);
            }

            RebelUI::PropertyLabel(TR("Gravity", "Gravedad"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat("##PSGrav", &ps.gravity, 0.2f, -50.0f, 50.0f, "%.2f")) Remember();

            RebelUI::PropertyLabel(TR("Size Start/End", "Tamaño I/F"));
            ImGui::SetNextItemWidth(-1.0f);
            float sizeRange[2] = { ps.startSize, ps.endSize };
            if (ImGui::DragFloat2("##PSSize", sizeRange, 0.02f, 0.01f, 20.0f, "%.2f")) {
                Remember();
                ps.startSize = sizeRange[0];
                ps.endSize = sizeRange[1];
            }

            RebelUI::PropertyLabel(TR("Start Color", "Color inicio"));
            if (ImGui::ColorEdit4("##PSStartCol", &ps.startColor.x, ImGuiColorEditFlags_NoInputs)) Remember();
            RebelUI::PropertyLabel(TR("End Color", "Color fin"));
            if (ImGui::ColorEdit4("##PSEndCol", &ps.endColor.x, ImGuiColorEditFlags_NoInputs)) Remember();

            RebelUI::PropertyLabel(TR("HDR Glow", "Brillo HDR"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat("##PSGlow", &ps.emissiveBoost, 0.1f, 0.0f, 20.0f, "%.2f")) Remember();

            RebelUI::PropertyLabel(TR("Additive", "Aditivo"));
            if (RebelUI::ToggleSwitch("##PSAdd", &ps.additiveBlend)) Remember();

            RebelUI::PropertyLabel(TR("Texture", "Textura"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string texPrev = ps.texture.empty() ? std::string("(Soft Glow)") : std::filesystem::path(ps.texture).filename().string();
            if (ImGui::BeginCombo("##PSTex", texPrev.c_str())) {
                if (ImGui::Selectable("(Soft Glow)", ps.texture.empty())) { Remember(); ps.texture.clear(); }
                for (const AssetEntry& e : assets.Entries()) {
                    if (e.kind != AssetKind::Texture) continue;
                    if (ImGui::Selectable(e.key.c_str(), ps.texture == e.key)) { Remember(); ps.texture = e.key; }
                }
                ImGui::EndCombo();
            }

            RebelUI::PropertyLabel("Flipbook C/R");
            ImGui::SetNextItemWidth(-1.0f);
            int flip[2] = { ps.flipbookCols, ps.flipbookRows };
            if (ImGui::DragInt2("##PSFlip", flip, 1.0f, 1, 16)) {
                Remember();
                ps.flipbookCols = std::clamp(flip[0], 1, 16);
                ps.flipbookRows = std::clamp(flip[1], 1, 16);
            }

            RebelUI::PropertyLabel(TR("Active", "Activas"));
            ImGui::TextDisabled("%zu / %d", particleRuntimes[object.id].ActiveCount(), ps.maxParticles);
            ImGui::EndTable();
        }
        ImGui::Spacing();
        const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
        if (RebelUI::Button(TR("Burst +25", "Ráfaga +25"), { halfW, 24.0f }, RebelUI::Kind::Secondary)) {
            particleRuntimes[object.id].EmitBurst(ps, scene.WorldMatrix(object.id), 25);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Reset", "Reiniciar"), { halfW, 24.0f }, RebelUI::Kind::Utility)) {
            particleRuntimes[object.id].Reset();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.particleSystem.reset();
        particleRuntimes.erase(object.id);
    }
}

void Editor::LightProbeGroupInspector(GameObject& object) {
    using namespace ZealUI;
    LightProbeGroupComponent& lp = *object.lightProbeGroup;
    bool enabled = lp.enabled;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "LightProbeGroup", TR("Light Probe Group (SH L2)", "Grupo Light Probes (SH L2)"), RebelUI::Icon::Light, &enabled, true, true, true);
    if (card.toggledEnabled) { Remember(); lp.enabled = enabled; }
    if (card.resetClicked) { Remember(); lp = LightProbeGroupComponent{}; }
    if (card.open) {
        if (ImGui::BeginTable("##LPProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Grid Size", "Rejilla"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragInt3("##LPGrid", &lp.gridSize.x, 1.0f, 1, 16)) {
                Remember();
                lp.gridSize = glm::clamp(lp.gridSize, glm::ivec3(1), glm::ivec3(16));
            }

            RebelUI::PropertyLabel(TR("Spacing", "Espaciado"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat3("##LPSpacing", &lp.spacing.x, 0.2f, 0.5f, 50.0f, "%.1f")) {
                Remember();
            }

            RebelUI::PropertyLabel(TR("Status", "Estado"));
            ImGui::TextDisabled("%s", lp.baked ? TR("Baked (SH L2)", "Horneado (SH L2)") : TR("Not baked", "Sin hornear"));
            ImGui::EndTable();
        }
        ImGui::Spacing();
        if (RebelUI::Button(TR("Bake Light Probes", "Hornear Light Probes"), { ImGui::GetContentRegionAvail().x, 26.0f }, RebelUI::Kind::Primary)) {
            Remember();
            const glm::vec3 zenith = glm::max(scene.lighting.background * 1.4f + glm::vec3(0.06f, 0.12f, 0.24f), glm::vec3(0.04f, 0.08f, 0.18f));
            const glm::vec3 horizon = glm::max(scene.lighting.background * 1.8f + glm::vec3(0.22f, 0.26f, 0.34f), glm::vec3(0.18f, 0.22f, 0.28f));
            const glm::vec3 ground(0.07f, 0.06f, 0.055f);
            glm::vec3 sunDir = glm::normalize(glm::vec3(0.5f, 0.85f, 0.35f));
            glm::vec3 sunCol(1.0f, 0.96f, 0.90f);
            for (const GameObject& obj : scene.objects) {
                if (obj.light && obj.light->enabled && obj.light->type == LightType::Directional) {
                    const glm::mat4 w = scene.WorldMatrix(obj.id);
                    sunDir = -glm::normalize(glm::mat3(w) * glm::vec3(0.0f, 0.0f, -1.0f));
                    sunCol = obj.light->color;
                    break;
                }
            }
            lp.bakedIrradiance = SphericalHarmonicsL2::BakeSkyAndSun(zenith, horizon, ground, sunDir, sunCol);
            lp.baked = true;
            Log("Baked LightProbeGroup SH L2 irradiance.");
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) { Remember(); object.lightProbeGroup.reset(); }
}



void Editor::DecalInspector(GameObject& object) {
    using namespace ZealUI;
    DecalComponent& dc = *object.decal;
    bool enabled = dc.enabled;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "Decal", TR("Decal (Projected)", "Decal (Proyectado)"), RebelUI::Icon::Cube, &enabled, true, true, true);
    if (card.toggledEnabled) { Remember(); dc.enabled = enabled; }
    if (card.resetClicked) { Remember(); dc = DecalComponent{}; }
    if (card.open) {
        if (ImGui::BeginTable("##DecalProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Texture", "Textura"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string preview = dc.texture.empty()
                ? std::string(TR("(None)", "(Ninguna)"))
                : std::filesystem::path(dc.texture).filename().string();
            if (ImGui::BeginCombo("##DecalTex", preview.c_str())) {
                if (ImGui::Selectable(TR("(None)", "(Ninguna)"), dc.texture.empty())) {
                    Remember();
                    dc.texture.clear();
                }
                for (const AssetEntry& entry : assets.Entries()) {
                    if (entry.kind != AssetKind::Texture) continue;
                    const bool isSelected = (dc.texture == entry.key);
                    if (ImGui::Selectable(entry.key.c_str(), isSelected)) {
                        Remember();
                        dc.texture = entry.key;
                    }
                    if (isSelected) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            RebelUI::PropertyLabel(TR("Color", "Color"));
            glm::vec4 col = dc.color;
            const bool colEdited = ImGui::ColorEdit4("##DecalColor", &col.x, ImGuiColorEditFlags_NoInputs);
            if (ImGui::IsItemActivated()) Remember();
            if (colEdited) dc.color = col;

            RebelUI::PropertyLabel(TR("Opacity", "Opacidad"));
            float op = dc.opacity;
            ImGui::SetNextItemWidth(-1.0f);
            const bool opEdited = ImGui::SliderFloat("##DecalOpacity", &op, 0.0f, 1.0f, "%.2f");
            if (ImGui::IsItemActivated()) Remember();
            if (opEdited) dc.opacity = op;

            RebelUI::PropertyLabel(TR("Angle Fade", "Corte ángulo"));
            float fade = dc.normalAngleFade;
            ImGui::SetNextItemWidth(-1.0f);
            const bool fadeEdited = ImGui::SliderFloat("##DecalAngleFade", &fade, -0.5f, 0.9f, "%.2f");
            if (ImGui::IsItemActivated()) Remember();
            if (fadeEdited) dc.normalAngleFade = fade;

            RebelUI::PropertyLabel(TR("Sort Order", "Orden"));
            int order = dc.sortOrder;
            ImGui::SetNextItemWidth(-1.0f);
            const bool orderEdited = ImGui::DragInt("##DecalSort", &order, 1.0f, -100, 100);
            if (ImGui::IsItemActivated()) Remember();
            if (orderEdited) dc.sortOrder = order;

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) { Remember(); object.decal.reset(); }
}


void Editor::AnimatorInspector(GameObject& object) {
    using namespace ZealUI;
    auto& anim = *object.animator;
    bool enabled = anim.enabled;
    const auto card = RebelUI::BeginComponentCard("Animator", TR("Animator", "Animador"), RebelUI::Icon::Play, &enabled,
                                                  true, true, true);
    if (card.toggledEnabled) {
        Remember();
        anim.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        anim = AnimatorComponent{};
    }
    if (card.open) {
        const SkinnedModelAsset* asset = (object.skinnedMesh && !object.skinnedMesh->modelAsset.empty())
                                             ? assets.GetSkinnedAsset(object.skinnedMesh->modelAsset)
                                             : nullptr;
        float clipDuration = 0.0f;

        if (ImGui::BeginTable("##AnimatorProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Clip", "Clip"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string clipPreview =
                anim.clipName.empty() ? std::string(TR("(None)", "(Ninguno)")) : anim.clipName;
            if (ImGui::BeginCombo("##AnimClip", clipPreview.c_str())) {
                if (ImGui::Selectable(TR("(None)", "(Ninguno)"), anim.clipName.empty())) {
                    Remember();
                    anim.clipName.clear();
                }
                if (asset) {
                    for (const AnimationClipAsset& clip : asset->clips) {
                        const bool isSelected = (anim.clipName == clip.name);
                        if (ImGui::Selectable(clip.name.c_str(), isSelected)) {
                            Remember();
                            anim.clipName = clip.name;
                            anim.currentTime = 0.0f;
                        }
                        if (isSelected)
                            ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            if (asset && !anim.clipName.empty()) {
                const int idx = asset->FindClipIndex(anim.clipName.c_str());
                if (idx >= 0)
                    clipDuration = asset->clips[static_cast<std::size_t>(idx)].duration;
            }

            RebelUI::PropertyLabel(TR("Playing", "Reproducir"));
            bool isPlaying = anim.playing;
            if (RebelUI::ToggleSwitch("##AnimPlaying", &isPlaying)) {
                Remember();
                anim.playing = isPlaying;
            }

            RebelUI::PropertyLabel(TR("Loop", "Bucle"));
            bool isLoop = anim.loop;
            if (RebelUI::ToggleSwitch("##AnimLoop", &isLoop)) {
                Remember();
                anim.loop = isLoop;
            }

            RebelUI::PropertyLabel(TR("Speed", "Velocidad"));
            float speedVal = anim.speed;
            ImGui::SetNextItemWidth(-1.0f);
            const bool speedEdited = ImGui::DragFloat("##AnimSpeed", &speedVal, 0.05f, -5.0f, 5.0f, "%.2f");
            if (ImGui::IsItemActivated())
                Remember();
            if (speedEdited && std::isfinite(speedVal))
                anim.speed = std::clamp(speedVal, -5.0f, 5.0f);

            RebelUI::PropertyLabel(TR("Time Channel", "Canal Tiempo"));
            const char* channels[] = {"World", "Player", "Enemies", "Effects", "UI"};
            int chIdx = std::clamp(static_cast<int>(anim.timeChannel), 0, 4);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##AnimTimeChannel", &chIdx, channels, 5)) {
                Remember();
                anim.timeChannel = static_cast<TimeChannelId>(chIdx);
            }

            RebelUI::PropertyLabel(TR("Scrub Time", "Tiempo"));
            float scrub = anim.currentTime;
            const float maxScrub = std::max(clipDuration, 0.01f);
            ImGui::SetNextItemWidth(-1.0f);
            const bool scrubEdited = ImGui::SliderFloat("##AnimScrub", &scrub, 0.0f, maxScrub, "%.3f s");
            if (ImGui::IsItemActivated())
                Remember();
            if (scrubEdited && std::isfinite(scrub)) {
                anim.currentTime = std::clamp(scrub, 0.0f, maxScrub);
            }

            ImGui::EndTable();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.animator.reset();
    }
}

void Editor::PlayerInspector(GameObject& object) {
    using namespace ZealUI;
    auto& p = *object.player;
    bool enabled = p.enabled;
    const auto card = RebelUI::BeginComponentCard("Player", TR("Player FPS", "Jugador FPS"), RebelUI::Icon::Player,
                                                  &enabled, true, true, true);
    if (card.toggledEnabled) {
        Remember();
        p.enabled = enabled;
    }
    if (card.resetClicked) {
        Remember();
        p = PlayerComponent{};
    }
    if (card.open) {
        ImGui::TextDisabled("%s", TR("Object origin marks feet. Camera sits at eye height.",
                                     "El origen marca los pies. La cámara se coloca a la altura de los ojos."));
        ImGui::Spacing();
        auto field = [&](const char* label, const char* id, float& target, float low, float high, float speed = 0.05f) {
            RebelUI::PropertyLabel(label);
            float value = target;
            const bool changed = ImGui::DragFloat(id, &value, speed, low, high, "%.2f");
            if (ImGui::IsItemActivated())
                Remember();
            if (changed && std::isfinite(value))
                target = std::clamp(value, low, high);
        };

        if (ImGui::TreeNodeEx(TR("Movement", "Movimiento"),
                              ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (ImGui::BeginTable("##PMove", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 118.0f);
                ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);
                field(TR("Speed", "Velocidad"), "##PSpd", p.speed, 0.1f, 30.0f);
                p.walkSpeed = std::min(p.walkSpeed, p.speed);
                p.crouchSpeed = std::min(p.crouchSpeed, p.speed);
                field(TR("Walk (Shift)", "Caminar (Shift)"), "##PWalk", p.walkSpeed, 0.1f, p.speed);
                field(TR("Crouch (Ctrl)", "Agachado (Ctrl)"), "##PCrouch", p.crouchSpeed, 0.1f, p.speed);
                field(TR("Jump", "Salto"), "##PJump", p.jumpSpeed, 0.0f, 20.0f);
                field(TR("Sensitivity", "Sensibilidad"), "##PSens", p.sensitivity, 0.01f, 2.0f, 0.01f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx(TR("Air & Physics", "Aire y Física"), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (ImGui::BeginTable("##PPhys", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 118.0f);
                ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);
                field(TR("Gravity", "Gravedad"), "##PGrav", p.gravity, 1.0f, 60.0f);
                field(TR("Ground Accel", "Acel. suelo"), "##PGAcc", p.groundAcceleration, 0.1f, 100.0f);
                field(TR("Air Accel", "Acel. aire"), "##PAAcc", p.airAcceleration, 0.0f, 100.0f);
                field(TR("Air Speed Cap", "Límite aire"), "##PACap", p.airSpeedCap, 0.0f, 30.0f);
                field(TR("Friction", "Fricción"), "##PFric", p.friction, 0.0f, 30.0f);
                field(TR("Stop Speed", "Frenado mín."), "##PStop", p.stopSpeed, 0.0f, 10.0f);
                field(TR("Max Step", "Escalón máx."), "##PStep", p.stepHeight, 0.0f, 0.7f, 0.01f);
                field(TR("Max Slope", "Pendiente máx."), "##PSlope", p.maxSlope, 0.0f, 80.0f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx(TR("Capsule & Eyes", "Cápsula y Cámara"), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (ImGui::BeginTable("##PCap", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("L", ImGuiTableColumnFlags_WidthFixed, 118.0f);
                ImGui::TableSetupColumn("V", ImGuiTableColumnFlags_WidthStretch);
                field(TR("Radius", "Radio"), "##PRad", p.radius, 0.1f, 0.49f, 0.01f);
                p.height = std::max(p.height, 2.0f * p.radius + 0.02f);
                field(TR("Height", "Altura"), "##PHgt", p.height, 2.0f * p.radius + 0.02f, 4.0f, 0.01f);
                p.crouchHeight = std::clamp(p.crouchHeight, 2.0f * p.radius + 0.02f, p.height);
                field(TR("Crouch Height", "Alt. agachado"), "##PCHgt", p.crouchHeight, 2.0f * p.radius + 0.02f,
                      p.height, 0.01f);
                p.eyeHeight = std::min(p.eyeHeight, p.height - 0.05f);
                p.crouchEyeHeight = std::min(p.crouchEyeHeight, p.crouchHeight - 0.05f);
                field(TR("Eye Height", "Alt. ojos"), "##PEye", p.eyeHeight, 0.1f, p.height - 0.05f, 0.01f);
                field(TR("Crouch Eyes", "Ojos agachado"), "##PCEye", p.crouchEyeHeight, 0.1f, p.crouchHeight - 0.05f,
                      0.01f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        Remember();
        object.player.reset();
    }
}

void Editor::DrawCollisionHelpers() {
    const auto* object = scene.Find(selected);
    if (!object || !scene.IsVisible(selected))
        return;
    if (!object->collider && !object->player)
        return;
    const auto vp = camera.Projection(sceneSize.x / sceneSize.y) * camera.View();
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(sceneOrigin, {sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y}, true);
    auto line = [&](glm::vec3 a, glm::vec3 b, ImU32 color) {
        auto ca = vp * glm::vec4(a, 1), cb = vp * glm::vec4(b, 1);
        const float da = ca.z + ca.w, db = cb.z + cb.w;
        if (da <= 0 && db <= 0)
            return;
        if (da <= 0)
            ca = glm::mix(ca, cb, da / (da - db));
        else if (db <= 0)
            cb = glm::mix(cb, ca, db / (db - da));
        if (ca.w <= .00001f || cb.w <= .00001f)
            return;
        const auto na = glm::vec3(ca) / ca.w, nb = glm::vec3(cb) / cb.w;
        draw->AddLine({sceneOrigin.x + (na.x + 1) * .5f * sceneSize.x, sceneOrigin.y + (1 - na.y) * .5f * sceneSize.y},
                      {sceneOrigin.x + (nb.x + 1) * .5f * sceneSize.x, sceneOrigin.y + (1 - nb.y) * .5f * sceneSize.y},
                      color, 1.5f);
    };
    const auto world = scene.WorldMatrix(selected);
    if (object->collider && object->collider->enabled) {
        const auto& collider = *object->collider;
        glm::vec3 minimum(-.5f), maximum(.5f);
        if ((collider.useMeshBounds || collider.type == ColliderType::Mesh) && !object->mesh.empty()) {
            const auto& mesh = assets.GetModel(object->mesh);
            minimum = mesh.Min();
            maximum = mesh.Max();
        }
        if (collider.type == ColliderType::Box && !collider.useMeshBounds) {
            minimum = collider.center - collider.size * .5f;
            maximum = collider.center + collider.size * .5f;
        } else {
            minimum += collider.center;
            maximum += collider.center;
        }
        glm::vec3 points[8];
        for (int i = 0; i < 8; ++i)
            points[i] = glm::vec3(world * glm::vec4((i & 1) ? maximum.x : minimum.x, (i & 2) ? maximum.y : minimum.y,
                                                    (i & 4) ? maximum.z : minimum.z, 1));
        const auto color =
            collider.type == ColliderType::Box ? IM_COL32(99, 255, 151, 230) : IM_COL32(255, 207, 99, 230);
        for (int i = 0; i < 8; ++i)
            for (int bit = 1; bit <= 4; bit *= 2)
                if (!(i & bit))
                    line(points[i], points[i | bit], color);
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 36}, color,
                      collider.type == ColliderType::Box ? "Box Collider" : "Mesh Collider: mesh bounds");
    }
    if (object->player && object->player->enabled) {
        const auto& p = *object->player;
        const auto feet = glm::vec3(world[3]);
        const ImU32 color = IM_COL32(100, 205, 255, 230);
        for (const float h : {p.radius, p.height - p.radius})
            for (int i = 0; i < 32; ++i) {
                const float a = i * 6.2831853f / 32, b = (i + 1) * 6.2831853f / 32;
                line(feet + glm::vec3(p.radius * std::cos(a), h, p.radius * std::sin(a)),
                     feet + glm::vec3(p.radius * std::cos(b), h, p.radius * std::sin(b)), color);
            }
        for (int axis = 0; axis < 2; ++axis)
            for (int side : {-1, 1}) {
                glm::vec3 offset(0);
                offset[axis == 0 ? 0 : 2] = side * p.radius;
                line(feet + offset + glm::vec3(0, p.radius, 0), feet + offset + glm::vec3(0, p.height - p.radius, 0),
                     color);
            }
        for (int axis = 0; axis < 2; ++axis)
            for (int upper = 0; upper < 2; ++upper)
                for (int i = 0; i < 16; ++i) {
                    const float a = i * 3.14159265f / 16, b = (i + 1) * 3.14159265f / 16;
                    auto point = [&](float angle) {
                        glm::vec3 v(0);
                        v[axis == 0 ? 0 : 2] = p.radius * std::cos(angle);
                        v.y = (upper ? p.height - p.radius : p.radius) + (upper ? 1 : -1) * p.radius * std::sin(angle);
                        return feet + v;
                    };
                    line(point(a), point(b), color);
                }
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 56}, color, "Player: standing capsule (meters)");
    }
    draw->PopClipRect();
}
