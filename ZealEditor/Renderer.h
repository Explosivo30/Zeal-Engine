#pragma once
#include "Assets.h"
#include "Scene.h"
#include "CameraView.h"
#include "RHI.h"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>
#include <GL/glew.h>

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

struct EditorCamera {
    glm::vec3 position{10.f,8.f,14.f};
    float yaw=-125.f, pitch=-22.f, speed=7.f, fov=55.f,nearPlane=.05f,farPlane=1000.f;
    glm::vec3 Forward() const;
    glm::mat4 View() const;
    glm::mat4 Projection(float aspect) const;
    void LookAt(const glm::vec3& target);
    CameraView ToCameraView(float aspect, const glm::vec2& viewport, const glm::mat4& prevVP = glm::mat4(1.0f)) const;
};

class Renderer {
public:
    explicit Renderer(const std::filesystem::path& root);
    ~Renderer();
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void Resize(int w,int h);

    void Draw(const Scene& scene,AssetManager& assets,const EditorCamera& camera,uint32_t selected,bool grid,
              const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes = nullptr);

    void Draw(const Scene& scene, AssetManager& assets, const CameraView& cameraView, uint32_t selected, bool grid,

        const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes = nullptr);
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
private:
    struct Pipeline {
        GLuint program=0;
        GLint model=-1,view=-1,projection=-1,tint=-1,id=-1,unlit=-1,rotation=-1,light=-1,emission=-1,alphaCutoff=-1;
        GLint skinned=-1,joints=-1, lodFade = -1;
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

    void UploadLightsSSBO(const Scene& scene, const CameraView& cameraView);
    const Zeal::RHI::ShaderProgram* ResolveMaterialShader(const MaterialAsset& mat, const std::filesystem::path& projectRoot);

    GLuint gridProgram=0,fbo=0,color=0,ids=0,depth=0,gridVao=0,gridVbo=0, debugLineVao=0, debugLineVbo=0;
    GLuint thumbFbo=0,thumbDepth=0;
    int width=0,height=0,gridCount=0,thumbSize=0;
};
