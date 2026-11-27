#include <windows.h>
#include <commdlg.h>
#include <utility>
#include "Editor.h"
#include "ViewportInput.h"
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
#include <shellapi.h>
#include <shlobj.h>

#pragma comment(lib, "Comdlg32.lib")
#pragma comment(lib, "Advapi32.lib")

namespace {
    class InspectorFields final : public FieldVisual {
    public:
        InspectorFields(Editor& editor, GameObject& object, const std::string& scriptName)
            : editor(editor), object(object), scriptName(scriptName) {
        }

        void Float(const char* key, const char* label, float& value) override {
            const auto script = object.scriptFloats.find(scriptName);
            if (script != object.scriptFloats.end()) {
                const auto field = script->second.find(key);
                if (field != script->second.end())
                    value = field->second;
            }

            ImGui::PushID(key);
            const bool changed = ImGui::DragFloat(label, &value, 0.1f);
            if (ImGui::IsItemActivated())
                editor.Remember();
            if (changed)
                object.scriptFloats[scriptName][key] = value;
            ImGui::PopID();
        }

        void Object(const char* key, const char* label, GameObjectReference& value) override
        {
            const std::map<std::string, ObjectFields>::const_iterator script =
                object.scriptObjects.find(scriptName);

            if (script != object.scriptObjects.end()) {
                const ObjectFields::const_iterator field = script->second.find(key);
                if (field != script->second.end())
                    value.id = field->second;
            }

            const GameObject* selected = editor.scene.Find(value.id);
            const char* preview = "None";
            if (selected)
                preview = selected->name.c_str();
            else if (value.id != 0)
                preview = "Deleted object";

            ImGui::PushID(key);
            if (ImGui::BeginCombo(label, preview)) {
                std::uint32_t chosenId = value.id;

                if (ImGui::Selectable("None", value.id == 0))
                    chosenId = 0;

                for (const GameObject& candidate : editor.scene.objects) {
                    ImGui::PushID(&candidate);
                    if (ImGui::Selectable(candidate.name.c_str(), candidate.id == value.id))
                        chosenId = candidate.id;
                    ImGui::PopID();
                }

                if (chosenId != value.id) {
                    editor.Remember();
                    object.scriptObjects[scriptName][key] = chosenId;
                    value.id = chosenId;
                }

                ImGui::EndCombo();
            }
            ImGui::PopID();
        }

    private:
        Editor& editor;
        GameObject& object;
        const std::string& scriptName;
    };

    class ApplyFields final : public FieldVisual {
    public:
        ApplyFields(const GameObject& owner, const std::string& scriptName)
            : owner(owner), scriptName(scriptName) {
        }

        void Float(const char* key, const char*, float& value) override {
            const std::map<std::string, FloatFields>::const_iterator script =
                owner.scriptFloats.find(scriptName);
            if (script == owner.scriptFloats.end()) return;

            const FloatFields::const_iterator field = script->second.find(key);
            if (field != script->second.end())
                value = field->second;
        }

        void Object(const char* key, const char*, GameObjectReference& value) override {
            const std::map<std::string, ObjectFields>::const_iterator script =
                owner.scriptObjects.find(scriptName);
            if (script == owner.scriptObjects.end()) return;

            const ObjectFields::const_iterator field = script->second.find(key);
            if (field != script->second.end())
                value.id = field->second;
        }

    private:
        const GameObject& owner;
        const std::string& scriptName;
      
    };

std::string SafeName(const char* name) {
    std::string result;
    for(const unsigned char c : std::string(name))
        if(std::isalnum(c)||c=='_'||c=='-'||c==' ') result+=static_cast<char>(c);
    while(!result.empty()&&result.back()==' ') result.pop_back();
    if(result.empty()||result.size()>100) throw std::runtime_error("Enter a valid name.");
    return result;
}
bool Contains(std::string text,std::string term) {
    auto lower=[](std::string& s){for(char& c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));};
    lower(text);lower(term);return text.find(term)!=std::string::npos;
}
constexpr ImVec4 PersonaRed{.82f,.10f,.19f,1},HaloCyan{.40f,.85f,.96f,1},Alert{1.f,.65f,.45f,1};
ImFont* DisplayFont() {
    for(auto* font:ImGui::GetIO().Fonts->Fonts)
        if(std::strcmp(font->GetDebugName(),"EditorDisplay")==0)return font;
    return ImGui::GetFont();
}
void SectionLabel(const char* index,const char* title) {
    auto p=ImGui::GetCursorScreenPos();auto* draw=ImGui::GetWindowDrawList();
    draw->AddRectFilled(p,{p.x+3,p.y+20},ImGui::GetColorU32(PersonaRed));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()+12);
    ImGui::TextColored(HaloCyan,"%s",index);ImGui::SameLine();
    ImGui::PushFont(DisplayFont());ImGui::TextUnformatted(title);ImGui::PopFont();
    ImGui::Spacing();
}
bool ToolChoice(const char* label,bool active,float width) {
    return RebelUI::Button(label,{width,28},RebelUI::Kind::Toggle,active);
}
}
void ConfigureEditorFonts() {
    auto& io=ImGui::GetIO();
    if(std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf"))
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf",16.f);
    else io.Fonts->AddFontDefault();
    if(std::filesystem::exists("C:/Windows/Fonts/bahnschrift.ttf")) {
        ImFontConfig display;strcpy_s(display.Name,"EditorDisplay");
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/bahnschrift.ttf",20.f,&display);
    }
    if(std::filesystem::exists("C:/Windows/Fonts/tahoma.ttf")) {
        ImFontConfig classic;strcpy_s(classic.Name,"BuyClassic");
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/tahoma.ttf",15.f,&classic);
    }
}
void DrawEditorButtonShowcase() {
    const auto* viewport=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("Button study",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
    ImGui::SetCursorPos({32,26});
    SectionLabel("UI","REBEL TACTICAL / BUTTONS");
    ImGui::TextDisabled("Button states");
    ImGui::Spacing();ImGui::Spacing();
    const char* names[]={"DEFAULT","HOVER","PRESSED","FOCUS","SELECTED","DISABLED"};
    const char* rows[]={"PRIMARY","SECONDARY","UTILITY","DESTRUCTIVE","ICON","TOGGLE"};
    const char* labels[]={"Play","Save","Clear","Delete",">","Move [W]"};
    const RebelUI::Kind kinds[]={RebelUI::Kind::Primary,RebelUI::Kind::Secondary,RebelUI::Kind::Utility,RebelUI::Kind::Destructive,RebelUI::Kind::Icon,RebelUI::Kind::Toggle};
    if(ImGui::BeginTable("States",7,ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn("Type");for(const char* name:names)ImGui::TableSetupColumn(name);
        ImGui::TableHeadersRow();
        for(int row=0;row<6;++row) {
            ImGui::TableNextRow(0,64);ImGui::TableNextColumn();ImGui::TextDisabled("%s",rows[row]);
            for(int column=0;column<6;++column) {
                ImGui::TableNextColumn();const auto p=ImGui::GetCursorScreenPos();
                const float w=row==4?32.f:std::min(138.f,ImGui::GetContentRegionAvail().x-6);
                RebelUI::State state{column==1,column==2,column==3,column==4,column==5};
                if(row==0) {
                    ImGui::PushStyleColor(ImGuiCol_Button,PersonaRed);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,{.91f,.12f,.22f,1});
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive,{.68f,.07f,.15f,1});
                }
                ImGui::BeginDisabled(state.disabled);
                RebelUI::Surface(*ImGui::GetWindowDrawList(),p,{w,30},labels[row],kinds[row],state);
                ImGui::EndDisabled();if(row==0)ImGui::PopStyleColor(3);ImGui::Dummy({w,38});
            }
        }
        ImGui::EndTable();
    }
    ImGui::SeparatorText("INTERACTIVE / KEYBOARD + MOUSE");
    static bool toggle=false;
    RebelUI::Button("Save");ImGui::SameLine();
    if(RebelUI::Button("Move [W]",{110,28},RebelUI::Kind::Toggle,toggle))toggle=!toggle;
    ImGui::SameLine();ImGui::BeginDisabled();RebelUI::Button("Unavailable");ImGui::EndDisabled();
    ImGui::TextDisabled("Asymmetric button shape");
    ImGui::TextDisabled("Use the controls below to try each state.");
    ImGui::End();
}

static bool DrawVec3Control(const char* label, glm::vec3& values, float resetValue = 0.0f,
                            float speed = 0.05f, float min = 0.0f, float max = 0.0f,
                            const char* format = "%.2f") {
    bool changed = false;
    ImGui::PushID(label);

    ImGui::Columns(2, nullptr, false);
    ImGui::SetColumnWidth(0, 75.0f);
    ImGui::TextUnformatted(label);
    ImGui::NextColumn();

    ImGui::PushMultiItemsWidths(3, ImGui::CalcItemWidth());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{3.0f, 4.0f});

    const float lineHeight = ImGui::GetFontSize() + ImGui::GetStyle().FramePadding.y * 2.0f;
    const ImVec2 buttonSize{18.0f, lineHeight};

    // X axis (Red)
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.82f, 0.16f, 0.16f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{0.95f, 0.22f, 0.22f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{0.68f, 0.10f, 0.10f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 1.0f, 1.0f, 1.0f});
    if (ImGui::Button("X", buttonSize)) {
        values.x = resetValue;
        changed = true;
    }
    ImGui::PopStyleColor(4);
    ImGui::SameLine();
    if (ImGui::DragFloat("##X", &values.x, speed, min, max, format)) changed = true;
    ImGui::PopItemWidth();
    ImGui::SameLine();

    // Y axis (Green)
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.22f, 0.68f, 0.26f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{0.28f, 0.80f, 0.32f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{0.16f, 0.52f, 0.20f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 1.0f, 1.0f, 1.0f});
    if (ImGui::Button("Y", buttonSize)) {
        values.y = resetValue;
        changed = true;
    }
    ImGui::PopStyleColor(4);
    ImGui::SameLine();
    if (ImGui::DragFloat("##Y", &values.y, speed, min, max, format)) changed = true;
    ImGui::PopItemWidth();
    ImGui::SameLine();

    // Z axis (Blue)
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.18f, 0.48f, 0.88f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{0.24f, 0.58f, 0.98f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{0.14f, 0.38f, 0.72f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 1.0f, 1.0f, 1.0f});
    if (ImGui::Button("Z", buttonSize)) {
        values.z = resetValue;
        changed = true;
    }
    ImGui::PopStyleColor(4);
    ImGui::SameLine();
    if (ImGui::DragFloat("##Z", &values.z, speed, min, max, format)) changed = true;
    ImGui::PopItemWidth();

    ImGui::PopStyleVar();
    ImGui::Columns(1);
    ImGui::PopID();
    return changed;
}

void ApplyEditorTheme() {
    ImGui::StyleColorsDark();
    auto& s=ImGui::GetStyle();
    s.WindowPadding={10, 8}; s.FramePadding={7, 5}; s.ItemSpacing={8, 6};
    s.ItemInnerSpacing={6, 4};
    s.WindowRounding=0.0f; s.ChildRounding=4.0f; s.FrameRounding=4.0f; s.GrabRounding=3.0f;
    s.ScrollbarRounding=4.0f; s.TabRounding=4.0f; s.PopupRounding=4.0f;
    s.WindowBorderSize=1.0f; s.ChildBorderSize=1.0f; s.FrameBorderSize=1.0f;
    s.PopupBorderSize=1.0f; s.DockingSeparatorSize=2.0f; s.ScrollbarSize=12.0f;
    s.IndentSpacing=16.0f; s.DisabledAlpha=0.50f; s.SeparatorTextBorderSize=1.0f;
    auto* c=s.Colors;
    c[ImGuiCol_WindowBg]={.062f,.066f,.078f,1.0f}; // Deep obsidian
    c[ImGuiCol_ChildBg]={.078f,.082f,.095f,0.30f};
    c[ImGuiCol_PopupBg]={.095f,.102f,.120f,0.98f};
    c[ImGuiCol_Border]={.18f,.195f,.235f,1.0f}; // Subtle dark border
    c[ImGuiCol_BorderShadow]={0.f,0.f,0.f,0.f};
    c[ImGuiCol_FrameBg]={.112f,.118f,.140f,1.0f};
    c[ImGuiCol_FrameBgHovered]={.165f,.175f,.205f,1.0f};
    c[ImGuiCol_FrameBgActive]={.200f,.215f,.255f,1.0f};
    c[ImGuiCol_Button]={.128f,.138f,.162f,1.0f};
    c[ImGuiCol_ButtonHovered]={.180f,.195f,.230f,1.0f};
    c[ImGuiCol_ButtonActive]={.110f,.115f,.135f,1.0f};
    c[ImGuiCol_Header]={.24f,.07f,.10f,0.65f}; // Refined dark crimson tint
    c[ImGuiCol_HeaderHovered]={.32f,.09f,.13f,0.85f};
    c[ImGuiCol_HeaderActive]={.42f,.10f,.16f,1.0f};
    c[ImGuiCol_CheckMark]=HaloCyan;
    c[ImGuiCol_SliderGrab]=HaloCyan;
    c[ImGuiCol_SliderGrabActive]={.65f,.95f,1.f,1.0f};
    c[ImGuiCol_CheckboxSelectedBg]={.12f,.25f,.30f,1.0f};
    c[ImGuiCol_Tab]={.080f,.085f,.100f,1.0f};
    c[ImGuiCol_TabSelected]={.115f,.122f,.142f,1.0f}; // Slate dark, not wine red!
    c[ImGuiCol_TabHovered]={.160f,.170f,.200f,1.0f};
    c[ImGuiCol_TabSelectedOverline]=PersonaRed; // Crisp red indicator line
    c[ImGuiCol_TabDimmed]={.070f,.075f,.090f,1.0f};
    c[ImGuiCol_TabDimmedSelected]={.095f,.102f,.120f,1.0f};
    c[ImGuiCol_TabDimmedSelectedOverline]=PersonaRed;
    c[ImGuiCol_TitleBg]={.070f,.075f,.090f,1.0f};
    c[ImGuiCol_TitleBgActive]={.090f,.096f,.112f,1.0f}; // Neutral slate, not wine red!
    c[ImGuiCol_TitleBgCollapsed]=c[ImGuiCol_TitleBg];
    c[ImGuiCol_MenuBarBg]={.050f,.053f,.062f,1.0f};
    c[ImGuiCol_ScrollbarBg]={.055f,.058f,.068f,0.6f};
    c[ImGuiCol_ScrollbarGrab]={.22f,.24f,.28f,1.0f};
    c[ImGuiCol_ScrollbarGrabHovered]={.30f,.33f,.38f,1.0f};
    c[ImGuiCol_ScrollbarGrabActive]=HaloCyan;
    c[ImGuiCol_Separator]={.18f,.195f,.235f,1.0f};
    c[ImGuiCol_SeparatorHovered]=HaloCyan;
    c[ImGuiCol_SeparatorActive]=HaloCyan;
    c[ImGuiCol_DockingEmptyBg]={.040f,.042f,.050f,1.0f};
    c[ImGuiCol_DockingPreview]={.82f,.10f,.19f,0.25f};
    c[ImGuiCol_Text]={.92f,.93f,.94f,1.0f};
    c[ImGuiCol_TextDisabled]={.52f,.55f,.60f,1.0f};
    c[ImGuiCol_TextSelectedBg]={.14f,.38f,.46f,.8f};
    c[ImGuiCol_NavHighlight]=HaloCyan;
    c[ImGuiCol_TableHeaderBg]={.095f,.100f,.118f,1.0f};
    c[ImGuiCol_TableBorderLight]=c[ImGuiCol_Separator];
    c[ImGuiCol_TableBorderStrong]=c[ImGuiCol_Separator];
    c[ImGuiCol_TableRowBg]={0,0,0,0};
    c[ImGuiCol_TableRowBgAlt]={.11f,.115f,.13f,0.35f};
    c[ImGuiCol_ResizeGrip]={.40f,.85f,.96f,.15f};
    c[ImGuiCol_ResizeGripHovered]=HaloCyan;
    c[ImGuiCol_ResizeGripActive]=HaloCyan;
    c[ImGuiCol_DragDropTarget]=HaloCyan;
    c[ImGuiCol_DragDropTargetBg]={.40f,.85f,.96f,.15f};
    c[ImGuiCol_TextLink]=HaloCyan;
    c[ImGuiCol_InputTextCursor]=HaloCyan;
    c[ImGuiCol_UnsavedMarker]=Alert;
}
Editor::Editor(AssetManager& a, Renderer& r,
               const std::filesystem::path& engineFolder,
               const std::filesystem::path& initial)
    : assets(a), renderer(r), engineRoot(engineFolder) {
    const auto aa4=assets.Root()/"Assets/Scenes/AA4_Iluminacion.zealscene";
    scenePath=initial.empty()?(std::filesystem::exists(aa4)?aa4:assets.Root()/"Assets/Scenes/Principal.zealscene"):initial;
    if(!initial.empty()&&!std::filesystem::exists(scenePath))throw std::runtime_error("Scene not found: "+initial.string());
    if(std::filesystem::exists(scenePath)) {
        try { scene=Scene::Load(scenePath); }
        catch(const std::exception& e) {
            if (!initial.empty()) throw;
            Log(e.what());
            Demo();
        }
    } else if (assets.Root() == engineRoot) {
        Demo();
    }
    if(!scene.objects.empty()&&!scene.Find(selected)) {
        selected=scene.objects.front().id;
        for(const auto& object:scene.objects)if(object.name=="Orange Box"||object.name=="Caja naranja"||object.name=="Suelo AA4"){selected=object.id;break;}
    }
    camera.LookAt(glm::vec3(0,1,0));
    RestoreSceneView();
    const auto name=scenePath.stem().string();strncpy_s(sceneName,name.c_str(),_TRUNCATE);
    Log("Editor ready. Drag a model from Assets into the Scene view.");
}
namespace {
constexpr wchar_t editorKey[] = L"Software\\ZealEngine\\Preferences";

std::wstring ExternalEditor()
{
    wchar_t path[32768];
    DWORD bytes = sizeof(path);
    if (RegGetValueW(HKEY_CURRENT_USER, editorKey, L"CodeEditor", RRF_RT_REG_SZ, nullptr, path, &bytes) == ERROR_SUCCESS) return path;
    return {};
}
}

void Editor::OpenScript(const std::string& key) {
    const auto file=assets.Path(key);
    if(!std::filesystem::is_regular_file(file)) { Log("Script not found: "+key);return; }
    const std::wstring editor = ExternalEditor();
    if (!editor.empty()) {
        const std::wstring argument = L"\"" + file.wstring() + L"\"";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", editor.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) <= 32) {
            Log("Could not launch the selected editor. Choose another under Edit > External Code Editor.");
        }
        return;
    }
    const auto result=reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",file.c_str(),nullptr,nullptr,SW_SHOWNORMAL));
    if(result==SE_ERR_NOASSOC) {
        OPENASINFO options{file.c_str(),nullptr,OAIF_EXEC};
        if(SUCCEEDED(SHOpenWithDialog(nullptr,&options)))return;
    }
    if(result<=32)Log("Could not open "+key+" in the code editor.");
}
void Editor::Log(const std::string& text) {
    messages.push_back(text);
    if(messages.size()>300) messages.erase(messages.begin());
}
Editor::~Editor(){
    CancelPlayerBuild();
    if(scriptBuild.valid()) {
        try {const auto file=scriptBuild.get();std::filesystem::remove_all(file.parent_path());}
        catch(const std::exception&) {}
    }
}
void Editor::PrepareResources() {
    if(!preloadNeeded)return;
    std::vector<std::string> meshes,textures;
    for(const auto& object:scene.objects) {
        if(!object.mesh.empty())meshes.push_back(object.mesh);
        if(object.meshVisible&&!object.mesh.empty())textures.push_back(object.texture);
    }
    assets.Preload(meshes,textures,scene.lighting.mode!=LightingMode::Session09);
    preloadNeeded=false;
}
void Editor::CancelPlayerBuild() {
    if(physicsProgress)physicsProgress->cancel=true;
    if(pendingPlayer.valid()) {try{pendingPlayer.get();}catch(...){}}
    physicsProgress.reset();
}
void Editor::CancelLoading() {
    if(pendingPlayer.valid())StopPlay();
    else {assets.CancelLoading();preloadNeeded=false;loadCancelled=true;}
}
bool Editor::LoadingFrame() {
    PrepareResources();assets.PumpLoading();
    if(pendingPlayer.valid()&&pendingPlayer.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try{playerController=pendingPlayer.get();physicsProgress.reset();FinishPlayer();}
        catch(const std::exception& e){Log(e.what());StopPlay();}
    }
    if(!IsLoading())return false;
    const auto* viewport=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("##SceneLoading",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings);
    const bool physics=pendingPlayer.valid();
    ImGui::SetCursorPos({40,65});ImGui::TextUnformatted(sceneName);
    ImGui::SetCursorPosX(40);ImGui::TextUnformatted(loadCancelled?"Loading cancelled":physics?"Preparing collisions...":"Loading models and textures...");
    float progress=assets.LoadingProgress();
    if(physics) {
        const auto total=physicsProgress->total.load();
        progress=total?float(physicsProgress->completed.load())/float(total):0.f;
    }
    ImGui::SetCursorPosX(40);ImGui::ProgressBar(progress,{std::max(200.f,viewport->WorkSize.x-80),18});
    ImGui::SetCursorPosX(40);ImGui::TextWrapped("%s",physics?"Building player collisions.":assets.LoadingAsset().c_str());
    ImGui::SetCursorPosX(40);ImGui::TextDisabled("You can move or minimize this window while loading.");
    ImGui::SetCursorPosX(40);
    if(loadCancelled) {
        if(RebelUI::Button("Retry"))RetryLoading();
    }else if(RebelUI::Button("Cancel"))CancelLoading();
    ImGui::End();return true;
}
void Editor::Demo() {
    scene=Scene{}; selected=0;
    auto cube=[&](const char* name,glm::vec3 p,glm::vec3 scale,glm::vec4 color) {
        GameObject o; o.name=name; o.transform.position=p; o.transform.scale=scale; o.color=color;
        return scene.Add(std::move(o));
    };
    cube("Ground",{0,-.12f,0},{18,.2f,18},{.26f,.31f,.36f,1});
    cube("North Wall",{0,1.5f,-6},{12,3,.35f},{.38f,.48f,.53f,1});
    cube("West Wall",{-6,1.5f,0},{.35f,3,12},{.38f,.48f,.53f,1});
    cube("Platform",{2,.25f,-3},{4,.5f,3},{.34f,.40f,.46f,1});
    selected=cube("Orange Box",{2.4f,.75f,1.8f},{1.5f,1.5f,1.5f},{.92f,.42f,.13f,1});
    cube("Blue Box",{-2,.6f,2},{1.2f,1.2f,1.2f},{.14f,.50f,.67f,1});
    cube("Stacked Box",{-2,1.65f,2},{.9f,.9f,.9f},{.26f,.69f,.72f,1});
    for(const auto& e:assets.Entries()) {
        if(e.kind!=AssetKind::Mesh||e.key=="builtin:cube") continue;
        const auto label=std::filesystem::path(e.key).stem().string();
        if(Contains(label,"troll")) AddMesh(e.key,{0,0,-1.5f});
        else if(Contains(label,"rock")) AddMesh(e.key,{-3.8f,0,-2.f});
    }
    undo.clear();redo.clear();dirty=false;
    if(scene.objects.size()>4) selected=scene.objects[4].id;
}
void Editor::Remember() {
    undo.push_back({scene,selected});
    if(undo.size()>100) undo.erase(undo.begin());
    redo.clear();dirty=true;
}

void Editor::Undo() {
    if(undo.empty())return;
    redo.push_back({scene,selected}); scene=std::move(undo.back().scene);selected=undo.back().selected;
    undo.pop_back();dirty=true;preloadNeeded=interactiveLoading;loadCancelled=false;
}
void Editor::Redo() {
    if(redo.empty())return;
    undo.push_back({scene,selected});scene=std::move(redo.back().scene);selected=redo.back().selected;
    redo.pop_back();dirty=true;preloadNeeded=interactiveLoading;loadCancelled=false;
}
uint32_t Editor::AddMesh(const std::string& key,const glm::vec3& point) {
    const Model& model=assets.GetModel(key);
    GameObject o;o.mesh=key;o.collider=ColliderComponent{};
    o.collider->type=key=="builtin:cube"?ColliderType::Box:ColliderType::Mesh;
    o.name=key=="builtin:cube"?"Cube":std::filesystem::path(key).stem().string();
    o.texture=assets.MatchingTexture(key);
    const auto extent=model.Max()-model.Min();
    const float size=std::max({extent.x,extent.y,extent.z,.001f});
    const float scale=key=="builtin:cube"?1.f:2.f/size;
    o.transform.scale=glm::vec3(scale);
    const auto center=(model.Min()+model.Max())*.5f;
    o.transform.position=point-glm::vec3(center.x,model.Min().y,center.z)*scale;
    return selected=scene.Add(std::move(o));
}
uint32_t Editor::CreatePlayer() {
    if(scene.objects.size()>=10000){Log("Object limit reached.");return 0;}
    Remember();GameObject player;player.name="Player FPS";player.tag="Player";player.mesh.clear();
    player.player=PlayerComponent{};player.camera=CameraComponent{};player.camera->fov=74;player.camera->nearPlane=.05f;
    player.transform.position=camera.position+camera.Forward()*3.f;
    player.transform.rotation=DirectionToRotation(glm::vec3(camera.Forward().x,0,camera.Forward().z));
    for(auto& object:scene.objects)if(object.camera)object.camera->main=false;
    return selected=scene.Add(std::move(player));
}
void Editor::DuplicateSelection() {
    const auto* object=scene.Find(selected);if(!object)return;
    std::vector<GameObject> copies{*object};std::unordered_set<uint32_t> collected{selected};
    for(size_t i=0;i<copies.size();++i)
        for(const auto& child:scene.objects)
            if(child.parent==copies[i].id&&collected.insert(child.id).second)copies.push_back(child);
    if(scene.objects.size()+copies.size()>10000){Log("Object limit reached.");return;}
    Remember();std::unordered_map<uint32_t,uint32_t> ids;uint32_t root=0;
    for(auto copy:copies) {
        const uint32_t old=copy.id;
        if(ids.count(copy.parent))copy.parent=ids.at(copy.parent);
        if(!root)copy.name=(copy.name+" copy").substr(0,127);
        if(copy.camera)copy.camera->main=false;
        const auto id=scene.Add(std::move(copy));ids[old]=id;if(!root)root=id;
    }
    selected=root;
}
void Editor::DeleteSelection() {
    if(!scene.Find(selected))return;
    Remember();scene.Remove(selected);selected=0;
}
void Editor::RestoreSceneView() {
    if(!scene.view.hasCamera)return;
    camera.position=scene.view.position;camera.yaw=scene.view.yaw;camera.pitch=scene.view.pitch;
    camera.fov=scene.view.fov;camera.nearPlane=scene.view.nearPlane;camera.farPlane=scene.view.farPlane;
}
void Editor::FocusSelection() {
    const auto* object=scene.Find(selected);if(!object)return;
    const auto world=scene.WorldMatrix(selected);
    glm::vec3 center(world[3]);float distance=3.f;
    if(!object->mesh.empty()) {
        const auto& mesh=assets.GetModel(object->mesh);
        center=glm::vec3(world*glm::vec4((mesh.Min()+mesh.Max())*.5f,1));
        const auto size=glm::vec3(glm::length(glm::vec3(world[0])),glm::length(glm::vec3(world[1])),glm::length(glm::vec3(world[2])));
        distance=std::max(2.f,glm::length((mesh.Max()-mesh.Min())*size)*1.6f);
    }
    camera.position=center-camera.Forward()*distance;camera.LookAt(center);
}
void Editor::StartPlay() {
    if (playing || IsLoading() || scriptBuild.valid()) {
        return;
    }

    if (interactiveLoading && std::filesystem::exists(engineRoot / "ScriptModule.vcxproj")) {
        const std::filesystem::path scriptsFolder = assets.Root() / "Scripts";

        try {
            buildingSources = LiveScripts::Sources(scriptsFolder);
            if (!loadedSources || *loadedSources != buildingSources) {
                playScripts.clear();

                scriptBuild = std::async(std::launch::async, [engineFolder = engineRoot, scriptsFolder] {
                    return LiveScripts::Build(engineFolder, scriptsFolder);
                });

                playRequested = true;
                Log("Compiling scripts before Play...");
                return;
            }
        } catch (const std::exception& error) {
            Log(error.what());
            return;
        }
    }

    EnterPlay();
}
void Editor::PollScriptBuild() {
    if(!scriptBuild.valid()||scriptBuild.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    try {
        const auto file=scriptBuild.get();
        if(!playRequested){std::filesystem::remove_all(file.parent_path());return;}
        playRequested=false;
        if(LiveScripts::Sources(assets.Root()/"Scripts")!=buildingSources) {
            std::filesystem::remove_all(file.parent_path());
            StartPlay();return;
        }
        liveScripts.Load(file);
        loadedSources=buildingSources;
        Log("Scripts reloaded.");
        EnterPlay();
    }catch(const std::exception& e){Log(e.what());ImGui::SetWindowFocus("Console");}
}
void Editor::EnterPlay() {
    playScene=scene;editCamera=camera;playing=true;paused=false;
    playScripts.clear();
    scriptsStarted=false;
    scriptInput.Reset();
    for(const GameObject& object : playScene.objects) {
        for(const std::string& name : object.scripts) {
            const auto& types=liveScripts.Types();
            const auto type=types.find(name);

            if(type==types.end()) { Log("Script not compiled: "+name); continue; }
             std::unique_ptr instance = type->second(ScriptTransform(playScene, object.id));

            ApplyFields fields(object,name);
            instance->SerializeFields(fields);
            
            playScripts.push_back(std::move(instance));
        }
    }
    const GameObject* chosen=nullptr;
    for(const auto& object:playScene.objects)
        if(object.camera&&object.camera->enabled&&playScene.IsVisible(object.id)&&(!chosen||object.camera->main)){chosen=&object;if(object.camera->main)break;}
    for(const auto& object:playScene.objects){
        if(object.camera&&object.player&&object.name.find(characterTeam?"Spawn CT":"Spawn T")!=std::string::npos){chosen=&object;break;}
    }
    playCameraId=chosen?chosen->id:0;
    if(chosen) {
        const auto world=playScene.WorldMatrix(chosen->id);
        camera.position=glm::vec3(world[3]);
        camera.LookAt(camera.position+glm::normalize(glm::mat3(world)*glm::vec3(0,0,-1)));
        camera.fov=chosen->camera->fov;camera.nearPlane=chosen->camera->nearPlane;
        camera.farPlane=chosen->camera->farPlane;camera.speed=chosen->camera->moveSpeed;
    }
    if(chosen&&chosen->player&&chosen->player->enabled) {
        if(interactiveLoading) {
            physicsProgress=std::make_shared<PhysicsBuildProgress>();
            pendingPlayer=std::async(std::launch::async,[snapshot=playScene,root=assets.Root(),id=chosen->id,progress=physicsProgress] {
                return std::make_unique<PlayerController>(snapshot,root,id,progress);
            });
            return;
        }
        try {
            playerController=std::make_unique<PlayerController>(playScene,assets.Root(),chosen->id);
            FinishPlayer();
        }catch(const std::exception& e){playing=false;playScene=Scene{};camera=editCamera;Log(e.what());return;}
    }else Log("Play: hold the right mouse button and use WASD to move. F toggles the flashlight.");
}
void Editor::FinishPlayer() {
    camera.position=playerController->Eye();camera.nearPlane=.05f;
    if(std::filesystem::exists(assets.Path("Assets/Characters/CT.gltf"))){
        GameObject actor;actor.name="Animated Player";actor.mesh="";actor.character=CharacterComponent{};
        actor.character->asset=characterTeam?"Assets/Characters/CT.gltf":"Assets/Characters/T.gltf";
        actor.transform.position=playerController->Feet();avatarId=playScene.Add(actor);
        actor.name="Character Preview";actor.character->asset=characterTeam?"Assets/Characters/T.gltf":"Assets/Characters/CT.gltf";
        const auto forward=glm::normalize(glm::vec3(camera.Forward().x,0,camera.Forward().z));
        partnerOrigin=playerController->Feet()+forward*4.f;
        if(auto wall=playerController->TraceStatic(playerController->Eye(),partnerOrigin+glm::vec3(0,1.6f,0)))partnerOrigin=*wall-forward*.6f-glm::vec3(0,1.6f,0);
        if(auto floor=playerController->TraceStatic(partnerOrigin+glm::vec3(0,1,0),partnerOrigin-glm::vec3(0,4,0)))partnerOrigin=*floor;
        actor.transform.position=partnerOrigin;partnerId=playScene.Add(actor);characterClock=0;
    }
    Log("Click the scene to play. WASD moves, Space jumps, Ctrl crouches and Shift walks. Esc releases the mouse.");
    try {
        buySession=std::make_unique<BuySession>(ShopCatalog::Load(assets.Path("Assets/Game/BuyCatalog.json")));
        buyMenu=std::make_unique<BuyMenu>(*buySession,assets);
        Log("Press B to buy. Use 1, 2 or 3 to equip your primary weapon, pistol or grenade.");
    }catch(const std::exception& e){buyMenu.reset();buySession.reset();Log(e.what());}
}
void Editor::StopPlay() {
    scriptInput.Reset();
    playRequested=false;
    CancelPlayerBuild();
    playScripts.clear();
    if(!playing)return;
    ReleasePlayerInput();playerController.reset();playerInput=PlayerInput{};
    // Let the UI close its modal before destroying the session it references.
    if(buyMenu)buyMenu->Close();
    avatarId=partnerId=0;characterClock=0;
    playing=false;paused=false;camera=editCamera;playScene=Scene{};
}
void Editor::TickPlay(float dt) {
    if(!playing||paused||pendingPlayer.valid())return;
    {
        const ScopedScriptInput input(scriptInput);
        if (!scriptsStarted) {
            for (const std::unique_ptr<Component>& script : playScripts) script->Start();
            scriptsStarted = true;
        }
        for (const std::unique_ptr<Component>& script : playScripts) script->Update(dt);
    }
    playScene.UpdateDayNight(dt);
    for(auto& actor:playScene.objects)if(actor.character&&actor.id!=avatarId&&actor.id!=partnerId)AnimateCharacter(*actor.character,actor.character->clip,dt);
    if(playerController){playerController->Update(dt,playerInput);playerInput.jumpPressed=false;camera.position=playerController->Eye();}
    if(playerController&&avatarId){
        auto* actor=playScene.Find(avatarId);actor->transform.position=playerController->Feet();actor->meshVisible=thirdPerson;
        actor->transform.rotation.y=90.f-camera.yaw;
        const auto velocity=playerController->Velocity();const float speed=glm::length(glm::vec2(velocity.x,velocity.z));
        std::string clip="idle";
        if(!playerController->Grounded())clip="jump";
        else if(playerController->Crouched())clip="crouch";
        else if(speed>.15f){if(std::abs(playerInput.move.x)>.5f)clip=playerInput.move.x>0?"right":"left";else if(playerInput.move.y<-.1f)clip="back";else clip=speed>3.5f?"run":"walk";}
        AnimateCharacter(*actor->character,clip,dt,clip=="run"?std::clamp(speed/6.f,.5f,1.5f):1.f);
        characterClock+=dt;
        if(auto* partner=playScene.Find(partnerId)){
            partner->meshVisible=characterDemo;
            const float phase=std::fmod(characterClock,12.f);const bool moving=phase>2.f&&phase<10.f;
            const float distance=phase<6.f?std::max(0.f,phase-2.f):std::max(0.f,10.f-phase);
            auto destination=partnerOrigin+glm::vec3(distance*.5f,0,0);
            if(auto wall=playerController->TraceStatic(partnerOrigin+glm::vec3(0,.9f,0),destination+glm::vec3(0,.9f,0)))destination=*wall-glm::vec3(.4f,.9f,0);
            if(auto floor=playerController->TraceStatic(destination+glm::vec3(0,1,0),destination-glm::vec3(0,2,0)))destination=*floor;else destination=partnerOrigin;
            partner->transform.position=destination;partner->transform.rotation.y=phase<6.f?90.f:-90.f;
            const char* clips[]={"idle","idle","walk","run","left","right","back","crouch","jump","death"};
            if(previewClip)partner->transform.position=partnerOrigin;
            AnimateCharacter(*partner->character,previewClip?clips[previewClip]:(moving?"walk":"idle"),dt);
        }
    }
    if(const auto* object=playScene.Find(playCameraId)) {
        const auto current=playScene.WorldMatrix(object->id);
        Transform world;world.position=playerController?playerController->Feet():camera.position;
        world.rotation=DirectionToRotation(playerController?glm::vec3(camera.Forward().x,0,camera.Forward().z):camera.Forward());
        world.scale={glm::length(glm::vec3(current[0])),glm::length(glm::vec3(current[1])),glm::length(glm::vec3(current[2]))};
        playScene.SetWorldMatrix(object->id,world.Matrix());
    }
}
void Editor::ToggleFlashlight() {
    auto& target=playing?playScene:scene;
    bool available=false;
    for(auto& object:target.objects)
        if(object.light&&object.light->type==LightType::Spot&&object.light->followCamera){available=true;break;}
    if(!available)return;
    if(!playing)Remember();
    for(auto& object:target.objects)
        if(object.light&&object.light->type==LightType::Spot&&object.light->followCamera)object.light->enabled=!object.light->enabled;
}
uint32_t Editor::CreateLight(LightType type) {
    if(scene.objects.size()>=10000){Log("Object limit reached.");return 0;}
    Remember();GameObject object;object.mesh.clear();object.light=LightComponent{};object.light->type=type;
    object.name=type==LightType::Directional?"Directional Light":type==LightType::Point?"Point Light":"Spot Light";
    object.transform.position=camera.position+camera.Forward()*3.f;
    object.transform.rotation=DirectionToRotation(camera.Forward());return selected=scene.Add(std::move(object));
}
void Editor::SaveScene() {
    try {
        scenePath=assets.Root()/"Assets/Scenes"/(SafeName(sceneName)+".zealscene");
        scene.view.hasCamera=true;scene.view.position=camera.position;
        scene.view.yaw=camera.yaw;scene.view.pitch=camera.pitch;scene.view.fov=camera.fov;
        scene.view.nearPlane=camera.nearPlane;scene.view.farPlane=camera.farPlane;
        scene.Save(scenePath);dirty=false;assets.Scan();Log("Scene saved: "+scenePath.filename().string());
    } catch(const std::exception& e){Log(e.what());}
}
void Editor::OpenScene(const std::filesystem::path& path) {
    if(dirty){pendingPath=path;pendingNewScene=false;pendingClose=false;confirmSceneChange=true;return;}
    ReplaceScene(path,false);
}
void Editor::ReplaceScene(const std::filesystem::path& path,bool empty) {
    try {
        auto loaded=empty?Scene{}:Scene::Load(path);
        Remember();scene=std::move(loaded);selected=0;
        preloadNeeded=interactiveLoading;loadCancelled=false;
        if(empty){strcpy_s(sceneName,"Untitled");dirty=true;}
        else {
            scenePath=path;const auto name=path.stem().string();strncpy_s(sceneName,name.c_str(),_TRUNCATE);
            RestoreSceneView();
            if(!scene.objects.empty())selected=scene.objects.front().id;
            dirty=false;Log("Scene opened: "+path.filename().string());
        }
    }catch(const std::exception& e){Log(e.what());}
}
void Editor::RequestClose() {
    pendingProject.reset();
    pendingProjectFolder.clear();
    projectChangeApproved = false;
    ReleasePlayerInput();
    StopPlay();
    if(!dirty)closeApproved=true;
    else {pendingClose=true;confirmSceneChange=true;}
}
void Editor::RequestProjectChange(const std::filesystem::path& file)
{
    pendingProject = Project::Open(file);
    pendingProjectFolder.clear();
    pendingClose = false;
    projectChangeApproved = !dirty;
    confirmSceneChange = dirty;
}

void Editor::RequestNewProject(const std::filesystem::path& folder)
{
    pendingProjectFolder = folder;
    pendingProject.reset();
    pendingClose = false;
    projectChangeApproved = !dirty;
    confirmSceneChange = dirty;
}

std::optional<Project> Editor::TakeApprovedProject()
{
    if (!projectChangeApproved) return std::nullopt;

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

bool Editor::ResolveSceneChange(SceneChangeChoice choice)
{
    if (choice == SceneChangeChoice::Cancel) {
        pendingProject.reset();
        pendingProjectFolder.clear();
        pendingClose = false;
        return true;
    }

    if (choice == SceneChangeChoice::Save) {
        SaveScene();
        if (dirty) return false;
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
    if(confirmSceneChange){ImGui::OpenPopup("Unsaved Changes");confirmSceneChange=false;}
    if(ImGui::BeginPopupModal("Unsaved Changes",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Save changes to the current scene before continuing?");
        if(RebelUI::Button("Save and Continue")) {
            if (ResolveSceneChange(SceneChangeChoice::Save)) ImGui::CloseCurrentPopup();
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
    const auto* o=scene.Find(selected);if(!o)return;
    try {
        const auto path=assets.Root()/"Assets/Prefabs"/(SafeName(prefabName)+".prefab");
        Scene::SavePrefab(*o,path);assets.Scan();Log("Prefab saved: "+path.filename().string());
    } catch(const std::exception& e){Log(e.what());}
}
void Editor::AddPrefab(const std::string& key,const glm::vec3& point) {
    try {
        auto object=Scene::LoadPrefab(assets.Path(key));
        if(object.mesh.empty())object.transform.position=point;
        else {
        const auto& mesh=assets.GetModel(object.mesh);
        auto shape=object.transform;shape.position=glm::vec3(0);
        const auto matrix=shape.Matrix();
        glm::vec3 minimum(1e30f),maximum(-1e30f);
        for(int corner=0;corner<8;++corner) {
            const glm::vec3 p((corner&1)?mesh.Max().x:mesh.Min().x,
                (corner&2)?mesh.Max().y:mesh.Min().y,(corner&4)?mesh.Max().z:mesh.Min().z);
            const auto transformed=glm::vec3(matrix*glm::vec4(p,1));
            minimum=glm::min(minimum,transformed);maximum=glm::max(maximum,transformed);
        }
        const auto center=(minimum+maximum)*.5f;
        object.transform.position=point-glm::vec3(center.x,minimum.y,center.z);
        }
        Remember();selected=scene.Add(std::move(object));
    }catch(const std::exception& e){Log(e.what());}
}
void Editor::Shell() {
    const auto* viewport=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::Begin("Workspace",nullptr,ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoTitleBar|
        ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
        ImGuiWindowFlags_NoBringToFrontOnFocus|ImGuiWindowFlags_NoNavFocus|ImGuiWindowFlags_MenuBar);
    ImGui::PopStyleVar();
    ImGui::BeginDisabled(playing||IsLoading());
    if(ImGui::BeginMenuBar()) {
        const auto p=ImGui::GetCursorScreenPos();auto* draw=ImGui::GetWindowDrawList();
        draw->AddRectFilled({p.x, p.y + 1}, {p.x + 128, p.y + 23}, ImGui::GetColorU32(PersonaRed), 4.0f);
        draw->AddText(DisplayFont(), 19, {p.x + 8, p.y + 2}, IM_COL32(255, 255, 255, 255), "ZEAL ENGINE");
        ImGui::Dummy({134, 24});
        if(ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("New Project..."))
            {
                wchar_t selectedPath[32768] = {};
                OPENFILENAMEW dialog = {};
                dialog.lStructSize = sizeof(dialog);
                dialog.hwndOwner = GetActiveWindow();
                dialog.lpstrTitle = L"New Zeal Project - choose a parent folder and project name";
                dialog.lpstrFilter = L"Zeal Projects (*.zeal)\0*.zeal\0";
                dialog.lpstrDefExt = L"zeal";
                dialog.lpstrFile = selectedPath;
                dialog.nMaxFile = ARRAYSIZE(selectedPath);
                dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

                if (GetSaveFileNameW(&dialog)) {
                    const std::filesystem::path selection(selectedPath);
                    const std::filesystem::path name = selection.extension() == L".zeal" ? selection.stem() : selection.filename();
                    RequestNewProject(selection.parent_path() / name);
                } else if (const DWORD error = CommDlgExtendedError()) {
                    Log("Could not open the new project dialog: " + std::to_string(error));
                }
            }
            if (ImGui::MenuItem("Open Project..."))
            {
                wchar_t selectedPath[32768] = {};
                OPENFILENAMEW dialog = {};
                dialog.lStructSize = sizeof(dialog);
                dialog.hwndOwner = GetActiveWindow();
                dialog.lpstrTitle = L"Open Zeal Project";
                dialog.lpstrFilter = L"Zeal Projects (*.zeal)\0*.zeal\0";
                dialog.lpstrFile = selectedPath;
                dialog.nMaxFile = ARRAYSIZE(selectedPath);

                // Keep the editor's working directory when browsing project folders.
                dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

                if (GetOpenFileNameW(&dialog))
                {
                    try
                    {
                        RequestProjectChange(selectedPath);
                    }
                    catch (const std::exception& error)
                    {
                        Log(error.what());
                    }
                }
                else
                {
                    // Windows returns zero here if the user cancelled.
                    const DWORD error = CommDlgExtendedError();
                    if (error != 0)
                    {
                        Log("Could not open the project picker: " + std::to_string(error));
                    }
                }
            }
            if(ImGui::MenuItem("Save Scene","Ctrl+S"))SaveScene();
            if(ImGui::MenuItem("Browse Scenes")){assetTab=3;ImGui::SetWindowFocus("Assets");}
            if(ImGui::MenuItem("New Scene")) {
                if(dirty){pendingNewScene=true;pendingClose=false;pendingPath.clear();confirmSceneChange=true;}
                else ReplaceScene({},true);
            }
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu("Edit")) {
            if (ImGui::BeginMenu("External Code Editor")) {
                const std::wstring editor = ExternalEditor();
                if (!editor.empty()) ImGui::TextDisabled("%s", std::filesystem::path(editor).filename().u8string().c_str());
                if (ImGui::MenuItem("Windows Default", nullptr, editor.empty()) && !editor.empty()) {
                    if (RegDeleteKeyValueW(HKEY_CURRENT_USER, editorKey, L"CodeEditor") != ERROR_SUCCESS) Log("Could not reset the code editor preference.");
                }
                if (ImGui::MenuItem("Choose Application...")) {
                    wchar_t path[32768] = {};
                    OPENFILENAMEW dialog = {};
                    dialog.lStructSize = sizeof(dialog);
                    dialog.hwndOwner = GetActiveWindow();
                    dialog.lpstrFilter = L"Applications (*.exe)\0*.exe\0";
                    dialog.lpstrTitle = L"Choose a code editor";
                    dialog.lpstrFile = path;
                    dialog.nMaxFile = ARRAYSIZE(path);
                    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
                    if (GetOpenFileNameW(&dialog)) {
                        const DWORD size = static_cast<DWORD>((wcslen(path) + 1) * sizeof(wchar_t));
                        if (RegSetKeyValueW(HKEY_CURRENT_USER, editorKey, L"CodeEditor", REG_SZ, path, size) != ERROR_SUCCESS) Log("Could not save the code editor preference.");
                    }
                }
                ImGui::EndMenu();
            }
            if(ImGui::MenuItem("Undo","Ctrl+Z",false,!undo.empty()))Undo();
            if(ImGui::MenuItem("Redo","Ctrl+Y",false,!redo.empty()))Redo();
            if(ImGui::MenuItem("Duplicate","Ctrl+D",false,selected!=0))DuplicateSelection();
            if(ImGui::MenuItem("Delete","Del",false,selected!=0))DeleteSelection();
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu("View")) {
            bool grid=scene.view.showGrid;
            if(ImGui::MenuItem("Show Grid",nullptr,&grid)){Remember();scene.view.showGrid=grid;}
            bool highlight=scene.view.highlightSelection;
            if(ImGui::MenuItem("Highlight Selection",nullptr,&highlight)){Remember();scene.view.highlightSelection=highlight;}
            ImGui::MenuItem("Show Selected Collider",nullptr,&showColliders);
            if(ImGui::MenuItem("Frame Selection","F"))FocusSelection();
            if(ImGui::MenuItem("Reset Panel Layout"))resetLayout=true;
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu("Assets")) {
            if(ImGui::MenuItem("Refresh Assets"))assets.Scan();
            if(ImGui::MenuItem("Browse Models")){assetTab=0;ImGui::SetWindowFocus("Assets");}
            if(ImGui::MenuItem("Browse Textures")){assetTab=1;ImGui::SetWindowFocus("Assets");}
            if(ImGui::MenuItem("Browse Prefabs")){assetTab=2;ImGui::SetWindowFocus("Assets");}
            if(ImGui::MenuItem("Browse Scenes")){assetTab=3;ImGui::SetWindowFocus("Assets");}
            if(ImGui::MenuItem("Browse Scripts")){assetTab=4;ImGui::SetWindowFocus("Assets");}
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu("GameObject")) {
            if(ImGui::MenuItem("Create Cube")){Remember();AddMesh("builtin:cube",{0,0,0});}
            if(ImGui::MenuItem("Create Player FPS"))CreatePlayer();
            if(ImGui::MenuItem("Create Directional Light"))CreateLight(LightType::Directional);
            if(ImGui::MenuItem("Create Point Light"))CreateLight(LightType::Point);
            if(ImGui::MenuItem("Create Spot Light"))CreateLight(LightType::Spot);
            if(ImGui::MenuItem("Create Empty Object")){Remember();GameObject o;o.name="Empty Object";o.mesh.clear();selected=scene.Add(o);}
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu("Help")) {
            ImGui::MenuItem("Zeal Engine 3D Editor", nullptr, false, false);
            ImGui::Separator();
            ImGui::MenuItem("WASD + Right Mouse: Navigate", nullptr, false, false);
            ImGui::MenuItem("W / E / R: Gizmo Modes", nullptr, false, false);
            ImGui::MenuItem("F: Frame Selection", nullptr, false, false);
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }
    ImGui::EndDisabled();

    // Sleek single-row toolbar
    const float toolbarHeight = 42.0f;
    ImGui::BeginChild("Toolbar",{0,toolbarHeight},ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar);
    ImGui::BeginDisabled(IsLoading());

    // Left side actions
    ImGui::SetCursorPos({12,7});
    ImGui::BeginDisabled(playing);
    if(RebelUI::Button("Save",{56,28}))SaveScene();
    ImGui::SameLine();if(RebelUI::Button("+ Cube",{64,28})){Remember();AddMesh("builtin:cube",{0,0,0});}
    ImGui::SameLine();if(RebelUI::Button("Flashlight [F]",{98,28},RebelUI::Kind::Utility))ToggleFlashlight();
    ImGui::SameLine();if(RebelUI::Button("Characters",{84,28},RebelUI::Kind::Utility))ImGui::OpenPopup("FPS Characters");
    if(ImGui::BeginPopup("FPS Characters")){
        ImGui::BeginDisabled(playing);ImGui::Combo("Team",&characterTeam,"T\0CT\0");ImGui::EndDisabled();
        ImGui::Checkbox("Third Person [V]",&thirdPerson);ImGui::Checkbox("Preview Character",&characterDemo);
        ImGui::Combo("Preview Animation",&previewClip,"Patrol\0Idle\0Walk\0Run\0Left\0Right\0Back\0Crouch\0Jump\0Death\0");
        ImGui::TextDisabled("Jump and crouch use their starting poses.");ImGui::EndPopup();
    }
    ImGui::SameLine();ImGui::TextDisabled("|");ImGui::SameLine();
    ImGui::TextColored(dirty?Alert:ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled),"%s%s",sceneName,dirty?" *":"");
    ImGui::EndDisabled();

    // Centered Play / Pause controls
    const float transportWidth = 145.0f;
    const float centerX = std::max(480.0f, (ImGui::GetWindowWidth() - transportWidth) * 0.5f);
    ImGui::SetCursorPos({centerX, 6});

    ImGui::BeginDisabled(scriptBuild.valid());
    const bool playPressed=RebelUI::Button(scriptBuild.valid()?"Compiling...":playing?"Stop":"Play",
        {scriptBuild.valid()?105.f:66.f,30},RebelUI::Kind::Primary);
    ImGui::EndDisabled();
    if(playPressed){if(playing)StopPlay();else StartPlay();}
    ImGui::SameLine();
    ImGui::BeginDisabled(!playing);
    if(RebelUI::Button(paused?"Resume":"Pause",{66,30},RebelUI::Kind::Toggle,paused)){paused=!paused;if(paused)ReleasePlayerInput();}
    ImGui::EndDisabled();

    ImGui::EndDisabled();
    ImGui::EndChild();

    const float statusBarHeight = 24.0f;
    const auto dock=ImGui::GetID("EditorDock");
    if(!ImGui::DockBuilderGetNode(dock)||resetLayout) {
        resetLayout=false;ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock,ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock,{ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - statusBarHeight});
        ImGuiID center=dock,left=0,right=0,bottom=0,console=0;
        ImGui::DockBuilderSplitNode(center,ImGuiDir_Left,.18f,&left,&center);
        ImGui::DockBuilderSplitNode(center,ImGuiDir_Right,.27f,&right,&center);
        ImGui::DockBuilderSplitNode(center,ImGuiDir_Down,.27f,&bottom,&center);
        ImGui::DockBuilderSplitNode(bottom,ImGuiDir_Right,.35f,&console,&bottom);
        ImGui::DockBuilderDockWindow("Hierarchy",left);ImGui::DockBuilderDockWindow("Inspector",right);
        ImGui::DockBuilderDockWindow("Scene",center);ImGui::DockBuilderDockWindow("Assets",bottom);
        ImGui::DockBuilderDockWindow("Console",console);ImGui::DockBuilderFinish(dock);
    }
    ImGui::DockSpace(dock,{0,-statusBarHeight});

    // Sleek Status Bar at the bottom
    ImGui::SetCursorPos({0, ImGui::GetWindowHeight() - statusBarHeight});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.050f, 0.053f, 0.062f, 1.0f});
    ImGui::BeginChild("StatusBar", {0, statusBarHeight}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos({12, 4});
    const float fps = ImGui::GetIO().Framerate;
    const float ms = fps > 0.0f ? 1000.0f / fps : 0.0f;
    const auto* selObj = (playing ? playScene : scene).Find(selected);
    ImGui::TextColored(HaloCyan, "FPS: %.1f", fps);
    ImGui::SameLine();
    ImGui::TextDisabled("(%.1f ms)  |  %zu Objects  |  Selected: %s  |  Ready",
        ms, (playing ? playScene : scene).objects.size(),
        selObj ? selObj->name.c_str() : "None");
    ImGui::EndChild();
    ImGui::PopStyleColor();

    SceneChangeDialog();ImGui::End();
}
void Editor::Hierarchy() {
    ImGui::Begin("Hierarchy");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##HierarchyFilter", "Search objects...", hierarchyFilter, sizeof(hierarchyFilter));
    if(RebelUI::Button("+ Create",{ImGui::GetContentRegionAvail().x,26}))ImGui::OpenPopup("CrearObjeto");
    if(ImGui::BeginPopup("CrearObjeto")) {
        if(ImGui::MenuItem("Cube")){Remember();AddMesh("builtin:cube",{0,0,0});}
        if(ImGui::MenuItem("Player FPS"))CreatePlayer();
        if(ImGui::MenuItem("Directional Light"))CreateLight(LightType::Directional);
        if(ImGui::MenuItem("Point Light"))CreateLight(LightType::Point);
        if(ImGui::MenuItem("Spot Light"))CreateLight(LightType::Spot);
        if(ImGui::MenuItem("Empty Object")){Remember();GameObject o;o.name="Empty Object";o.mesh.clear();selected=scene.Add(o);}
        ImGui::EndPopup();
    }
    ImGui::Spacing();
    ImGui::BeginChild("ObjectList",{0,-ImGui::GetFrameHeightWithSpacing()});
    uint32_t duplicate=0,remove=0,reparent=0,newParent=0;
    std::function<void(uint32_t)> draw=[&](uint32_t parent) {
        for(auto& object:scene.objects){
            const bool searching = hierarchyFilter[0] != 0;
            if (searching ? !Contains(object.name, hierarchyFilter) : object.parent != parent) continue;
            const bool children = !searching && std::any_of(scene.objects.begin(), scene.objects.end(),
                [&](const GameObject& child) { return child.parent == object.id; });
            const char* icon=object.camera?"[Cam] ":object.light?"[Light] ":object.mesh.empty()?"[Empty] ":"[Cube] ";
            const std::string label=std::string(icon)+object.name;
            ImGuiTreeNodeFlags flags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_SpanAvailWidth|ImGuiTreeNodeFlags_DefaultOpen;
            if(selected==object.id)flags|=ImGuiTreeNodeFlags_Selected;
            if(!children)flags|=ImGuiTreeNodeFlags_Leaf|ImGuiTreeNodeFlags_NoTreePushOnOpen;
            ImGui::PushID(static_cast<int>(object.id));

            // Visibility toggle (eye icon / indicator)
            const bool isVisible = object.visible;
            if (ImGui::SmallButton(isVisible ? "V" : "-")) {
                Remember();
                object.visible = !isVisible;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(isVisible ? "Hide object" : "Show object");
            ImGui::SameLine();

            const bool open=ImGui::TreeNodeEx("node",flags,"%s",label.c_str());
            if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))ImGui::SetTooltip("%s\nDouble-click to frame. Drag to reparent.",object.name.c_str());
            if(ImGui::IsItemClicked()&&!ImGui::IsItemToggledOpen()){selected=object.id;if(ImGui::IsMouseDoubleClicked(0))FocusSelection();}
            if(ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("ENGINE_OBJECT",&object.id,sizeof(object.id));
                ImGui::TextUnformatted(object.name.c_str());ImGui::EndDragDropSource();
            }
            if(ImGui::BeginDragDropTarget()) {
                if(const auto* payload=ImGui::AcceptDragDropPayload("ENGINE_OBJECT")) {
                    reparent=*static_cast<const uint32_t*>(payload->Data);newParent=object.id;
                }
                ImGui::EndDragDropTarget();
            }
            if(ImGui::BeginPopupContextItem()) {
                selected=object.id;
                if(ImGui::MenuItem("Frame Selection"))FocusSelection();
                if(ImGui::MenuItem("Duplicate"))duplicate=object.id;
                if(ImGui::MenuItem("Delete Object and Children"))remove=object.id;
                if(object.parent&&ImGui::MenuItem("Move to Root")){reparent=object.id;newParent=0;}
                ImGui::EndPopup();
            }
            if(children&&open){draw(object.id);ImGui::TreePop();}
            ImGui::PopID();
        }
    };
    draw(0);ImGui::EndChild();
    if(duplicate){selected=duplicate;DuplicateSelection();}
    if(remove){selected=remove;DeleteSelection();}
    if(reparent) {
        Scene candidate=scene;
        if(candidate.SetParent(reparent,newParent)){Remember();scene=std::move(candidate);}
        else Log("Cannot keep the world transform under this parent.");
    }
    ImGui::Separator();ImGui::TextDisabled("Double-click to frame");ImGui::End();
}
void Editor::Inspector() {
    ImGui::Begin("Inspector");
    SceneSettings();
    auto* object=(playing?playScene:scene).Find(selected);
    if(!object){ImGui::TextDisabled("Select an object in the Scene view or Hierarchy.");ImGui::End();return;}
    ImGui::Separator();

    char name[128];strncpy_s(name,object->name.c_str(),_TRUNCATE);
    ImGui::SetNextItemWidth(-1);
    const bool renamed=ImGui::InputText("##ObjectName",name,sizeof(name));
    if(ImGui::IsItemActivated())Remember();
    if(renamed)object->name=name;

    bool visible=object->visible;
    if(ImGui::Checkbox("Visible",&visible)){Remember();object->visible=visible;}
    ImGui::SameLine();
    ImGui::TextDisabled(object->parent?"(Child object)":"(Root object)");
    ImGui::Spacing();

    // Transform Component Card
    if(ImGui::CollapsingHeader(object->parent?"Local Transform":"Transform",ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Spacing();
        if(DrawVec3Control("Position",object->transform.position,0.0f,0.05f)) {
            Remember();SetLocalPosition(object->transform,object->transform.position);
        }
        if(DrawVec3Control("Rotation",object->transform.rotation,0.0f,0.5f)) {
            Remember();SetLocalRotation(object->transform,object->transform.rotation);
        }
        if(DrawVec3Control("Scale",object->transform.scale,1.0f,0.05f,MinimumScale,10000.f,"%.4f")) {
            Remember();SetLocalScale(object->transform,glm::max(object->transform.scale,glm::vec3(MinimumScale)));
        }
        ImGui::Spacing();
        if(RebelUI::Button("Reset Transform",{ImGui::GetContentRegionAvail().x,24})) {
            Remember();object->transform=Transform{};
        }
        ImGui::Spacing();
    }

    if(object->light)LightInspector(*object);
    if(object->camera)CameraInspector(*object);
    if(object->collider)ColliderInspector(*object);
    if(object->player)PlayerInspector(*object);
    if(object->character&&ImGui::CollapsingHeader("Animated Character",ImGuiTreeNodeFlags_DefaultOpen)){
        ImGui::TextWrapped("%s",object->character->asset.c_str());
        ImGui::Text("Clip: %s",object->character->clip.c_str());
        ImGui::TextDisabled("Animations run in Play mode. Press V to switch cameras.");
    }

    // Mesh Renderer Component Card
    if(!object->mesh.empty()&&ImGui::CollapsingHeader("Mesh Renderer",ImGuiTreeNodeFlags_DefaultOpen)) {
        bool meshVisible=object->meshVisible;
        if(ImGui::Checkbox("Render Mesh",&meshVisible)){Remember();object->meshVisible=meshVisible;}
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Hide the mesh while keeping its collider active.");
        ImGui::SameLine();
        bool doubleSided=object->doubleSided;
        if(ImGui::Checkbox("Double-Sided",&doubleSided)){Remember();object->doubleSided=doubleSided;}

        float cutoff=object->alphaCutoff;
        ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Alpha Cutoff").x - ImGui::GetStyle().ItemInnerSpacing.x);
        const bool cutoffChanged=ImGui::SliderFloat("Alpha Cutoff",&cutoff,0.f,1.f,"%.2f");
        if(ImGui::IsItemActivated())Remember();
        if(cutoffChanged)object->alphaCutoff=cutoff;

        glm::vec4 color=object->color;
        const bool changed=ImGui::ColorEdit3("Color",glm::value_ptr(color),ImGuiColorEditFlags_NoInputs);
        if(ImGui::IsItemActivated())Remember();
        if(changed)object->color=color;

        float emission=object->emission;
        ImGui::TextDisabled("Emission");
        ImGui::SetNextItemWidth(-1);
        const bool emissionChanged=ImGui::DragFloat("##Emision",&emission,.05f,0.f,100.f,"%.2f");
        if(ImGui::IsItemActivated())Remember();
        if(emissionChanged&&std::isfinite(emission))object->emission=std::clamp(emission,0.f,100.f);

        ImGui::TextDisabled("Mesh");ImGui::TextWrapped("%s",object->mesh.c_str());
        if(object->mesh!="builtin:cube") {
            try {
                int normals=assets.GetNormalsMode(object->mesh)==NormalsMode::Smooth?1:0;
                ImGui::TextDisabled("Mesh Normals");ImGui::SetNextItemWidth(-1);
                if(ImGui::Combo("##Normales",&normals,"Use OBJ normals\0Recalculate smooth normals\0")) {
                    assets.SetNormalsMode(object->mesh,normals==1?NormalsMode::Smooth:NormalsMode::Preserve);
                    Log("Updated normals for all instances of "+std::filesystem::path(object->mesh).stem().string()+".");
                }
            }catch(const std::exception& e){ImGui::TextWrapped("%s",e.what());}
        }
        ImGui::TextDisabled("Texture");ImGui::TextWrapped("%s",object->texture.empty()?"Solid Color":object->texture.c_str());
        if(!object->texture.empty()) {
            if(RebelUI::Button("Remove Texture",{0,24},RebelUI::Kind::Destructive)){Remember();object->texture.clear();}
        }
    }

    if(ImGui::CollapsingHeader("Prefab")) {
        ImGui::SetNextItemWidth(-1);ImGui::InputText("##PrefabNombre",prefabName,sizeof(prefabName));
        if(RebelUI::Button("Save Prefab",{ImGui::GetContentRegionAvail().x,24}))SavePrefab();
        ImGui::TextDisabled("Drag the prefab from Assets to create an independent copy.");
    }

    // Scripts
    for(size_t index=0;index<object->scripts.size();++index) {
        ImGui::PushID(static_cast<int>(index));
        if(ImGui::CollapsingHeader(object->scripts[index].c_str(),ImGuiTreeNodeFlags_DefaultOpen)) {
            if(ImGui::SmallButton("Open Script")) {
                const auto& entries=assets.Entries();
                const auto item=std::find_if(entries.begin(),entries.end(),[&](const AssetEntry& e){
                    return e.kind==AssetKind::Script&&e.label==object->scripts[index];
                });
                if(item!=entries.end())OpenScript(item->key);
                else Log("Source file not found for "+object->scripts[index]+" in Scripts.");
            }
            ImGui::SameLine();
            const bool remove=ImGui::SmallButton("Remove Script");
            if (!playing) {
                const std::string& scriptName = object->scripts[index];
                const auto& types = liveScripts.Types();
                const auto type = types.find(scriptName);

                if (type != types.end()) {
                    auto preview = type->second(ScriptTransform(scene, object->id));
                    InspectorFields inspector(*this, *object, scriptName);
                    preview->SerializeFields(inspector);
                }
            }
            if (remove) {
                Remember();
                const std::string& scriptName = object->scripts[index];
                object->scriptObjects.erase(scriptName);
                object->scriptFloats.erase(scriptName);
                object->scripts.erase(object->scripts.begin() + index);
                ImGui::PopID();
                break;
            }
        }
        ImGui::PopID();
    }

    // Prominent + Add Component Button at bottom!
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if(RebelUI::Button("+ Add Component",{ImGui::GetContentRegionAvail().x,30},RebelUI::Kind::Secondary)) {
        ImGui::OpenPopup("AddComponent");
    }

    // Duplicate & Delete buttons at bottom
    ImGui::Spacing();
    const float halfW=(ImGui::GetContentRegionAvail().x-ImGui::GetStyle().ItemSpacing.x)*0.5f;
    if(RebelUI::Button("Duplicate",{halfW,26}))DuplicateSelection();
    ImGui::SameLine();
    if(RebelUI::Button("Delete",{halfW,26},RebelUI::Kind::Destructive))DeleteSelection();

    bool createScript=false;
    if(ImGui::BeginPopup("AddComponent")) {
        for (const AssetEntry& entry : assets.Entries()) 
        {
            if (entry.kind != AssetKind::Script) continue;
            const std::string& scriptName = entry.label;
            const bool alreadyAssigned = std::find(object->scripts.begin(), object->scripts.end(), scriptName) != object->scripts.end();
            if (alreadyAssigned) continue;
            if (ImGui::MenuItem(scriptName.c_str())) 
            {
                Remember();
                object->scripts.push_back(scriptName);
            }
        }

        if (ImGui::MenuItem("New C++ Script...")) {
            createScript = true;
        }
        if(!object->light&&ImGui::MenuItem("Light")){Remember();object->light=LightComponent{};scene.lighting.mode=LightingMode::AA4;}
        if(!object->collider&&ImGui::MenuItem("Collider")){Remember();object->collider=ColliderComponent{};object->collider->type=object->mesh=="builtin:cube"||object->mesh.empty()?ColliderType::Box:ColliderType::Mesh;}
        if(object->camera&&!object->player&&ImGui::MenuItem("Player FPS")){Remember();object->player=PlayerComponent{};object->camera->fov=74;}
        if(!object->camera&&ImGui::MenuItem("Camera")){Remember();object->camera=CameraComponent{};object->camera->main=false;}
        if(object->mesh.empty()&&ImGui::MenuItem("Mesh Renderer (Cube)")){Remember();object->mesh="builtin:cube";}
        ImGui::EndPopup();
    }
    if(createScript){newScriptName[0]=0;ImGui::OpenPopup("New C++ Script");}
    if(ImGui::BeginPopupModal("New C++ Script",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("Name",newScriptName,sizeof(newScriptName));
        ImGui::TextUnformatted("Save your script. Play compiles your changes.");
        if(ImGui::Button("Create, Attach and Open")) {
            try {
                CreateScriptSource(assets.Root(),newScriptName);
                Remember();object->scripts.emplace_back(newScriptName);
                Log(std::string("Created script at Scripts/Script_")+newScriptName+".cpp");
                ImGui::CloseCurrentPopup();
                assets.Scan();
                OpenScript(std::string("Scripts/Script_")+newScriptName+".cpp");
            }catch(const std::exception& e){Log(e.what());}
        }
        ImGui::SameLine();if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::End();
}
void Editor::Assets() {
    ImGui::Begin("Assets");
    const char* tabs[]={"Models","Textures","Prefabs","Scenes","Scripts"};
    const float tabsWidth = 4 * 72.f + 76.f + 4 * ImGui::GetStyle().ItemSpacing.x;
    if (ImGui::GetContentRegionAvail().x < tabsWidth) {
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo("##AssetType", &assetTab, tabs, IM_ARRAYSIZE(tabs));
    } else {
        for (int i = 0; i < IM_ARRAYSIZE(tabs); ++i) {
            if (i > 0) ImGui::SameLine();
            if (ToolChoice(tabs[i], assetTab == i, i == 1 ? 76.f : 72.f)) assetTab = i;
        }
    }
    ImGui::SetNextItemWidth(std::max(100.f,ImGui::GetContentRegionAvail().x-92));
    ImGui::InputTextWithHint("##Buscar","Search assets...",filter,sizeof(filter));
    ImGui::SameLine();if(RebelUI::Button("Refresh",{84,0}))assets.Scan();
    ImGui::BeginDisabled(playing&&assetTab!=4);
    if(assetTab==3) {
        ImGui::SetNextItemWidth(std::max(100.f,ImGui::GetContentRegionAvail().x-84));ImGui::InputText("##EscenaNombre",sceneName,sizeof(sceneName));
        ImGui::SameLine();if(RebelUI::Button("Save"))SaveScene();
    }
    ImGui::Separator();

    const auto entries=assets.Entries();
    const float cardWidth = 84.0f;
    const float cardHeight = 88.0f;
    const float availWidth = ImGui::GetContentRegionAvail().x;
    const int cols = std::max(1, static_cast<int>(availWidth / (cardWidth + 10.0f)));

    if(ImGui::BeginTable("AssetCardGrid", cols, ImGuiTableFlags_ScrollY, ImGui::GetContentRegionAvail())) {
        for(const auto& e : entries) {
            if(static_cast<int>(e.kind) != assetTab || !Contains(e.label, filter)) continue;
            ImGui::TableNextColumn();
            ImGui::PushID(e.key.c_str());

            const ImVec2 p = ImGui::GetCursorScreenPos();
            const bool hovered = ImGui::IsMouseHoveringRect(p, {p.x + cardWidth, p.y + cardHeight});
            auto* draw = ImGui::GetWindowDrawList();

            // Modern card body
            const ImU32 cardBg = hovered ? IM_COL32(36, 40, 50, 255) : IM_COL32(23, 25, 31, 255);
            const ImU32 cardBorder = hovered ? IM_COL32(209, 26, 48, 220) : IM_COL32(40, 44, 54, 255);
            draw->AddRectFilled(p, {p.x + cardWidth, p.y + cardHeight}, cardBg, 4.0f);
            draw->AddRect(p, {p.x + cardWidth, p.y + cardHeight}, cardBorder, 4.0f, 0, 1.0f);

            // Preview thumbnail container
            const ImVec2 prevMin{p.x + 6.0f, p.y + 6.0f};
            const ImVec2 prevMax{p.x + cardWidth - 6.0f, p.y + 52.0f};
            draw->AddRectFilled(prevMin, prevMax, IM_COL32(15, 17, 21, 255), 3.0f);

            const float cx = (prevMin.x + prevMax.x) * 0.5f;
            const float cy = (prevMin.y + prevMax.y) * 0.5f;

            if (e.kind == AssetKind::Mesh) {
                draw->AddRectFilled({cx - 12.0f, cy - 12.0f}, {cx + 12.0f, cy + 12.0f}, IM_COL32(235, 120, 40, 220), 2.0f);
                draw->AddRect({cx - 12.0f, cy - 12.0f}, {cx + 12.0f, cy + 12.0f}, IM_COL32(255, 180, 80, 255), 2.0f, 0, 1.2f);
            } else if (e.kind == AssetKind::Texture) {
                draw->AddCircleFilled({cx, cy}, 13.0f, IM_COL32(75, 135, 215, 220));
                draw->AddCircle({cx, cy}, 13.0f, IM_COL32(135, 195, 255, 255), 0, 1.2f);
            } else if (e.kind == AssetKind::Script) {
                draw->AddText({cx - 11.0f, cy - 7.0f}, IM_COL32(100, 220, 245, 255), "C++");
            } else if (e.kind == AssetKind::Prefab) {
                draw->AddRectFilled({cx - 11.0f, cy - 11.0f}, {cx + 11.0f, cy + 11.0f}, IM_COL32(45, 175, 135, 220), 2.0f);
            } else { // Scene
                draw->AddCircleFilled({cx, cy}, 12.0f, IM_COL32(190, 55, 85, 220));
            }

            // Asset name truncated
            std::string shortName = e.label;
            if (shortName.size() > 10) shortName = shortName.substr(0, 9) + "..";
            draw->AddText({p.x + 5.0f, p.y + 58.0f}, IM_COL32(225, 230, 235, 255), shortName.c_str());

            ImGui::InvisibleButton("##CardItem", {cardWidth, cardHeight});
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nDouble-click to open/add. Drag into scene.", e.key.c_str());

            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                if (e.kind == AssetKind::Script) OpenScript(e.key);
                else if (e.kind == AssetKind::Scene) OpenScene(assets.Path(e.key));
                else if (e.kind == AssetKind::Mesh) { Remember(); AddMesh(e.key, {0, 0, 0}); }
                else if (e.kind == AssetKind::Prefab) AddPrefab(e.key, {0, 0, 0});
                else if (e.kind == AssetKind::Texture && scene.Find(selected)) {
                    Remember(); scene.Find(selected)->texture = e.key;
                }
            }

            if (ImGui::BeginDragDropSource()) {
                const char* payload = e.kind == AssetKind::Mesh ? "ENGINE_MESH" :
                                      e.kind == AssetKind::Texture ? "ENGINE_TEXTURE" :
                                      e.kind == AssetKind::Prefab ? "ENGINE_PREFAB" : "ENGINE_SCENE";
                ImGui::SetDragDropPayload(payload, e.key.c_str(), e.key.size() + 1);
                ImGui::TextUnformatted(e.label.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::End();
}
void Editor::Console() {
    ImGui::Begin("Console");
    ImGui::TextDisabled("Log (%zu msgs, %zu warnings)", messages.size(), assets.messages.size());
    ImGui::SameLine();
    if(RebelUI::SmallButton("Clear")){messages.clear();assets.messages.clear();}
    ImGui::Separator();
    for(const auto& text:messages) {
        ImGui::TextColored(HaloCyan, "[INFO]"); ImGui::SameLine();
        ImGui::TextWrapped("%s",text.c_str());
    }
    for(const auto& text:assets.messages) {
        ImGui::TextColored(Alert, "[WARN]"); ImGui::SameLine();
        ImGui::TextColored(Alert,"%s",text.c_str());
    }
    ImGui::End();
}
glm::vec3 Editor::PlacementPoint(const ImVec2& mouse) const {
    const float x=(mouse.x-sceneOrigin.x)/std::max(sceneSize.x,1.f)*2.f-1.f;
    const float y=1.f-(mouse.y-sceneOrigin.y)/std::max(sceneSize.y,1.f)*2.f;
    const int px=static_cast<int>((mouse.x-sceneOrigin.x)/std::max(sceneSize.x,1.f)*renderer.Width());
    const int py=renderer.Height()-1-static_cast<int>((mouse.y-sceneOrigin.y)/std::max(sceneSize.y,1.f)*renderer.Height());
    if(const auto point=renderer.SurfacePoint(px,py,camera))return *point;
    const auto inverse=glm::inverse(camera.Projection(sceneSize.x/std::max(sceneSize.y,1.f))*camera.View());
    auto nearPoint=inverse*glm::vec4(x,y,-1,1);nearPoint/=nearPoint.w;
    auto farPoint=inverse*glm::vec4(x,y,1,1);farPoint/=farPoint.w;
    const auto direction=glm::normalize(glm::vec3(farPoint-nearPoint));
    if(std::abs(direction.y)>.0001f) {
        const float t=-nearPoint.y/direction.y;
        if(t>0&&t<500.f)return glm::vec3(nearPoint)+direction*t;
    }
    return camera.position+camera.Forward()*5.f;
}
void Editor::Viewport(float dt) {
    // A scene accepted by the assets panel is prepared on the next frame.
    if(IsLoading())return;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::Begin("Scene");ImGui::PopStyleVar();
    ImGui::BeginChild("SceneControls",{0,32},ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos({10,5});
    if(playing&&playerController)ImGui::TextDisabled("Click to play  |  WASD: move  |  Space: jump  |  Ctrl: crouch  |  B: buy  |  Esc: release");
    else ImGui::TextDisabled("Right mouse + WASD: navigate  |  Q/E: up/down  |  F: frame selection");
    ImGui::EndChild();
    sceneOrigin=ImGui::GetCursorScreenPos();sceneSize=ImGui::GetContentRegionAvail();
    if (sceneSize.x < 1 || sceneSize.y < 1) {
        scriptInput.Reset();
        ImGui::End();
        return;
    }
    const bool windowHovered=ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    auto& io=ImGui::GetIO();
    if(playing&&playerController) {
        bool menuKeyHandled=false;
        if(buyMenu&&!paused&&!io.WantTextInput) {
            if(ImGui::IsKeyPressed(ImGuiKey_B,false)&&(playerCaptured||windowHovered||buyMenu->IsOpen())) {
                if(buyMenu->IsOpen()){buyMenu->Close();CapturePlayerInput();}
                else{buyMenu->Open();ReleasePlayerInput();}
                menuKeyHandled=true;
            }else if(buyMenu->IsOpen()&&ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {
                buyMenu->Close();CapturePlayerInput();menuKeyHandled=true;
            }
        }
        if(playerCaptured&&((!menuKeyHandled&&ImGui::IsKeyPressed(ImGuiKey_Escape))||paused||
            nativeWindow&&!glfwGetWindowAttrib(nativeWindow,GLFW_FOCUSED)))ReleasePlayerInput();
        if(!paused&&!playerCaptured&&!IsBuyMenuOpen()&&!menuKeyHandled&&windowHovered&&ImGui::IsMouseClicked(0))CapturePlayerInput();
        playerInput=PlayerInput{};playerInput.yaw=camera.yaw;
        if(playerCaptured&&!paused) {
            if(nativeWindow) {
                double x=0,y=0;glfwGetCursorPos(nativeWindow,&x,&y);
                if(rawMouseReady) {
                    const float sensitivity=playerController->Settings().sensitivity;
                    camera.yaw+=static_cast<float>(x-lastMouseX)*sensitivity;
                    camera.pitch=std::clamp(camera.pitch-static_cast<float>(y-lastMouseY)*sensitivity,-89.f,89.f);
                }
                lastMouseX=x;lastMouseY=y;rawMouseReady=true;
            }
            playerInput.yaw=camera.yaw;
            playerInput.move.x=(ImGui::IsKeyDown(ImGuiKey_D)?1.f:0.f)-(ImGui::IsKeyDown(ImGuiKey_A)?1.f:0.f);
            playerInput.move.y=(ImGui::IsKeyDown(ImGuiKey_W)?1.f:0.f)-(ImGui::IsKeyDown(ImGuiKey_S)?1.f:0.f);
            playerInput.jumpPressed=ImGui::IsKeyPressed(ImGuiKey_Space,false);
            playerInput.crouch=io.KeyCtrl;playerInput.walk=io.KeyShift;
            if(ImGui::IsKeyPressed(ImGuiKey_V,false))thirdPerson=!thirdPerson;
            if(ImGui::IsKeyPressed(ImGuiKey_F))ToggleFlashlight();
            if(ImGui::IsKeyPressed(ImGuiKey_R))playerController->Respawn();
            if(buySession) {
                if(ImGui::IsKeyPressed(ImGuiKey_1,false))buySession->EquipSlot("primary");
                if(ImGui::IsKeyPressed(ImGuiKey_2,false))buySession->EquipSlot("secondary");
                if(ImGui::IsKeyPressed(ImGuiKey_3,false))buySession->EquipSlot("grenade");
            }
        }
    }else {
        if(!ImGui::IsMouseDown(1))navigating=false;
        if(windowHovered&&ImGui::IsMouseClicked(1))navigating=true;
        if(navigating) {
            camera.yaw+=io.MouseDelta.x*.20f;camera.pitch=std::clamp(camera.pitch-io.MouseDelta.y*.20f,-89.f,89.f);
            const auto forward=camera.Forward(),right=glm::normalize(glm::cross(forward,glm::vec3(0,1,0)));
            glm::vec3 movement(0);
            if(ImGui::IsKeyDown(ImGuiKey_W))movement+=forward;if(ImGui::IsKeyDown(ImGuiKey_S))movement-=forward;
            if(ImGui::IsKeyDown(ImGuiKey_D))movement+=right;if(ImGui::IsKeyDown(ImGuiKey_A))movement-=right;
            if(ImGui::IsKeyDown(ImGuiKey_E))movement.y+=1;if(ImGui::IsKeyDown(ImGuiKey_Q))movement.y-=1;
            if(glm::length(movement)>.001f)camera.position+=glm::normalize(movement)*camera.speed*(io.KeyShift?3.f:1.f)*dt;
        }
        if(windowHovered&&!navigating&&ImGui::IsMouseDragging(2)) {
            const auto right=glm::normalize(glm::cross(camera.Forward(),glm::vec3(0,1,0)));
            camera.position-=right*io.MouseDelta.x*.015f;camera.position+=glm::vec3(0,1,0)*io.MouseDelta.y*.015f;
        }
        if(windowHovered&&io.MouseWheel!=0&&!ImGui::IsAnyItemActive())
            camera.position+=camera.Forward()*io.MouseWheel*std::max(1.f,camera.speed*.3f);
        if(playing&&windowHovered&&!io.WantTextInput&&ImGui::IsKeyPressed(ImGuiKey_F))ToggleFlashlight();
    }
    const bool viewportFocused = playerCaptured || ImGui::IsWindowFocused();
    const bool gameReceivesInput = playing && !paused && !pendingPlayer.valid() &&
        viewportFocused && !io.AppFocusLost && !io.WantTextInput && !navigating && !IsBuyMenuOpen() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (gameReceivesInput) {
        const ImVec2 sceneEnd(sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y);
        const bool mouseInScene = windowHovered && ImGui::IsMouseHoveringRect(sceneOrigin, sceneEnd);
        scriptInput.Advance(ReadViewportInput(playerCaptured || mouseInScene));
    } else {
        scriptInput.Reset();
    }

    TickPlay(dt);
    const auto& visibleScene=RenderScene();
    const auto renderSize=IsBuyMenuOpen()?ImGui::GetMainViewport()->WorkSize:sceneSize;
    renderer.Resize(static_cast<int>(renderSize.x),static_cast<int>(renderSize.y));
    auto renderCamera=camera;
    if(playing&&playerController&&thirdPerson){
        const auto offset=-camera.Forward()*3.5f+glm::vec3(0,.4f,0);renderCamera.position=camera.position+offset;
        if(auto wall=playerController->TraceStatic(camera.position,renderCamera.position))renderCamera.position=*wall-glm::normalize(offset)*.2f;
    }
    renderer.Draw(visibleScene,assets,renderCamera,playing?0:selected,playing?false:scene.view.showGrid);
    ImGui::Image(static_cast<ImTextureID>(renderer.ColorTexture()),sceneSize,{0,1},{1,0});

    // Floating Viewport HUD Toolbar (Move [W], Rotate [E], Scale [R], Local/World, Snap)
    if (!playing) {
        const float hudWidth = 425.0f;
        const float hudHeight = 32.0f;
        const ImVec2 hudPos{sceneOrigin.x + (sceneSize.x - hudWidth) * 0.5f, sceneOrigin.y + 8.0f};
        ImGui::SetCursorScreenPos(hudPos);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.070f, 0.075f, 0.090f, 0.88f});
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4{0.22f, 0.24f, 0.30f, 0.90f});
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{5.0f, 3.0f});

        if (ImGui::BeginChild("##ViewportHUD", {hudWidth, hudHeight}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar)) {
            ImGui::SetCursorPosY(2);
            if (ToolChoice("Move [W]", operation == ImGuizmo::TRANSLATE, 74)) operation = ImGuizmo::TRANSLATE;
            ImGui::SameLine();
            if (ToolChoice("Rotate [E]", operation == ImGuizmo::ROTATE, 76)) operation = ImGuizmo::ROTATE;
            ImGui::SameLine();
            if (ToolChoice("Scale [R]", operation == ImGuizmo::SCALE, 72)) operation = ImGuizmo::SCALE;
            ImGui::SameLine();
            ImGui::TextDisabled("|");
            ImGui::SameLine();
            ImGui::Checkbox("Local", &local);
            ImGui::SameLine();
            ImGui::Checkbox("Snap", &snap);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(44);
            ImGui::DragFloat("##HUD_Snap", &snapValue, 0.1f, 0.1f, 100.f, "%.1f");
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
    }
    if(playing&&playerController) {
        auto* draw=ImGui::GetWindowDrawList();
        const ImVec2 center(sceneOrigin.x+sceneSize.x*.5f,sceneOrigin.y+sceneSize.y*.5f);
        draw->AddLine({center.x-5,center.y},{center.x+5,center.y},IM_COL32(240,245,240,220));
        draw->AddLine({center.x,center.y-5},{center.x,center.y+5},IM_COL32(240,245,240,220));
        const std::string status=std::string(playerCaptured?"FPS":"Click to control")+"  |  "+
            (playerController->Grounded()?"Ground":"Airborne")+"  |  "+(playerController->Crouched()?"Crouched":"Standing");
        draw->AddText({sceneOrigin.x+12,sceneOrigin.y+12},IM_COL32(245,245,235,255),status.c_str());
        if(buyMenu)buyMenu->DrawHUD(*draw,sceneOrigin,sceneSize);
    }
    const bool hovered=ImGui::IsItemHovered();
    if(!playing&&ImGui::BeginDragDropTarget()) {
        if(const auto* p=ImGui::AcceptDragDropPayload("ENGINE_MESH")){Remember();AddMesh(static_cast<const char*>(p->Data),PlacementPoint(io.MousePos));}
        if(const auto* p=ImGui::AcceptDragDropPayload("ENGINE_PREFAB"))AddPrefab(static_cast<const char*>(p->Data),PlacementPoint(io.MousePos));
        if(const auto* p=ImGui::AcceptDragDropPayload("ENGINE_TEXTURE")) {
            if(auto* object=scene.Find(selected)){Remember();object->texture=static_cast<const char*>(p->Data);}
        }
        if(const auto* p=ImGui::AcceptDragDropPayload("ENGINE_SCENE"))OpenScene(assets.Path(static_cast<const char*>(p->Data)));
        ImGui::EndDragDropTarget();
    }
    auto* object=scene.Find(selected);
    if(object&&!navigating&&!playing) {
        const auto view=camera.View(),projection=camera.Projection(sceneSize.x/sceneSize.y);
        auto matrix=scene.WorldMatrix(object->id);
        ImGuizmo::SetOrthographic(false);ImGuizmo::SetDrawlist();ImGuizmo::SetRect(sceneOrigin.x,sceneOrigin.y,sceneSize.x,sceneSize.y);
        const float amount=operation==ImGuizmo::ROTATE?15.f:snapValue;
        const float steps[]={amount,amount,amount};
        const bool changed=ImGuizmo::Manipulate(glm::value_ptr(view),glm::value_ptr(projection),operation,
            local?ImGuizmo::LOCAL:ImGuizmo::WORLD,glm::value_ptr(matrix),nullptr,snap?steps:nullptr);
        const bool usingGizmo=ImGuizmo::IsUsing();
        if(usingGizmo&&!gizmoWasUsing)Remember();
        if(changed) {
            if(!scene.SetWorldMatrix(object->id,matrix))Log("Cannot apply this transform under the current parent.");
        }
        gizmoWasUsing=usingGizmo;
    }else gizmoWasUsing=false;
    uint32_t helperHit=0;
    if(!playing&&scene.view.showHelpers) {
        const auto vp=camera.Projection(sceneSize.x/sceneSize.y)*camera.View();
        auto* draw=ImGui::GetWindowDrawList();
        draw->PushClipRect(sceneOrigin,{sceneOrigin.x+sceneSize.x,sceneOrigin.y+sceneSize.y},true);
        for(const auto& helper:scene.objects) {
            if((!helper.light&&!helper.camera)||!scene.IsVisible(helper.id))continue;
            const auto clip=vp*scene.WorldMatrix(helper.id)*glm::vec4(0,0,0,1);
            if(clip.w<=0)continue;
            const auto ndc=glm::vec3(clip)/clip.w;
            if(std::abs(ndc.x)>1||std::abs(ndc.y)>1||ndc.z<-1||ndc.z>1)continue;
            const ImVec2 point(sceneOrigin.x+(ndc.x+1)*.5f*sceneSize.x,sceneOrigin.y+(1-ndc.y)*.5f*sceneSize.y);
            const bool light=helper.light.has_value();
            const ImU32 color=light?IM_COL32(255,209,99,255):IM_COL32(107,193,241,255);
            draw->AddCircleFilled(point,10,IM_COL32(20,26,33,220));draw->AddCircle(point,10,color);
            draw->AddText({point.x-4,point.y-10},color,light?"L":"C");
            const float dx=io.MousePos.x-point.x,dy=io.MousePos.y-point.y;
            if(hovered&&dx*dx+dy*dy<144.f)helperHit=helper.id;
        }
        draw->PopClipRect();
    }
    if(!playing&&showColliders)DrawCollisionHelpers();
    if(!playing&&hovered&&ImGui::IsMouseClicked(0)&&!ImGuizmo::IsOver()&&!ImGuizmo::IsUsing()) {
        const int x=static_cast<int>((io.MousePos.x-sceneOrigin.x)/sceneSize.x*renderer.Width());
        const int y=renderer.Height()-1-static_cast<int>((io.MousePos.y-sceneOrigin.y)/sceneSize.y*renderer.Height());
        selected=helperHit?helperHit:renderer.Pick(x,y);
    }
    if(!playing&&hovered&&!io.WantTextInput&&ImGui::IsKeyPressed(ImGuiKey_F))FocusSelection();
    const auto origin=sceneOrigin;
    if(!playing) {
    ImGui::GetWindowDrawList()->AddRectFilled({origin.x+12,origin.y+sceneSize.y-30},
        {origin.x+210,origin.y+sceneSize.y-8},IM_COL32(14,16,21,230),4.0f);
    ImGui::GetWindowDrawList()->AddText({origin.x+20,origin.y+sceneSize.y-27},IM_COL32(165,230,246,255),playing?"PLAY  /  F: flashlight":"Perspective  |  F: frame");
    }
    ImGui::End();
}
void Editor::Shortcuts() {
    const auto& io=ImGui::GetIO();
    if(playing||io.WantTextInput||ImGui::IsAnyItemActive()||navigating||ImGuizmo::IsUsing())return;
    if(io.KeyCtrl) {
        if(ImGui::IsKeyPressed(ImGuiKey_S))SaveScene();
        if(ImGui::IsKeyPressed(ImGuiKey_Z))Undo();
        if(ImGui::IsKeyPressed(ImGuiKey_Y))Redo();
        if(ImGui::IsKeyPressed(ImGuiKey_D))DuplicateSelection();
    }else {
        if(ImGui::IsKeyPressed(ImGuiKey_Delete))DeleteSelection();
        if(ImGui::IsKeyPressed(ImGuiKey_W))operation=ImGuizmo::TRANSLATE;
        if(ImGui::IsKeyPressed(ImGuiKey_E))operation=ImGuizmo::ROTATE;
        if(ImGui::IsKeyPressed(ImGuiKey_R))operation=ImGuizmo::SCALE;
    }
}
void Editor::Frame(float dt) {
    PollScriptBuild();
    PrepareResources();
    ImGuizmo::BeginFrame();Shell();
    if(LoadingFrame())return;
    ImGui::BeginDisabled(playing);Hierarchy();Inspector();ImGui::EndDisabled();Assets();
    Console();Viewport(dt);Shortcuts();
    if(buyMenu) {
        if(buyMenu->IsOpen()) {
            // The classic translucent menu sits over the live game, using the
            // existing scene texture rather than a screenshot or another world.
            const auto* viewport=ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos);ImGui::SetNextWindowSize(viewport->WorkSize);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
            const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoNav|
                ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoFocusOnAppearing;
            ImGui::Begin("##BuyGameBackdrop",nullptr,flags);ImGui::PopStyleVar();
            ImGui::Image(static_cast<ImTextureID>(renderer.ColorTexture()),viewport->WorkSize,{0,1},{1,0});
            ImGui::End();
        }
        const bool wasOpen=buyMenu->IsOpen();buyMenu->Draw();
        if(wasOpen&&!buyMenu->IsOpen()&&!paused&&(!nativeWindow||glfwGetWindowAttrib(nativeWindow,GLFW_FOCUSED)))CapturePlayerInput();
        if(!playing){buyMenu.reset();buySession.reset();}
    }
}


void Editor::SceneSettings() {
    Scene& settings=playing?playScene:scene;
    if(!ImGui::CollapsingHeader("Scene Settings", settings.lighting.mode == LightingMode::AA4 ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None))return;
    int mode=settings.lighting.mode==LightingMode::AA4?2:settings.lighting.mode==LightingMode::Session09?1:0;
    ImGui::SetNextItemWidth(-1);
    if(ImGui::Combo("##Iluminacion",&mode,"Editor lighting\0Session 09 lighting\0AA4 lighting\0")) {
        Remember();settings.lighting.mode=mode==2?LightingMode::AA4:mode==1?LightingMode::Session09:LightingMode::Editor;
    }
    if(settings.lighting.mode==LightingMode::Session09) {
        auto position=settings.lighting.position;ImGui::TextDisabled("Light Position");ImGui::SetNextItemWidth(-1);
        const bool changed=ImGui::DragFloat3("##Luz",glm::value_ptr(position),.05f,0.f,0.f,"%.2f");
        if(ImGui::IsItemActivated())Remember();
        if(changed&&std::isfinite(position.x)&&std::isfinite(position.y)&&std::isfinite(position.z))settings.lighting.position=position;
    }
    if(settings.lighting.mode==LightingMode::AA4) {
        auto color=settings.lighting.ambientColor;
        const bool changed=ImGui::ColorEdit3("Ambient",glm::value_ptr(color),ImGuiColorEditFlags_NoInputs);
        if(ImGui::IsItemActivated())Remember();if(changed)settings.lighting.ambientColor=color;
        float intensity=settings.lighting.ambientIntensity;ImGui::SetNextItemWidth(-1);
        const bool valueChanged=ImGui::DragFloat("##IntensidadAmbiente",&intensity,.01f,0.f,10.f,"Ambient: %.2f");
        if(ImGui::IsItemActivated())Remember();if(valueChanged&&std::isfinite(intensity))settings.lighting.ambientIntensity=std::clamp(intensity,0.f,10.f);
        bool cycle=settings.dayNight.enabled;
        if(ImGui::Checkbox("Day/Night Cycle",&cycle)) {
            Scene candidate=settings;candidate.dayNight.enabled=cycle;
            try{candidate.ValidateHierarchy();candidate.UpdateDayNight(0);Remember();settings=std::move(candidate);}
            catch(const std::exception& e){Log(e.what());}
        }
        if(settings.dayNight.enabled) {
            float angle=settings.dayNight.angle;ImGui::SetNextItemWidth(-1);
            const bool moved=ImGui::SliderFloat("##Hora",&angle,0.f,360.f,"Cycle: %.0f degrees");
            if(ImGui::IsItemActivated())Remember();
            if(moved&&std::isfinite(angle)){settings.dayNight.angle=angle;settings.UpdateDayNight(0);}
            if(RebelUI::Button("Day",{},RebelUI::Kind::Utility)){Remember();settings.dayNight.angle=0;settings.UpdateDayNight(0);}
            ImGui::SameLine();if(RebelUI::Button("Sunset",{},RebelUI::Kind::Utility)){Remember();settings.dayNight.angle=80;settings.UpdateDayNight(0);}
            ImGui::SameLine();if(RebelUI::Button("Night",{},RebelUI::Kind::Utility)){Remember();settings.dayNight.angle=180;settings.UpdateDayNight(0);}
            float duration=settings.dayNight.duration;
            const bool durationChanged=ImGui::DragFloat("Duration",&duration,.5f,.1f,10000.f,"%.1f s");
            if(ImGui::IsItemActivated())Remember();
            if(durationChanged&&std::isfinite(duration))settings.dayNight.duration=std::clamp(duration,.1f,10000.f);
            ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Play animates the cycle. Stop restores the scene.");ImGui::PopStyleColor();
        }
    }
    ImGui::Separator();
}
void Editor::LightInspector(GameObject& object) {
    ImGui::PushID("Light");
    if(ImGui::CollapsingHeader("Light",ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& light=*object.light;
        int type=light.type==LightType::Directional?0:light.type==LightType::Point?1:2;
        if(ImGui::Combo("Type",&type,"Directional\0Point\0Spot\0")) {
            Remember();light.type=type==0?LightType::Directional:type==1?LightType::Point:LightType::Spot;
            if(light.type!=LightType::Directional&&(object.id==scene.dayNight.sun||object.id==scene.dayNight.moon))scene.dayNight.enabled=false;
        }
        bool enabled=light.enabled;if(ImGui::Checkbox("Enabled",&enabled)){Remember();light.enabled=enabled;}
        auto color=light.color;
        const bool changed=ImGui::ColorEdit3("Light Color",glm::value_ptr(color),ImGuiColorEditFlags_NoInputs);
        if(ImGui::IsItemActivated())Remember();if(changed)light.color=color;
        auto field=[&](const char* label,float& destination,float low,float high,float speed) {
            float value=destination;ImGui::SetNextItemWidth(-1);
            const bool edited=ImGui::DragFloat(label,&value,speed,low,high,"%.2f");
            if(ImGui::IsItemActivated())Remember();
            if(edited&&std::isfinite(value))destination=std::clamp(value,low,high);
        };
        ImGui::TextDisabled("Intensity");field("##Intensidad",light.intensity,0,100,.05f);
        if(light.type!=LightType::Directional){ImGui::TextDisabled("Range");field("##Alcance",light.range,.01f,10000,.1f);}
        if(light.type==LightType::Spot) {
            ImGui::TextDisabled("Inner / Outer Cone");
            field("##Interior",light.innerAngle,.1f,std::min(light.outerAngle,89.8f),.1f);
            field("##Exterior",light.outerAngle,light.innerAngle,89.9f,.1f);
            bool follow=light.followCamera;if(ImGui::Checkbox("Follow Active Camera",&follow)){Remember();light.followCamera=follow;}
        }
    }
    ImGui::PopID();
}
void Editor::CameraInspector(GameObject& object) {
    ImGui::PushID("Camera");
    if(ImGui::CollapsingHeader("Camera",ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& component=*object.camera;
        bool enabled=component.enabled;if(ImGui::Checkbox("Enabled",&enabled)){Remember();component.enabled=enabled;}
        bool main=component.main;
        if(ImGui::Checkbox("Main Camera",&main)) {
            Remember();
            if(main)for(auto& other:scene.objects)if(other.camera)other.camera->main=false;
            component.main=main;
        }
        float fov=component.fov;const bool changed=ImGui::SliderFloat("FOV",&fov,10,120,"%.0f degrees");
        if(ImGui::IsItemActivated())Remember();if(changed&&std::isfinite(fov))component.fov=fov;
        float speed=component.moveSpeed;const bool edited=ImGui::DragFloat("Speed",&speed,.1f,.01f,1000.f,"%.2f");
        if(ImGui::IsItemActivated())Remember();if(edited&&std::isfinite(speed))component.moveSpeed=std::clamp(speed,.01f,1000.f);
    }
    ImGui::PopID();
}
void Editor::CapturePlayerInput() {
    if(!playing||!playerController||paused)return;
    auto& io=ImGui::GetIO();restoreKeyboardNav=(io.ConfigFlags&ImGuiConfigFlags_NavEnableKeyboard)!=0;
    io.ConfigFlags|=ImGuiConfigFlags_NoMouse;io.ConfigFlags&=~ImGuiConfigFlags_NavEnableKeyboard;
    playerCaptured=true;rawMouseReady=false;navigating=false;
    if(nativeWindow){
        glfwSetInputMode(nativeWindow,GLFW_CURSOR,GLFW_CURSOR_DISABLED);
        if(glfwRawMouseMotionSupported())glfwSetInputMode(nativeWindow,GLFW_RAW_MOUSE_MOTION,GLFW_TRUE);
    }
}
void Editor::ReleasePlayerInput() {
    if(!playerCaptured)return;
    playerCaptured=false;rawMouseReady=false;playerInput=PlayerInput{};
    auto& io=ImGui::GetIO();io.ConfigFlags&=~ImGuiConfigFlags_NoMouse;
    if(restoreKeyboardNav)io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    if(nativeWindow){
        if(glfwRawMouseMotionSupported())glfwSetInputMode(nativeWindow,GLFW_RAW_MOUSE_MOTION,GLFW_FALSE);
        glfwSetInputMode(nativeWindow,GLFW_CURSOR,GLFW_CURSOR_NORMAL);
    }
}
void Editor::ColliderInspector(GameObject& object) {
    ImGui::PushID("Collider");
    if(ImGui::CollapsingHeader("Collider",ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& c=*object.collider;
        bool enabled=c.enabled;if(ImGui::Checkbox("Collision Enabled",&enabled)){Remember();c.enabled=enabled;}
        int type=c.type==ColliderType::Box?0:1;
        if(ImGui::Combo("Shape",&type,"Box\0Static Mesh\0")){Remember();c.type=type==0?ColliderType::Box:ColliderType::Mesh;}
        if(c.type==ColliderType::Box){
            bool automatic=c.useMeshBounds;
            if(ImGui::Checkbox("Fit to Mesh",&automatic)){Remember();c.useMeshBounds=automatic;}
            auto field=[&](const char* label,glm::vec3& value,bool size){
                auto edited=value;ImGui::TextDisabled("%s",label);ImGui::SetNextItemWidth(-1);
                const std::string id=std::string("##Collider")+label;
                const bool changed=ImGui::DragFloat3(id.c_str(),glm::value_ptr(edited),.02f,0,0,"%.2f");
                if(ImGui::IsItemActivated())Remember();
                if(changed&&std::isfinite(edited.x)&&std::isfinite(edited.y)&&std::isfinite(edited.z))
                    value=size?glm::clamp(edited,glm::vec3(.001f),glm::vec3(10000.f)):edited;
            };
            field("Center",c.center,false);if(!c.useMeshBounds)field("Size",c.size,true);
        }else ImGui::TextWrapped("Uses mesh triangles for ramps and uneven surfaces.");
        if(RebelUI::Button("Remove Collider",{},RebelUI::Kind::Destructive)){Remember();object.collider.reset();}
    }
    ImGui::PopID();
}
void Editor::PlayerInspector(GameObject& object) {
    ImGui::PushID("Player");
    if(ImGui::CollapsingHeader("Player FPS",ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& p=*object.player;
        bool enabled=p.enabled;if(ImGui::Checkbox("Player Enabled",&enabled)){Remember();p.enabled=enabled;}
        ImGui::TextWrapped("The object marks the feet. Play uses a capsule and places the camera at eye height.");
        auto field=[&](const char* label,float& target,float low,float high,float speed=.05f){
            auto value=target;ImGui::TextDisabled("%s",label);ImGui::SetNextItemWidth(-1);
            const auto id=std::string("##Player")+label;
            const bool changed=ImGui::DragFloat(id.c_str(),&value,speed,low,high,"%.2f");
            if(ImGui::IsItemActivated())Remember();
            if(changed&&std::isfinite(value))target=std::clamp(value,low,high);
        };
        field("Speed",p.speed,.1f,30);p.walkSpeed=std::min(p.walkSpeed,p.speed);p.crouchSpeed=std::min(p.crouchSpeed,p.speed);field("Walk (Shift)",p.walkSpeed,.1f,p.speed);
        field("Crouch (Ctrl)",p.crouchSpeed,.1f,p.speed);
        field("Jump",p.jumpSpeed,0,20);field("Gravity",p.gravity,1,60);
        field("Ground Acceleration",p.groundAcceleration,.1f,100);
        field("Air Acceleration",p.airAcceleration,0,100);field("Air Acceleration Limit",p.airSpeedCap,0,30);
        field("Friction",p.friction,0,30);field("Minimum Braking Speed",p.stopSpeed,0,10);field("Radius",p.radius,.1f,.49f,.01f);
        p.height=std::max(p.height,2*p.radius+.02f);
        field("Height",p.height,2*p.radius+.02f,4,.01f);
        p.crouchHeight=std::clamp(p.crouchHeight,2*p.radius+.02f,p.height);
        field("Crouch Height",p.crouchHeight,2*p.radius+.02f,p.height,.01f);
        p.crouchHeight=std::clamp(p.crouchHeight,2*p.radius+.02f,p.height);
        p.eyeHeight=std::min(p.eyeHeight,p.height-.05f);p.crouchEyeHeight=std::min(p.crouchEyeHeight,p.crouchHeight-.05f);
        field("Eye Height",p.eyeHeight,.1f,p.height-.05f,.01f);
        field("Crouched Eye Height",p.crouchEyeHeight,.1f,p.crouchHeight-.05f,.01f);
        field("Maximum Step Height",p.stepHeight,0,.7f,.01f);field("Maximum Slope",p.maxSlope,0,80);
        field("Sensitivity",p.sensitivity,.01f,2,.01f);
        if(RebelUI::Button("Remove FPS Player",{},RebelUI::Kind::Destructive)){Remember();object.player.reset();}
    }
    ImGui::PopID();
}

void Editor::DrawCollisionHelpers() {
    const auto* object=scene.Find(selected);if(!object||!scene.IsVisible(selected))return;
    if(!object->collider&&!object->player)return;
    const auto vp=camera.Projection(sceneSize.x/sceneSize.y)*camera.View();
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(sceneOrigin,{sceneOrigin.x+sceneSize.x,sceneOrigin.y+sceneSize.y},true);
    auto line=[&](glm::vec3 a,glm::vec3 b,ImU32 color){
        auto ca=vp*glm::vec4(a,1),cb=vp*glm::vec4(b,1);
        const float da=ca.z+ca.w,db=cb.z+cb.w;
        if(da<=0&&db<=0)return;
        if(da<=0)ca=glm::mix(ca,cb,da/(da-db));
        else if(db<=0)cb=glm::mix(cb,ca,db/(db-da));
        if(ca.w<=.00001f||cb.w<=.00001f)return;
        const auto na=glm::vec3(ca)/ca.w,nb=glm::vec3(cb)/cb.w;
        draw->AddLine({sceneOrigin.x+(na.x+1)*.5f*sceneSize.x,sceneOrigin.y+(1-na.y)*.5f*sceneSize.y},
            {sceneOrigin.x+(nb.x+1)*.5f*sceneSize.x,sceneOrigin.y+(1-nb.y)*.5f*sceneSize.y},color,1.5f);
    };
    const auto world=scene.WorldMatrix(selected);
    if(object->collider&&object->collider->enabled){
        const auto& collider=*object->collider;glm::vec3 minimum(-.5f),maximum(.5f);
        if((collider.useMeshBounds||collider.type==ColliderType::Mesh)&&!object->mesh.empty()){
            const auto& mesh=assets.GetModel(object->mesh);minimum=mesh.Min();maximum=mesh.Max();
        }
        if(collider.type==ColliderType::Box&&!collider.useMeshBounds){minimum=collider.center-collider.size*.5f;maximum=collider.center+collider.size*.5f;}
        else{minimum+=collider.center;maximum+=collider.center;}
        glm::vec3 points[8];for(int i=0;i<8;++i)points[i]=glm::vec3(world*glm::vec4((i&1)?maximum.x:minimum.x,(i&2)?maximum.y:minimum.y,(i&4)?maximum.z:minimum.z,1));
        const auto color=collider.type==ColliderType::Box?IM_COL32(99,255,151,230):IM_COL32(255,207,99,230);
        for(int i=0;i<8;++i)for(int bit=1;bit<=4;bit*=2)if(!(i&bit))line(points[i],points[i|bit],color);
        draw->AddText({sceneOrigin.x+12,sceneOrigin.y+36},color,collider.type==ColliderType::Box?"Box Collider":"Mesh Collider: mesh bounds");
    }
    if(object->player&&object->player->enabled){
        const auto& p=*object->player;const auto feet=glm::vec3(world[3]);const ImU32 color=IM_COL32(100,205,255,230);
        for(const float h:{p.radius,p.height-p.radius})for(int i=0;i<32;++i){
            const float a=i*6.2831853f/32,b=(i+1)*6.2831853f/32;
            line(feet+glm::vec3(p.radius*std::cos(a),h,p.radius*std::sin(a)),feet+glm::vec3(p.radius*std::cos(b),h,p.radius*std::sin(b)),color);
        }
        for(int axis=0;axis<2;++axis)for(int side:{-1,1}){
            glm::vec3 offset(0);offset[axis==0?0:2]=side*p.radius;
            line(feet+offset+glm::vec3(0,p.radius,0),feet+offset+glm::vec3(0,p.height-p.radius,0),color);
        }
        for(int axis=0;axis<2;++axis)for(int upper=0;upper<2;++upper)for(int i=0;i<16;++i){
            const float a=i*3.14159265f/16,b=(i+1)*3.14159265f/16;
            auto point=[&](float angle){glm::vec3 v(0);v[axis==0?0:2]=p.radius*std::cos(angle);v.y=(upper?p.height-p.radius:p.radius)+(upper?1:-1)*p.radius*std::sin(angle);return feet+v;};
            line(point(a),point(b),color);
        }
        draw->AddText({sceneOrigin.x+12,sceneOrigin.y+56},color,"Player: standing capsule (meters)");
    }
    draw->PopClipRect();
}
