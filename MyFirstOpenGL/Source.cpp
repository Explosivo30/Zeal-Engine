
#include <windows.h>
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include "Editor.h"
#include "Validation.h"
#include "AA4Import.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <optional>

#include "Project.h"
#include "../EngineRuntimeZeal/EngineAPI.h"

namespace {
void LoadEditorLayout(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file) return;

    // Keep each panel in its existing dock when loading older layouts.
    std::string settings;
    std::string line;
    while (std::getline(file, line)) {
        if (line == "[Window][Objetos]") line = "[Window][Hierarchy]";
        else if (line == "[Window][Escena]") line = "[Window][Scene]";
        else if (line == "[Window][Recursos]") line = "[Window][Assets]";
        else if (line == "[Window][Consola]") line = "[Window][Console]";

        settings += line;
        settings += '\n';
    }

    if (!file.bad() && !settings.empty()) {
        ImGui::LoadIniSettingsFromMemory(settings.c_str(), settings.size());
    }
}

std::filesystem::path ExecutableFolder() {
    wchar_t path[32768];
    const DWORD n=GetModuleFileNameW(nullptr,path,static_cast<DWORD>(std::size(path)));
    if(!n||n==std::size(path))throw std::runtime_error("Could not locate the executable.");
    return std::filesystem::path(std::wstring(path,n)).parent_path();
}
std::filesystem::path FindProject() {
    const auto exe=ExecutableFolder();
    const auto project=exe.parent_path().parent_path()/"MyFirstOpenGL";
    if(std::filesystem::exists(project/"MyFirstOpenGL.vcxproj")&&std::filesystem::exists(project/"Shaders/Scene.vert"))
        return project; // Keep authoring data outside disposable build folders.
    for(const auto& candidate : {exe,std::filesystem::current_path()}) {
        if(std::filesystem::exists(candidate/"Shaders/Scene.vert"))return candidate;
    }
    throw std::runtime_error("Shaders and Assets were not found next to the executable. Rebuild the solution.");
}
struct ProjectSession {
    AssetManager assets;
    Renderer renderer;
    Editor editor;

    ProjectSession(const std::filesystem::path& engineRoot, const std::filesystem::path& projectRoot,
                   const std::string& requestedScene)
        : assets(projectRoot), renderer(engineRoot),
          editor(assets, renderer, engineRoot, InitialScene(engineRoot, requestedScene)) {}

private:
    std::filesystem::path InitialScene(const std::filesystem::path& engineRoot,
                                       const std::string& requestedScene) const
    {
        if (!requestedScene.empty()) return assets.Path(requestedScene);
        if (assets.Root() == engineRoot) return {};

        const std::filesystem::path principal = assets.Path("Assets/Scenes/Principal.zealscene");
        if (std::filesystem::is_regular_file(principal)) return principal;

        for (const AssetEntry& entry : assets.Entries()) {
            if (entry.kind == AssetKind::Scene) return assets.Path(entry.key);
        }
        return {};
    }
};

struct Runtime {
    GLFWwindow* window=nullptr;
    bool glfw=false,imgui=false,platform=false,backend=false;
    ~Runtime() {
        if(backend)ImGui_ImplOpenGL3_Shutdown();
        if(platform)ImGui_ImplGlfw_Shutdown();
        if(imgui)ImGui::DestroyContext();
        if(window)glfwDestroyWindow(window);
        if(glfw)glfwTerminate();
    }
};

void GLAPIENTRY OpenGLDebugCallback(GLenum source, GLenum type, GLuint id, GLenum severity,
                                    GLsizei, const GLchar* message, const void*) {
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
    const char* severityLabel = severity == GL_DEBUG_SEVERITY_HIGH ? "HIGH"
        : severity == GL_DEBUG_SEVERITY_MEDIUM ? "MEDIUM" : "LOW";
    std::cerr << "[OpenGL " << severityLabel << " src=0x" << std::hex << source
              << " type=0x" << type << " id=" << std::dec << id << "] " << message << '\n';
}

void VerifyOpenGL46Context() {
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 4 || (major == 4 && minor < 6)) {
        throw std::runtime_error("Zeal Engine requires OpenGL 4.6 Core, but the driver provided " +
                                 std::to_string(major) + "." + std::to_string(minor) + ".");
    }
    const auto* rendererName = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const auto* versionString = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    std::cout << "OpenGL " << major << "." << minor << " Core | "
              << (rendererName ? rendererName : "Unknown GPU") << " ("
              << (versionString ? versionString : "Unknown Version") << ")\n";

    GLint contextFlags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &contextFlags);
    if ((contextFlags & GL_CONTEXT_FLAG_DEBUG_BIT) && glDebugMessageCallback) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(OpenGLDebugCallback, nullptr);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, nullptr, GL_FALSE);
        glDebugMessageControl(GL_DONT_CARE, GL_DEBUG_TYPE_PERFORMANCE, GL_DONT_CARE, 0, nullptr, GL_FALSE);
    }
}
}


int main(int argc,char** argv) {
    const int runtimeVersion = GetRuntimeApiVersion();
    std::cout << "Engine RuntimeZeal API v" << runtimeVersion << '\n';
    bool smoke=false,loadingTest=false,characterTest=false,characterPlayTest=false,uiPreview=false;
    bool componentPreview=false,scriptReloadTest=false,projectPlayTest=false;
    bool projectWorkflowTest = false;
    bool glTest = false;
    int previewWidth=1440,previewHeight=900;std::string requestedScene;
    std::filesystem::path requestedProject;

    for(int i=1;i<argc;++i) { // argv[0] executable rute
        const std::string argument=argv[i]; //  argv[1]  is the first argument Zeal engine receives.
        if (argument == "--project-workflow-test") {
            projectWorkflowTest = true;
            uiPreview = true;
        }
        if (argument == "--gl-test") { glTest = true; uiPreview = true; }
        if (argument == "--project-play-test") { projectPlayTest = true; uiPreview = true; }
        if(argument=="--script-reload-test"){scriptReloadTest=true;smoke=true;} //Enables the script reload test and automated testing mode.

        if(argument=="--character-play-test"){characterPlayTest=true;loadingTest=true;}// Enables the character test during Play and loading test mode.

        if(argument=="--character-test"){characterTest=true;loadingTest=true;}// Enables the character test and loading test mode.

        if(argument=="--smoke-test")smoke=true; // Enables general automated engine tests.

        else if(argument == "--ui-preview")uiPreview=true;// Enables the UI preview.

        else if(argument == "--ui-components"){uiPreview=true;componentPreview=true;} // Enables the preview and displays the UI components.


        // If there is a value after --width, reads it as width in pixels.
        // clamp keeps the result between 1024 and 3840.
        else if(argument == "--width"&&i+1<argc)previewWidth=std::clamp(std::atoi(argv[++i]),1024,3840);

        // Reads the height in pixels and limits it to the range from 700 to 2160.
        else if(argument == "--height"&&i+1<argc)previewHeight=std::clamp(std::atoi(argv[++i]),700,2160);

        else if(argument == "--loading-test")loadingTest=true; // Enables the loading test

        else if(argument == "--scene"&&i+1<argc)requestedScene=argv[++i];// Saves the next argument as the requested scene path.

        else if (argument == "--project") // Indicates that the next argument must be the project path.
        {
            // The path is missing if there are no more arguments or if the next one
        // starts with "--", as would happen with "--project --scene".
            if (i + 1 >= argc || std::string(argv[i + 1]).rfind("--", 0) == 0) {
                std::cerr << "--Project requires a path to a .zeal file. \n";
                return 1;
            }
            // Advances the path and saves.
            requestedProject = argv[++i];
        }
    }
    if(!smoke&&!loadingTest&&!uiPreview)FreeConsole();
    try {

        const std::filesystem::path root = FindProject();
        if (requestedProject.empty() && requestedScene.empty() && !smoke && !loadingTest) {
            const std::filesystem::path starter = root.parent_path() / "Projects/Starter/Starter.zeal";
            if (std::filesystem::is_regular_file(starter)) {
                requestedProject = starter;
            }
        }

        std::optional<Project> activeProject;
        if (!requestedProject.empty()) {
            activeProject = Project::Open(requestedProject);
        }

        const std::filesystem::path projectRoot = 
            activeProject.has_value() ? activeProject->Root() : root;

        if(scriptReloadTest)RunScriptReloadTests(root,ExecutableFolder()/"Validation/ScriptReload");
        const std::string validationName=requestedScene.find("AA4")!=std::string::npos?"ValidationAA4":requestedScene.empty()?"Validation":"Validation09";
        const auto validation=ExecutableFolder()/validationName;
        if(smoke)RunCoreTests(validation);
        if(smoke)RunShopTests(root,validation);
        const std::string layout=(root/"editor-layout.ini").string();
        Runtime runtime;
        glfwSetErrorCallback([](int code,const char* message){std::cerr<<"GLFW "<<code<<": "<<message<<'\n';});
        if(!glfwInit())throw std::runtime_error("Could not initialize GLFW.");
        runtime.glfw=true;
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,6);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT,GLFW_TRUE);
#ifdef _DEBUG
        glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT,GLFW_TRUE);
#endif
        glfwWindowHint(GLFW_VISIBLE,smoke||loadingTest||uiPreview?GLFW_FALSE:GLFW_TRUE);
        const std::string title=requestedScene.empty()?"Zeal Engine - 3D Editor":"Zeal Engine - "+std::filesystem::path(requestedScene).stem().string();
        runtime.window=glfwCreateWindow(previewWidth,previewHeight,title.c_str(),nullptr,nullptr);
        if(!runtime.window)throw std::runtime_error("Could not create an OpenGL 4.6 Core window. Verify that your GPU driver supports OpenGL 4.6.");
        glfwSetWindowSizeLimits(runtime.window,1024,700,GLFW_DONT_CARE,GLFW_DONT_CARE);
        glfwMakeContextCurrent(runtime.window);glewExperimental=GL_TRUE;
        if(glewInit()!=GLEW_OK)throw std::runtime_error("Could not initialize GLEW.");
        while(glGetError()!=GL_NO_ERROR){} // GLEW may leave GL_INVALID_ENUM with a core context.
        VerifyOpenGL46Context();
        glfwSwapInterval(smoke||loadingTest||uiPreview?0:1);
        IMGUI_CHECKVERSION();ImGui::CreateContext();runtime.imgui=true;
        auto& io=ImGui::GetIO();io.ConfigFlags|=ImGuiConfigFlags_DockingEnable|ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename=smoke||loadingTest||uiPreview?nullptr:layout.c_str();
        if (io.IniFilename) LoadEditorLayout(root / "editor-layout.ini");
        ConfigureEditorFonts();
        ApplyEditorTheme();
        if(!ImGui_ImplGlfw_InitForOpenGL(runtime.window,true))throw std::runtime_error("Could not initialize the GLFW interface.");
        runtime.platform=true;
        if(!ImGui_ImplOpenGL3_Init("#version 460 core"))throw std::runtime_error("Could not initialize the OpenGL interface.");
        runtime.backend=true;
        // These resources are destroyed before Runtime tears down the current GL context.
        if (!activeProject.has_value()) {
            EnsureAA4Scene(root);
        }

        std::unique_ptr<ProjectSession> session = std::make_unique<ProjectSession>(root, projectRoot, requestedScene);
        AssetManager& initialAssets = session->assets;
        Renderer& initialRenderer = session->renderer;

        if(characterTest){
            initialRenderer.ValidateCharacters(initialAssets);
            const auto folder=ExecutableFolder()/"CharacterValidation";std::filesystem::create_directories(folder);
            Scene fixture;fixture.lighting.mode=LightingMode::AA4;fixture.lighting.ambientIntensity=.65f;
            GameObject sun;sun.mesh="";sun.light=LightComponent{};sun.transform.rotation={-35,25,0};fixture.Add(sun);
            GameObject actor;actor.mesh="";actor.name="CT";actor.character=CharacterComponent{};actor.transform.position={-.75f,0,0};const auto ct=fixture.Add(actor);
            actor.name="T";actor.character->asset="Assets/Characters/T.gltf";actor.transform.position.x=.75f;const auto t=fixture.Add(actor);
            EditorCamera view;view.position={3,1.8f,4};view.LookAt({0,.9f,0});initialRenderer.Resize(1280,720);
            for(const auto* clip:{"idle","walk","run","left","right","back","crouch","jump","death"}){
                for(float time:{0.f,.2f,.45f}){
                    for(auto id:{ct,t}){auto& c=*fixture.Find(id)->character;c.clip=c.previousClip=clip;c.time=c.previousTime=time;c.blend=1;}
                    initialRenderer.Draw(fixture,initialAssets,view,0,true);
                    if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("OpenGL error while rendering characters");
                    initialRenderer.CaptureViewport(folder/(std::string(clip)+"-"+std::to_string(int(time*100))+".tga"));
                }
            }
            fixture.Save(folder/"roundtrip.zealscene");const auto loaded=Scene::Load(folder/"roundtrip.zealscene");
            if(!loaded.Find(ct)->character)throw std::runtime_error("The Character component was not saved");
            std::cout<<"PASS: T/CT skins, nine clips, finite palettes, render, scene roundtrip\n";return 0;
        }
        if (smoke && !scriptReloadTest) {
            initialRenderer.ValidateCharacters(initialAssets);
        }

        Editor& initialEditor = session->editor;
        initialEditor.AttachWindow(runtime.window);
        if (glTest) {
            RunOpenGL46Tests(initialRenderer);
            return 0;
        }
        if (projectWorkflowTest) {
            const std::filesystem::path output = validation / std::to_string(GetTickCount64());
            RunOpenGL46Tests(initialRenderer);
            RunProjectChangeTests(initialEditor, output);
            RunLivePlayTest(initialEditor, true);
            return 0;
        }
        if(scriptReloadTest || projectPlayTest){RunLivePlayTest(initialEditor);return 0;}
        if(characterPlayTest){RunCharacterPlayTests(initialEditor,initialRenderer,initialAssets,ExecutableFolder()/"CharacterValidation");std::cout<<"PASS: T/CT spawn, movement, clips, camera and Play/Stop in requested scene\n";return 0;}
        if(!smoke&&!uiPreview)initialEditor.EnableInteractiveLoading();
        std::unique_ptr<LoadingValidation> loadingValidation;
        if(loadingTest)loadingValidation=std::make_unique<LoadingValidation>(initialEditor,initialRenderer,initialAssets,runtime.window,ExecutableFolder()/"LoadingValidation");
        for(const auto& object:initialEditor.scene.objects)if(object.player&&object.player->enabled){glfwSetWindowTitle(runtime.window,(title+" | Player FPS").c_str());break;}
        if(smoke){RunPhysicsTests(root,validation);RunEditorTests(initialEditor,initialRenderer,initialAssets,validation);RunAA4Tests(initialEditor,initialRenderer,initialAssets,validation);}
        std::unique_ptr<InputValidation> inputTest;std::unique_ptr<FPSInputValidation> fpsInputTest;
        std::unique_ptr<BuyInputValidation> buyInputTest;
        if(smoke)inputTest=std::make_unique<InputValidation>(initialEditor);
        double last=glfwGetTime();int frame=0;
        while(true) {
            if(glfwWindowShouldClose(runtime.window)) {
                if(smoke)break;
                glfwSetWindowShouldClose(runtime.window,false);session->editor.RequestClose();
            }
            if (session->editor.CloseApproved()) break;
            std::optional<Project> nextProject = session->editor.TakeApprovedProject();
            if (nextProject) {
                try {
                    // Keep the current project open until the new scene is ready.
                    std::unique_ptr<ProjectSession> nextSession =
                        std::make_unique<ProjectSession>(root, nextProject->Root(), "");
                    nextSession->editor.AttachWindow(runtime.window);
                    nextSession->editor.EnableInteractiveLoading();
                    nextSession->editor.Log("Project opened: " + nextProject->Name());
                    session = std::move(nextSession);
                    activeProject = std::move(nextProject);
                    glfwSetWindowTitle(runtime.window, ("Zeal - " + activeProject->Name()).c_str());
                } catch (const std::exception& error) {
                    session->editor.Log(error.what());
                }
            }
            Editor& editor = session->editor;
            Renderer& renderer = session->renderer;
            AssetManager& assets = session->assets;
            glfwPollEvents();
            const double now=glfwGetTime();const float dt=std::clamp(static_cast<float>(now-last),.0001f,.1f);last=now;
            int w=0,h=0;glfwGetFramebufferSize(runtime.window,&w,&h);
            if(w==0||h==0){glfwWaitEventsTimeout(.05);continue;}
            ImGui_ImplOpenGL3_NewFrame();ImGui_ImplGlfw_NewFrame();
            if(inputTest&&frame<82)inputTest->BeforeFrame(frame);
            if(smoke&&frame==82)fpsInputTest=std::make_unique<FPSInputValidation>(editor,root,runtime.window);
            if(fpsInputTest)fpsInputTest->BeforeFrame(frame-82);
            if(smoke&&frame==304)buyInputTest=std::make_unique<BuyInputValidation>(editor,root,runtime.window);
            if(buyInputTest)buyInputTest->BeforeFrame(frame-304);
            ImGui::NewFrame();
            if(componentPreview)DrawEditorButtonShowcase();else editor.Frame(smoke?1.f/60.f:dt);
            if(inputTest&&frame<82)inputTest->AfterFrame(frame);
            if(fpsInputTest)fpsInputTest->AfterFrame(frame-82);
            if(buyInputTest)buyInputTest->AfterFrame(frame-304);
            ImGui::Render();
            glBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,w,h);glDisable(GL_DEPTH_TEST);
            glClearColor(.075f,.085f,.105f,1);glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if(uiPreview&&frame==24) {
                const auto folder=ExecutableFolder()/"UIReview";std::filesystem::create_directories(folder);
                renderer.Capture(folder/((componentPreview?"buttons-":"editor-")+std::to_string(w)+"x"+std::to_string(h)+".tga"),w,h);
                if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("OpenGL error in UI preview.");
                std::cout<<"PASS: UI preview "<<w<<"x"<<h<<'\n';break;
            }
            if(loadingValidation&&loadingValidation->AfterFrame(w,h))glfwSetWindowShouldClose(runtime.window,true);
            if(smoke&&(frame==57||frame==70||frame==75)&&editor.scene.lighting.mode==LightingMode::AA4)
                renderer.Capture(validation/(frame==57?"play.tga":frame==70?"sunset.tga":"night.tga"),w,h);
            if(smoke&&frame==81) {
                renderer.Capture(validation/"editor.tga",w,h);
                if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("OpenGL error while drawing the interface.");
                std::cout<<"PASS: full interface rendered ("<<w<<"x"<<h<<").\n";
                std::cout<<"Capture: "<<(validation/"editor.tga").string()<<'\n';
                for(const auto& message:assets.messages)std::cout<<"WARNING: "<<message<<'\n';
            }
            if(smoke&&frame==218)renderer.Capture(validation/"player-crouch.tga",w,h);
            if(smoke&&frame==328)renderer.Capture(validation/"buy-menu.tga",w,h);
            if(smoke&&frame==380)glfwSetWindowShouldClose(runtime.window,true);
            glfwSwapBuffers(runtime.window);++frame;
        }
        return 0;
    }catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        if(!smoke&&!loadingTest&&!uiPreview)MessageBoxA(nullptr,e.what(),"Zeal Engine - Error",MB_OK|MB_ICONERROR);
        return 1;
    }
}
