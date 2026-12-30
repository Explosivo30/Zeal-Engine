#pragma once
#include "../EngineRuntimeZeal/ZealConstants.h"
#include "Assets.h"
#include "Scene.h"
#include "CameraView.h"
#include "RHI.h"
#include "UIRenderer.h"
#include "ImpostorBaker.h"
#include "GpuCuller.h"
#include "ClusteredLightManager.h"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>
#include <GL/glew.h>
#include <array>

struct GraphicsCapabilities {
    int majorVersion = 0;
    int minorVersion = 0;
    std::string vendor;
    std::string renderer;
    std::string version;
    int maxTextureSize = 0;
    int maxComputeWorkGroupInvocations = 0;
    int maxShaderStorageBufferBindings = 0;
    float maxAnisotropy = 1.f;
    bool computeShaders = false;
    bool directStateAccess = false;
};

struct RenderStats {
    float shadowsMs = 0.0f;
    float prepassMs = 0.0f;
    float ssaoMs = 0.0f;
    float sceneMs = 0.0f;
    float postFxMs = 0.0f;
    float totalGpuMs = 0.0f;
    float cpuRenderSubmitMs = 0.0f;
    std::uint32_t skinMatrices = 0;
    std::uint32_t activeMorphs = 0;
    std::uint32_t drawCalls = 0;
    std::uint32_t impostorDraws = 0;
    GpuCullStats cullStats;
};

struct VramStats {
    bool hardwareSupported = false;
    std::uint64_t processUsedBytes = 0;
    std::uint64_t totalBytes = 0;
    std::uint64_t availableBytes = 0;
    std::uint64_t usedBytes = 0;
    std::string gpuName;
};

struct EditorCamera {
    glm::vec3 position{10.f,8.f,14.f};
    float yaw = ZealConstants::Editor::Camera::DefaultYaw;
    float pitch = ZealConstants::Editor::Camera::DefaultPitch;
    float roll = 0.0f;
    float speed = ZealConstants::Editor::Camera::DefaultSpeed;
    float fov = ZealConstants::Editor::Camera::DefaultFov;
    float nearPlane = ZealConstants::Editor::Camera::DefaultNearPlane;
    float farPlane = ZealConstants::Editor::Camera::DefaultFarPlane;
    float focusDistance = ZealConstants::CameraView::DefaultFocusDistance;
    float aperture = ZealConstants::CameraView::DefaultAperture;
    glm::vec3 Forward() const;
    glm::vec3 Up() const;
    glm::mat4 View() const;
    glm::mat4 Projection(float aspect) const;
    void LookAt(const glm::vec3& target);
    void SetFromPose(const glm::vec3& pos, const glm::quat& orientation);
    CameraView ToCameraView(float aspect, const glm::vec2& viewport, const glm::mat4& prevVP = glm::mat4(1.0f)) const;
};

struct ParticleRenderBatch {
    std::string texture;
    bool additiveBlend = true;
    std::vector<ParticleInstanceGpu> instances;
};

class Renderer {
public:
    explicit Renderer(const std::filesystem::path& root);
    ~Renderer();
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void Resize(int w,int h);
    void ApplySceneLighting(const SceneLighting& lighting);

    void Draw(const Scene& scene,AssetManager& assets,const EditorCamera& camera,uint32_t selected,bool grid,
              const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes = nullptr,
              const std::vector<ParticleRenderBatch>* particleBatches = nullptr);

    void Draw(const Scene& scene, AssetManager& assets, const CameraView& cameraView, uint32_t selected, bool grid,
              const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes = nullptr,
              const std::vector<ParticleRenderBatch>* particleBatches = nullptr);
    void DrawGameUI(const std::vector<UIDrawCommand>& commands, AssetManager& assets);
    void PresentToBackbuffer(int dstW, int dstH) const;
    void InvalidateHiZ() { gpuCuller.InvalidateHiZ(); }
    uint32_t Pick(int x,int y) const; // Coordinates in texture space, origin at bottom left.
    GLuint ColorTexture() const { return color; }
    std::optional<glm::vec3> SurfacePoint(int x,int y,const EditorCamera& camera) const;
    int Width() const { return width; }
    int Height() const { return height; }
    void CaptureViewport(const std::filesystem::path& path) const;
    void Capture(const std::filesystem::path& path,int w,int h) const;
    GLuint RenderMeshThumbnail(const std::string& meshKey, const std::string& textureKey,
                               const glm::vec4& tint, AssetManager& assets, int size = 160);
    GLuint CaptureViewportThumbnail(int outW = 160, int outH = 100);
    const GraphicsCapabilities& Capabilities() const { return capabilities; }

    bool ssaoEnabled = true;
    float ssaoRadius = ZealConstants::Editor::Renderer::DefaultSsaoRadius;
    float ssaoBias = ZealConstants::Editor::Renderer::DefaultSsaoBias;
    float ssaoPower = ZealConstants::Editor::Renderer::DefaultSsaoPower;

    bool shadowsEnabled = true;
    bool skyboxEnabled = true;
    bool bloomEnabled = true;
    bool fxaaEnabled = true;
    bool impostorsEnabled = true;
    bool forceImpostors = false;
    float impostorDistanceScale = 1.0f;
    bool gpuDrivenEnabled = true;
    bool gpuFrustumCulling = true;
    bool gpuHiZCulling = true;
    bool freezeCullingCamera = false;
    bool clusteredForwardEnabled = true;
    bool clusterHeatmap = false;
    float exposure = 1.0f;
    float bloomThreshold = 1.0f;
    float bloomIntensity = ZealConstants::Editor::Renderer::DefaultBloomIntensity;
    const RenderStats& Stats() const { return stats; }
    VramStats QueryVramStats() const;

    bool BakeImpostorForMesh(const std::string& meshKey,
                             AssetManager& assets,
                             const ImpostorBakeSettings& settings,
                             ImpostorAsset& outAsset,
                             const std::vector<MaterialAsset>* slotMaterials = nullptr);

private:
    struct Pipeline {
        GLuint program=0;
        GLint model=-1,view=-1,projection=-1,tint=-1,id=-1,unlit=-1,linearOutput=-1,rotation=-1,light=-1,emission=-1,alphaCutoff=-1;
        GLint skinned=-1, lodFade = -1;
    };
    GraphicsCapabilities capabilities;
    Pipeline modern;
    Zeal::RHI::GpuBuffer cameraUbo;
    glm::mat4 prevViewProjection{ 1.0f };
    std::filesystem::path shadersRoot;
    Zeal::RHI::GpuBuffer lightsSsbo;
    Zeal::RHI::ShaderProgram pbrShader;
    Zeal::RHI::ShaderProgram toonShader;
    Zeal::RHI::ShaderProgram unlitShader;
    std::unordered_map<std::string, Zeal::RHI::ShaderProgram> customShaders;

    Zeal::RHI::ShaderProgram depthNormalShader;
    Zeal::RHI::ShaderProgram ssaoShader;
    Zeal::RHI::ShaderProgram ssaoBlurShader;
    Zeal::RHI::ShaderProgram decalShader;

    Zeal::RHI::Framebuffer prepassFbo;
    Zeal::RHI::Texture2D prepassNormalTex;
    Zeal::RHI::Texture2D prepassDepthTex;

    Zeal::RHI::Framebuffer ssaoFbo;
    Zeal::RHI::Texture2D ssaoRawTex;
    Zeal::RHI::Framebuffer ssaoBlurFbo;
    Zeal::RHI::Texture2D ssaoBlurTex;
    Zeal::RHI::Texture2D ssaoNoiseTex;
    std::array<glm::vec3, 16> ssaoKernel{};
    GLuint fullscreenVao = 0;

    Zeal::RHI::ShaderProgram shadowShader;
    Zeal::RHI::ShaderProgram skyboxShader;
    Zeal::RHI::ShaderProgram bloomExtractShader;
    Zeal::RHI::ShaderProgram bloomBlurShader;
    Zeal::RHI::ShaderProgram postProcessShader;
    Zeal::RHI::ShaderProgram particleShader;
    Zeal::RHI::ShaderProgram impostorShader;
    Zeal::RHI::ShaderProgram impostorShadowShader;
    ImpostorBaker impostorBaker;
    GpuCuller gpuCuller;
    Zeal::RHI::GpuBuffer skinBuffer, shapeBuffer;
    GLint64 maxStorageBytes = 0;
    ClusteredLightManager clusteredLights;

    Zeal::RHI::GpuBuffer shadowsUbo;
    Zeal::RHI::GpuBuffer probeUbo;
    Zeal::RHI::GpuBuffer fogUbo;
    Zeal::RHI::GpuBuffer particleInstanceVbo;
    GLuint particleVao = 0;

    Zeal::RHI::Framebuffer csmFbo[3];
    Zeal::RHI::Texture2D csmDepthTex[3];
    Zeal::RHI::Framebuffer spotShadowFbo;
    Zeal::RHI::Texture2D spotShadowTex;

    Zeal::RHI::Texture2D hdrColorTex;
    Zeal::RHI::Framebuffer bloomFbo[2];
    Zeal::RHI::Texture2D bloomTex[2];
    Zeal::RHI::Framebuffer postFbo;
    UIRenderer uiRenderer;

    static constexpr int kGpuQueryRingSize = 4;
    GLuint gpuQueries[kGpuQueryRingSize][5]{};
    int queryWriteIdx = 0;
    bool queryReady[kGpuQueryRingSize]{};
    RenderStats stats;

    void UploadLightsSSBO(const Scene& scene, const CameraView& cameraView);
    const Zeal::RHI::ShaderProgram* ResolveMaterialShader(const MaterialAsset& mat, const std::filesystem::path& projectRoot);

    GLuint gridProgram=0,fbo=0,color=0,ids=0,depth=0,gridVao=0,gridVbo=0, debugLineVao=0, debugLineVbo=0;
    GLuint thumbFbo=0,thumbDepth=0;
    int width=0,height=0,gridCount=0,thumbSize=0;
};
