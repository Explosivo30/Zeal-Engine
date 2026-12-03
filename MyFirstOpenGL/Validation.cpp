#include "Validation.h"
#include "AA4Import.h"
#include <GLFW/glfw3.h>
#include <json.hpp>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <type_traits>

namespace {
void Require(bool value,const char* message) { if(!value)throw std::runtime_error(std::string("Prueba fallida: ")+message); }
void Text(const std::filesystem::path& path,const std::string& content) {std::ofstream out(path);out<<content;}
}

void RunOpenGL46Tests(const Renderer& renderer) {
    const GraphicsCapabilities& caps = renderer.Capabilities();
    Require(caps.majorVersion > 4 || (caps.majorVersion == 4 && caps.minorVersion >= 6),
            "contexto OpenGL 4.6 Core activo");
    Require(caps.computeShaders && caps.directStateAccess,
            "soporte de Compute Shaders y Direct State Access (DSA)");
    Require(caps.maxShaderStorageBufferBindings >= 8 && caps.maxComputeWorkGroupInvocations >= 64,
            "limites minimos de SSBO y compute disponibles");

    const char* computeSrc = R"(#version 460 core
layout(local_size_x = 1) in;
layout(std430, binding = 0) buffer ZealProbeBuffer { uint values[]; };
void main() {
    uint idx = gl_GlobalInvocationID.x;
    values[idx] = values[idx] * 2u + 1u;
}
)";
    GLuint cs = glCreateShader(GL_COMPUTE_SHADER);
    GLuint program = 0;
    GLuint ssbo = 0;
    try {
        glShaderSource(cs, 1, &computeSrc, nullptr);
        glCompileShader(cs);
        GLint compiled = 0;
        glGetShaderiv(cs, GL_COMPILE_STATUS, &compiled);
        Require(compiled == GL_TRUE, "compilacion de compute shader GLSL 460");

        program = glCreateProgram();
        glAttachShader(program, cs);
        glLinkProgram(program);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        Require(linked == GL_TRUE, "enlazado de compute shader GLSL 460");

        const GLuint input[4] = {1u, 2u, 3u, 4u};
        glCreateBuffers(1, &ssbo);
        glNamedBufferStorage(ssbo, sizeof(input), input, GL_DYNAMIC_STORAGE_BIT);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, ssbo);
        glUseProgram(program);
        glDispatchCompute(4, 1, 1);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);

        GLuint output[4] = {};
        glGetNamedBufferSubData(ssbo, 0, sizeof(output), output);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
        glUseProgram(0);
        Require(output[0] == 3u && output[1] == 5u && output[2] == 7u && output[3] == 9u,
                "ejecucion de compute shader 460 con SSBO y DSA");
        Require(glGetError() == GL_NO_ERROR, "sin errores OpenGL tras prueba de compute/DSA");
    } catch (...) {
        if (ssbo) glDeleteBuffers(1, &ssbo);
        if (program) glDeleteProgram(program);
        if (cs) glDeleteShader(cs);
        throw;
    }
    glDeleteBuffers(1, &ssbo);
    glDeleteProgram(program);
    glDeleteShader(cs);
    std::cout << "PASS: OpenGL " << caps.majorVersion << "." << caps.minorVersion
              << " Core, DSA, SSBO y Compute Shader GLSL 460 (" << caps.renderer << ").\n";
}
void RunScriptReloadTests(const std::filesystem::path& project,const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    LiveScripts modules;
    Scene scene;
    const auto id=scene.Add(GameObject{});
    ScriptGameObject owner(scene,id);
    const auto source=folder/"Probe.cpp";
    for(int height : {2,0,5}) {
        if(height==0) {
            Text(source,"#error ZealReloadDiagnostic\n");
            bool reported=false;
            try {modules.Load(LiveScripts::Build(project,folder));}
            catch(const std::exception& e){reported=std::string(e.what()).find("ZealReloadDiagnostic")!=std::string::npos;}
            Require(reported,"diagnostico de compilacion del script");
            continue;
        }
        Text(source,"#include \"Component.h\"\nclass Probe : public Component {public: using Component::Component;"
            "void Update(float) override { transform.localPosition=Vector3(0,"+std::to_string(height)+",0); }};"
            "static bool registered=RegisterScript<Probe>(\"Probe\");");
        modules.Load(LiveScripts::Build(project,folder));
        auto script=modules.Types().at("Probe")(owner);
        script->Start();script->Update(.1f);
        Require(owner.transform.localPosition.y==height,"ejecutar la revision recien compilada");
    }
    modules.Load(LiveScripts::Build(project,project/"Scripts"));
    Require(modules.Types().count("Rotator")!=0,"cargar los scripts del proyecto");
    std::cout<<"PASS: dos revisiones en el mismo proceso, diagnostico, recuperacion y scripts del proyecto.\n";
}
void RunLivePlayTest(Editor& editor, bool verifyStarter) {
    const bool testingEngineScene = editor.assets.Root() == editor.engineRoot;
    uint32_t cubeId = 0;
    if (testingEngineScene) {
        editor.scene = Scene{};
        GameObject cube;
        cube.scripts = {"Rotator"};
        cubeId = editor.scene.Add(cube);
    }

    uint32_t starterCubeId = 0;
    if (verifyStarter) {
        for (const GameObject& object : editor.scene.objects) {
            if (std::find(object.scripts.begin(), object.scripts.end(), "GiroStarter") != object.scripts.end()) {
                starterCubeId = object.id;
                break;
            }
        }
        Require(starterCubeId != 0, "Starter has an attached rotation script");
    }

    std::size_t expectedScripts = 0;
    for (const GameObject& object : editor.scene.objects) {
        expectedScripts += object.scripts.size();
    }
    Require(expectedScripts > 0, "la escena de prueba contiene scripts asignados");
    editor.interactiveLoading=true;
    editor.StartPlay();
    Require(editor.scriptBuild.valid()&&!editor.IsPlaying(),"Play espera al compilador");
    editor.scriptBuild.wait();
    editor.PollScriptBuild();
    if (!editor.IsPlaying()) for (const std::string& message : editor.messages) std::cerr << message << std::endl;
    Require(editor.IsPlaying(),"Play arranca al cargar la DLL");
    Require(editor.playScripts.size() == expectedScripts, "Play instancia los scripts del proyecto activo");
    editor.TickPlay(.5f);
    if (testingEngineScene) {
        const float rotation = editor.RenderScene().Find(cubeId)->transform.rotation.y;
        Require(std::abs(rotation - 45.f) < .001f, "Update desde la DLL recargada");
    }
    if (verifyStarter) {
        const float rotation = editor.RenderScene().Find(starterCubeId)->transform.rotation.y;
        Require(std::abs(rotation - 45.f) < .001f, "Starter rotates at 90 degrees per second");
    }

    editor.StopPlay();
    if (verifyStarter) {
        editor.scene.Find(starterCubeId)->scriptFloats["GiroStarter"]["degreesPerSecond"] = 30.f;
    }
    editor.StartPlay();
    Require(editor.IsPlaying()&&!editor.scriptBuild.valid(),"Play reutiliza el modulo sin cambios");
    if (verifyStarter) {
        editor.TickPlay(.5f);
        const float rotation = editor.RenderScene().Find(starterCubeId)->transform.rotation.y;
        Require(std::abs(rotation - 15.f) < .001f, "Starter uses the overridden rotation speed");
        uint32_t moverId = 0;
        for (const GameObject& object : editor.scene.objects) {
            if (std::find(object.scripts.begin(), object.scripts.end(), "MoveWithInput") != object.scripts.end()) {
                moverId = object.id;
                break;
            }
        }
        Require(moverId != 0, "Starter has an input component");
        const glm::vec3 origin = editor.scene.Find(moverId)->transform.position;
        const auto requirePosition = [&](float x, float z, const char* message) {
            const glm::vec3 position = editor.RenderScene().Find(moverId)->transform.position - origin;
            Require(std::abs(position.x - x) < .001f && std::abs(position.z - z) < .001f, message);
        };

        InputSample sample;
        editor.scriptInput.Advance(sample);

        sample.keys[static_cast<int>(Key::W)] = true;
        editor.scriptInput.Advance(sample);
        editor.TickPlay(.25f);
        requirePosition(0.f, -1.f, "W moves the cube");

        sample.keys[static_cast<int>(Key::Space)] = true;
        editor.scriptInput.Advance(sample);
        editor.TickPlay(.25f);
        requirePosition(0.f, 0.f, "Space toggles the action once");

        sample.mouse[static_cast<int>(MouseButton::Left)] = true;
        editor.scriptInput.Advance(sample);
        editor.TickPlay(.25f);
        requirePosition(0.f, 1.f, "clicking while Space is held does not repeat the action");

        sample = {};
        editor.scriptInput.Advance(sample);
        {
            const ScopedScriptInput input(editor.scriptInput);
            Require(Input::GetActionUp({Key::Space, MouseButton::Left, GamepadButton::South}),
                    "the action releases when its last binding is released");
        }

        sample.mouse[static_cast<int>(MouseButton::Left)] = true;
        sample.keys[static_cast<int>(Key::W)] = true;
        editor.scriptInput.Advance(sample);
        editor.TickPlay(.25f);
        requirePosition(0.f, 0.f, "a new click reverses the direction");

        sample = {};
        sample.hasGamepad = true;
        sample.leftStick = {.5f, 0.f};
        editor.scriptInput.Advance(sample);
        editor.TickPlay(.25f);
        requirePosition(.5f, 0.f, "the left stick preserves analog strength");

        sample.gamepad[static_cast<int>(GamepadButton::South)] = true;
        editor.scriptInput.Advance(sample);
        editor.TickPlay(.25f);
        requirePosition(0.f, 0.f, "the controller button triggers the same action");

        editor.scriptInput.Reset();
        editor.TickPlay(.25f);
        requirePosition(0.f, 0.f, "reset clears all held inputs");
        Require(editor.scene.Find(moverId)->transform.position == origin, "input changes only the Play scene");
        std::cout << "PASS: Starter rotation, Inspector value and script input.\n";
    }
    editor.StopPlay();
    std::cout<<"PASS: Play asincrono, Update, Stop y Play sin recompilacion.\n";
}
void RunCoreTests(const std::filesystem::path& folder) {
    const Vector3 origin;
    const Vector3 offset(3,4,0);
    Require(Vector3::Distance(origin,offset)==5.f,"Vector3.Distance");
    Require(Vector3::Distance(offset.Normalized(),Vector3(.6f,.8f,0))<.00001f&&origin.Normalized()==origin,"Vector3.Normalized");
    Require(Vector3::Lerp(origin,offset,2.f)==offset&&Vector3::Lerp(origin,offset,.5f)==Vector3(1.5f,2,0),"Vector3.Lerp");
    static_assert(!std::is_copy_constructible_v<Model>,"GPU resources cannot be copied.");
    static_assert(std::is_nothrow_move_constructible_v<Model>,"GPU resources must be movable.");
    std::filesystem::create_directories(folder);
    const auto templateProject=folder/"ScriptTemplateTest";
    CreateScriptSource(templateProject,"SpinExample");
    const auto generated=templateProject/"Scripts/Script_SpinExample.cpp";
    bool protectedSource=false;
    try { CreateScriptSource(templateProject,"SpinExample"); }
    catch(const std::runtime_error&) { protectedSource=true; }
    const std::string templateText= [&] {
        std::ifstream input(generated);
        return std::string(std::istreambuf_iterator<char>(input),{});
    }();
    std::filesystem::remove(generated);
    Require(protectedSource&&templateText.find("RegisterScript<Script_SpinExample>")!=std::string::npos,
            "crear una plantilla de script sin sobrescribirla");
    Scene scene;GameObject a;a.name="Caja \"A\"";a.transform.position={1,2,3};a.emission=1.5f;
    const auto first=scene.Add(a),second=scene.Add(a);
    Require(first!=second,"identificadores independientes");
    scene.Find(second)->transform.position.x=8;
    scene.Find(second)->scripts={"Rotator"};
    Require(scene.Find(first)->transform.position.x==1,"transformaciones independientes");
    scene.Save(folder/"roundtrip.zealscene");
    auto loaded=Scene::Load(folder/"roundtrip.zealscene");
    Require(loaded.objects.size()==2&&loaded.Find(second)->transform.position.x==8,"guardar y cargar transformaciones");
    Require(loaded.objects.front().name==a.name,"nombres con comillas");
    Require(loaded.objects.front().emission==1.5f,"emision persiste en escenas");
    loaded.Find(first)->meshVisible=false;loaded.Find(first)->doubleSided=false;loaded.Find(first)->alphaCutoff=.45f;
    loaded.Save(folder/"roundtrip.zealscene"); // Exercise atomic replacement of an existing save.
    const auto rendererSettings=Scene::Load(folder/"roundtrip.zealscene");
    Require(!rendererSettings.Find(first)->meshVisible&&!rendererSettings.Find(first)->doubleSided&&rendererSettings.Find(first)->alphaCutoff==.45f,
            "visibilidad del renderer y recorte alfa persisten");
    const auto third=loaded.Add(a);
    Require(third>second,"identificadores despues de cargar");
    Scene::SavePrefab(*scene.Find(second),folder/"roundtrip.prefab");
    const auto prefab=Scene::LoadPrefab(folder/"roundtrip.prefab");
    Require(prefab.scripts==loaded.Find(second)->scripts&&prefab.scripts==std::vector<std::string>{"Rotator"}&&loaded.Find(first)->scripts.empty(),
            "scripts en escenas y prefabs");
    Require(prefab.id==0&&prefab.transform.position.x==8&&prefab.emission==1.5f,"plantilla sin identidad y con emision");
    const auto prefabId=loaded.Add(prefab);
    Require(prefabId!=second,"instancia de prefab con identidad nueva");
    auto doc=nlohmann::json::parse(std::ifstream(folder/"roundtrip.zealscene"));
    doc["objects"][1]["id"]=doc["objects"][0]["id"];
    Text(folder/"invalid.zealscene",doc.dump());
    bool rejected=false;try{Scene::Load(folder/"invalid.zealscene");}catch(...){rejected=true;}
    Require(rejected,"rechazo de identificadores duplicados");
    Text(folder/"quad.obj","v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf -4 -3 -2 -1\n");
    const auto quad=ReadOBJ(folder/"quad.obj");
    Require(quad.size()==6,"caras convexas e indices negativos");
    Require(std::abs(quad[0].normal.z-1.f)<.001f,"normales calculadas");
    Text(folder/"normal.obj","v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
    Require(ReadOBJ(folder/"normal.obj").size()==3,"OBJ sin UV");
    Text(folder/"seam.obj","v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\n"
        "vt 0 0\nvt 1 0\nvt 0 1\nvt .25 .75\nvt 1 1\nvt .5 .5\n"
        "vn 0 0 1\nvn 0 1 0\nf 1/1/1 2/2/1 3/3/1\nf 1/4/2 4/5/2 2/6/2\n");
    const auto authored=ReadOBJ(folder/"seam.obj");
    const auto smooth=ReadOBJ(folder/"seam.obj",NormalsMode::Smooth);
    Require(authored.size()==smooth.size()&&authored[0].normal.z==1&&authored[3].normal.y==1,
            "importacion conserva las normales originales por defecto");
    Require(glm::length(smooth[0].normal-smooth[3].normal)<.00001f&&smooth[0].normal.y>.7f&&smooth[0].normal.z>.7f,
            "normales suaves continuas a traves de una costura UV");
    for(size_t i=0;i<authored.size();++i)
        Require(authored[i].position==smooth[i].position&&authored[i].uv==smooth[i].uv,
                "suavizar no altera geometria ni UV");
    Text(folder/"invalid.obj","v 0 0 0\nf 1 2 9\n");
    rejected=false;try{ReadOBJ(folder/"invalid.obj");}catch(...){rejected=true;}
    Require(rejected,"rechazo de indices OBJ fuera de rango");
    scene.lighting.mode=LightingMode::Session09;scene.lighting.position={2,3,4};scene.lighting.background={0,0,0};
    scene.view.hasCamera=true;scene.view.showGrid=false;scene.view.position={0,1,5};
    scene.view.yaw=-90;scene.view.pitch=0;scene.view.fov=45;scene.view.nearPlane=.1f;scene.view.farPlane=100;
    scene.Save(folder/"lighting.zealscene");
    const auto recovered=Scene::Load(folder/"lighting.zealscene");
    Require(recovered.lighting.mode==LightingMode::Session09&&recovered.lighting.position.z==4,
            "guardar la iluminacion original");
    Require(recovered.view.hasCamera&&!recovered.view.showGrid&&recovered.view.fov==45&&recovered.view.position.z==5,
            "guardar y recuperar la camara original");
    Require(!recovered.objects.front().player&&!recovered.objects.front().collider,"escenas antiguas compatibles sin fisica");
    Scene components;GameObject physics;physics.name="Physics roundtrip";physics.collider=ColliderComponent{};
    physics.collider->type=ColliderType::Mesh;physics.collider->enabled=false;physics.collider->useMeshBounds=false;
    physics.collider->center={.2f,.3f,-.4f};physics.collider->size={2,3,4};physics.player=PlayerComponent{};
    physics.player->radius=.32f;physics.player->height=1.95f;physics.player->crouchHeight=1.15f;
    physics.player->eyeHeight=1.7f;physics.player->crouchEyeHeight=.94f;physics.player->speed=5.8f;
    physics.player->walkSpeed=2.1f;physics.player->crouchSpeed=1.6f;physics.player->gravity=23.f;
    physics.player->jumpSpeed=7.2f;physics.player->friction=4.3f;physics.player->airAcceleration=8.f;
    physics.player->airSpeedCap=.61f;physics.player->stepHeight=.24f;physics.player->maxSlope=42.f;
    physics.player->stopSpeed=1.9f;physics.player->sensitivity=.22f;components.Add(physics);
    components.Save(folder/"physics.zealscene");const auto before=nlohmann::json::parse(std::ifstream(folder/"physics.zealscene"));
    Scene::Load(folder/"physics.zealscene").Save(folder/"physics-roundtrip.zealscene");
    const auto after=nlohmann::json::parse(std::ifstream(folder/"physics-roundtrip.zealscene"));
    Require(before["objects"]==after["objects"],"todos los ajustes de Player y Collider persisten");
    Scene::SavePrefab(physics,folder/"physics.prefab");const auto physicsPrefab=Scene::LoadPrefab(folder/"physics.prefab");
    Require(physicsPrefab.player&&physicsPrefab.collider&&physicsPrefab.player->gravity==23.f&&
        physicsPrefab.collider->type==ColliderType::Mesh&&!physicsPrefab.collider->enabled&&physicsPrefab.collider->center.z==-.4f,"componentes fisicos persisten en prefab");
    for(int invalid=0;invalid<4;++invalid){
        auto broken=before;
        if(invalid==0)broken["objects"][0]["player"]["crouchHeight"]=.2f;
        if(invalid==1)broken["objects"][0]["player"]["gravity"]=-1;
        if(invalid==2)broken["objects"][0]["collider"]["size"]={0,1,1};
        if(invalid==3)broken["objects"][0]["collider"]["type"]="unknown";
        Text(folder/"invalid-physics.zealscene",broken.dump());rejected=false;
        try{Scene::Load(folder/"invalid-physics.zealscene");}catch(...){rejected=true;}
        Require(rejected,"rechazar componentes fisicos invalidos");
    }
    std::cout<<"PASS: escena, serializacion, prefabs e importador OBJ.\n";
}
LoadingValidation::LoadingValidation(Editor& e,Renderer& r,AssetManager& a,GLFWwindow* w,const std::filesystem::path& out)
    :editor(e),renderer(r),assets(a),window(w),output(out) {
    std::filesystem::create_directories(output);start=last=glfwGetTime();
}
bool LoadingValidation::AfterFrame(int width,int height) {
    const double now=glfwGetTime();maxGap=std::max(maxGap,now-last);last=now;++frames;
    Require(now-start<300,"la carga completa termina en menos de cinco minutos");
    if(editor.IsLoading())++loadingFrames;
    if(stage==0&&frames==10) {
        Require(editor.IsLoading(),"la precarga real ocupa varios fotogramas");
        renderer.Capture(output/"loading.tga",width,height);
        const double before=glfwGetTime();editor.CancelLoading();
        Require(glfwGetTime()-before<1,"cancelar un OBJ no bloquea el editor");
        stage=1;
    }else if(stage==1) {
        editor.RetryLoading();glfwSetWindowSize(window,1280,800);stage=2;
    }else if(stage==2&&!editor.IsLoading()) {
        Require(loadingFrames>10,"se siguen procesando eventos durante la carga");
        Require(assets.messages.empty(),"todos los recursos de la escena se cargan sin errores");
        stage=20;frames=0;
    }else if(stage==20&&frames>=3) {
        Require(renderer.Width()>0&&renderer.Height()>0,"viewport inicializado tras la carga");
        renderer.Capture(output/"ready.tga",width,height);
        std::cout<<"PASS: carga asincrona, cancelacion y cambio de tamano; "<<loadingFrames
                 <<" frames, "<<now-start<<" s, pausa maxima "<<maxGap<<" s.\n";
        editor.StartPlay();Require(editor.IsLoading(),"Play construye los colliders en segundo plano");stage=3;
    }else if(stage==3) {
        editor.CancelLoading();Require(!editor.IsPlaying()&&!editor.HasPlayer(),"cancelar Play restaura el editor");
        editor.StartPlay();stage=4;
    }else if(stage==4&&!editor.IsLoading()) {
        Require(editor.HasPlayer(),"Player construido tras la carga asincrona");
        for(int i=0;i<240;++i)editor.TickPlay(1.f/120.f);
        Require(editor.Player()->Grounded()&&editor.Player()->ColliderCount()>0,"Player apoyado sobre las colisiones cargadas");
        stage=5;
    }else if(stage==5) {
        renderer.Capture(output/"play.tga",width,height);
        Require(glGetError()==GL_NO_ERROR,"carga y primer render sin errores OpenGL");
        Require(maxGap<2,"el bucle de eventos no se bloquea durante dos segundos");
        const nlohmann::json report={{"frames",frames},{"loadingFrames",loadingFrames},{"seconds",now-start},
            {"maxFrameSeconds",maxGap},{"colliders",editor.Player()->ColliderCount()},
            {"grounded",editor.Player()->Grounded()},{"cancelAndRetry",true},{"cancelPlay",true}};
        Text(output/"loading.json",report.dump(2));
        std::cout<<"PASS: Play asincrono, cancelacion y Player sobre el suelo; pausa maxima "<<maxGap<<" s.\n";
        editor.StopPlay();return true;
    }
    return false;
}
void RunProjectChangeTests(Editor& current, const std::filesystem::path& folder)
{
    const std::filesystem::path first = folder / "ProjectSwitch" / "First";
    const std::filesystem::path second = folder / "ProjectSwitch" / "Second";
    std::filesystem::create_directories(first / "Assets/Scenes");
    std::filesystem::create_directories(second);
    const std::filesystem::path projectFile = second / "Second.zeal";
    Text(projectFile, R"({"formatVersion":1,"name":"Second"})");

    const std::filesystem::path sceneFile = first / "Assets/Scenes/Principal.zealscene";
    Scene original;
    original.Save(sceneFile);
    AssetManager assets(first);
    Editor editor(assets, current.renderer, current.engineRoot, sceneFile);

    editor.RequestProjectChange(projectFile);
    Require(editor.TakeApprovedProject().value().Root() == second, "cambio inmediato con escena guardada");
    editor.Remember();
    editor.scene.Add(GameObject{});
    editor.RequestProjectChange(projectFile);
    Require(!editor.TakeApprovedProject(), "el cambio espera confirmacion");
    editor.ResolveSceneChange(Editor::SceneChangeChoice::Cancel);
    Require(!editor.TakeApprovedProject() && editor.dirty && editor.scene.objects.size() == 1,
            "cancelar conserva la escena modificada");

    editor.RequestProjectChange(projectFile);
    editor.ResolveSceneChange(Editor::SceneChangeChoice::Discard);
    Require(editor.TakeApprovedProject().value().Root() == second && Scene::Load(sceneFile).objects.empty(),
            "descartar abre el destino sin escribir la escena");

    editor.RequestProjectChange(projectFile);
    editor.scene.objects.front().parent = editor.scene.objects.front().id;
    Require(!editor.ResolveSceneChange(Editor::SceneChangeChoice::Save) && !editor.TakeApprovedProject(),
            "un fallo al guardar mantiene abierto el proyecto");
    editor.scene.objects.front().parent = 0;
    editor.ResolveSceneChange(Editor::SceneChangeChoice::Save);
    Require(editor.TakeApprovedProject().value().Root() == second && Scene::Load(sceneFile).objects.size() == 1,
            "guardar escribe en el proyecto de origen antes de cambiar");
    const std::filesystem::path third = folder / "ProjectSwitch" / "New Project";
    editor.Remember();
    editor.RequestNewProject(third);
    Require(!editor.TakeApprovedProject() && !std::filesystem::exists(third),
            "creating a project waits for confirmation");
    editor.ResolveSceneChange(Editor::SceneChangeChoice::Cancel);
    Require(!editor.TakeApprovedProject() && !std::filesystem::exists(third),
            "cancelling creates no files");

    editor.RequestNewProject(third);
    editor.ResolveSceneChange(Editor::SceneChangeChoice::Save);
    const std::optional<Project> created = editor.TakeApprovedProject();
    Require(created && created->Root() == third && created->Name() == "New Project", "project descriptor was created");
    Require(std::filesystem::is_directory(third / "Scripts"), "project has a scripts folder");

    const std::filesystem::path newScene = third / "Assets/Scenes/Principal.zealscene";
    AssetManager newAssets(third);
    Editor newEditor(newAssets, current.renderer, current.engineRoot, newScene);
    Require(newEditor.scene.objects.empty(), "new project starts with a blank scene");
    newEditor.AddMesh("builtin:cube", {0.f, 0.f, 0.f});
    newEditor.SaveScene();
    const Project reopened = Project::Open(third / "New Project.zeal");
    Require(reopened.Root() == third && Scene::Load(newScene).objects.size() == 1, "project reopens with the saved cube");
    newEditor.RequestNewProject(third);
    Require(!newEditor.TakeApprovedProject() && Scene::Load(newScene).objects.size() == 1,
            "creating an existing project preserves its files");
    std::cout << "PASS: project switch, create, cancel, save, reopen and name collision.\n";
}

void RunEditorTests(Editor& editor,Renderer& renderer,AssetManager& assets,const std::filesystem::path& folder) {
    RunProjectChangeTests(editor, folder);
    const auto original=editor.scene;const auto selected=editor.selected;
    editor.scene=Scene{};
    GameObject parent;parent.transform.position={10,2,1};parent.transform.rotation.y=90.f;parent.transform.scale={2,3,4};
    GameObject child;child.parent=editor.scene.Add(parent);child.scripts={"Rotator"};
    const uint32_t childId=editor.scene.Add(child);
    ScriptTransform bound(editor.scene,childId);
    bound.position=Vector3(6,4,-2);
    Require(Vector3::Distance(bound.position,Vector3(6,4,-2))<.0001f,"posicion mundial con padre rotado y escalado");
    bound.localPosition=Vector3(1,0,0);
    Require(Vector3::Distance(bound.position,Vector3(10,2,-1))<.0001f,"posicion local respecto al padre");
    editor.StartPlay();editor.TickPlay(.5f);
    Require(std::abs(editor.RenderScene().Find(childId)->transform.rotation.y-45.f)<.001f,"Rotator gira a 90 grados por segundo");
    Require(editor.RenderScene().Find(child.parent)->transform.rotation.y==90.f,"Rotator afecta solo a su objeto");
    editor.StopPlay();
    Require(editor.scene.Find(childId)->transform.rotation.y==0.f,"Stop recupera la rotacion de edicion");
    editor.scene=original;
    const size_t count=editor.scene.objects.size();
    editor.DuplicateSelection();const auto duplicate=editor.selected;
    Require(editor.scene.objects.size()==count+1&&duplicate!=selected,"duplicar sin reutilizar ID");
    Require(editor.scene.Find(duplicate)->mesh==editor.scene.Find(selected)->mesh,"geometria compartida");
    editor.DeleteSelection();
    Require(!editor.scene.Find(duplicate)&&editor.scene.Find(selected),"borrar sin afectar el original");
    editor.Undo();Require(editor.scene.Find(duplicate)!=nullptr,"deshacer borrado");
    editor.Undo();Require(editor.scene.objects.size()==count,"deshacer duplicado");
    editor.Redo();Require(editor.scene.objects.size()==count+1,"rehacer duplicado");
    editor.scene=original;editor.selected=selected;
    const auto created=editor.AddMesh("builtin:cube",{0,0,0});
    Require(editor.scene.Find(created)->collider.has_value(),"nuevos cubos incluyen collider");
    const auto playerID=editor.CreatePlayer();const auto* player=editor.scene.Find(playerID);
    Require(player->player&&player->camera&&player->camera->main&&player->mesh.empty(),"crear Player con camara principal y capsula");
    size_t mainCameras=0;for(const auto& o:editor.scene.objects)if(o.camera&&o.camera->main)++mainCameras;
    Require(mainCameras==1,"crear jugador establece una sola camara principal");
    editor.scene=original;editor.selected=selected;
    Scene test;GameObject cube;cube.name="Picking";const auto id=test.Add(cube);
    EditorCamera camera;camera.position={0,0,5};camera.LookAt({0,0,0});
    renderer.Resize(256,256);renderer.Draw(test,assets,camera,0,false);
    Require(renderer.Pick(128,128)==id,"seleccion GPU del objeto visible");
    Require(renderer.Pick(-1,20)==0&&renderer.Pick(500,500)==0,"seleccion fuera del viewport");
    test.Find(id)->visible=false;renderer.Draw(test,assets,camera,0,false);
    Require(renderer.Pick(128,128)==0,"objeto oculto no seleccionable");
    test.Find(id)->visible=true;test.Find(id)->transform.position={4,0,0};renderer.Draw(test,assets,camera,0,false);
    Require(renderer.Pick(128,128)==0,"transformacion propia aplicada al renderizado");
    test.Find(id)->transform.position={0,0,0};test.lighting.mode=LightingMode::Session09;
    test.lighting.position={0,0,1};renderer.Draw(test,assets,camera,0,false);
    std::vector<unsigned char> pixels(256*256*4);
    auto sample=[&]() {
        glBindTexture(GL_TEXTURE_2D,renderer.ColorTexture());
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,0);
        return pixels[(128*256+128)*4]/255.f;
    };
    const float centroid=.5f*.33f;
    const float dz=1.f-1.5f*.33f;
    const float expected=dz/std::sqrt(dz*dz+2.f*centroid*centroid);
    Require(std::abs(sample()-expected)<2.f/255.f,"luz puntual sin ambiente ni gamma coincide con el calculo Sesion09");
    Require(renderer.Pick(128,128)==id,"seleccion GPU con geometry shader de Sesion09");
    test.lighting.position={0,0,-1};renderer.Draw(test,assets,camera,0,false);
    Require(sample()<1.f/255.f,"cara sin iluminar conserva el negro original");
    std::cout<<"PASS: iluminacion Sesion09 contrastada con su formula y luz desplazada.\n";
    renderer.Resize(640,320);renderer.Draw(original,assets,editor.camera,selected,true);
    RunOpenGL46Tests(renderer);
    Require(glGetError()==GL_NO_ERROR,"OpenGL sin errores en las pruebas");
    editor.scene.Save(folder/"editor.zealscene");
    Require(Scene::Load(folder/"editor.zealscene").objects.size()==count,"escena del editor persistente");
    std::cout<<"PASS: duplicado, borrado, deshacer/rehacer, picking y viewport OpenGL.\n";
}

InputValidation::InputValidation(Editor& e):editor(e),original(e.scene),camera(e.camera),selection(e.selected),count(e.scene.objects.size()){aa4=e.scene.lighting.mode==LightingMode::AA4&&e.scene.dayNight.enabled;}
void InputValidation::BeforeFrame(int frame) {
    auto& io=ImGui::GetIO();
    auto shortcut=[&](ImGuiKey key,bool down){
        io.AddKeyEvent(ImGuiMod_Ctrl,down);io.AddKeyEvent(ImGuiKey_LeftCtrl,down);io.AddKeyEvent(key,down);
    };
    if(frame==10)shortcut(ImGuiKey_D,true);if(frame==11)shortcut(ImGuiKey_D,false);
    if(frame==14)shortcut(ImGuiKey_Z,true);if(frame==15)shortcut(ImGuiKey_Z,false);
    if(frame==18)shortcut(ImGuiKey_Y,true);if(frame==19)shortcut(ImGuiKey_Y,false);
    if(frame==22)io.AddKeyEvent(ImGuiKey_Delete,true);if(frame==23)io.AddKeyEvent(ImGuiKey_Delete,false);
    // Drag the first resource row into the viewport through ImGui's event queue.
    if(frame==28){io.AddMousePosEvent(345,810);io.AddMouseButtonEvent(0,true);}
    if(frame==29)io.AddMousePosEvent(352,802);
    if(frame==30){
        const auto origin=editor.ViewportOrigin(),size=editor.ViewportSize();
        destination={origin.x+size.x*.38f,origin.y+size.y*.65f};
        io.AddMousePosEvent(destination.x,destination.y);
    }
    if(frame==32)io.AddMouseButtonEvent(0,false);
    if(frame==36){
        io.AddMousePosEvent(destination.x,destination.y);
        io.AddMouseButtonEvent(1,true);io.AddKeyEvent(ImGuiKey_W,true);
    }
    if(frame==42){io.AddMouseButtonEvent(1,false);io.AddKeyEvent(ImGuiKey_W,false);}
    if(aa4) {
        if(frame==48){io.AddMousePosEvent(33,52);io.AddMouseButtonEvent(0,true);}
        if(frame==49)io.AddMouseButtonEvent(0,false);
        if(frame==54){io.AddMousePosEvent(destination.x,destination.y);io.AddKeyEvent(ImGuiKey_F,true);}
        if(frame==55)io.AddKeyEvent(ImGuiKey_F,false);
        if(frame==56)editor.TickPlay(30);
        if(frame==60){io.AddMousePosEvent(33,52);io.AddMouseButtonEvent(0,true);}
        if(frame==61)io.AddMouseButtonEvent(0,false);
        if(frame==68){io.AddMousePosEvent(1216,359);io.AddMouseButtonEvent(0,true);}
        if(frame==69)io.AddMouseButtonEvent(0,false);
        if(frame==72){io.AddMousePosEvent(1293,359);io.AddMouseButtonEvent(0,true);}
        if(frame==73)io.AddMouseButtonEvent(0,false);
    }
}
void InputValidation::AfterFrame(int frame) {
    if(frame==13)Require(editor.scene.objects.size()==count+1,"Ctrl+D en la interfaz");
    if(frame==17)Require(editor.scene.objects.size()==count,"Ctrl+Z en la interfaz");
    if(frame==21)Require(editor.scene.objects.size()==count+1,"Ctrl+Y en la interfaz");
    if(frame==26)Require(editor.scene.objects.size()==count,"Supr en la interfaz");
    if(frame==35)Require(editor.scene.objects.size()==count+1,"arrastrar un modelo desde Recursos a Escena");
    if(aa4&&frame==53)Require(editor.IsPlaying(),"boton Play de la interfaz");
    if(aa4&&frame==57) {
        bool enabled=false;for(const auto& object:editor.RenderScene().objects)
            if(object.light&&object.light->followCamera&&object.light->enabled)enabled=true;
        Require(enabled,"F activa la linterna durante Play");
        Require(editor.RenderScene().dayNight.angle>179.f&&editor.RenderScene().dayNight.angle<190.f,"vista de juego nocturna con linterna");
        Require(editor.scene.dayNight.angle==0,"Play deja intacta la hora del mapa");
    }
    if(aa4&&frame==65)Require(!editor.IsPlaying(),"boton Stop de la interfaz");
    if(aa4&&frame==70)Require(editor.scene.dayNight.angle>79.f&&editor.scene.dayNight.angle<81.f,"preset Atardecer de la interfaz");
    if(aa4&&frame==75)Require(editor.scene.dayNight.angle>179.f&&editor.scene.dayNight.angle<181.f,"preset Noche de la interfaz");
    if(aa4&&frame==78) {
        editor.scene=original;editor.camera=camera;editor.selected=selection;
        std::cout<<"PASS: botones Play/Stop, tecla de linterna y preset Noche reales.\n";
    }
    if(frame==44) {
        Require(glm::length(editor.camera.position-camera.position)>.05f,"navegacion con raton derecho y WASD");
        editor.scene=original;editor.camera=camera;editor.selected=selection;
        std::cout<<"PASS: atajos, arrastre real de recursos y navegacion de camara.\n";
    }
}

void RunAA4Tests(Editor& editor,Renderer& renderer,AssetManager& assets,const std::filesystem::path& folder) {
    const auto original=editor.scene;const auto selected=editor.selected;const auto savedCamera=editor.camera;
    auto imported=CreateAA4Scene();
    Require(imported.objects.size()==28,"escena AA4 completa con 21 modelos, Sol/Luna, suelo, camara y linterna");
    for(const char* name:{"troll","rock","Primarina","TapuFini","Sun","Moon"}) {
        const auto key=std::string("Assets/AA4/Modelos/")+name+".obj";
        Require(assets.GetModel(key).VertexCount()>36,"modelo AA4 importado sin sustitucion por cubo");
        assets.GetTexture(std::string("Assets/AA4/Texturas/")+name+".png");
    }
    auto night=imported;night.UpdateDayNight(30);
    Require(!night.Find(night.dayNight.sun)->light->enabled&&night.Find(night.dayNight.moon)->light->enabled,"Sol/Luna cambian al llegar la noche");
    Require(night.lighting.ambientIntensity<imported.lighting.ambientIntensity&&night.lighting.ambientIntensity>0&&
            imported.lighting.ambientIntensity<.25f,"ambiente moderado de dia y tenue de noche");
    const auto noon=imported;
    auto sunset=imported;sunset.dayNight.angle=80;sunset.UpdateDayNight(0);
    Require(sunset.Find(sunset.dayNight.sun)->light->intensity<noon.Find(noon.dayNight.sun)->light->intensity&&
            sunset.Find(sunset.dayNight.sun)->light->color.b<noon.Find(noon.dayNight.sun)->light->color.b,
            "el Sol baja de intensidad y se vuelve calido al atardecer");
    auto closeLighting=[](const Scene& a,const Scene& b) {
        return glm::length(a.lighting.ambientColor-b.lighting.ambientColor)<.002f&&
            glm::length(a.lighting.background-b.lighting.background)<.002f&&
            std::abs(a.lighting.ambientIntensity-b.lighting.ambientIntensity)<.002f&&
            std::abs(a.Find(a.dayNight.sun)->light->intensity-b.Find(b.dayNight.sun)->light->intensity)<.002f&&
            std::abs(a.Find(a.dayNight.moon)->light->intensity-b.Find(b.dayNight.moon)->light->intensity)<.002f;
    };
    for(float angle:{glm::degrees(std::acos(.7f)),glm::degrees(std::acos(.2f)),
                     glm::degrees(std::acos(-.2f)),90.f,270.f}) {
        auto before=imported,after=imported;before.dayNight.angle=angle-.001f;after.dayNight.angle=angle+.001f;
        before.UpdateDayNight(0);after.UpdateDayNight(0);
        Require(closeLighting(before,after),"colores e intensidades sin saltos en horizontes y antiguos umbrales");
    }
    auto end=imported;end.dayNight.angle=359.999f;end.UpdateDayNight(0);
    Require(closeLighting(imported,end),"transicion continua al reiniciar el ciclo");
    Require(imported.dayNight.angle==0&&imported.Find(imported.dayNight.sun)->light->enabled,
            "evaluar otras fases no cambia la escena original");
    const auto moonWorld=night.WorldMatrix(night.dayNight.moon);
    const auto visualWorld=night.WorldMatrix(night.dayNight.moonVisual);
    Require(glm::length(glm::vec3(moonWorld[3]-visualWorld[3]))<.001f,"modelo lunar sigue a su luz");
    imported.Save(folder/"aa4.zealscene");const auto loaded=Scene::Load(folder/"aa4.zealscene");
    Require(loaded.objects.size()==28&&loaded.dayNight.enabled&&loaded.dayNight.radius==40,"persistencia del mapa y ciclo AA4");
    Require(loaded.Find(loaded.dayNight.sunVisual)->transform.scale.x==.0001f,"escala diminuta del Sol preservada");
    Scene hierarchy;GameObject parent;parent.name="Parent";parent.mesh.clear();parent.transform.position={5,2,1};
    const auto parentId=hierarchy.Add(parent);
    GameObject child;child.name="Child";child.transform.position={1,0,0};const auto childId=hierarchy.Add(child);
    const auto before=hierarchy.WorldMatrix(childId);
    Require(hierarchy.SetParent(childId,parentId),"crear jerarquia conservando la posicion");
    Require(glm::length(glm::vec3(hierarchy.WorldMatrix(childId)[3]-before[3]))<.001f,"reparentado conserva posicion mundial");
    Require(!hierarchy.SetParent(parentId,childId),"rechazo de ciclos de parentesco");
    Require(hierarchy.Remove(parentId)&&hierarchy.objects.empty(),"eliminar padre elimina descendientes");
    editor.scene=imported;uint32_t cameraId=0,floorId=0;
    for(const auto& o:imported.objects){if(o.camera)cameraId=o.id;if(o.name=="Suelo AA4")floorId=o.id;}
    editor.selected=cameraId;editor.DuplicateSelection();const auto cloneId=editor.selected;
    Require(editor.scene.objects.size()==30&&!editor.scene.Find(cloneId)->camera->main,"duplicar camara y sus hijos sin duplicar Main Camera");
    bool clonedChild=false;for(const auto& o:editor.scene.objects)if(o.parent==cloneId&&o.light)clonedChild=true;
    Require(clonedChild,"linterna duplicada conserva padre nuevo");
    editor.DeleteSelection();Require(editor.scene.objects.size()==28,"eliminar copia con hijos");
    editor.scene=imported;editor.scene.Find(cameraId)->transform.scale=glm::vec3(2);
    editor.selected=floorId;editor.StartPlay();editor.TickPlay(30);
    Require(editor.IsPlaying()&&editor.RenderScene().dayNight.angle>179,"Play actualiza copia del mundo");
    Require(editor.scene.dayNight.angle==0&&editor.scene.Find(editor.scene.dayNight.sun)->light->enabled,"Play no modifica el mapa del editor");
    Require(editor.camera.fov==60&&editor.camera.position.y==.5f,"Play usa la camara original AA4");
    Require(std::abs(editor.RenderScene().Find(cameraId)->transform.scale.x-2.f)<.001f,"Play conserva la escala de la entidad camara");
    editor.StopPlay();
    Require(!editor.IsPlaying()&&glm::length(editor.camera.position-savedCamera.position)<.001f,"Stop recupera la camara de edicion");
    Scene test;test.lighting.mode=LightingMode::AA4;test.lighting.ambientColor=glm::vec3(.1f);test.lighting.ambientIntensity=1;
    GameObject cube;cube.name="AA4 sample";const auto cubeId=test.Add(cube);
    GameObject light;light.name="Directional";light.mesh.clear();light.light=LightComponent{};
    light.light->color={.2f,.4f,.6f};light.light->intensity=.5f;const auto lightId=test.Add(light);
    EditorCamera camera;camera.position={0,0,5};camera.LookAt({0,0,0});renderer.Resize(256,256);
    std::vector<unsigned char> pixels(256*256*4);
    auto sample=[&]() {
        renderer.Draw(test,assets,camera,0,false);glBindTexture(GL_TEXTURE_2D,renderer.ColorTexture());
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,0);
        const size_t i=(128*256+128)*4;
        return glm::vec3(pixels[i],pixels[i+1],pixels[i+2])/255.f;
    };
    const auto color=sample();
    // Independent sRGB reference: decode colors, sum the two linear light contributions, encode once.
    Require(glm::length(color-glm::vec3(.177641f,.306419f,.448324f))<.012f,
            "luces y colores se combinan en espacio lineal y se muestran en sRGB");
    Require(renderer.Pick(128,128)==cubeId,"picking compatible con AA4");
    const auto surface=renderer.SurfacePoint(128,128,camera);
    Require(surface&&std::abs(surface->z-.5f)<.002f,"colocacion lee superficie real del objeto");
    test.Find(cubeId)->meshVisible=false;sample();
    Require(renderer.Pick(128,128)==0,"modelo de colision no se dibuja ni participa en picking");
    test.Find(cubeId)->meshVisible=true;test.Find(cubeId)->alphaCutoff=.5f;test.Find(cubeId)->color.a=0;
    sample();Require(renderer.Pick(128,128)==0,"recorte alfa descarta color, profundidad y picking");
    test.Find(cubeId)->alphaCutoff=0;test.Find(cubeId)->color.a=1;
    test.lighting.ambientIntensity=0;auto& component=*test.Find(lightId)->light;
    component.type=LightType::Spot;component.color=glm::vec3(1);component.intensity=1;component.range=15;
    test.Find(lightId)->transform.position={0,0,3};
    Require(std::abs(sample().r-.954687f)<.012f,"linterna ilumina dentro del cono con altas luces suaves");
    component.innerAngle=5;test.Find(lightId)->transform.rotation.y=10;
    const float centerFalloff=sample().r;
    test.Find(lightId)->transform.rotation.y=12;
    const float edgeFalloff=sample().r;
    Require(centerFalloff>.8f&&centerFalloff<.9f&&edgeFalloff>.5f&&edgeFalloff<centerFalloff-.05f,
            "linterna se desvanece de forma continua entre los dos conos");
    test.Find(lightId)->transform.rotation.y=20;
    Require(sample().r<.001f,"fuera del cono no hay luz");
    component.innerAngle=component.outerAngle;test.Find(lightId)->transform.rotation.y=0;
    Require(sample().r>.94f,"conos coincidentes no producen smoothstep indefinido");
    component.enabled=false;Require(sample().r<.001f,"linterna desactivada no deja luz residual");
    component.enabled=true;component.type=LightType::Point;component.range=5;test.Find(lightId)->transform.rotation=glm::vec3(0);
    Require(std::abs(sample().r-.537099f)<.012f,"luz puntual con alcance y conversion sRGB");
    test.Remove(lightId);
    for(int i=0;i<9;++i){light.light->intensity=.05f;light.light->color=glm::vec3(1);test.Add(light);}
    Require(std::abs(sample().r-.665185f)<.012f,"limite de luces se respeta sin desbordar arrays del shader");
    AssetManager fixtureAssets(folder);
    fixtureAssets.GetModel("seam.obj");
    fixtureAssets.SetNormalsMode("seam.obj",NormalsMode::Smooth);
    Require(fixtureAssets.GetNormalsMode("seam.obj")==NormalsMode::Smooth&&fixtureAssets.GetModel("seam.obj").VertexCount()==6,
            "cambiar importacion regenera la malla compartida");
    {AssetManager reopened(folder);Require(reopened.GetNormalsMode("seam.obj")==NormalsMode::Smooth,
            "configuracion de normales persistente");}
    fixtureAssets.SetNormalsMode("seam.obj",NormalsMode::Preserve);
    {AssetManager reopened(folder);Require(reopened.GetNormalsMode("seam.obj")==NormalsMode::Preserve,
            "configuracion de importacion admite reemplazo atomico");}
    for(const char* rockPath:{"Assets/AA4/Modelos/rock.obj","Assets/Modelos/rock.obj"}) {
        const auto baked=ReadOBJ(assets.Path(rockPath));
        const auto recalculated=ReadOBJ(assets.Path(rockPath),NormalsMode::Smooth);
        Require(baked.size()==recalculated.size(),"roca corregida conserva todos sus vertices");
        for(size_t i=0;i<baked.size();++i)
            Require(glm::length(baked[i].normal-recalculated[i].normal)<.00001f&&
                    std::abs(glm::length(baked[i].normal)-1.f)<.00001f,
                    "roca contiene normales suaves correctas aun sin opciones de importacion");
        Require(assets.GetNormalsMode(rockPath)==NormalsMode::Preserve,
                "roca utiliza las normales ya corregidas del OBJ");
    }
    Require(assets.GetNormalsMode("Assets/AA4/Modelos/troll.obj")==NormalsMode::Preserve,
            "otros modelos conservan sus normales");

    // A triangle whose interpolated normal is shorter than one at the center.
    Text(folder/"gradient.obj","v -1 -1 0\nv 1 -1 0\nv 0 2 0\n"
        "vn .8660254 0 .5\nvn -.8660254 0 .5\nvn 0 0 1\nf 1//1 2//2 3//3\n");
    Scene gradient;gradient.lighting.mode=LightingMode::AA4;gradient.lighting.ambientIntensity=0;
    GameObject triangle;triangle.mesh="gradient.obj";gradient.Add(triangle);
    GameObject whiteLight;whiteLight.mesh.clear();whiteLight.light=LightComponent{};const auto whiteLightId=gradient.Add(whiteLight);
    auto fixtureSample=[&]() {
        renderer.Draw(gradient,fixtureAssets,camera,0,false);
        glBindTexture(GL_TEXTURE_2D,renderer.ColorTexture());
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,0);
        return pixels[(128*256+128)*4]/255.f;
    };
    Require(std::abs(fixtureSample()-.954687f)<.012f,"normal interpolada se normaliza por fragmento");
    gradient.lighting.mode=LightingMode::Session09;gradient.lighting.position={0,0,10};
    Require(fixtureSample()>.99f,"Sesion09 tambien normaliza la normal interpolada");
    gradient.lighting.mode=LightingMode::AA4;
    gradient.Find(whiteLightId)->light->intensity=3;
    Require(fixtureSample()>.98f&&fixtureSample()<1.f,"altas luces conservan detalle sin recorte brusco");

    const unsigned char grayTga[]={0,0,2,0,0,0,0,0,0,0,0,0,1,0,1,0,24,32,128,128,128};
    {std::ofstream out(folder/"gray.tga",std::ios::binary);
     out.write(reinterpret_cast<const char*>(grayTga),sizeof(grayTga));}
    auto srgb=fixtureAssets.GetTexture("gray.tga"),raw=fixtureAssets.GetTexture("gray.tga",false);
    GLint format=0;glBindTexture(GL_TEXTURE_2D,srgb);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
    Require(format==GL_SRGB8_ALPHA8,"texturas de color usan sRGB");
    glBindTexture(GL_TEXTURE_2D,raw);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
    Require(format==GL_RGBA8&&raw!=srgb,"Sesion09 dispone de su textura original sin conversion");
    gradient.objects.front().texture="gray.tga";gradient.Remove(whiteLightId);
    gradient.lighting.ambientColor=glm::vec3(1);gradient.lighting.ambientIntensity=.5f;
    Require(std::abs(fixtureSample()-.362249f)<.012f,"textura gris recibe media luz en espacio lineal");
    gradient.objects.front().texture.clear();gradient.lighting.ambientIntensity=0;
    gradient.objects.front().emission=1;
    Require(std::abs(fixtureSample()-.954687f)<.012f,"material emisivo visible sin luces");
    gradient.objects.front().emission=0;
    Require(fixtureSample()<.001f,"material normal sin luz permanece oscuro");
    Require(glGetError()==GL_NO_ERROR,"AA4 sin errores OpenGL");
    editor.scene=original;editor.selected=selected;editor.camera=savedCamera;
    std::cout<<"PASS: escena AA4 completa, luces, jerarquia, ciclo dia/noche y Play/Stop.\n";
}

FPSInputValidation::FPSInputValidation(Editor& e,const std::filesystem::path& root,GLFWwindow* w):
    editor(e),original(e.scene),sector(Scene::Load(root/"Assets/Scenes/Sector09_Entrenamiento.zealscene")),editCamera(e.camera),selection(e.selected),window(w){}
void FPSInputValidation::BeforeFrame(int frame) {
    auto& io=ImGui::GetIO();
    auto click=[&](float x,float y,bool down){io.AddMousePosEvent(x,y);io.AddMouseButtonEvent(0,down);};
    if(frame==0){editor.scene=sector;editor.selected=0;editor.AttachWindow(nullptr);}
    if(frame==2)click(33,52,true);if(frame==3)click(33,52,false);
    if(frame==8||frame==194){const auto o=editor.ViewportOrigin(),s=editor.ViewportSize();target={o.x+s.x*.5f,o.y+s.y*.5f};click(target.x,target.y,true);}
    if(frame==10||frame==196)io.AddMouseButtonEvent(0,false);
    if(frame==14)io.AddKeyEvent(ImGuiKey_W,true);if(frame==50)io.AddKeyEvent(ImGuiKey_W,false);
    if(frame==53)io.AddKeyEvent(ImGuiKey_R,true);if(frame==54)io.AddKeyEvent(ImGuiKey_R,false);
    if(frame==60)io.AddKeyEvent(ImGuiKey_Space,true);if(frame==61)io.AddKeyEvent(ImGuiKey_Space,false);
    if(frame==124){io.AddKeyEvent(ImGuiMod_Ctrl,true);io.AddKeyEvent(ImGuiKey_LeftCtrl,true);}
    if(frame==140){io.AddKeyEvent(ImGuiMod_Ctrl,false);io.AddKeyEvent(ImGuiKey_LeftCtrl,false);}
    if(frame==164)io.AddKeyEvent(ImGuiKey_Escape,true);if(frame==165)io.AddKeyEvent(ImGuiKey_Escape,false);
    if(frame==170)io.AddKeyEvent(ImGuiKey_W,true);if(frame==185)io.AddKeyEvent(ImGuiKey_W,false);
    if(frame==200)editor.AttachWindow(window); // A hidden test window has no native focus.
    if(frame==216)click(33,52,true);if(frame==217)click(33,52,false);
}
void FPSInputValidation::AfterFrame(int frame) {
    auto& io=ImGui::GetIO();const auto* player=editor.Player();
    if(frame==6)Require(editor.IsPlaying()&&player,"boton Play crea controlador FPS");
    if(frame==12){Require(io.ConfigFlags&ImGuiConfigFlags_NoMouse,"click captura controles FPS");start=player->Feet();}
    if(frame==52){Require(glm::length(player->Feet()-start)>1.f,"W mueve el jugador capturado");Require(glm::length(editor.camera.position-player->Eye())<.001f,"camara sigue ojos de la capsula");}
    if(frame==57){Require(glm::length(player->Feet()-start)<.06f,"R recupera spawn");}
    if(frame==80)Require(player->Feet().y-start.y>.8f,"Espacio salta mediante eventos de interfaz");
    if(frame==120)Require(player->Grounded(),"jugador aterriza en la plataforma");
    if(frame==136)Require(player->Crouched()&&player->Eye().y-player->Feet().y<1.11f,"Ctrl agacha forma y ojos");
    if(frame==160)Require(!player->Crouched(),"soltar Ctrl levanta jugador");
    if(frame==169){Require(!(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"Esc libera el raton");released=player->Feet();}
    if(frame==190)Require(glm::length(player->Feet()-released)<.015f,"W no mueve al jugador sin captura");
    if(frame==198)Require(io.ConfigFlags&ImGuiConfigFlags_NoMouse,"recapturar tras Escape");
    if(frame==202){Require(!(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"perder foco libera controles");Require(glfwGetInputMode(window,GLFW_CURSOR)==GLFW_CURSOR_NORMAL,"cursor nativo restaurado");}
    if(frame==220){
        Require(!editor.IsPlaying()&&!editor.HasPlayer(),"Stop destruye el controlador");
        uint32_t id=0;for(const auto& o:sector.objects)if(o.player)id=o.id;
        Require(editor.scene.Find(id)->transform.position==sector.Find(id)->transform.position,"Play no modifica el spawn de edicion");
        Require(glm::length(editor.camera.position-editCamera.position)<.001f,"Stop recupera camara de edicion");
        editor.scene=original;editor.camera=editCamera;editor.selected=selection;
        std::cout<<"PASS: controles FPS reales, salto, agachado, captura, Escape, foco y Play/Stop.\n";
    }
}
