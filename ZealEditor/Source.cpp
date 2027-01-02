#include "../EngineRuntimeZeal/ZealConstants.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include "Editor.h"
#include "Panels/AnimationPanel.h"
#include "GamePackager.h"
#include "Project.h"
#include "../EngineRuntimeZeal/CrashHandler.h"
#include "../EngineRuntimeZeal/EngineAPI.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
// Prefer discrete GPU over integrated graphics on dual-GPU Windows laptops (Optimus / Switchable Graphics)
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace {

void LoadEditorLayout(const std::filesystem::path& path) {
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
    return Zeal::Platform::ExecutableDirectory();
}

std::filesystem::path FindProject() {
    const auto exe = ExecutableFolder();
    std::filesystem::path probe = exe;
    for (int depth = 0; depth < 5; ++depth) {
        const auto editorDir = probe / "ZealEditor";
        if (std::filesystem::exists(editorDir / "Shaders/Scene.vert") &&
            (std::filesystem::exists(editorDir / "ZealEditor.vcxproj") ||
             std::filesystem::exists(probe / "CMakeLists.txt"))) {
            return editorDir; // Keep authoring data outside disposable build folders.
        }
        if (!probe.has_parent_path() || probe.parent_path() == probe) break;
        probe = probe.parent_path();
    }
    for (const auto& candidate : {exe, std::filesystem::current_path()}) {
        if (std::filesystem::exists(candidate / "Shaders/Scene.vert")) return candidate;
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
                                       const std::string& requestedScene) const {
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
    GLFWwindow* window = nullptr;
    bool glfw = false, imgui = false, platform = false, backend = false;
    ~Runtime() {
        if (backend) ImGui_ImplOpenGL3_Shutdown();
        if (platform) ImGui_ImplGlfw_Shutdown();
        if (imgui) ImGui::DestroyContext();
        if (window) glfwDestroyWindow(window);
        if (glfw) glfwTerminate();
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
    if (major < ZealConstants::OpenGL::Major || (major == ZealConstants::OpenGL::Major && minor < ZealConstants::OpenGL::Minor)) {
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

void BakeProjectAnimation(const std::filesystem::path& projectRoot, const std::string& reference) {
    AssetManager assets(projectRoot);
    const std::filesystem::path path = assets.Path(reference);
    if (path.extension() != ".zealanim")
        throw std::runtime_error("Expected a .zealanim clip");
    AnimationDocument document = AnimationDocument::Load(path);
    if (document.model.empty() || !document.layers.empty())
        throw std::runtime_error("The clip needs a model and cannot contain graph layers.");
    const SkinnedModelAsset model = LoadGltfSkinnedAsset(assets.Path(document.model));
    if (!document.clip.voice.empty()) {
        document.clip.analysis = AnalyzeDialogue(assets.Path(document.clip.voice));
        document.clip.duration = std::max(document.clip.duration, document.clip.analysis.keys.back().time);
    }
    BakeAnimation(document, model);
    document.Save(path);
    std::cout << "Baked " << reference << " | Bones=" << document.clip.baked.size()
              << " | Lip keys=" << document.clip.analysis.keys.size() << '\n';
}

void ProbeOpenGL46Capabilities(Renderer& renderer) {
    const GraphicsCapabilities& caps = renderer.Capabilities();
    if (!caps.computeShaders || !caps.directStateAccess) {
        throw std::runtime_error("OpenGL 4.6 Compute Shaders or DSA not available.");
    }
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
        GLint ok = 0;
        glGetShaderiv(cs, GL_COMPILE_STATUS, &ok);
        if (ok != GL_TRUE) throw std::runtime_error("Compute shader 460 compilation failed.");

        program = glCreateProgram();
        glAttachShader(program, cs);
        glLinkProgram(program);
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (ok != GL_TRUE) throw std::runtime_error("Compute shader 460 link failed.");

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
        if (output[0] != 3u || output[1] != 5u || output[2] != 7u || output[3] != 9u ||
            glGetError() != GL_NO_ERROR) {
            throw std::runtime_error("Compute shader 460 SSBO/DSA probe failed.");
        }
    } catch (...) {
        if (ssbo) glDeleteBuffers(1, &ssbo);
        if (program) glDeleteProgram(program);
        if (cs) glDeleteShader(cs);
        throw;
    }
    glDeleteBuffers(1, &ssbo);
    glDeleteProgram(program);
    glDeleteShader(cs);

    // Verify end-to-end GPU octahedral impostor bake + CSM shadow + PBR impostor render
    const std::filesystem::path impTempDir = std::filesystem::temp_directory_path() /
        ("ZealGlImpostorProbe-" + std::to_string(Zeal::Platform::ProcessId()));
    struct ImpTempGuard {
        std::filesystem::path dir;
        ~ImpTempGuard() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } impGuard{ impTempDir };

    std::filesystem::create_directories(impTempDir / "Assets");
    AssetManager probeAssets(impTempDir);
    ImpostorBakeSettings bakeSettings;
    bakeSettings.gridSize = 8;
    bakeSettings.atlasSize = 512;
    bakeSettings.hemiOctahedron = true;
    ImpostorAsset baked;
    if (!renderer.BakeImpostorForMesh("builtin:cube", probeAssets, bakeSettings, baked) ||
        probeAssets.GetImpostor("builtin:cube") == nullptr) {
        throw std::runtime_error("GPU Octahedral Impostor bake probe failed.");
    }

    Scene probeScene;
    GameObject cubeObj;
    cubeObj.name = "ImpostorProbeCube";
    cubeObj.mesh = "builtin:cube";
    cubeObj.transform.position = { 0.0f, 0.5f, 0.0f };
    probeScene.Add(cubeObj);

    const bool prevForce = renderer.forceImpostors;
    const bool prevGpu = renderer.gpuDrivenEnabled;
    const bool prevFrustum = renderer.gpuFrustumCulling;
    const bool prevHiZ = renderer.gpuHiZCulling;
    renderer.Resize(256, 256);
    renderer.gpuDrivenEnabled = true;
    renderer.gpuFrustumCulling = true;
    renderer.gpuHiZCulling = true;
    renderer.forceImpostors = true;
    EditorCamera probeCam;
    probeCam.position = { 3.0f, 2.5f, 4.0f };
    probeCam.LookAt({ 0.0f, 0.5f, 0.0f });
    renderer.Draw(probeScene, probeAssets, probeCam, 0, false);
    glFinish();
    renderer.Draw(probeScene, probeAssets, probeCam, 0, false);
    if (renderer.Stats().impostorDraws == 0 || glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("GPU Octahedral Impostor render/shadow probe failed.");
    }

    // Verify GPU-Driven Frustum Culling, Hi-Z Occlusion Culling behind a wall, and MultiDrawIndirect
    probeAssets.DeleteImpostor("builtin:cube");
    renderer.forceImpostors = false;
    Scene cullScene;
    GameObject wall;
    wall.name = "OccluderWall";
    wall.mesh = "builtin:cube";
    wall.transform.position = { 0.0f, 0.0f, -4.0f };
    wall.transform.scale = { 14.0f, 14.0f, 0.6f };
    cullScene.Add(wall);

    for (int i = 0; i < 12; ++i) {
        GameObject hidden;
        hidden.name = "HiddenBehindWall_" + std::to_string(i);
        hidden.mesh = "builtin:cube";
        hidden.transform.position = { (i % 4 - 1.5f) * 1.2f, (i / 4 - 1.0f) * 1.2f, -12.0f };
        cullScene.Add(hidden);
    }
    for (int i = 0; i < 8; ++i) {
        GameObject behindCam;
        behindCam.name = "BehindCamera_" + std::to_string(i);
        behindCam.mesh = "builtin:cube";
        behindCam.transform.position = { (i - 3.5f) * 1.5f, 0.0f, 12.0f };
        cullScene.Add(behindCam);
    }

    EditorCamera cullCam;
    cullCam.position = { 0.0f, 0.0f, 0.0f };
    cullCam.LookAt({ 0.0f, 0.0f, -10.0f });
    // Frame 1 populates Hi-Z pyramid; Frame 2 culls behind wall; Frame 3 reads Frame 2's telemetry
    for (int f = 0; f < 3; ++f) {
        renderer.Draw(cullScene, probeAssets, cullCam, 0, false);
        glFinish();
    }

    const GpuCullStats cullStats = renderer.Stats().cullStats;
    renderer.forceImpostors = prevForce;
    renderer.gpuDrivenEnabled = prevGpu;
    renderer.gpuFrustumCulling = prevFrustum;
    renderer.gpuHiZCulling = prevHiZ;

    if (cullStats.submitted < 21 || cullStats.frustumCulled < 8 || cullStats.hiZCulled < 10 || cullStats.visibleGeometry < 1 ||
        glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("GPU-Driven Frustum/Hi-Z/MDI probe failed (sub=" + std::to_string(cullStats.submitted) +
            " frust=" + std::to_string(cullStats.frustumCulled) +
            " hiz=" + std::to_string(cullStats.hiZCulled) +
            " vis=" + std::to_string(cullStats.visibleGeometry) + ").");
    }

    // Verify unoccluded cubes in open view at non-POT resolution are NEVER falsely culled by Hi-Z mips
    renderer.Resize(639, 357);
    Scene openScene;
    for (int i = 0; i < 6; ++i) {
        GameObject visibleCube;
        visibleCube.name = "VisibleOpenCube_" + std::to_string(i);
        visibleCube.mesh = "builtin:cube";
        visibleCube.transform.position = { (static_cast<float>(i) - 2.5f) * 2.2f, 0.0f, -10.0f };
        openScene.Add(visibleCube);
    }
    for (int f = 0; f < 4; ++f) {
        renderer.Draw(openScene, probeAssets, cullCam, 0, false);
        glFinish();
    }
    const GpuCullStats openStats = renderer.Stats().cullStats;
    renderer.Resize(256, 256);
    if (openStats.submitted != 6 || openStats.hiZCulled != 0 || openStats.visibleGeometry != 6 ||
        glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("GPU Hi-Z false-occlusion regression failed (sub=" + std::to_string(openStats.submitted) +
            " frust=" + std::to_string(openStats.frustumCulled) +
            " hiz=" + std::to_string(openStats.hiZCulled) +
            " vis=" + std::to_string(openStats.visibleGeometry) + ").");
    }

    // Verify GPU hardware decoding of our BC7 & BC5 KTX2 compressed textures + Clustered Forward+ (64 lights) + Atmospheric Fog
    {
        std::vector<std::uint8_t> solidColor(16 * 16 * 4, 0);
        for (int i = 0; i < 16 * 16; ++i) {
            solidColor[i * 4 + 0] = 200;
            solidColor[i * 4 + 1] = 100;
            solidColor[i * 4 + 2] = 50;
            solidColor[i * 4 + 3] = 220;
        }
        const Ktx2Texture bc7Tex = CompressRgbaToKtx2(solidColor.data(), 16, 16, CompressedFormat::BC7, false, true);
        const Ktx2Texture bc5Tex = CompressRgbaToKtx2(solidColor.data(), 16, 16, CompressedFormat::BC5, false, true);
        if (!SaveKtx2(bc7Tex, impTempDir / "Assets/probe_bc7.ktx2") ||
            !SaveKtx2(bc5Tex, impTempDir / "Assets/probe_bc5.ktx2")) {
            throw std::runtime_error("Failed to write KTX2 probe files.");
        }
        probeAssets.Scan();
        const GLuint glBc7 = probeAssets.GetTexture("Assets/probe_bc7.ktx2", false);
        const GLuint glBc5 = probeAssets.GetTexture("Assets/probe_bc5.ktx2", false);
        if (glBc7 == 0 || glBc5 == 0 || !probeAssets.IsTextureBC5("Assets/probe_bc5.ktx2")) {
            throw std::runtime_error("Failed to upload compressed BC7/BC5 KTX2 textures to GPU.");
        }
        std::vector<std::uint8_t> gpuDecoded(16 * 16 * 4, 0);
        glGetTextureImage(glBc7, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(gpuDecoded.size()), gpuDecoded.data());
        if (std::abs(static_cast<int>(gpuDecoded[0]) - 200) > 6 ||
            std::abs(static_cast<int>(gpuDecoded[1]) - 100) > 6 ||
            std::abs(static_cast<int>(gpuDecoded[2]) - 50) > 6 ||
            std::abs(static_cast<int>(gpuDecoded[3]) - 220) > 6) {
            throw std::runtime_error("GPU hardware BC7 Mode 6 decode mismatch.");
        }

        Scene clusterFogScene;
        clusterFogScene.lighting.fog.enabled = true;
        clusterFogScene.lighting.fog.density = 0.025f;
        clusterFogScene.lighting.fog.heightFalloff = 0.10f;
        GameObject floorObj;
        floorObj.name = "ClusterFloor";
        floorObj.mesh = "builtin:cube";
        floorObj.texture = "Assets/probe_bc7.ktx2";
        floorObj.transform.scale = { 40.0f, 0.2f, 40.0f };
        clusterFogScene.Add(floorObj);
        for (int i = 0; i < 64; ++i) {
            GameObject lightObj;
            lightObj.name = "PointLight_" + std::to_string(i);
            lightObj.mesh.clear();
            lightObj.transform.position = { (i % 8 - 3.5f) * 4.0f, 1.5f, (i / 8 - 3.5f) * 4.0f };
            LightComponent l;
            l.type = LightType::Point;
            l.color = { 0.8f, 0.5f, 0.9f };
            l.intensity = 3.0f;
            l.range = 8.0f;
            lightObj.light = l;
            clusterFogScene.Add(lightObj);
        }
        const bool prevClustered = renderer.clusteredForwardEnabled;
        renderer.clusteredForwardEnabled = true;
        renderer.Draw(clusterFogScene, probeAssets, probeCam, 0, false);
        glFinish();
        renderer.clusteredForwardEnabled = prevClustered;
        if (glGetError() != GL_NO_ERROR) {
            throw std::runtime_error("Clustered Forward+ (64 lights) / Atmospheric Fog GPU probe failed.");
        }
    }

    std::cout << "PASS: OpenGL " << caps.majorVersion << "." << caps.minorVersion
              << " Core, DSA, SSBO, Compute Shader GLSL 460, Impostors, GPU Culling (sub="
              << cullStats.submitted << ", frust=" << cullStats.frustumCulled << ", Hi-Z=" << cullStats.hiZCulled
              << ", vis=" << cullStats.visibleGeometry << "), Clustered F+ (64 lights), BC7/BC5 KTX2 & Fog (" << caps.renderer << ").\n";
}

} // namespace

int main(int argc, char** argv) {
    bool uiPreview = false;
    bool componentPreview = false;
    std::string animationPreview;
    bool animationWindowTest = false;
    bool glProbe = false;
    bool forceImpostorsFlag = false;
    bool buildGameCli = false;
    bool noOpenFolderCli = false;
    bool attachConsoleFlag = false;
    std::string buildPlatformCli;
    std::string bakeImpostorMesh;
    std::string animationToBake;
    int previewWidth = 1440, previewHeight = 900;
    std::string requestedScene;
    std::filesystem::path requestedProject;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--gl-test") { glProbe = true; uiPreview = true; }
        else if (argument == "--build-game") { buildGameCli = true; uiPreview = true; }
        else if (argument == "--console") { attachConsoleFlag = true; }
        else if (argument == "--no-open") { noOpenFolderCli = true; }
        else if (argument == "--platform" && i + 1 < argc) { buildPlatformCli = argv[++i]; }
        else if (argument == "--animation-preview" && i + 1 < argc) { animationPreview = argv[++i]; uiPreview = true; }
        else if (argument == "--open-animation" && i + 1 < argc) { animationPreview = argv[++i]; }
        else if (argument == "--animation-window-test" && i + 1 < argc) {
            animationPreview = argv[++i];
            animationWindowTest = uiPreview = true;
        }
        else if (argument == "--ui-preview") { uiPreview = true; }
        else if (argument == "--ui-components") { uiPreview = true; componentPreview = true; }
        else if (argument == "--force-impostors") { forceImpostorsFlag = true; }
        else if (argument == "--bake-impostor" && i + 1 < argc) { bakeImpostorMesh = argv[++i]; uiPreview = true; }
        else if (argument == "--bake-animation" && i + 1 < argc) { animationToBake = argv[++i]; uiPreview = true; }
        else if (argument == "--width" && i + 1 < argc) previewWidth = std::clamp(std::atoi(argv[++i]), 1024, 3840);
        else if (argument == "--height" && i + 1 < argc) previewHeight = std::clamp(std::atoi(argv[++i]), 700, 2160);
        else if (argument == "--scene" && i + 1 < argc) requestedScene = argv[++i];
        else if (argument == "--project") {
            if (i + 1 >= argc || std::string(argv[i + 1]).rfind("--", 0) == 0) {
                Zeal::Platform::AttachParentConsoleIfAvailable();
                std::cerr << "--project requires a path to a .zeal file.\n";
                return 1;
            }
            requestedProject = argv[++i];
        }
    }

    if (uiPreview || attachConsoleFlag) {
        Zeal::Platform::AttachParentConsoleIfAvailable();
    }

    CrashHandlerConfig editorCrashCfg;
    editorCrashCfg.appName = "ZealEditor";
    editorCrashCfg.appVersion = GetEngineVersionString();
    editorCrashCfg.installSignalHandlers = !uiPreview;
    CrashHandler::Initialize(editorCrashCfg);
    struct CrashGuard {
        ~CrashGuard() { CrashHandler::Shutdown(); }
    } crashGuard;

    const int runtimeVersion = GetRuntimeApiVersion();
    std::cout << "Engine RuntimeZeal API v" << runtimeVersion << '\n';

    try {
        const std::filesystem::path root = FindProject();
        if (requestedProject.empty() && requestedScene.empty()) {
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

        if (!animationToBake.empty()) {
            BakeProjectAnimation(projectRoot, animationToBake);
            return 0;
        }
        if (buildGameCli) {
            std::string startupScene = requestedScene;
            if (startupScene.empty()) {
                AssetManager scanAssets(projectRoot);
                const std::filesystem::path principal = scanAssets.Path("Assets/Scenes/Principal.zealscene");
                if (std::filesystem::is_regular_file(principal)) {
                    startupScene = "Assets/Scenes/Principal.zealscene";
                } else {
                    for (const AssetEntry& entry : scanAssets.Entries()) {
                        if (entry.kind == AssetKind::Scene) {
                            startupScene = entry.key;
                            break;
                        }
                    }
                }
            }
            const std::string fallbackName = activeProject.has_value() ? activeProject->Name() : projectRoot.filename().u8string();
            Zeal::BuildSpec spec = GamePackager::LoadOrDefaultSpec(projectRoot, fallbackName, startupScene);
            if (!requestedScene.empty()) spec.startupScene = requestedScene;
            if (!buildPlatformCli.empty()) spec.platform = Zeal::BuildPlatformFromId(buildPlatformCli);
            const BuildPackageResult res = GamePackager::Package(spec, projectRoot, root, !noOpenFolderCli);
            if (!res.success) {
                std::cerr << "Build Game failed: " << res.error << '\n';
                return 1;
            }
            std::cout << "Build Game OK | Executable: " << res.executablePath.u8string()
                      << " | Assets: " << res.assetsCopied
                      << " | GameModule: " << (res.includedGameModule ? "yes" : "no") << '\n';
            for (const std::string& w : res.warnings) {
                std::cout << "Warning: " << w << '\n';
            }
            return 0;
        }

        const std::string layout = (root / "editor-layout.ini").string();
        Runtime runtime;
        glfwSetErrorCallback([](int code, const char* message) { std::cerr << "GLFW " << code << ": " << message << '\n'; });
        if (!glfwInit()) throw std::runtime_error("Could not initialize GLFW.");
        runtime.glfw = true;
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, ZealConstants::OpenGL::Major);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, ZealConstants::OpenGL::Minor);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#ifdef _DEBUG
        glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
        glfwWindowHint(GLFW_VISIBLE, uiPreview ? GLFW_FALSE : GLFW_TRUE);
        const std::string title = requestedScene.empty()
            ? "Zeal Engine - 3D Editor"
            : "Zeal Engine - " + std::filesystem::path(requestedScene).stem().string();
        runtime.window = glfwCreateWindow(previewWidth, previewHeight, title.c_str(), nullptr, nullptr);
        if (!runtime.window) throw std::runtime_error("Could not create an OpenGL 4.6 Core window. Verify that your GPU driver supports OpenGL 4.6.");
        glfwSetWindowSizeLimits(runtime.window, 1024, 700, GLFW_DONT_CARE, GLFW_DONT_CARE);
        glfwMakeContextCurrent(runtime.window);
        glewExperimental = GL_TRUE;
        if (glewInit() != GLEW_OK) throw std::runtime_error("Could not initialize GLEW.");
        while (glGetError() != GL_NO_ERROR) {} // GLEW may leave GL_INVALID_ENUM with a core context.
        VerifyOpenGL46Context();
        glfwSwapInterval(uiPreview ? 0 : 1);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        runtime.imgui = true;
        auto& io = ImGui::GetIO();
        bool platformWindows = !uiPreview || animationWindowTest;
#if defined(__linux__)
        if (std::getenv("WAYLAND_DISPLAY") && !std::getenv("DISPLAY")) platformWindows = false;
#endif
        if (platformWindows) io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = uiPreview ? nullptr : layout.c_str();
        if (io.IniFilename) LoadEditorLayout(root / "editor-layout.ini");
        ConfigureEditorFonts();
#if defined(__linux__)
        float contentScaleX = 1.0f, contentScaleY = 1.0f;
        glfwGetWindowContentScale(runtime.window, &contentScaleX, &contentScaleY);
        const float contentScale = std::max(contentScaleX, contentScaleY);
        if (contentScale > 1.05f && std::isfinite(contentScale)) {
            io.FontGlobalScale = std::clamp(contentScale, 1.0f, 2.5f);
            SetEditorUiScale(std::clamp(contentScale, 1.0f, 2.0f));
        }
#endif
        ApplyEditorTheme();
        if (!ImGui_ImplGlfw_InitForOpenGL(runtime.window, true)) throw std::runtime_error("Could not initialize the GLFW interface.");
        runtime.platform = true;
        if (!ImGui_ImplOpenGL3_Init("#version 460 core")) throw std::runtime_error("Could not initialize the OpenGL interface.");
        runtime.backend = true;
        if (animationWindowTest) {
            if (!platformWindows) throw std::runtime_error("Platform windows unavailable in this session.");
            // Exercise the real GLFW contexts offscreen and retain their back buffers for capture.
            ImGui::GetPlatformIO().Platform_ShowWindow = [](ImGuiViewport*) {};
            ImGui::GetPlatformIO().Platform_SwapBuffers = [](ImGuiViewport*, void*) {};
        }

        std::unique_ptr<ProjectSession> session = std::make_unique<ProjectSession>(root, projectRoot, requestedScene);
        Editor& initialEditor = session->editor;
        initialEditor.AttachWindow(runtime.window);
        if (!animationPreview.empty()) {
            for (const GameObject& object : initialEditor.scene.objects) {
                if (!object.skinnedMesh) continue;
                initialEditor.OpenAnimation(object.id, animationPreview == "new" ? "" : animationPreview);
                break;
            }
        }

        // Route OS drag-and-drop files (Windows Explorer) directly into the active Editor session
        ProjectSession* activeSessionPtr = session.get();
        glfwSetWindowUserPointer(runtime.window, &activeSessionPtr);
        glfwSetDropCallback(runtime.window, [](GLFWwindow* win, int count, const char** paths) {
            if (count <= 0 || paths == nullptr) return;
            ProjectSession** ptr = static_cast<ProjectSession**>(glfwGetWindowUserPointer(win));
            if (ptr == nullptr || *ptr == nullptr) return;
            std::vector<std::filesystem::path> dropped;
            dropped.reserve(static_cast<std::size_t>(count));
            for (int i = 0; i < count; ++i) {
                if (paths[i] != nullptr) {
                    dropped.push_back(std::filesystem::u8path(paths[i]));
                }
            }
            (*ptr)->editor.ImportDroppedFiles(dropped);
        });

        std::string lastWindowTitle = title;

        if (glProbe) {
            ProbeOpenGL46Capabilities(session->renderer);
            return 0;
        }
        if (!bakeImpostorMesh.empty()) {
            ImpostorBakeSettings bakeSettings;
            ImpostorAsset baked;
            if (!session->renderer.BakeImpostorForMesh(bakeImpostorMesh, session->assets, bakeSettings, baked)) {
                throw std::runtime_error("Failed to bake octahedral impostor for: " + bakeImpostorMesh);
            }
            std::cout << "PASS: Baked octahedral impostor for " << bakeImpostorMesh
                      << " (" << baked.gridSize << "x" << baked.gridSize << " @ " << baked.atlasSize << "px)\n";
            return 0;
        }
        if (forceImpostorsFlag) {
            session->renderer.forceImpostors = true;
        }
        if (!uiPreview) initialEditor.EnableInteractiveLoading();
        for (const auto& object : initialEditor.scene.objects) {
            if (object.player && object.player->enabled) {
                glfwSetWindowTitle(runtime.window, (title + " | Player FPS").c_str());
                break;
            }
        }

        double last = glfwGetTime();
        int frame = 0;
        while (true) {
            if (glfwWindowShouldClose(runtime.window)) {
                glfwSetWindowShouldClose(runtime.window, false);
                session->editor.RequestClose();
            }
            if (session->editor.CloseApproved()) break;

            std::optional<Project> nextProject = session->editor.TakeApprovedProject();
            if (nextProject) {
                try {
                    std::unique_ptr<ProjectSession> nextSession =
                        std::make_unique<ProjectSession>(root, nextProject->Root(), "");
                    nextSession->editor.AttachWindow(runtime.window);
                    nextSession->editor.EnableInteractiveLoading();
                    nextSession->editor.Log("Project opened: " + nextProject->Name());
                    session = std::move(nextSession);
                    activeSessionPtr = session.get();
                    activeProject = std::move(nextProject);
                    lastWindowTitle.clear();
                } catch (const std::exception& error) {
                    session->editor.Log(error.what());
                }
            }

            Editor& editor = session->editor;
            Renderer& renderer = session->renderer;
            const std::string currentTitle = editor.WindowTitle();
            if (currentTitle != lastWindowTitle) {
                lastWindowTitle = currentTitle;
                glfwSetWindowTitle(runtime.window, currentTitle.c_str());
            }
            glfwPollEvents();
            const double now = glfwGetTime();
            const float dt = std::clamp(static_cast<float>(now - last), .0001f, .1f);
            last = now;
            Time::BeginFrame(dt);

            int w = 0, h = 0;
            glfwGetFramebufferSize(runtime.window, &w, &h);
            if ((w == 0 || h == 0) && (!platformWindows || ImGui::GetPlatformIO().Viewports.Size < 2)) {
                glfwWaitEventsTimeout(.05);
                continue;
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            AnimationPanel* studio = animationWindowTest
                ? static_cast<AnimationPanel*>(editor.FindPanel("Animation")) : nullptr;
            if (animationWindowTest && !studio) throw std::runtime_error("Animation panel missing");
            if (studio && frame == 3) {
                studio->SeekFrame(18);
                studio->SetSeparateWindow(true);
            }
            if (studio && frame == 8) studio->SetSceneReference(true);
            if (studio && frame == 16) {
                studio->SetSceneReference(false);
                studio->SetSeparateWindow(false);
            }
            if (componentPreview) DrawEditorButtonShowcase();
            else editor.Frame(dt);
            ImGui::Render();

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, w, h);
            glDisable(GL_DEPTH_TEST);
            glClearColor(.075f, .085f, .105f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            if (uiPreview && frame == 24) {
                if (studio && (studio->ViewportId() != ImGui::GetMainViewport()->ID || studio->CurrentFrame() != 18))
                    throw std::runtime_error("Animation window did not return to the editor at frame 18");
                const auto folder = ExecutableFolder() / "UIReview";
                std::filesystem::create_directories(folder);
                renderer.Capture(folder / ((componentPreview ? "buttons-" : "editor-") +
                                           std::to_string(w) + "x" + std::to_string(h) + ".tga"), w, h);
                if (glGetError() != GL_NO_ERROR) throw std::runtime_error("OpenGL error in UI preview.");
                std::cout << "PASS: UI preview " << w << "x" << h << '\n';
                break;
            }

            if (platformWindows) {
                GLFWwindow* previousContext = glfwGetCurrentContext();
                ImGui::UpdatePlatformWindows();
                ImGui::RenderPlatformWindowsDefault();
                if (studio && frame == 13) {
                    ImGuiViewport* viewport = ImGui::FindViewportByID(studio->ViewportId());
                    if (!viewport || !viewport->PlatformHandle || viewport == ImGui::GetMainViewport() ||
                        studio->CurrentFrame() != 18)
                        throw std::runtime_error("Could not display frame 18 in the separate animation window");
                    GLFWwindow* other = static_cast<GLFWwindow*>(viewport->PlatformHandle);
                    glfwMakeContextCurrent(other);
                    int width = 0, height = 0;
                    glfwGetFramebufferSize(other, &width, &height);
                    const auto folder = ExecutableFolder() / "UIReview";
                    std::filesystem::create_directories(folder);
                    renderer.Capture(folder / "animation-window.tga", width, height);
                    const GLenum error = glGetError();
                    glfwMakeContextCurrent(previousContext);
                    if (error != GL_NO_ERROR) throw std::runtime_error("OpenGL error in animation window");
                    std::cout << "PASS: Separate animation window " << width << "x" << height << " at frame 18\n";
                }
                glfwMakeContextCurrent(previousContext);
            }
            if (w > 0 && h > 0) glfwSwapBuffers(runtime.window);
            ++frame;
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        if (!uiPreview) Zeal::Platform::ShowErrorDialog("Zeal Engine - Error", e.what());
        return 1;
    }
}
