#include "../EngineRuntimeZeal/ZealConstants.h"
#include "Renderer.h"
#include "../EngineRuntimeZeal/Debug.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <gtc/matrix_transform.hpp>
#include <gtc/type_ptr.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <random>
#include <functional>

namespace {
std::string ShaderSource(const std::filesystem::path& path,int depth=0) {
    if(depth>8)throw std::runtime_error("Shader includes are circular or nested too deeply.");
    std::ifstream in(path);
    if(!in)throw std::runtime_error("Shader not found: "+path.string());
    std::ostringstream source;std::string line;int lineNumber=0;
    while(std::getline(in,line)) {
        ++lineNumber;const auto first=line.find_first_not_of(" \t");
        if(first!=std::string::npos&&line.compare(first,8,"#include")==0) {
            const auto quote=line.find('"',first+8),end=quote==std::string::npos?quote:line.find('"',quote+1);
            if(quote==std::string::npos||end==std::string::npos)
                throw std::runtime_error("Invalid shader include: "+path.string());
            const std::filesystem::path include(line.substr(quote+1,end-quote-1));
            if(include.empty()||include.has_parent_path()||include.is_absolute()||include.has_root_name())
                throw std::runtime_error("The include must be in the shader folder.");
            source<<"#line 1\n"<<ShaderSource(path.parent_path()/include,depth+1)
                  <<"\n#line "<<lineNumber+1<<"\n";
        }else source<<line<<'\n';
    }
    return source.str();
}
GLuint Compile(GLenum type,const std::filesystem::path& path) {
    const std::string text=ShaderSource(path);const char* ptr=text.c_str();
    const GLuint shader=glCreateShader(type); glShaderSource(shader,1,&ptr,nullptr); glCompileShader(shader);
    GLint ok=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) {
        GLint length=0; glGetShaderiv(shader,GL_INFO_LOG_LENGTH,&length);
        std::string log(std::max(length,1),'\0'); glGetShaderInfoLog(shader,length,nullptr,log.data());
        glDeleteShader(shader); throw std::runtime_error(path.filename().string()+": "+log);
    }
    return shader;
}
GLuint Program(const std::filesystem::path& v,const std::filesystem::path& f,const std::filesystem::path& g={}) {
    GLuint vs=0,fs=0,gs=0,p=0;
    try {
        vs=Compile(GL_VERTEX_SHADER,v); fs=Compile(GL_FRAGMENT_SHADER,f);
        if(!g.empty())gs=Compile(GL_GEOMETRY_SHADER,g);
        p=glCreateProgram();glAttachShader(p,vs);glAttachShader(p,fs);
        if(gs)glAttachShader(p,gs);glLinkProgram(p);
        GLint ok=0; glGetProgramiv(p,GL_LINK_STATUS,&ok);
        if(!ok) {
            GLint length=0; glGetProgramiv(p,GL_INFO_LOG_LENGTH,&length);
            std::string log(std::max(length,1),'\0'); glGetProgramInfoLog(p,length,nullptr,log.data());
            throw std::runtime_error("Shader link failed: "+log);
        }
        glDetachShader(p,vs);glDetachShader(p,fs);glDeleteShader(vs);glDeleteShader(fs);
        if(gs){glDetachShader(p,gs);glDeleteShader(gs);}return p;
    } catch (...) { if(vs)glDeleteShader(vs); if(fs)glDeleteShader(fs); if(gs)glDeleteShader(gs); if(p)glDeleteProgram(p); throw; }
}
struct GridVertex { glm::vec3 position,color; };
}
glm::vec3 EditorCamera::Forward() const {
    const float y=glm::radians(yaw),p=glm::radians(pitch);
    return glm::normalize(glm::vec3(std::cos(y)*std::cos(p),std::sin(p),std::sin(y)*std::cos(p)));
}

// ZealLight of ZealLighting.glsl std430 is 64 bytes per light
struct alignas(16) GpuLight {
    glm::vec4 positionAndType{ 0.0f };
    glm::vec4 directionAndRange{ 0.0f, -1.0f, 0.0f, 15.0f };
    glm::vec4 colorAndIntensity{ 1.0f };
    glm::vec4 spotParams{ 0.98f, 0.96f, 0.0f, 0.0f };
};

// the 16 bytes of ZealLightsBuffer of ZealLighting.glsl
struct alignas(16) GpuLightsHeader {
    int lightCount = 0;
    int pad0 = 0;
    int pad1 = 0;
    int pad2 = 0;
};

// layout(std140, binding = 2) uniform ZealShadows in ZealLighting.glsl
struct alignas(16) GpuShadowsData {
    glm::mat4 csmLightVP[3]{ glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f) };
    glm::mat4 spotLightVP{ 1.0f };
    glm::vec4 csmSplits{ 14.0f, 45.0f, 130.0f, 0.0018f };
    glm::vec4 shadowFlags{ 0.0f, 0.0f, -1.0f, 0.0f };
};

// layout(std140, binding = 4) uniform ZealFog in ZealFog.glsl
struct alignas(16) GpuFogData {
    glm::vec4 colorAndDensity{ 0.35f, 0.45f, 0.65f, 0.0f };
    glm::vec4 scatterAndPower{ 1.0f, 0.85f, 0.55f, 0.45f };
    glm::vec4 heightParams{ 12.0f, 0.08f, 0.0f, 0.92f };
    glm::vec4 sunDirAndEnabled{ 0.5f, 0.85f, 0.35f, 0.0f };
    glm::vec4 skyParams{ 0.65f, 0.0f, 0.0f, 0.0f };
};

glm::vec3 SrgbToLinearCpu(const glm::vec3& c) {
    glm::vec3 out(0.0f);
    for (int i = 0; i < 3; ++i) {
        const float v = std::max(c[i], 0.0f);
        out[i] = (v <= 0.04045f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }
    return out;
}

glm::vec3 EditorCamera::Up() const {
    const glm::vec3 fwd = Forward();
    const glm::vec3 worldUp = std::fabs(fwd.y) > 0.995f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 right = glm::normalize(glm::cross(fwd, worldUp));
    const glm::vec3 baseUp = glm::normalize(glm::cross(right, fwd));
    if (std::fabs(roll) <= 1e-4f) return baseUp;
    const float rad = glm::radians(roll);
    return glm::normalize(baseUp * std::cos(rad) + right * std::sin(rad));
}

glm::mat4 EditorCamera::View() const { return glm::lookAt(position,position+Forward(),Up()); }
glm::mat4 EditorCamera::Projection(float aspect) const { return glm::perspective(glm::radians(fov),aspect,nearPlane,farPlane); }

void EditorCamera::LookAt(const glm::vec3& target) {
    const auto delta=target-position;
    if (glm::length(delta)<.001f) return;
    const auto dir=glm::normalize(delta);
    yaw=glm::degrees(std::atan2(dir.z,dir.x)); pitch=glm::degrees(std::asin(std::clamp(dir.y,-1.f,1.f)));
}

void EditorCamera::SetFromPose(const glm::vec3& pos, const glm::quat& orientation) {
    position = pos;
    const glm::quat q = glm::length(orientation) > 1e-6f ? glm::normalize(orientation) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 fwd = glm::normalize(q * glm::vec3(0.0f, 0.0f, -1.0f));
    yaw = glm::degrees(std::atan2(fwd.z, fwd.x));
    pitch = glm::degrees(std::asin(std::clamp(fwd.y, -1.0f, 1.0f)));
    const glm::vec3 actualUp = glm::normalize(q * glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 worldUp = std::fabs(fwd.y) > 0.995f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 baseRight = glm::normalize(glm::cross(fwd, worldUp));
    const glm::vec3 baseUp = glm::normalize(glm::cross(baseRight, fwd));
    roll = glm::degrees(std::atan2(glm::dot(actualUp, baseRight), glm::dot(actualUp, baseUp)));
}

CameraView EditorCamera::ToCameraView(float aspect, const glm::vec2& viewport, const glm::mat4& prevVP) const {
    CameraView cv = CameraView::FromPerspective(position, Forward(), fov, aspect, nearPlane, farPlane, viewport, prevVP, Up());
    cv.focusDistance = focusDistance;
    cv.aperture = aperture;
    return cv;
}

Renderer::Renderer(const std::filesystem::path& root) {
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxStorageBytes);
    glGetIntegerv(GL_MAJOR_VERSION,&capabilities.majorVersion);
    glGetIntegerv(GL_MINOR_VERSION,&capabilities.minorVersion);
    if(const auto* s=reinterpret_cast<const char*>(glGetString(GL_VENDOR)))capabilities.vendor=s;
    if(const auto* s=reinterpret_cast<const char*>(glGetString(GL_RENDERER)))capabilities.renderer=s;
    if(const auto* s=reinterpret_cast<const char*>(glGetString(GL_VERSION)))capabilities.version=s;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE,&capabilities.maxTextureSize);
    glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS,&capabilities.maxComputeWorkGroupInvocations);
    glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS,&capabilities.maxShaderStorageBufferBindings);
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY,&capabilities.maxAnisotropy);
    capabilities.computeShaders=(capabilities.majorVersion>4||(capabilities.majorVersion==4&&capabilities.minorVersion>=3))&&glDispatchCompute!=nullptr;
    capabilities.directStateAccess=(capabilities.majorVersion>4||(capabilities.majorVersion==4&&capabilities.minorVersion>=5))&&glCreateBuffers!=nullptr;

    auto pipeline=[](GLuint program) {
        Pipeline result;result.program=program;
        result.model=glGetUniformLocation(program,"model");result.view=glGetUniformLocation(program,"view");
        result.projection=glGetUniformLocation(program,"projection");result.tint=glGetUniformLocation(program,"tint");
        result.emission=glGetUniformLocation(program,"emission");
        result.id=glGetUniformLocation(program,"objectId");result.unlit=glGetUniformLocation(program,"unlit");
        result.linearOutput=glGetUniformLocation(program,"linearOutput");
        result.rotation=glGetUniformLocation(program,"rotationMatrix");result.light=glGetUniformLocation(program,"sourceLight");
        result.alphaCutoff=glGetUniformLocation(program,"alphaCutoff");
        result.skinned=glGetUniformLocation(program,"uSkinned");

        result.lodFade = glGetUniformLocation(program, "uLodFade");
        glUseProgram(program);glUniform1i(glGetUniformLocation(program,"albedo"),0);glUseProgram(0);
        return result;
    };
    modern=pipeline(Program(root/"Shaders/Scene.vert",root/"Shaders/Scene.frag"));
    try {
        gridProgram=Program(root/"Shaders/Grid.vert",root/"Shaders/Grid.frag");
    }catch(...) {
        glDeleteProgram(modern.program);throw;
    }
    std::vector<GridVertex> vertices;
    for(int i=-50;i<=50;++i) {
        const float p=static_cast<float>(i);
        const glm::vec3 c=i%5==0 ? glm::vec3(.23f,.28f,.34f) : glm::vec3(.14f,.18f,.23f);
        const glm::vec3 x=i==0 ? glm::vec3(.65f,.23f,.25f) : c;
        const glm::vec3 z=i==0 ? glm::vec3(.24f,.42f,.72f) : c;
        vertices.push_back({{-50,.002f,p},x}); vertices.push_back({{50,.002f,p},x});
        vertices.push_back({{p,.002f,-50},z}); vertices.push_back({{p,.002f,50},z});
    }

    gridCount=static_cast<int>(vertices.size());
    glGenVertexArrays(1,&gridVao); glGenBuffers(1,&gridVbo); glBindVertexArray(gridVao); glBindBuffer(GL_ARRAY_BUFFER,gridVbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(GridVertex),vertices.data(),GL_STATIC_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(GridVertex),nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(GridVertex),reinterpret_cast<void*>(sizeof(glm::vec3)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1); 
    glBindVertexArray(0);

    // Dynamic VAO/VBO for Debug::DrawLine / DrawRay / DrawBox / DrawSphere
    glGenVertexArrays(1, &debugLineVao);
    glGenBuffers(1, &debugLineVbo);
    glBindVertexArray(debugLineVao);
    glBindBuffer(GL_ARRAY_BUFFER, debugLineVbo);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(GridVertex), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(GridVertex), reinterpret_cast<void*>(sizeof(glm::vec3)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    glGenFramebuffers(1,&fbo); glGenTextures(1,&color); glGenTextures(1,&ids); glGenRenderbuffers(1,&depth);

    cameraUbo.Create(sizeof(CameraUniformData), nullptr, Zeal::RHI::BufferUsage::Dynamic);
    cameraUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 0);

    //Shaders to load
    shadersRoot = root / "Shaders";
    pbrShader.Load(shadersRoot / "StandardPBR.vert", shadersRoot / "StandardPBR.frag");
    toonShader.Load(shadersRoot / "StandardPBR.vert", shadersRoot / "StylizedToon.frag");
    unlitShader.Load(shadersRoot / "StandardPBR.vert", shadersRoot / "Unlit.frag");

    // Pre-allocate SSBO for 64 lights (grows automatically if a scene has more)
    lightsSsbo.Create(sizeof(GpuLightsHeader) + sizeof(GpuLight) * 64, nullptr, Zeal::RHI::BufferUsage::Dynamic);
    lightsSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 1);


    depthNormalShader.Load(shadersRoot / "DepthNormal.vert", shadersRoot / "DepthNormal.frag");
    ssaoShader.Load(shadersRoot / "Fullscreen.vert", shadersRoot / "SSAO.frag");
    ssaoBlurShader.Load(shadersRoot / "Fullscreen.vert", shadersRoot / "SSAOBlur.frag");
    decalShader.Load(shadersRoot / "Decal.vert", shadersRoot / "Decal.frag");
    glCreateVertexArrays(1, &fullscreenVao);

    // Deterministic 16-sample stratified hemisphere kernel (golden-angle azimuth + elevated Z
    // to avoid grazing tangent-plane self-occlusion while concentrating samples near the origin)
    constexpr float kGoldenAngle = 2.39996323f;
    for (std::size_t i = 0; i < ssaoKernel.size(); ++i) {
        const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(ssaoKernel.size());
        const float phi = static_cast<float>(i) * kGoldenAngle;
        const float cosTheta = 0.18f + 0.80f * (1.0f - u);
        const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
        const glm::vec3 dir(std::cos(phi) * sinTheta, std::sin(phi) * sinTheta, cosTheta);
        const float scale = 0.12f + 0.88f * (u * u);
        ssaoKernel[i] = dir * scale;
    }

    // 4x4 random XY rotation vectors encoded in [0, 1] for SSAO hemisphere rotation
    std::mt19937 rng(1337u);
    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);
    std::array<glm::vec4, 16> noisePixels{};
    for (std::size_t i = 0; i < noisePixels.size(); ++i) {
        const glm::vec3 rot = glm::normalize(glm::vec3(dist01(rng) * 2.0f - 1.0f, dist01(rng) * 2.0f - 1.0f, 0.0f));
        noisePixels[i] = glm::vec4(rot * 0.5f + 0.5f, 1.0f);
    }
    ssaoNoiseTex.Create(4, 4, Zeal::RHI::TextureFormat::RGBA16F, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::Repeat);
    ssaoNoiseTex.Upload(noisePixels.data(), false);

    shadowShader.Load(shadersRoot / "ShadowDepth.vert", shadersRoot / "ShadowDepth.frag");
    skyboxShader.Load(shadersRoot / "Skybox.vert", shadersRoot / "Skybox.frag");
    bloomExtractShader.Load(shadersRoot / "Fullscreen.vert", shadersRoot / "BloomExtract.frag");
    bloomBlurShader.Load(shadersRoot / "Fullscreen.vert", shadersRoot / "BloomBlur.frag");
    postProcessShader.Load(shadersRoot / "Fullscreen.vert", shadersRoot / "PostProcess.frag");
    particleShader.Load(shadersRoot / "Particle.vert", shadersRoot / "Particle.frag");
    impostorShader.Load(shadersRoot / "Impostor.vert", shadersRoot / "Impostor.frag");
    impostorShadowShader.Load(shadersRoot / "ImpostorShadow.vert", shadersRoot / "ImpostorShadow.frag");
    impostorBaker.Initialize(shadersRoot);
    // Only enable GPU-driven MDI culling and Clustered Forward+ when the driver meets SSBO & compute limits
    const bool supportsGpuCulling = capabilities.computeShaders &&
                                    capabilities.maxShaderStorageBufferBindings >= 10 &&
                                    glMultiDrawElementsIndirect != nullptr &&
                                    glDrawArraysIndirect != nullptr;
    if (supportsGpuCulling) {
        gpuCuller.Initialize(shadersRoot);
    } else {
        gpuDrivenEnabled = false;
    }
    const bool supportsClustered = capabilities.computeShaders &&
                                   capabilities.maxShaderStorageBufferBindings >= 14;
    if (supportsClustered) {
        clusteredLights.Initialize(shadersRoot);
    } else {
        clusteredForwardEnabled = false;
    }

    // Instanced billboard VAO (binding 1 holds ParticleInstanceGpu with divisor = 1)
    particleInstanceVbo.Create(sizeof(ParticleInstanceGpu) * 2048, nullptr, Zeal::RHI::BufferUsage::Stream);
    glCreateVertexArrays(1, &particleVao);
    glVertexArrayVertexBuffer(particleVao, 1, particleInstanceVbo.Handle(), 0, sizeof(ParticleInstanceGpu));
    glVertexArrayBindingDivisor(particleVao, 1, 1);

    glEnableVertexArrayAttrib(particleVao, 1);
    glVertexArrayAttribFormat(particleVao, 1, 4, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(ParticleInstanceGpu, posAndSize)));
    glVertexArrayAttribBinding(particleVao, 1, 1);

    glEnableVertexArrayAttrib(particleVao, 2);
    glVertexArrayAttribFormat(particleVao, 2, 4, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(ParticleInstanceGpu, color)));
    glVertexArrayAttribBinding(particleVao, 2, 1);

    glEnableVertexArrayAttrib(particleVao, 3);
    glVertexArrayAttribFormat(particleVao, 3, 4, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsetof(ParticleInstanceGpu, uvRect)));
    glVertexArrayAttribBinding(particleVao, 3, 1);

    shadowsUbo.Create(sizeof(GpuShadowsData), nullptr, Zeal::RHI::BufferUsage::Dynamic);
    shadowsUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 2);
    probeUbo.Create(sizeof(ProbeUniformData), nullptr, Zeal::RHI::BufferUsage::Dynamic);
    probeUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 3);
    fogUbo.Create(sizeof(GpuFogData), nullptr, Zeal::RHI::BufferUsage::Dynamic);
    fogUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 4);

    const int shadowRes = 2048;
    for (int c = 0; c < 3; ++c) {
        csmDepthTex[c].Create(shadowRes, shadowRes, Zeal::RHI::TextureFormat::Depth24, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);
        csmFbo[c].Create();
        csmFbo[c].AttachDepth(csmDepthTex[c]);
        csmFbo[c].SetDrawBuffers(0);
    }
    spotShadowTex.Create(shadowRes, shadowRes, Zeal::RHI::TextureFormat::Depth24, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);
    spotShadowFbo.Create();
    spotShadowFbo.AttachDepth(spotShadowTex);
    spotShadowFbo.SetDrawBuffers(0);

    for (int q = 0; q < kGpuQueryRingSize; ++q) {
        glGenQueries(5, gpuQueries[q]);
        queryReady[q] = false;
    }

    uiRenderer.Initialize(shadersRoot);
}
Renderer::~Renderer() {
    clusteredLights.Shutdown();
    gpuCuller.Shutdown();
    impostorBaker.Shutdown();
    uiRenderer.Shutdown();
    if(thumbDepth) glDeleteRenderbuffers(1,&thumbDepth);
    if(thumbFbo) glDeleteFramebuffers(1,&thumbFbo);
    glDeleteRenderbuffers(1,&depth); 
    glDeleteTextures(1,&color);
    glDeleteTextures(1,&ids);
    glDeleteFramebuffers(1,&fbo);
    glDeleteBuffers(1,&gridVbo);
    glDeleteVertexArrays(1,&gridVao); 
    glDeleteBuffers(1, &debugLineVbo);
    glDeleteVertexArrays(1, &debugLineVao);
    glDeleteProgram(gridProgram);
    glDeleteProgram(modern.program);
    if (fullscreenVao) glDeleteVertexArrays(1, &fullscreenVao);
    if (particleVao) glDeleteVertexArrays(1, &particleVao);

    for (int q = 0; q < kGpuQueryRingSize; ++q) {
        glDeleteQueries(5, gpuQueries[q]);
    }
}

void Renderer::UploadLightsSSBO(const Scene& scene, const CameraView& cameraView) {
    std::vector<GpuLight> gpuLights;
    for (const GameObject& object : scene.objects) {
        if (!object.light || !object.light->enabled || !scene.IsVisible(object.id))
            continue;

        const LightComponent& light = *object.light;
        const glm::mat4 world = scene.WorldMatrix(object.id);
        glm::vec3 pos = glm::vec3(world[3]);
        const glm::vec3 rawDir = glm::mat3(world) * glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 dir = (glm::length(rawDir) > 1e-5f) ? glm::normalize(rawDir) : glm::vec3(0.0f, 0.0f, -1.0f);
        if (light.followCamera) {
            pos = cameraView.position;
            dir = cameraView.forward;
        }

        GpuLight g;
        g.positionAndType = glm::vec4(pos, static_cast<float>(light.type));
        g.directionAndRange = glm::vec4(dir, light.range);
        g.colorAndIntensity = glm::vec4(SrgbToLinearCpu(light.color), light.intensity);
        g.spotParams = glm::vec4(
            std::cos(glm::radians(light.innerAngle)),
            std::cos(glm::radians(light.outerAngle)),
            0.0f,
            0.0f);
        gpuLights.push_back(g);
    }

    // Fallback directional key light so empty scenes remain readable
    if (gpuLights.empty()) {
        GpuLight sun;
        const glm::vec3 sunDir = glm::length(scene.lighting.position) > ZealConstants::Rendering::MinSunDirectionLength
            ? glm::normalize(-scene.lighting.position)
            : glm::normalize(glm::vec3(0.5f, -1.0f, -0.35f));
        sun.positionAndType = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);
        sun.directionAndRange = glm::vec4(sunDir, ZealConstants::Rendering::SunRange);
        sun.colorAndIntensity = glm::vec4(1.0f, 0.98f, 0.95f, 1.8f);
        gpuLights.push_back(sun);
    }

    const std::size_t requiredBytes = sizeof(GpuLightsHeader) + gpuLights.size() * sizeof(GpuLight);
    if (requiredBytes > lightsSsbo.Size()) {
        lightsSsbo.Create(requiredBytes * 2, nullptr, Zeal::RHI::BufferUsage::Dynamic);
    }

    GpuLightsHeader header;
    header.lightCount = static_cast<int>(gpuLights.size());
    lightsSsbo.Update(0, sizeof(header), &header);
    lightsSsbo.Update(sizeof(header), gpuLights.size() * sizeof(GpuLight), gpuLights.data());
    lightsSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 1);
}

const Zeal::RHI::ShaderProgram* Renderer::ResolveMaterialShader(const MaterialAsset& mat, const std::filesystem::path& projectRoot) {
    if (mat.shader == MaterialShader::StandardPBR)  return &pbrShader;
    if (mat.shader == MaterialShader::StylizedToon) return &toonShader;
    if (mat.shader == MaterialShader::Unlit)        return &unlitShader;

    if (mat.customFragmentShader.empty())
        return &pbrShader;

    const std::filesystem::path vertPath = mat.customVertexShader.empty()
        ? (shadersRoot / "StandardPBR.vert")
        : (projectRoot / mat.customVertexShader);
    const std::filesystem::path fragPath = projectRoot / mat.customFragmentShader;
    const std::string cacheKey = vertPath.generic_string() + "|" + fragPath.generic_string();

    const std::unordered_map<std::string, Zeal::RHI::ShaderProgram>::const_iterator found = customShaders.find(cacheKey);
    if (found != customShaders.end())
        return found->second.Valid() ? &found->second : &pbrShader;

    Zeal::RHI::ShaderProgram program;
    try {
        program.Load(vertPath, fragPath);
    }
    catch (const std::exception&) {
        program.Reset();
    }
    const Zeal::RHI::ShaderProgram* ptr = program.Valid() ? nullptr : &pbrShader;
    const std::pair<std::unordered_map<std::string, Zeal::RHI::ShaderProgram>::iterator, bool> inserted =
        customShaders.emplace(cacheKey, std::move(program));
    return ptr ? ptr : &inserted.first->second;
}

void Renderer::Resize(int w,int h) {
    GLint limit=0; glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
    w=std::clamp(w,1,std::min(limit,ZealConstants::Rendering::MaxTargetSize)); h=std::clamp(h,1,std::min(limit,ZealConstants::Rendering::MaxTargetSize));

    if(w == width && h == height) return;

    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glBindTexture(GL_TEXTURE_2D,color); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
    glBindTexture(GL_TEXTURE_2D,ids); glTexImage2D(GL_TEXTURE_2D,0,GL_R32UI,w,h,0,GL_RED_INTEGER,GL_UNSIGNED_INT,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,ids,0);
    glBindRenderbuffer(GL_RENDERBUFFER,depth); glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT32F,w,h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
    const GLenum buffers[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1}; glDrawBuffers(2,buffers);
    const bool complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER,0); glBindTexture(GL_TEXTURE_2D,0);
    if(!complete) throw std::runtime_error("Could not create the 3D viewport.");
    width=w; 
    height=h;

    prepassNormalTex.Create(w, h, Zeal::RHI::TextureFormat::RGBA16F, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);
    prepassDepthTex.Create(w, h, Zeal::RHI::TextureFormat::Depth32F, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);
    prepassFbo.Create();
    prepassFbo.AttachColor(0, prepassNormalTex);
    prepassFbo.AttachDepth(prepassDepthTex);
    prepassFbo.SetDrawBuffers(1);

    //Create and redimensionate the 3 frame buffers prepass and ssao.
    ssaoRawTex.Create(w, h, Zeal::RHI::TextureFormat::R8, false, Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
    ssaoFbo.Create();
    ssaoFbo.AttachColor(0, ssaoRawTex);
    ssaoFbo.SetDrawBuffers(1);

    ssaoBlurTex.Create(w, h, Zeal::RHI::TextureFormat::R8, false, Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
    ssaoBlurFbo.Create();
    ssaoBlurFbo.AttachColor(0, ssaoBlurTex);
    ssaoBlurFbo.SetDrawBuffers(1);

    // Route main viewport FBO color0 to RGBA16F HDR target; postFbo outputs final LDR into 'color'
    hdrColorTex.Create(w, h, Zeal::RHI::TextureFormat::RGBA16F, false, Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, hdrColorTex.Handle(), 0);

    postFbo.Create();
    glNamedFramebufferTexture(postFbo.Handle(), GL_COLOR_ATTACHMENT0, color, 0);
    postFbo.SetDrawBuffers(1);

    const int bw = std::max(w / 2, 1);
    const int bh = std::max(h / 2, 1);
    for (int i = 0; i < 2; ++i) {
        bloomTex[i].Create(bw, bh, Zeal::RHI::TextureFormat::RGBA16F, false, Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
        bloomFbo[i].Create();
        bloomFbo[i].AttachColor(0, bloomTex[i]);
        bloomFbo[i].SetDrawBuffers(1);
    }

    gpuCuller.ResizeHiZ(w, h);
}
void Renderer::ApplySceneLighting(const SceneLighting& lighting) {
    shadowsEnabled = lighting.shadowsEnabled;
    ssaoEnabled = lighting.ssaoEnabled;
    skyboxEnabled = lighting.skyboxEnabled;
    bloomEnabled = lighting.bloomEnabled;
    fxaaEnabled = lighting.fxaaEnabled;
    exposure = lighting.exposure;
    bloomThreshold = lighting.bloomThreshold;
    bloomIntensity = lighting.bloomIntensity;
}

void Renderer::Draw(const Scene& scene, AssetManager& assets, const EditorCamera& camera, uint32_t selected, bool grid,
    const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes,
    const std::vector<ParticleRenderBatch>* particleBatches) {
    if (!width || !height) return;

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const CameraView view = camera.ToCameraView(aspect, glm::vec2(width, height), prevViewProjection);

    Draw(scene, assets, view, selected, grid, skinPalettes, particleBatches);
}

void Renderer::Draw(const Scene& scene, AssetManager& assets, const CameraView& cameraView, uint32_t selected, bool grid,
    const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes,
    const std::vector<ParticleRenderBatch>* particleBatches) {
    if (!width || !height) return;

    const std::chrono::steady_clock::time_point cpuSubmitStart = std::chrono::steady_clock::now();

    // Read GPU profiler timings from 3 frames ago so results are ready every frame without stalling
    const int readIdx = (queryWriteIdx + 1) % kGpuQueryRingSize;
    if (queryReady[readIdx]) {
        GLuint available = 0;
        glGetQueryObjectuiv(gpuQueries[readIdx][4], GL_QUERY_RESULT_AVAILABLE, &available);
        if (available) {
            GLuint64 ns[5]{};
            for (int i = 0; i < 5; ++i)
                glGetQueryObjectui64v(gpuQueries[readIdx][i], GL_QUERY_RESULT, &ns[i]);
            stats.shadowsMs = static_cast<float>(ns[0]) * 1e-6f;
            stats.prepassMs = static_cast<float>(ns[1]) * 1e-6f;
            stats.ssaoMs = static_cast<float>(ns[2]) * 1e-6f;
            stats.sceneMs = static_cast<float>(ns[3]) * 1e-6f;
            stats.postFxMs = static_cast<float>(ns[4]) * 1e-6f;
            stats.totalGpuMs = stats.shadowsMs + stats.prepassMs + stats.ssaoMs + stats.sceneMs + stats.postFxMs;
        }
    }
    stats.drawCalls = 0;
    stats.impostorDraws = 0;
    stats.cullStats = GpuCullStats{};
    const bool useGpuDriven = gpuDrivenEnabled && gpuCuller.IsInitialized();
    if (useGpuDriven) {
        gpuCuller.BeginFrame();
    }

    // Upload shared ZealCamera UBO once for all shaders (binding = 0)
    const CameraUniformData camUbo = CameraUniformData::FromView(cameraView, Time::ElapsedTime());
    cameraUbo.Update(0, sizeof(camUbo), &camUbo);
    cameraUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 0);
    prevViewProjection = cameraView.viewProjection;
    UploadLightsSSBO(scene, cameraView);
    if (clusteredForwardEnabled && clusteredLights.IsInitialized()) {
        clusteredLights.Update(cameraView);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    const float background[] = { scene.lighting.background.x, scene.lighting.background.y, scene.lighting.background.z, 1.f }, one = 1.f;
    const GLuint zero[4] = { 0, 0, 0, 0 };
    glClearBufferfv(GL_COLOR, 0, background); glClearBufferuiv(GL_COLOR, 1, zero); glClearBufferfv(GL_DEPTH, 0, &one);

    const auto& view = cameraView.view;
    const auto& projection = cameraView.projection;
    if (grid)
    {
        glUseProgram(gridProgram);
        glUniformMatrix4fv(glGetUniformLocation(gridProgram, "viewProjection"), 1, GL_FALSE, glm::value_ptr(cameraView.viewProjection));
        glBindVertexArray(gridVao); glDrawArrays(GL_LINES, 0, gridCount); glBindVertexArray(0);
    }
    glActiveTexture(GL_TEXTURE0);

    struct RenderItem {
        const GpuMesh* mesh = nullptr;
        std::size_t lodIndex = 0;
        std::size_t subMeshIndex = 0;
        glm::mat4 model{ 1.0f };
        glm::vec3 worldCenter{ 0.0f };
        float worldRadius = 1.0f;
        uint32_t objectId = 0;
        float lodFade = 0.0f;
        float distanceSq = 0.0f;
        bool inFrustum = true;
        bool selectedOutline = false;
        MaterialAsset material;
    };

    // Extract normalized camera frustum planes once per frame for CPU culling of dynamic/direct queues
    glm::vec4 camFrustumPlanes[6];
    {
        const glm::mat4& vp = cameraView.viewProjection;
        const glm::vec4 row0(vp[0][0], vp[1][0], vp[2][0], vp[3][0]);
        const glm::vec4 row1(vp[0][1], vp[1][1], vp[2][1], vp[3][1]);
        const glm::vec4 row2(vp[0][2], vp[1][2], vp[2][2], vp[3][2]);
        const glm::vec4 row3(vp[0][3], vp[1][3], vp[2][3], vp[3][3]);
        camFrustumPlanes[0] = row3 + row0; // Left
        camFrustumPlanes[1] = row3 - row0; // Right
        camFrustumPlanes[2] = row3 + row1; // Bottom
        camFrustumPlanes[3] = row3 - row1; // Top
        camFrustumPlanes[4] = row3 + row2; // Near
        camFrustumPlanes[5] = row3 - row2; // Far
        for (int pi = 0; pi < 6; ++pi) {
            const float len = glm::length(glm::vec3(camFrustumPlanes[pi]));
            if (len > 1e-6f) camFrustumPlanes[pi] /= len;
        }
    }
    auto sphereInCamFrustum = [&](const glm::vec3& c, float r) -> bool {
        for (int pi = 0; pi < 6; ++pi) {
            if (glm::dot(glm::vec3(camFrustumPlanes[pi]), c) + camFrustumPlanes[pi].w < -r) {
                return false;
            }
        }
        return true;
    };
    struct ImpostorRenderItem {
        const ImpostorAsset* impostor = nullptr;
        glm::mat4 model{ 1.0f };
        glm::mat4 invModel{ 1.0f };
        glm::vec4 tint{ 1.0f };
        uint32_t objectId = 0;
        float lodFade = 0.0f;
    };
    struct SkinnedRenderItem {
        const Model* mesh = nullptr;
        glm::mat4 model{ 1.0f };
        uint32_t objectId = 0;
        std::size_t subMeshIndex = 0;
        std::size_t paletteIndex = 0;
        bool useSubMesh = false;
        bool selectedOutline = false;
        MaterialAsset material;
        SkinPrimitive part;
        int matrixOffset{}, shapeOffset{}, shapeCount{};
    };
    std::vector<RenderItem> opaqueQueue;
    std::vector<RenderItem> cutoutQueue;
    std::vector<RenderItem> transparentQueue;
    std::vector<RenderItem> selectedOutlines;
    std::vector<ImpostorRenderItem> impostorQueue;
    std::vector<SkinnedRenderItem> skinnedQueue;

    struct ActiveShape { uint32_t firstDelta; float weight; };
    std::vector<glm::mat4> matrices;
    std::vector<ActiveShape> shapes;
    const auto bindSkin = [](const Zeal::RHI::ShaderProgram& shader, const SkinnedRenderItem& item) {
        using namespace ZealConstants::Animation;
        shader.SetInt("uSkinMatrixOffset", item.matrixOffset);
        shader.SetInt("uShapeOffset", item.shapeOffset);
        shader.SetInt("uShapeCount", item.shapeCount);
        shader.SetInt("uFirstVertex", static_cast<int>(item.part.firstVertex));
        if (item.shapeCount)
            item.mesh->shapeDeltas.BindBase(Zeal::RHI::BufferBindTarget::Storage, DeltaBinding);
    };

    for(const auto& object : scene.objects) {
        if(!scene.IsVisible(object.id))continue;
        const auto model=scene.WorldMatrix(object.id);

        // Queue static mesh submeshes by material RenderQueue (Opaque / AlphaCutout / Transparent)
        if (!object.mesh.empty() && object.meshVisible) {
            const RuntimeSubMeshSlice* chunkSlice = assets.ResolveRuntimeChunkSlice(object.mesh);
            const GpuMesh* gpuMesh = chunkSlice ? assets.GetGpuMesh(chunkSlice->atlasKey) : assets.GetGpuMesh(object.mesh);
            if (gpuMesh && gpuMesh->Valid()) {
                // Transform all 8 local AABB corners so world bounds stay conservative under any scale/rotation/shear
                const glm::vec3 bMin = chunkSlice ? chunkSlice->boundsMin : gpuMesh->BoundsMin();
                const glm::vec3 bMax = chunkSlice ? chunkSlice->boundsMax : gpuMesh->BoundsMax();
                glm::vec3 worldMin(std::numeric_limits<float>::max());
                glm::vec3 worldMax(std::numeric_limits<float>::lowest());
                for (int cornerIdx = 0; cornerIdx < 8; ++cornerIdx) {
                    const glm::vec3 localCorner(
                        (cornerIdx & 1) ? bMax.x : bMin.x,
                        (cornerIdx & 2) ? bMax.y : bMin.y,
                        (cornerIdx & 4) ? bMax.z : bMin.z);
                    const glm::vec3 worldCorner = glm::vec3(model * glm::vec4(localCorner, 1.0f));
                    worldMin = glm::min(worldMin, worldCorner);
                    worldMax = glm::max(worldMax, worldCorner);
                }
                const glm::vec3 worldCenter = (worldMin + worldMax) * 0.5f;
                const float worldRadius = std::max(glm::length(worldMax - worldCenter) * ZealConstants::Rendering::BoundsPadding, ZealConstants::Rendering::MinLodDistance);
                const glm::vec3 toCam = worldCenter - cameraView.position;
                const float distSq = glm::dot(toCam, toCam);
                const float dist = std::max(std::sqrt(distSq), ZealConstants::Rendering::MinLodDistance);
                const float halfTan = std::tan(glm::radians(std::clamp(cameraView.fovDegrees, 1.0f, ZealConstants::Rendering::MaxFovDegrees)) * 0.5f);
                const float screenFraction = worldRadius / std::max(dist * halfTan, 0.0001f);
                const bool isSelected = (object.id == selected && scene.view.highlightSelection);

                const ImpostorAsset* impostor = (impostorsEnabled && chunkSlice == nullptr) ? assets.GetImpostor(object.mesh) : nullptr;
                const bool hasAnyAssignedMaterial = std::any_of(object.materials.begin(), object.materials.end(),
                    [](const std::string& key) { return !key.empty(); });
                const glm::vec4 impostorTint = hasAnyAssignedMaterial ? glm::vec4(1.0f) : glm::vec4(glm::vec3(object.color), 1.0f);

                const bool isDynamicObject =
                    object.player.has_value() || object.characterController.has_value() || object.navMeshAgent.has_value() ||
                    (object.cloth && object.cloth->enabled) ||
                    (object.rigidBody && object.rigidBody->enabled && object.rigidBody->bodyType != BodyType::Static);

                // Route both static geometry AND dynamic fracture-atlas chunks through GpuCuller MultiDrawIndirect
                // (dynamic chunks set skipHiZ=true so they keep GPU frustum culling without stale-frame Hi-Z pop-in).
                const bool canGpuCull = useGpuDriven && (!isDynamicObject || chunkSlice != nullptr);

                if (canGpuCull) {
                    const glm::mat4 invModel = impostor ? glm::inverse(model) : glm::mat4(1.0f);
                    const std::vector<SubMesh>& lod0Subs = gpuMesh->Lods()[0].submeshes;
                    bool emittedImpostor = false;

                    const std::size_t iterCount = chunkSlice ? chunkSlice->subMeshIndices.size() : lod0Subs.size();
                    for (std::size_t idx = 0; idx < iterCount; ++idx) {
                        const std::size_t s = chunkSlice ? chunkSlice->subMeshIndices[idx] : idx;
                        if (s >= lod0Subs.size()) continue;
                        const std::uint32_t slot = lod0Subs[s].materialSlot;
                        MaterialAsset mat;
                        std::string batchMatKey;
                        const bool slotHasMat = (slot < object.materials.size() && !object.materials[slot].empty());
                        const MaterialAsset* loadedMat = slotHasMat ? assets.GetMaterial(object.materials[slot]) : nullptr;

                        if (loadedMat) {
                            mat = *loadedMat;
                            batchMatKey = "mat:" + assets.ResolveKey(object.materials[slot]);
                        }
                        else {
                            mat.shader = MaterialShader::StandardPBR;
                            mat.albedoColor = object.color;
                            mat.albedoMap = object.texture;
                            mat.doubleSided = object.doubleSided;
                            mat.alphaCutoff = object.alphaCutoff;
                            mat.emissiveColor = glm::vec3(object.color);
                            mat.emissiveIntensity = object.emission;
                            mat.queue = (object.color.a < ZealConstants::Rendering::OpaqueAlpha) ? RenderQueue::Transparent
                                : (object.alphaCutoff > ZealConstants::Rendering::MaterialThreshold) ? RenderQueue::AlphaCutout
                                : RenderQueue::Opaque;

                            if (object.texture.empty() && object.alphaCutoff <= ZealConstants::Rendering::MaterialThreshold && object.emission <= ZealConstants::Rendering::MaterialThreshold) {
                                batchMatKey = object.doubleSided ? "def:1" : "def:0";
                            }
                            else {
                                batchMatKey = "def:" + object.texture + "|" + (object.doubleSided ? "1" : "0") + "|" +
                                    std::to_string(static_cast<int>(std::round(object.alphaCutoff * ZealConstants::Rendering::AlphaKeyScale)));
                                if (object.emission > ZealConstants::Rendering::MaterialThreshold) {
                                    batchMatKey += "|em:" + std::to_string(static_cast<int>(std::round(object.emission * 100.0f))) +
                                        "_" + std::to_string(static_cast<int>(std::round(object.color.r * 255.0f))) +
                                        "_" + std::to_string(static_cast<int>(std::round(object.color.g * 255.0f))) +
                                        "_" + std::to_string(static_cast<int>(std::round(object.color.b * 255.0f)));
                                }
                            }
                        }

                        // Transparent and custom shaders stay on the direct draw queue
                        if (mat.queue == RenderQueue::Transparent || mat.shader == MaterialShader::Custom) {
                            const LodSelection lodSel = SelectLodForCamera(
                                gpuMesh->Lods(), worldCenter, worldRadius, cameraView.position, cameraView.fovDegrees);
                            const std::size_t safeLod = (lodSel.primaryLod < gpuMesh->Lods().size() &&
                                                         s < gpuMesh->Lods()[lodSel.primaryLod].submeshes.size())
                                ? lodSel.primaryLod : 0;
                            RenderItem item;
                            item.mesh = gpuMesh;
                            item.lodIndex = safeLod;
                            item.subMeshIndex = s;
                            item.model = model;
                            item.worldCenter = worldCenter;
                            item.worldRadius = worldRadius;
                            item.objectId = object.id;
                            item.distanceSq = distSq;
                            item.inFrustum = sphereInCamFrustum(worldCenter, worldRadius);
                            item.selectedOutline = isSelected;
                            item.material = mat;
                            if (mat.queue == RenderQueue::Transparent) transparentQueue.push_back(std::move(item));
                            else if (mat.queue == RenderQueue::AlphaCutout) cutoutQueue.push_back(std::move(item));
                            else opaqueQueue.push_back(std::move(item));
                            continue;
                        }

                        const bool emitImp = (impostor != nullptr) && !emittedImpostor;
                        if (emitImp) emittedImpostor = true;

                        gpuCuller.SubmitStaticSubmesh(object, model, invModel, worldCenter, worldRadius,
                            *gpuMesh, s, mat, batchMatKey, loadedMat != nullptr, impostor, emitImp, isDynamicObject);

                        if (isSelected) {
                            RenderItem outlineItem;
                            outlineItem.mesh = gpuMesh;
                            outlineItem.lodIndex = 0;
                            outlineItem.subMeshIndex = s;
                            outlineItem.model = model;
                            outlineItem.objectId = object.id;
                            selectedOutlines.push_back(std::move(outlineItem));
                        }
                    }
                    continue;
                }

                bool drawGeometry = true;
                bool overrideGeomFade = false;
                float geomFadeOut = 0.0f;

                if (impostor) {
                    const float threshold = std::clamp(impostor->screenSizeThreshold * std::max(impostorDistanceScale, ZealConstants::Rendering::MinImpostorScale), ZealConstants::Rendering::MinScreenThreshold, ZealConstants::Rendering::MaxScreenThreshold);
                    const float band = threshold * ZealConstants::Rendering::ImpostorBlendFraction;

                    if (forceImpostors || screenFraction <= threshold) {
                        ImpostorRenderItem imp;
                        imp.impostor = impostor;
                        imp.model = model;
                        imp.invModel = glm::inverse(model);
                        imp.tint = impostorTint;
                        imp.objectId = object.id;
                        imp.lodFade = 0.0f;
                        impostorQueue.push_back(imp);
                        drawGeometry = false;
                    }
                    else if (screenFraction < threshold + band && band > 1e-5f) {
                        const float fade = std::clamp((threshold + band - screenFraction) / band, 0.0f, 1.0f);
                        ImpostorRenderItem imp;
                        imp.impostor = impostor;
                        imp.model = model;
                        imp.invModel = glm::inverse(model);
                        imp.tint = impostorTint;
                        imp.objectId = object.id;
                        imp.lodFade = -fade;
                        impostorQueue.push_back(imp);
                        overrideGeomFade = true;
                        geomFadeOut = fade;
                    }
                }

                if (drawGeometry) {
                    const LodSelection lodSel = SelectLodForCamera(
                        gpuMesh->Lods(), worldCenter, worldRadius, cameraView.position, cameraView.fovDegrees);

                    std::size_t lodCountToDraw = 1;
                    std::size_t drawLods[2] = { lodSel.primaryLod, lodSel.secondaryLod };
                    float drawFades[2] = { 0.0f, 0.0f };
                    if (overrideGeomFade) {
                        drawLods[0] = gpuMesh->Lods().size() - 1;
                        drawFades[0] = geomFadeOut;
                    }
                    else if (lodSel.blend > ZealConstants::Rendering::MinLodBlend && lodSel.secondaryLod != lodSel.primaryLod) {
                        lodCountToDraw = 2;
                        drawFades[0] = lodSel.blend;
                        drawFades[1] = -lodSel.blend;
                    }

                    for (std::size_t p = 0; p < lodCountToDraw; ++p) {
                        const std::size_t lodIdx = drawLods[p];
                        const std::vector<SubMesh>& subs = gpuMesh->Lods()[lodIdx].submeshes;
                        const std::size_t iterCount = chunkSlice ? chunkSlice->subMeshIndices.size() : subs.size();
                        for (std::size_t idx = 0; idx < iterCount; ++idx) {
                            const std::size_t s = chunkSlice ? chunkSlice->subMeshIndices[idx] : idx;
                            if (s >= subs.size()) continue;
                            const std::uint32_t slot = subs[s].materialSlot;
                            MaterialAsset mat;
                            const MaterialAsset* loadedMat = (slot < object.materials.size() && !object.materials[slot].empty())
                                ? assets.GetMaterial(object.materials[slot]) : nullptr;
                            if (loadedMat) {
                                mat = *loadedMat;
                            }
                            else {
                                mat.shader = MaterialShader::StandardPBR;
                                mat.albedoColor = object.color;
                                mat.albedoMap = object.texture;
                                mat.doubleSided = object.doubleSided;
                                mat.alphaCutoff = object.alphaCutoff;
                                mat.emissiveColor = glm::vec3(object.color);
                                mat.emissiveIntensity = object.emission;
                                mat.queue = (object.color.a < ZealConstants::Rendering::OpaqueAlpha) ? RenderQueue::Transparent
                                    : (object.alphaCutoff > ZealConstants::Rendering::MaterialThreshold) ? RenderQueue::AlphaCutout
                                    : RenderQueue::Opaque;
                            }

                            RenderItem item;
                            item.mesh = gpuMesh;
                            item.lodIndex = lodIdx;
                            item.subMeshIndex = s;
                            item.model = model;
                            item.worldCenter = worldCenter;
                            item.worldRadius = worldRadius;
                            item.objectId = object.id;
                            item.lodFade = drawFades[p];
                            item.distanceSq = distSq;
                            item.inFrustum = sphereInCamFrustum(worldCenter, worldRadius);
                            item.selectedOutline = (isSelected && p == 0);
                            item.material = std::move(mat);

                            if (item.material.queue == RenderQueue::Transparent)      transparentQueue.push_back(std::move(item));
                            else if (item.material.queue == RenderQueue::AlphaCutout) cutoutQueue.push_back(std::move(item));
                            else opaqueQueue.push_back(std::move(item));
                        }
                    }
                }
            }
        }

        // Queue skinned glTF/GLB submeshes for unified Shadow, DepthNormal Pre-Pass, and PBR/Toon/Unlit shading
        if (object.skinnedMesh && object.skinnedMesh->enabled && !object.skinnedMesh->modelAsset.empty()) {
            const Model* skinnedModel = assets.GetSkinnedModel(object.skinnedMesh->modelAsset);
            const SkinnedModelAsset* skinnedAsset = assets.GetSkinnedAsset(object.skinnedMesh->modelAsset);
            if (skinnedModel && skinnedAsset) {
                const SkinnedModelAsset& asset = *skinnedAsset;
                const std::vector<glm::mat4>* palette = &asset.restMatrices;
                if (skinPalettes) {
                    const auto found = skinPalettes->find(object.id);
                    if (found != skinPalettes->end() && found->second.size() == palette->size())
                        palette = &found->second;
                }
                const int matrixOffset = static_cast<int>(matrices.size());
                if (palette->empty()) matrices.emplace_back(1.0f);
                else matrices.insert(matrices.end(), palette->begin(), palette->end());

                const std::vector<float>& weights = object.skinnedMesh->morphWeights.size() == asset.defaultWeights.size()
                    ? object.skinnedMesh->morphWeights : asset.defaultWeights;
                for (const SkinPrimitive& part : asset.primitives) {
                    SkinnedRenderItem item;
                    item.mesh = skinnedModel;
                    item.model = model;
                    item.objectId = object.id;
                    item.selectedOutline = (object.id == selected && scene.view.highlightSelection);
                    item.part = part;
                    item.matrixOffset = matrixOffset;
                    item.shapeOffset = static_cast<int>(shapes.size());
                    for (uint32_t i = 0; i < part.shapeCount; ++i) {
                        const float weight = weights[part.firstShape + i];
                        if (weight != 0.0f) {
                            shapes.push_back({part.deltaOffset + i * part.vertexCount, weight});
                            ++item.shapeCount;
                        }
                    }
                    const std::uint32_t slot = part.materialSlot;
                    const MaterialAsset* loadedMat = nullptr;
                    if (slot < object.skinnedMesh->materials.size() && !object.skinnedMesh->materials[slot].empty()) {
                        loadedMat = assets.GetMaterial(object.skinnedMesh->materials[slot]);
                    }
                    if (!loadedMat) {
                        const size_t objSlot = object.materials.size() == 1 ? 0 : slot;
                        if (objSlot < object.materials.size() && !object.materials[objSlot].empty()) {
                            loadedMat = assets.GetMaterial(object.materials[objSlot]);
                        }
                    }
                    if (loadedMat) {
                        item.material = *loadedMat;
                    } else if (slot < asset.embeddedMaterials.size()) {
                        const SkinnedEmbeddedMaterial& emb = asset.embeddedMaterials[slot];
                        item.material.shader = MaterialShader::StandardPBR;
                        item.material.albedoColor = emb.albedoColor * object.skinnedMesh->color;
                        item.material.metallic = emb.metallic;
                        item.material.roughness = emb.roughness;
                        item.material.emissiveColor = emb.emissiveColor;
                        item.material.emissiveIntensity = (emb.emissiveIntensity > 0.0f) ? emb.emissiveIntensity : object.emission;
                        item.material.doubleSided = emb.doubleSided || object.doubleSided;
                        item.material.alphaCutoff = emb.alphaCutout ? emb.alphaCutoff : object.alphaCutoff;
                        item.material.albedoMap = !emb.albedoTextureUri.empty() ? emb.albedoTextureUri : object.skinnedMesh->texture;
                        item.material.normalMap = emb.normalTextureUri;
                        item.material.metallicRoughnessMap = emb.metallicRoughnessTextureUri;
                        item.material.aoMap = emb.occlusionTextureUri;
                        item.material.emissiveMap = emb.emissiveTextureUri;
                        if (emb.transparent || item.material.albedoColor.a < ZealConstants::Rendering::OpaqueAlpha) {
                            item.material.queue = RenderQueue::Transparent;
                        } else if (emb.alphaCutout || object.alphaCutoff > ZealConstants::Rendering::MaterialThreshold) {
                            item.material.queue = RenderQueue::AlphaCutout;
                        } else {
                            item.material.queue = RenderQueue::Opaque;
                        }
                    } else {
                        item.material.shader = MaterialShader::StandardPBR;
                        item.material.albedoColor = object.skinnedMesh->color;
                        item.material.albedoMap = object.skinnedMesh->texture;
                        item.material.doubleSided = object.doubleSided;
                        item.material.alphaCutoff = object.alphaCutoff;
                        item.material.emissiveColor = glm::vec3(object.skinnedMesh->color);
                        item.material.emissiveIntensity = object.emission;
                        item.material.queue = (object.skinnedMesh->color.a < ZealConstants::Rendering::OpaqueAlpha) ? RenderQueue::Transparent
                            : (object.alphaCutoff > ZealConstants::Rendering::MaterialThreshold) ? RenderQueue::AlphaCutout
                            : RenderQueue::Opaque;
                    }
                    skinnedQueue.push_back(std::move(item));
                }
            }
        }
    }
    // Each pose is uploaded once and reused by every pass, including the outline.
    stats.skinMatrices = static_cast<std::uint32_t>(matrices.size());
    stats.activeMorphs = static_cast<std::uint32_t>(shapes.size());
    const auto upload = [this](Zeal::RHI::GpuBuffer& buffer, unsigned int binding, size_t bytes, const void* data) {
        if (!bytes) return;
        if (bytes > static_cast<size_t>(maxStorageBytes))
            throw std::runtime_error("Animation data exceeds the device storage block limit.");
        if (buffer.Size() < bytes) buffer.Create(bytes, data, Zeal::RHI::BufferUsage::Stream);
        else buffer.Update(0, bytes, data);
        buffer.BindBase(Zeal::RHI::BufferBindTarget::Storage, binding);
    };
    upload(skinBuffer, ZealConstants::Animation::SkinBinding, matrices.size() * sizeof(glm::mat4), matrices.data());
    upload(shapeBuffer, ZealConstants::Animation::WeightBinding, shapes.size() * sizeof(ActiveShape), shapes.data());

    GpuCullConfig cullCfg;
    cullCfg.frustumEnabled = gpuFrustumCulling;
    cullCfg.hiZEnabled = gpuHiZCulling;
    cullCfg.impostorsEnabled = impostorsEnabled;
    cullCfg.forceImpostors = forceImpostors;
    cullCfg.freezeCullingCamera = freezeCullingCamera;
    cullCfg.impostorDistanceScale = impostorDistanceScale;

    if (useGpuDriven) {
        gpuCuller.PrepareFrameBuffers();
    }

        // Shadow Maps Pass (3 Directional CSM Cascades + 1 Primary Spot Shadow)
    glBeginQuery(GL_TIME_ELAPSED, gpuQueries[queryWriteIdx][0]);
    GpuShadowsData shadowsData;
    glm::vec3 activeSunDir = glm::normalize(glm::vec3(0.5f, 0.85f, 0.35f));
    glm::vec3 activeSunColor(1.0f, 0.96f, 0.90f);

    // Resolve primary directional sun and first spot light unconditionally so skybox/fog/probes stay accurate even with shadows off.
    int dirIndex = -1;
    int spotIndex = -1;
    glm::vec3 spotPos(0.0f), spotDir(0.0f, 0.0f, -1.0f);
    float spotRange = 15.0f, spotOuter = 25.0f;
    float activeSunIntensity = 1.0f;
    int lightIdx = 0;
    bool foundDir = false;
    for (const GameObject& object : scene.objects) {
        if (!object.light || !object.light->enabled || !scene.IsVisible(object.id)) continue;
        const LightComponent& l = *object.light;
        const glm::mat4 wMat = scene.WorldMatrix(object.id);
        glm::vec3 pos = glm::vec3(wMat[3]);
        glm::vec3 rawDir = glm::mat3(wMat) * glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 dir = (glm::length(rawDir) > 1e-5f) ? glm::normalize(rawDir) : glm::vec3(0.0f, 0.0f, -1.0f);
        if (l.followCamera) { pos = cameraView.position; dir = cameraView.forward; }
        if (l.type == LightType::Directional && !foundDir) {
            activeSunDir = -dir;
            activeSunColor = SrgbToLinearCpu(l.color);
            activeSunIntensity = l.intensity;
            dirIndex = lightIdx;
            foundDir = true;
        }
        else if (l.type == LightType::Spot && spotIndex < 0) {
            spotIndex = lightIdx;
            spotPos = pos;
            spotDir = dir;
            spotRange = std::max(l.range, 1.0f);
            spotOuter = std::clamp(l.outerAngle, 5.0f, 80.0f);
        }
        ++lightIdx;
    }
    if (lightIdx == 0) {
        // Matches UploadLightsSSBO's fallback directional sun at light index 0
        const glm::vec3 fallbackDir = glm::length(scene.lighting.position) > ZealConstants::Rendering::MinSunDirectionLength
            ? glm::normalize(-scene.lighting.position)
            : glm::normalize(glm::vec3(0.5f, -1.0f, -0.35f));
        activeSunDir = -fallbackDir;
        activeSunIntensity = 1.0f;
        dirIndex = 0;
    } else if (!foundDir) {
        activeSunIntensity = 0.0f;
    }

    const bool hasShadowCasters = !opaqueQueue.empty() || !cutoutQueue.empty() || !impostorQueue.empty()
        || !skinnedQueue.empty() || (useGpuDriven && gpuCuller.HasStagedInstances());
    if (shadowsEnabled && hasShadowCasters) {
        const GLuint whiteTexShadow = assets.GetTexture("", true);
        const std::function<void(const Zeal::RHI::Framebuffer&, const glm::mat4&, const glm::vec4&, float)> renderShadowMap =
            [&](const Zeal::RHI::Framebuffer& targetFbo, const glm::mat4& lightVP, const glm::vec4& lightDirOrPos, float minShadowRadius) {
                targetFbo.Bind();
                glViewport(0, 0, 2048, 2048);
            glDisable(GL_BLEND);
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glDepthFunc(GL_LESS);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT); // Front-face culling reduces shadow acne
            const float oneDepth = 1.0f;
            glClearBufferfv(GL_DEPTH, 0, &oneDepth);

            shadowShader.Bind();
            shadowShader.SetMat4("uLightVP", lightVP);
            shadowShader.SetInt("uAlbedoMap", 0);
            shadowShader.SetInt("uSkinned", 0);

            if (useGpuDriven && gpuCuller.HasStagedInstances()) {
                gpuCuller.DispatchShadowCull(lightVP, cameraView, cullCfg, minShadowRadius);
                shadowShader.Bind();
                shadowShader.SetInt("uUseGpuInstancing", 1);
                gpuCuller.BindGeometryBuffers();
                for (const GpuGeometryBatch& batch : gpuCuller.GeometryBatches()) {
                    const MaterialAsset& mat = batch.material;
                    if (mat.doubleSided) {
                        glDisable(GL_CULL_FACE);
                    } else {
                        glEnable(GL_CULL_FACE);
                        glCullFace(GL_FRONT);
                    }
                    shadowShader.SetVec4("uAlbedoColor", mat.albedoColor);
                    const bool isCutout = (mat.queue == RenderQueue::AlphaCutout);
                    shadowShader.SetFloat("uAlphaCutoff", isCutout ? mat.alphaCutoff : 0.0f);
                    if (isCutout) {
                        glActiveTexture(GL_TEXTURE0);
                        glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.albedoMap, true));
                    }
                    glBindVertexArray(batch.mesh->Vao());
                    const std::uintptr_t cmdOffset = static_cast<std::uintptr_t>(batch.firstCmdIndex) * sizeof(DrawElementsIndirectCommand);
                    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                        reinterpret_cast<const void*>(cmdOffset),
                        static_cast<GLsizei>(batch.cmdCount),
                        static_cast<GLsizei>(sizeof(DrawElementsIndirectCommand)));
                    ++stats.drawCalls;
                }
                glBindVertexArray(0);
                glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

                if (!gpuCuller.ImpostorBatches().empty() && impostorShadowShader.Valid()) {
                    glDisable(GL_CULL_FACE);
                    impostorShadowShader.Bind();
                    impostorShadowShader.SetInt("uUseGpuInstancing", 1);
                    impostorShadowShader.SetMat4("uLightVP", lightVP);
                    impostorShadowShader.SetVec4("uShadowLightDirOrPos", lightDirOrPos);
                    impostorShadowShader.SetInt("uAlbedoAtlas", 0);
                    gpuCuller.BindImpostorBuffers();
                    glBindVertexArray(fullscreenVao);
                    for (const GpuImpostorBatch& impBatch : gpuCuller.ImpostorBatches()) {
                        const ImpostorAsset& imp = *impBatch.impostor;
                        impostorShadowShader.SetVec3("uBoundsCenter", imp.boundsCenter);
                        impostorShadowShader.SetFloat("uBoundsRadius", imp.boundsRadius);
                        impostorShadowShader.SetInt("uGridSize", imp.gridSize);
                        impostorShadowShader.SetFloat("uAtlasSize", static_cast<float>(imp.atlasSize));
                        impostorShadowShader.SetInt("uHemiOctahedron", imp.hemiOctahedron ? 1 : 0);
                        glActiveTexture(GL_TEXTURE0);
                        glBindTexture(GL_TEXTURE_2D, assets.GetTexture(imp.albedoAtlasKey, true));
                        const std::uintptr_t cmdOffset = static_cast<std::uintptr_t>(impBatch.cmdIndex) * sizeof(DrawArraysIndirectCommand);
                        glDrawArraysIndirect(GL_TRIANGLES, reinterpret_cast<const void*>(cmdOffset));
                        ++stats.drawCalls;
                    }
                    glBindVertexArray(0);
                    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
                    glEnable(GL_CULL_FACE);
                    glCullFace(GL_FRONT);
                    shadowShader.Bind();
                }
            }

            shadowShader.SetInt("uUseGpuInstancing", 0);
            shadowShader.SetInt("uSkinned", 0);
            glActiveTexture(GL_TEXTURE0);
            GLuint boundShadowTex = 0;
            int lastDoubleSided = -1;
            const std::vector<RenderItem>* lists[2] = { &opaqueQueue, &cutoutQueue };
            for (int li = 0; li < 2; ++li) {
                for (const RenderItem& item : *lists[li]) {
                    if (minShadowRadius > 0.0f && item.worldRadius < minShadowRadius) {
                        continue; // Skip tiny debris/props in far shadow cascades where they are sub-texel
                    }
                    const int ds = item.material.doubleSided ? 1 : 0;
                    if (ds != lastDoubleSided) {
                        lastDoubleSided = ds;
                        if (ds) {
                            glDisable(GL_CULL_FACE);
                        } else {
                            glEnable(GL_CULL_FACE);
                            glCullFace(GL_FRONT);
                        }
                    }
                    shadowShader.SetMat4("uModel", item.model);
                    const bool isCutout = (item.material.queue == RenderQueue::AlphaCutout);
                    shadowShader.SetFloat("uAlphaCutoff", isCutout ? item.material.alphaCutoff : 0.0f);
                    if (isCutout) {
                        shadowShader.SetVec4("uAlbedoColor", item.material.albedoColor);
                        const GLuint tex = item.material.albedoMap.empty() ? whiteTexShadow : assets.GetTexture(item.material.albedoMap, true);
                        if (tex != boundShadowTex) {
                            boundShadowTex = tex;
                            glBindTexture(GL_TEXTURE_2D, tex);
                        }
                    } else if (boundShadowTex != whiteTexShadow) {
                        boundShadowTex = whiteTexShadow;
                        glBindTexture(GL_TEXTURE_2D, whiteTexShadow);
                    }
                    item.mesh->DrawSubMesh(item.lodIndex, item.subMeshIndex);
                    ++stats.drawCalls;
                }
            }

            if (!skinnedQueue.empty()) {
                shadowShader.SetInt("uSkinned", 1);
                for (const SkinnedRenderItem& item : skinnedQueue) {
                    if (item.material.queue == RenderQueue::Transparent) continue;
                    if (item.material.doubleSided) {
                        glDisable(GL_CULL_FACE);
                    } else {
                        glEnable(GL_CULL_FACE);
                        glCullFace(GL_FRONT);
                    }
                    shadowShader.SetMat4("uModel", item.model);
                    shadowShader.SetVec4("uAlbedoColor", item.material.albedoColor);
                    shadowShader.SetFloat("uAlphaCutoff", item.material.queue == RenderQueue::AlphaCutout ? item.material.alphaCutoff : 0.0f);
                    bindSkin(shadowShader, item);
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, assets.GetTexture(item.material.albedoMap, true));
                    item.mesh->DrawPrimitive(item.part);
                    ++stats.drawCalls;
                }
                shadowShader.SetInt("uSkinned", 0);
            }

            if (!impostorQueue.empty() && impostorShadowShader.Valid()) {
                glDisable(GL_CULL_FACE);
                impostorShadowShader.Bind();
                impostorShadowShader.SetInt("uUseGpuInstancing", 0);
                impostorShadowShader.SetMat4("uLightVP", lightVP);
                impostorShadowShader.SetVec4("uShadowLightDirOrPos", lightDirOrPos);
                impostorShadowShader.SetInt("uAlbedoAtlas", 0);
                glBindVertexArray(fullscreenVao);
                for (const ImpostorRenderItem& item : impostorQueue) {
                    const ImpostorAsset& imp = *item.impostor;
                    impostorShadowShader.SetMat4("uModel", item.model);
                    impostorShadowShader.SetMat4("uInvModel", item.invModel);
                    impostorShadowShader.SetVec3("uBoundsCenter", imp.boundsCenter);
                    impostorShadowShader.SetFloat("uBoundsRadius", imp.boundsRadius);
                    impostorShadowShader.SetInt("uGridSize", imp.gridSize);
                    impostorShadowShader.SetFloat("uAtlasSize", static_cast<float>(imp.atlasSize));
                    impostorShadowShader.SetInt("uHemiOctahedron", imp.hemiOctahedron ? 1 : 0);
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, assets.GetTexture(imp.albedoAtlasKey, true));
                    glDrawArrays(GL_TRIANGLES, 0, 6);
                    ++stats.drawCalls;
                }
                glBindVertexArray(0);
            }
            };

        if (dirIndex >= 0) {
            const float radii[3] = { 18.0f, 52.0f, 145.0f };
            const float minCasterRadii[3] = { 0.0f, 0.85f, 1.80f };
            const glm::vec3 lightUp = std::fabs(activeSunDir.y) > 0.98f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            for (int c = 0; c < 3; ++c) {
                const float r = radii[c];
                glm::vec3 center = cameraView.position + cameraView.forward * (r * 0.45f);
                // Texel-snap cascade center in light space to eliminate shimmering sawtooth edges
                const glm::mat4 snapView = glm::lookAt(glm::vec3(0.0f) + activeSunDir, glm::vec3(0.0f), lightUp);
                const float texelWorldSize = (r * 2.0f) / 2048.0f;
                glm::vec4 centerLS = snapView * glm::vec4(center, 1.0f);
                centerLS.x = std::floor(centerLS.x / texelWorldSize) * texelWorldSize;
                centerLS.y = std::floor(centerLS.y / texelWorldSize) * texelWorldSize;
                center = glm::vec3(glm::inverse(snapView) * centerLS);

                const glm::mat4 lightView = glm::lookAt(center + activeSunDir * (r * 2.5f), center, lightUp);
                const glm::mat4 lightProj = glm::ortho(-r, r, -r, r, 0.5f, r * 6.0f);
                shadowsData.csmLightVP[c] = lightProj * lightView;
                renderShadowMap(csmFbo[c], shadowsData.csmLightVP[c], glm::vec4(activeSunDir, 0.0f), minCasterRadii[c]);
            }
            shadowsData.shadowFlags.x = 1.0f;
            shadowsData.shadowFlags.w = static_cast<float>(dirIndex);
        } else {
            shadowsData.shadowFlags.w = -1.0f;
        }

        if (spotIndex >= 0) {
            const glm::vec3 spotUp = std::fabs(spotDir.y) > 0.98f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::mat4 spotView = glm::lookAt(spotPos, spotPos + spotDir, spotUp);
            const glm::mat4 spotProj = glm::perspective(glm::radians(spotOuter * 2.0f), 1.0f, 0.1f, spotRange);
            shadowsData.spotLightVP = spotProj * spotView;
            shadowsData.shadowFlags.y = 1.0f;
            shadowsData.shadowFlags.z = static_cast<float>(spotIndex);
            renderShadowMap(spotShadowFbo, shadowsData.spotLightVP, glm::vec4(spotPos, 1.0f), 0.0f);
        }
        glCullFace(GL_BACK);
    }
    shadowsUbo.Update(0, sizeof(shadowsData), &shadowsData);
    shadowsUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 2);
    glEndQuery(GL_TIME_ELAPSED);

    // Main camera GPU Frustum + Hi-Z + LOD/Impostor Culling (populates indirect commands for Pre-Pass & Scene)
    if (useGpuDriven) {
        gpuCuller.DispatchCull(cameraView, cullCfg);
        stats.cullStats = gpuCuller.Stats();
    }

    glBeginQuery(GL_TIME_ELAPSED, gpuQueries[queryWriteIdx][1]);

        // Depth + Normal Pre-Pass (opaque + alpha cutout)
    if (prepassFbo.Valid()) {
        prepassFbo.Bind();
        glViewport(0, 0, width, height);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        const float zeroNormal[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
        const float clearDepth = 1.0f;
        glClearBufferfv(GL_COLOR, 0, zeroNormal);
        glClearBufferfv(GL_DEPTH, 0, &clearDepth);

        depthNormalShader.Bind();
        depthNormalShader.SetInt("uAlbedoMap", 0);
        depthNormalShader.SetInt("uSkinned", 0);

        if (useGpuDriven && !gpuCuller.GeometryBatches().empty()) {
            depthNormalShader.SetInt("uUseGpuInstancing", 1);
            gpuCuller.BindGeometryBuffers();
            for (const GpuGeometryBatch& batch : gpuCuller.GeometryBatches()) {
                const MaterialAsset& mat = batch.material;
                if (mat.doubleSided) glDisable(GL_CULL_FACE);
                else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
                depthNormalShader.SetVec4("uAlbedoColor", mat.albedoColor);
                depthNormalShader.SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.albedoMap, true));
                glBindVertexArray(batch.mesh->Vao());
                const std::uintptr_t cmdOffset = static_cast<std::uintptr_t>(batch.firstCmdIndex) * sizeof(DrawElementsIndirectCommand);
                glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                    reinterpret_cast<const void*>(cmdOffset),
                    static_cast<GLsizei>(batch.cmdCount),
                    static_cast<GLsizei>(sizeof(DrawElementsIndirectCommand)));
            }
            glBindVertexArray(0);
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
        }

        depthNormalShader.SetInt("uUseGpuInstancing", 0);
        const GLuint whiteTexPre = assets.GetTexture("", true);
        GLuint boundPreTex = 0;
        int lastPreDoubleSided = -1;
        glActiveTexture(GL_TEXTURE0);
        const std::vector<RenderItem>* prepassLists[2] = { &opaqueQueue, &cutoutQueue };
        for (int listIdx = 0; listIdx < 2; ++listIdx) {
            for (const RenderItem& item : *prepassLists[listIdx]) {
                if (!item.inFrustum) continue;
                const MaterialAsset& mat = item.material;
                const int ds = mat.doubleSided ? 1 : 0;
                if (ds != lastPreDoubleSided) {
                    lastPreDoubleSided = ds;
                    if (ds) glDisable(GL_CULL_FACE);
                    else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
                }
                depthNormalShader.SetMat4("uModel", item.model);
                depthNormalShader.SetVec4("uAlbedoColor", mat.albedoColor);
                depthNormalShader.SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
                depthNormalShader.SetFloat("uLodFade", item.lodFade);
                const GLuint tex = mat.albedoMap.empty() ? whiteTexPre : assets.GetTexture(mat.albedoMap, true);
                if (tex != boundPreTex) {
                    boundPreTex = tex;
                    glBindTexture(GL_TEXTURE_2D, tex);
                }
                item.mesh->DrawSubMesh(item.lodIndex, item.subMeshIndex);
            }
        }

        if (!skinnedQueue.empty()) {
            depthNormalShader.SetInt("uSkinned", 1);
            depthNormalShader.SetFloat("uLodFade", 0.0f);
            for (const SkinnedRenderItem& item : skinnedQueue) {
                if (item.material.queue == RenderQueue::Transparent) continue;
                const MaterialAsset& mat = item.material;
                if (mat.doubleSided) glDisable(GL_CULL_FACE);
                else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
                depthNormalShader.SetMat4("uModel", item.model);
                depthNormalShader.SetVec4("uAlbedoColor", mat.albedoColor);
                depthNormalShader.SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
                bindSkin(depthNormalShader, item);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.albedoMap, true));
                item.mesh->DrawPrimitive(item.part);
            }
            depthNormalShader.SetInt("uSkinned", 0);
        }

        // Build conservative Hi-Z depth pyramid from the finished pre-pass for next frame's occlusion culling
        if (useGpuDriven) {
            gpuCuller.BuildHiZPyramid(prepassDepthTex.Handle());
        }
    }

    glEndQuery(GL_TIME_ELAPSED);
    glBeginQuery(GL_TIME_ELAPSED, gpuQueries[queryWriteIdx][2]);


    // SSAO + Bilateral Blur (reads prepassDepthTex & prepassNormalTex)
    if (ssaoEnabled && ssaoFbo.Valid() && ssaoBlurFbo.Valid()) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glBindVertexArray(fullscreenVao);

        ssaoFbo.Bind();
        glViewport(0, 0, width, height);
        ssaoShader.Bind();
        ssaoShader.SetInt("uDepthTex", 0);
        ssaoShader.SetInt("uNormalTex", 1);
        ssaoShader.SetInt("uNoiseTex", 2);
        ssaoShader.SetFloat("uRadius", ssaoRadius);
        ssaoShader.SetFloat("uBias", ssaoBias);
        ssaoShader.SetFloat("uPower", ssaoPower);
        const int samplesLoc = ssaoShader.UniformLocation("uSamples");
        if (samplesLoc >= 0) {
            glProgramUniform3fv(ssaoShader.Handle(), samplesLoc, static_cast<GLsizei>(ssaoKernel.size()), glm::value_ptr(ssaoKernel[0]));
        }
        prepassDepthTex.BindUnit(0);
        prepassNormalTex.BindUnit(1);
        ssaoNoiseTex.BindUnit(2);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        ssaoBlurFbo.Bind();
        ssaoBlurShader.Bind();
        ssaoBlurShader.SetInt("uSsaoInput", 0);
        ssaoBlurShader.SetInt("uDepthTex", 1);
        ssaoBlurShader.SetInt("uNormalTex", 2);
        ssaoRawTex.BindUnit(0);
        prepassDepthTex.BindUnit(1);
        prepassNormalTex.BindUnit(2);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glBindVertexArray(0);
        glEnable(GL_DEPTH_TEST);
    }

    glEndQuery(GL_TIME_ELAPSED);
    glBeginQuery(GL_TIME_ELAPSED, gpuQueries[queryWriteIdx][3]);

    // Restore viewport FBO and blit prepass depth when no skinned meshes wrote depth earlier
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glDepthFunc(GL_LEQUAL);

    // Upload LightProbeGroup SH L2 (or sky-baked fallback) to UBO binding = 3
    const glm::vec3 bg = glm::max(scene.lighting.background, glm::vec3(0.0f));
    const float bgLum = std::clamp(glm::dot(bg, glm::vec3(0.2126f, 0.7152f, 0.0722f)), 0.0f, 1.0f);
    const float skyLift = glm::smoothstep(0.015f, 0.25f, bgLum);
    const glm::vec3 skyZenith = bg * 1.15f + glm::vec3(0.015f, 0.03f, 0.07f) * skyLift + glm::vec3(0.004f, 0.007f, 0.018f);
    const glm::vec3 skyHorizon = bg * 1.55f + glm::vec3(0.14f, 0.17f, 0.22f) * skyLift + glm::vec3(0.012f, 0.016f, 0.028f);
    const glm::vec3 skyGround = glm::mix(glm::vec3(0.012f, 0.012f, 0.016f), glm::vec3(0.07f, 0.06f, 0.055f), skyLift);
    const float sunAboveHorizon = glm::smoothstep(-0.08f, 0.12f, activeSunDir.y);
    const glm::vec3 skySunColor = activeSunColor * std::clamp(activeSunIntensity, 0.0f, 2.0f) * sunAboveHorizon;

    const glm::vec3 ambientTint = SrgbToLinearCpu(glm::clamp(scene.lighting.ambientColor, glm::vec3(0.0f), glm::vec3(1.0f)));
    const float ambientGain = std::max(0.0f, scene.lighting.ambientIntensity);
    const float skyMax = std::max({ skyHorizon.r, skyHorizon.g, skyHorizon.b, 0.25f });
    const glm::vec3 probeSkyZenith = glm::mix(glm::vec3(0.95f), skyZenith / skyMax, 0.35f) * ambientTint * (ambientGain * 1.35f);
    const glm::vec3 probeSkyHorizon = glm::mix(glm::vec3(1.0f), skyHorizon / skyMax, 0.35f) * ambientTint * (ambientGain * 1.65f);
    const glm::vec3 probeSkyGround = glm::vec3(0.45f, 0.42f, 0.40f) * ambientTint * (ambientGain * 0.85f);

    SphericalHarmonicsL2 activeProbe;
    bool hasBakedProbe = false;
    for (const GameObject& object : scene.objects) {
        if (object.lightProbeGroup && object.lightProbeGroup->enabled && object.lightProbeGroup->baked && scene.IsVisible(object.id)) {
            activeProbe = object.lightProbeGroup->bakedIrradiance;
            const float defaultAmbient = std::max(ZealConstants::SceneLighting::DefaultAmbientIntensity, 0.001f);
            const glm::vec3 probeScale = ambientTint * (ambientGain / defaultAmbient);
            for (glm::vec3& c : activeProbe.coeff) {
                c *= probeScale;
            }
            hasBakedProbe = true;
            break;
        }
    }
    if (!hasBakedProbe) {
        const glm::vec3 probeSunBounce = skySunColor * std::min(ambientGain / std::max(ZealConstants::SceneLighting::DefaultAmbientIntensity, 0.001f), 1.5f) * 0.25f;
        activeProbe = SphericalHarmonicsL2::BakeSkyAndSun(probeSkyZenith, probeSkyHorizon, probeSkyGround, activeSunDir, probeSunBounce);
    }
    const ProbeUniformData probeData = ProbeUniformData::FromSH(activeProbe, activeSunDir, true);
    probeUbo.Update(0, sizeof(probeData), &probeData);
    probeUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 3);

    // Upload atmospheric distance + height fog UBO (binding = 4) for skybox, opaque, transparent & impostors
    GpuFogData fogData;
    const SceneFog& sf = scene.lighting.fog;
    fogData.colorAndDensity = glm::vec4(SrgbToLinearCpu(sf.color), sf.density);
    fogData.scatterAndPower = glm::vec4(SrgbToLinearCpu(sf.sunScatterColor), sf.sunScatterIntensity);
    fogData.heightParams = glm::vec4(sf.startDistance, sf.heightFalloff, sf.baseHeight, sf.maxOpacity);
    fogData.sunDirAndEnabled = glm::vec4(activeSunDir, sf.enabled ? 1.0f : 0.0f);
    fogData.skyParams = glm::vec4(sf.skyFogBlend, 0.0f, 0.0f, 0.0f);
    fogUbo.Update(0, sizeof(fogData), &fogData);
    fogUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 4);

    if (clusteredForwardEnabled && clusteredLights.IsInitialized()) {
        clusteredLights.BindForShading();
    }

    // Draw procedural HDR Skybox at far plane (z = 1.0)
    if (skyboxEnabled) {
        glDepthMask(GL_FALSE);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_CULL_FACE);
        skyboxShader.Bind();
        skyboxShader.SetVec3("uSkyZenith", skyZenith);
        skyboxShader.SetVec3("uSkyHorizon", skyHorizon);
        skyboxShader.SetVec3("uGroundColor", skyGround);
        skyboxShader.SetVec3("uSunDir", activeSunDir);
        skyboxShader.SetVec3("uSunColor", skySunColor);
        glBindVertexArray(fullscreenVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
    }


    const glm::vec3 ambientSky = probeSkyHorizon;
    const glm::vec3 ambientGround = probeSkyGround;

    // State-caching PBR binder: avoids redundant shader binds, uniform lookups, and texture binds across batches/items.
    const GLuint whiteSrgbTex = assets.GetTexture("", true);
    const GLuint whiteLinTex = assets.GetTexture("", false);
    const GLuint ssaoBindTex = (ssaoEnabled && ssaoBlurTex.Valid()) ? ssaoBlurTex.Handle() : whiteLinTex;

    struct PbrPassStateCache {
        const Zeal::RHI::ShaderProgram* shader = nullptr;
        int instancingMode = -1;
        int doubleSided = -1;
        GLuint tex[5]{ 0, 0, 0, 0, 0 };
        bool hasMaterial = false;
        MaterialAsset lastMat{};

        void Reset() {
            shader = nullptr;
            instancingMode = -1;
            doubleSided = -1;
            for (int i = 0; i < 5; ++i) tex[i] = 0;
            hasMaterial = false;
        }
    } passState;

    auto bindPbrMaterial = [&](const MaterialAsset& mat, bool gpuInstanced) -> const Zeal::RHI::ShaderProgram* {
        const int ds = mat.doubleSided ? 1 : 0;
        if (ds != passState.doubleSided) {
            passState.doubleSided = ds;
            if (ds) glDisable(GL_CULL_FACE);
            else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
        }

        const Zeal::RHI::ShaderProgram* shader = ResolveMaterialShader(mat, assets.Root());
        const int instFlag = gpuInstanced ? 1 : 0;
        const bool shaderChanged = (shader != passState.shader);
        if (shaderChanged) {
            passState.shader = shader;
            passState.instancingMode = instFlag;
            passState.hasMaterial = false;
            shader->Bind();
            shader->SetInt("uUseGpuInstancing", instFlag);
            shader->SetInt("uSkinned", 0);
            clusteredLights.SetShaderUniforms(*shader, clusteredForwardEnabled, clusterHeatmap);
            shader->SetVec3("uAmbientSky", ambientSky);
            shader->SetVec3("uAmbientGround", ambientGround);
            shader->SetInt("uAlbedoMap", 0);
            shader->SetInt("uNormalMap", 1);
            shader->SetInt("uMetallicRoughnessMap", 2);
            shader->SetInt("uAoMap", 3);
            shader->SetInt("uEmissiveMap", 4);
            shader->SetInt("uSsaoMap", 5);
            shader->SetInt("uCsmMap0", 6);
            shader->SetInt("uCsmMap1", 7);
            shader->SetInt("uCsmMap2", 8);
            shader->SetInt("uSpotShadowMap", 9);

            glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, ssaoBindTex);
            csmDepthTex[0].BindUnit(6);
            csmDepthTex[1].BindUnit(7);
            csmDepthTex[2].BindUnit(8);
            spotShadowTex.BindUnit(9);
        } else if (passState.instancingMode != instFlag) {
            passState.instancingMode = instFlag;
            shader->SetInt("uUseGpuInstancing", instFlag);
        }

        const bool sameMat = passState.hasMaterial &&
            passState.lastMat.albedoColor == mat.albedoColor &&
            passState.lastMat.emissiveColor == mat.emissiveColor &&
            passState.lastMat.metallic == mat.metallic &&
            passState.lastMat.roughness == mat.roughness &&
            passState.lastMat.aoStrength == mat.aoStrength &&
            passState.lastMat.normalScale == mat.normalScale &&
            passState.lastMat.emissiveIntensity == mat.emissiveIntensity &&
            passState.lastMat.alphaCutoff == mat.alphaCutoff &&
            passState.lastMat.uvTiling == mat.uvTiling &&
            passState.lastMat.uvOffset == mat.uvOffset &&
            passState.lastMat.queue == mat.queue &&
            passState.lastMat.toonSteps == mat.toonSteps &&
            passState.lastMat.toonSmoothness == mat.toonSmoothness &&
            passState.lastMat.rimColor == mat.rimColor &&
            passState.lastMat.rimStrength == mat.rimStrength &&
            passState.lastMat.albedoMap == mat.albedoMap &&
            passState.lastMat.normalMap == mat.normalMap &&
            passState.lastMat.metallicRoughnessMap == mat.metallicRoughnessMap &&
            passState.lastMat.aoMap == mat.aoMap &&
            passState.lastMat.emissiveMap == mat.emissiveMap;

        if (!sameMat) {
            shader->SetVec4("uAlbedoColor", mat.albedoColor);
            shader->SetVec3("uEmissiveColor", mat.emissiveColor);
            shader->SetVec2("uUvTiling", mat.uvTiling);
            shader->SetVec2("uUvOffset", mat.uvOffset);
            shader->SetFloat("uMetallic", mat.metallic);
            shader->SetFloat("uRoughness", mat.roughness);
            shader->SetFloat("uAoStrength", mat.aoStrength);
            shader->SetFloat("uNormalScale", mat.normalScale);
            shader->SetFloat("uEmissiveIntensity", mat.emissiveIntensity);
            shader->SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
            shader->SetInt("uHasNormalMap", mat.normalMap.empty() ? 0 : 1);
            shader->SetInt("uNormalMapIsBC5", (!mat.normalMap.empty() && assets.IsTextureBC5(mat.normalMap)) ? 1 : 0);
            shader->SetInt("uToonSteps", mat.toonSteps);
            shader->SetFloat("uToonSmoothness", mat.toonSmoothness);
            shader->SetVec3("uRimColor", mat.rimColor);
            shader->SetFloat("uRimStrength", mat.rimStrength);

            const GLuint desiredTex[5] = {
                mat.albedoMap.empty() ? whiteSrgbTex : assets.GetTexture(mat.albedoMap, true),
                mat.normalMap.empty() ? whiteLinTex : assets.GetTexture(mat.normalMap, false),
                mat.metallicRoughnessMap.empty() ? whiteLinTex : assets.GetTexture(mat.metallicRoughnessMap, false),
                mat.aoMap.empty() ? whiteLinTex : assets.GetTexture(mat.aoMap, false),
                mat.emissiveMap.empty() ? whiteSrgbTex : assets.GetTexture(mat.emissiveMap, true)
            };
            for (int ti = 0; ti < 5; ++ti) {
                if (desiredTex[ti] != passState.tex[ti]) {
                    passState.tex[ti] = desiredTex[ti];
                    glActiveTexture(GL_TEXTURE0 + ti);
                    glBindTexture(GL_TEXTURE_2D, desiredTex[ti]);
                }
            }
            passState.lastMat = mat;
            passState.hasMaterial = true;
        }
        return shader;
    };

    const auto drawQueue = [&](const std::vector<RenderItem>& queue, bool isTransparent) {
        if (queue.empty()) return;
        if (isTransparent) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }
        else {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }

        passState.Reset();
        for (const RenderItem& item : queue) {
            if (!item.inFrustum) continue;
            const Zeal::RHI::ShaderProgram* shader = bindPbrMaterial(item.material, false);
            shader->SetMat4("uModel", item.model);
            shader->SetFloat("uLodFade", item.lodFade);
            shader->SetUInt("uObjectId", item.objectId);

            item.mesh->DrawSubMesh(item.lodIndex, item.subMeshIndex);
            ++stats.drawCalls;

            if (item.selectedOutline) {
                unlitShader.Bind();
                unlitShader.SetInt("uUseGpuInstancing", 0);
                unlitShader.SetMat4("uModel", item.model);
                unlitShader.SetVec4("uAlbedoColor", glm::vec4(1.0f, 0.64f, 0.20f, 1.0f));
                unlitShader.SetVec2("uUvTiling", glm::vec2(1.0f));
                unlitShader.SetVec2("uUvOffset", glm::vec2(0.0f));
                unlitShader.SetFloat("uEmissiveIntensity", 0.0f);
                unlitShader.SetFloat("uAlphaCutoff", 0.0f);
                unlitShader.SetFloat("uLodFade", 0.0f);
                unlitShader.SetUInt("uObjectId", item.objectId);
                unlitShader.SetInt("uAlbedoMap", 0);
                glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, whiteSrgbTex);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                glEnable(GL_POLYGON_OFFSET_LINE);
                glPolygonOffset(-1.0f, -1.0f);
                item.mesh->DrawSubMesh(item.lodIndex, item.subMeshIndex);
                glDisable(GL_POLYGON_OFFSET_LINE);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                passState.Reset();
            }
        }
        };

    // GPU-driven MultiDrawIndirect pass for static and fracture-atlas batches
    if (useGpuDriven && !gpuCuller.GeometryBatches().empty()) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        gpuCuller.BindGeometryBuffers();
        passState.Reset();

        for (const GpuGeometryBatch& batch : gpuCuller.GeometryBatches()) {
            bindPbrMaterial(batch.material, true);

            glBindVertexArray(batch.mesh->Vao());
            const std::uintptr_t cmdOffset = static_cast<std::uintptr_t>(batch.firstCmdIndex) * sizeof(DrawElementsIndirectCommand);
            glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                reinterpret_cast<const void*>(cmdOffset),
                static_cast<GLsizei>(batch.cmdCount),
                static_cast<GLsizei>(sizeof(DrawElementsIndirectCommand)));
            ++stats.drawCalls;
        }
        glBindVertexArray(0);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

        if (!selectedOutlines.empty()) {
            unlitShader.Bind();
            unlitShader.SetInt("uUseGpuInstancing", 0);
            unlitShader.SetVec4("uAlbedoColor", glm::vec4(1.0f, 0.64f, 0.20f, 1.0f));
            unlitShader.SetVec2("uUvTiling", glm::vec2(1.0f));
            unlitShader.SetVec2("uUvOffset", glm::vec2(0.0f));
            unlitShader.SetFloat("uEmissiveIntensity", 0.0f);
            unlitShader.SetFloat("uAlphaCutoff", 0.0f);
            unlitShader.SetFloat("uLodFade", 0.0f);
            unlitShader.SetInt("uAlbedoMap", 0);
            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, assets.GetTexture("", true));
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            glEnable(GL_POLYGON_OFFSET_LINE);
            glPolygonOffset(-1.0f, -1.0f);
            for (const RenderItem& out : selectedOutlines) {
                unlitShader.SetMat4("uModel", out.model);
                unlitShader.SetUInt("uObjectId", out.objectId);
                out.mesh->DrawSubMesh(out.lodIndex, out.subMeshIndex);
            }
            glDisable(GL_POLYGON_OFFSET_LINE);
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }
    }

    drawQueue(opaqueQueue, false);
    drawQueue(cutoutQueue, false);

    // Unified PBR / Toon / Unlit forward pass for Skinned Meshes (receives lights, CSM/Spot shadows, SSAO, probes & fog)
    if (!skinnedQueue.empty()) {
        auto drawSkinnedPass = [&](bool transparentPass) {
            if (transparentPass) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
            } else {
                glDisable(GL_BLEND);
                glDepthMask(GL_TRUE);
            }
            glDepthFunc(GL_LEQUAL);
            for (const SkinnedRenderItem& item : skinnedQueue) {
                const bool isTransparent = (item.material.queue == RenderQueue::Transparent);
                if (isTransparent != transparentPass) continue;

                const MaterialAsset& mat = item.material;
                if (mat.doubleSided) glDisable(GL_CULL_FACE);
                else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }

                const Zeal::RHI::ShaderProgram* shader = ResolveMaterialShader(mat, assets.Root());
                shader->Bind();
                shader->SetInt("uUseGpuInstancing", 0);
                shader->SetInt("uSkinned", 1);
                bindSkin(*shader, item);
                shader->SetMat4("uModel", item.model);
                shader->SetVec4("uAlbedoColor", mat.albedoColor);
                shader->SetVec3("uEmissiveColor", mat.emissiveColor);
                shader->SetVec2("uUvTiling", mat.uvTiling);
                shader->SetVec2("uUvOffset", mat.uvOffset);
                shader->SetFloat("uMetallic", mat.metallic);
                shader->SetFloat("uRoughness", mat.roughness);
                shader->SetFloat("uAoStrength", mat.aoStrength);
                shader->SetFloat("uNormalScale", mat.normalScale);
                shader->SetFloat("uEmissiveIntensity", mat.emissiveIntensity);
                shader->SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
                shader->SetInt("uHasNormalMap", mat.normalMap.empty() ? 0 : 1);
                shader->SetInt("uNormalMapIsBC5", (!mat.normalMap.empty() && assets.IsTextureBC5(mat.normalMap)) ? 1 : 0);
                clusteredLights.SetShaderUniforms(*shader, clusteredForwardEnabled, clusterHeatmap);
                shader->SetInt("uToonSteps", mat.toonSteps);
                shader->SetFloat("uToonSmoothness", mat.toonSmoothness);
                shader->SetVec3("uRimColor", mat.rimColor);
                shader->SetFloat("uRimStrength", mat.rimStrength);
                shader->SetFloat("uLodFade", 0.0f);
                shader->SetUInt("uObjectId", item.objectId);
                shader->SetVec3("uAmbientSky", ambientSky);
                shader->SetVec3("uAmbientGround", ambientGround);

                shader->SetInt("uAlbedoMap", 0);
                shader->SetInt("uNormalMap", 1);
                shader->SetInt("uMetallicRoughnessMap", 2);
                shader->SetInt("uAoMap", 3);
                shader->SetInt("uEmissiveMap", 4);
                shader->SetInt("uSsaoMap", 5);
                shader->SetInt("uCsmMap0", 6);
                shader->SetInt("uCsmMap1", 7);
                shader->SetInt("uCsmMap2", 8);
                shader->SetInt("uSpotShadowMap", 9);

                glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.albedoMap, true));
                glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.normalMap, false));
                glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.metallicRoughnessMap, false));
                glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.aoMap, false));
                glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.emissiveMap, true));
                glActiveTexture(GL_TEXTURE5);
                glBindTexture(GL_TEXTURE_2D, (ssaoEnabled && ssaoBlurTex.Valid()) ? ssaoBlurTex.Handle() : assets.GetTexture("", false));
                csmDepthTex[0].BindUnit(6);
                csmDepthTex[1].BindUnit(7);
                csmDepthTex[2].BindUnit(8);
                spotShadowTex.BindUnit(9);

                item.mesh->DrawPrimitive(item.part);
                ++stats.drawCalls;
                shader->SetInt("uSkinned", 0);

                if (item.selectedOutline) {
                    unlitShader.Bind();
                    unlitShader.SetInt("uUseGpuInstancing", 0);
                    unlitShader.SetInt("uSkinned", 1);
                    bindSkin(unlitShader, item);
                    unlitShader.SetMat4("uModel", item.model);
                    unlitShader.SetVec4("uAlbedoColor", glm::vec4(1.0f, 0.64f, 0.20f, 1.0f));
                    unlitShader.SetVec2("uUvTiling", glm::vec2(1.0f));
                    unlitShader.SetVec2("uUvOffset", glm::vec2(0.0f));
                    unlitShader.SetFloat("uEmissiveIntensity", 0.0f);
                    unlitShader.SetFloat("uAlphaCutoff", 0.0f);
                    unlitShader.SetFloat("uLodFade", 0.0f);
                    unlitShader.SetUInt("uObjectId", item.objectId);
                    unlitShader.SetInt("uAlbedoMap", 0);
                    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, assets.GetTexture("", true));
                    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                    glEnable(GL_POLYGON_OFFSET_LINE);
                    glPolygonOffset(-1.0f, -1.0f);
                    item.mesh->DrawPrimitive(item.part);
                    glDisable(GL_POLYGON_OFFSET_LINE);
                    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                    unlitShader.SetInt("uSkinned", 0);
                }
            }
            if (transparentPass) {
                glDepthMask(GL_TRUE);
                glDisable(GL_BLEND);
            }
        };
        drawSkinnedPass(false);
        drawSkinnedPass(true);
    }

    // GPU-driven indirect octahedral impostors (1 glDrawArraysIndirect per baked mesh)
    if (useGpuDriven && !gpuCuller.ImpostorBatches().empty() && impostorShader.Valid()) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_CULL_FACE);

        impostorShader.Bind();
        impostorShader.SetInt("uUseGpuInstancing", 1);
        clusteredLights.SetShaderUniforms(impostorShader, clusteredForwardEnabled, clusterHeatmap);
        impostorShader.SetInt("uAlbedoAtlas", 0);
        impostorShader.SetInt("uNormalDepthAtlas", 1);
        impostorShader.SetInt("uSsaoMap", 5);
        impostorShader.SetInt("uCsmMap0", 6);
        impostorShader.SetInt("uCsmMap1", 7);
        impostorShader.SetInt("uCsmMap2", 8);
        impostorShader.SetInt("uSpotShadowMap", 9);
        impostorShader.SetVec3("uAmbientSky", ambientSky);
        impostorShader.SetVec3("uAmbientGround", ambientGround);

        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, (ssaoEnabled && ssaoBlurTex.Valid()) ? ssaoBlurTex.Handle() : assets.GetTexture("", false));
        csmDepthTex[0].BindUnit(6);
        csmDepthTex[1].BindUnit(7);
        csmDepthTex[2].BindUnit(8);
        spotShadowTex.BindUnit(9);

        gpuCuller.BindImpostorBuffers();
        glBindVertexArray(fullscreenVao);
        for (const GpuImpostorBatch& impBatch : gpuCuller.ImpostorBatches()) {
            const ImpostorAsset& imp = *impBatch.impostor;
            impostorShader.SetVec3("uBoundsCenter", imp.boundsCenter);
            impostorShader.SetFloat("uBoundsRadius", imp.boundsRadius);
            impostorShader.SetInt("uGridSize", imp.gridSize);
            impostorShader.SetFloat("uAtlasSize", static_cast<float>(imp.atlasSize));
            impostorShader.SetInt("uHemiOctahedron", imp.hemiOctahedron ? 1 : 0);
            impostorShader.SetFloat("uRoughness", imp.roughness);
            impostorShader.SetFloat("uMetallic", imp.metallic);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, assets.GetTexture(imp.albedoAtlasKey, true));
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, assets.GetTexture(imp.normalDepthAtlasKey, false));

            const std::uintptr_t cmdOffset = static_cast<std::uintptr_t>(impBatch.cmdIndex) * sizeof(DrawArraysIndirectCommand);
            glDrawArraysIndirect(GL_TRIANGLES, reinterpret_cast<const void*>(cmdOffset));
            ++stats.drawCalls;
        }
        glBindVertexArray(0);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
        stats.impostorDraws = stats.cullStats.visibleImpostors;
    }

    // Legacy single-draw octahedral impostor pass (used when GPU-Driven MDI is toggled off)
    if (!impostorQueue.empty() && impostorShader.Valid()) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_CULL_FACE);

        impostorShader.Bind();
        impostorShader.SetInt("uUseGpuInstancing", 0);
        clusteredLights.SetShaderUniforms(impostorShader, clusteredForwardEnabled, clusterHeatmap);
        impostorShader.SetInt("uAlbedoAtlas", 0);
        impostorShader.SetInt("uNormalDepthAtlas", 1);
        impostorShader.SetInt("uSsaoMap", 5);
        impostorShader.SetInt("uCsmMap0", 6);
        impostorShader.SetInt("uCsmMap1", 7);
        impostorShader.SetInt("uCsmMap2", 8);
        impostorShader.SetInt("uSpotShadowMap", 9);
        impostorShader.SetVec3("uAmbientSky", ambientSky);
        impostorShader.SetVec3("uAmbientGround", ambientGround);

        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, (ssaoEnabled && ssaoBlurTex.Valid()) ? ssaoBlurTex.Handle() : assets.GetTexture("", false));
        csmDepthTex[0].BindUnit(6);
        csmDepthTex[1].BindUnit(7);
        csmDepthTex[2].BindUnit(8);
        spotShadowTex.BindUnit(9);

        glBindVertexArray(fullscreenVao);
        for (const ImpostorRenderItem& item : impostorQueue) {
            const ImpostorAsset& imp = *item.impostor;
            impostorShader.SetMat4("uModel", item.model);
            impostorShader.SetMat4("uInvModel", item.invModel);
            impostorShader.SetVec3("uBoundsCenter", imp.boundsCenter);
            impostorShader.SetFloat("uBoundsRadius", imp.boundsRadius);
            impostorShader.SetInt("uGridSize", imp.gridSize);
            impostorShader.SetFloat("uAtlasSize", static_cast<float>(imp.atlasSize));
            impostorShader.SetInt("uHemiOctahedron", imp.hemiOctahedron ? 1 : 0);
            impostorShader.SetFloat("uRoughness", imp.roughness);
            impostorShader.SetFloat("uMetallic", imp.metallic);
            impostorShader.SetVec4("uTint", item.tint);
            impostorShader.SetFloat("uLodFade", item.lodFade);
            impostorShader.SetUInt("uObjectId", item.objectId);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, assets.GetTexture(imp.albedoAtlasKey, true));
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, assets.GetTexture(imp.normalDepthAtlasKey, false));

            glDrawArrays(GL_TRIANGLES, 0, 6);
            ++stats.drawCalls;
            ++stats.impostorDraws;
        }
        glBindVertexArray(0);
    }

    // 3. Projected Decals (OBB boxes reading prepassDepthTex & prepassNormalTex)
    struct DecalEntry { const GameObject* obj = nullptr; glm::mat4 world{ 1.0f }; };
    std::vector<DecalEntry> decals;
    for (const GameObject& object : scene.objects) {
        if (object.decal && object.decal->enabled && scene.IsVisible(object.id)) {
            decals.push_back({ &object, scene.WorldMatrix(object.id) });
        }
    }
    if (!decals.empty()) {
        std::sort(decals.begin(), decals.end(),
            [](const DecalEntry& a, const DecalEntry& b) { return a.obj->decal->sortOrder < b.obj->decal->sortOrder; });
        if (const GpuMesh* unitCube = assets.GetGpuMesh("builtin:cube")) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT);     // Back-faces prevent decal from vanishing when camera is inside the box
            glDepthFunc(GL_GREATER);  // Draw only where back-face is behind scene geometry

            decalShader.Bind();
            decalShader.SetInt("uDepthTex", 0);
            decalShader.SetInt("uNormalTex", 1);
            decalShader.SetInt("uDecalMap", 2);
            prepassDepthTex.BindUnit(0);
            prepassNormalTex.BindUnit(1);

            for (const DecalEntry& d : decals) {
                const DecalComponent& dc = *d.obj->decal;
                const glm::vec3 worldUp = glm::normalize(glm::vec3(d.world[1]));
                const glm::vec3 viewUp = glm::normalize(glm::mat3(cameraView.view) * worldUp);
                decalShader.SetMat4("uModel", d.world);
                decalShader.SetMat4("uInvModel", glm::inverse(d.world));
                decalShader.SetVec3("uDecalUpView", viewUp);
                decalShader.SetVec4("uColor", dc.color);
                decalShader.SetFloat("uOpacity", dc.opacity);
                decalShader.SetFloat("uNormalFade", dc.normalAngleFade);
                decalShader.SetUInt("uObjectId", d.obj->id);
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, assets.GetTexture(dc.texture, true));
                unitCube->DrawLod(0);
            }

            glDepthFunc(GL_LEQUAL);
            glCullFace(GL_BACK);
            glDisable(GL_CULL_FACE);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }

    std::sort(transparentQueue.begin(), transparentQueue.end(),
        [](const RenderItem& a, const RenderItem& b) { return a.distanceSq > b.distanceSq; });
    drawQueue(transparentQueue, true);

    // Instanced particle billboards rendered in the transparent pass
    if (particleBatches && !particleBatches->empty() && particleVao != 0) {
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDepthFunc(GL_LEQUAL);
        // Preserve underlying 3D object picking IDs in integer attachment 1
        glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        particleShader.Bind();
        particleShader.SetInt("uParticleTex", 0);
        glBindVertexArray(particleVao);

        for (const ParticleRenderBatch& batch : *particleBatches) {
            if (batch.instances.empty()) continue;
            const std::size_t bytes = batch.instances.size() * sizeof(ParticleInstanceGpu);
            if (bytes > particleInstanceVbo.Size()) {
                particleInstanceVbo.Create(bytes * 2, nullptr, Zeal::RHI::BufferUsage::Stream);
                glVertexArrayVertexBuffer(particleVao, 1, particleInstanceVbo.Handle(), 0, sizeof(ParticleInstanceGpu));
            }
            particleInstanceVbo.Update(0, bytes, batch.instances.data());

            if (batch.additiveBlend) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

            const bool hasTex = !batch.texture.empty();
            particleShader.SetInt("uHasTexture", hasTex ? 1 : 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, assets.GetTexture(batch.texture, true));

            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(batch.instances.size()));
            ++stats.drawCalls;
        }
        glBindVertexArray(0);
        glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }

    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);


    // Render queued Debug::Draw* lines (Pass 1: depth-tested, Pass 2: always on top)
    const std::vector<DebugLine>& debugLines = Debug::GetDrawLines();
    if (!debugLines.empty())
    {
        std::vector<GridVertex> depthVerts;
        std::vector<GridVertex> overlayVerts;
        depthVerts.reserve(debugLines.size() * 2);

        for (std::size_t i = 0; i < debugLines.size(); i++)
        {
            const DebugLine& line = debugLines[i];
            const glm::vec3 col(line.color.r, line.color.g, line.color.b);
            const GridVertex a{ glm::vec3(line.start.x, line.start.y, line.start.z), col };
            const GridVertex b{ glm::vec3(line.end.x, line.end.y, line.end.z), col };
            std::vector<GridVertex>& target = line.depthTest ? depthVerts : overlayVerts;
            target.push_back(a);
            target.push_back(b);
        }

        const glm::mat4 vp = projection * view;
        glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glUseProgram(gridProgram);
        glUniformMatrix4fv(glGetUniformLocation(gridProgram, "viewProjection"), 1, GL_FALSE, glm::value_ptr(vp));
        glBindVertexArray(debugLineVao);
        glBindBuffer(GL_ARRAY_BUFFER, debugLineVbo);

        if (!depthVerts.empty())
        {
            glEnable(GL_DEPTH_TEST);
            glBufferData(GL_ARRAY_BUFFER, depthVerts.size() * sizeof(GridVertex), depthVerts.data(), GL_STREAM_DRAW);
            glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(depthVerts.size()));
        }
        if (!overlayVerts.empty())
        {
            glDisable(GL_DEPTH_TEST);
            glBufferData(GL_ARRAY_BUFFER, overlayVerts.size() * sizeof(GridVertex), overlayVerts.data(), GL_STREAM_DRAW);
            glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(overlayVerts.size()));
            glEnable(GL_DEPTH_TEST);
        }

        glBindVertexArray(0);
        glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }

    glEndQuery(GL_TIME_ELAPSED);

    // 4. HDR Post-Processing: Bloom Extract + Gaussian Ping-Pong + ACES ToneMap + FXAA -> 'color'
    glBeginQuery(GL_TIME_ELAPSED, gpuQueries[queryWriteIdx][4]);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBindVertexArray(fullscreenVao);

    const int bw = std::max(width / 2, 1);
    const int bh = std::max(height / 2, 1);
    if (bloomEnabled && bloomFbo[0].Valid() && bloomFbo[1].Valid()) {
        bloomFbo[0].Bind();
        glViewport(0, 0, bw, bh);
        bloomExtractShader.Bind();
        bloomExtractShader.SetInt("uHdrInput", 0);
        bloomExtractShader.SetFloat("uThreshold", bloomThreshold);
        hdrColorTex.BindUnit(0);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        bloomBlurShader.Bind();
        bloomBlurShader.SetInt("uInputTex", 0);
        for (int pass = 0; pass < 4; ++pass) {
            const float step = 1.0f + static_cast<float>(pass) * 0.5f;
            bloomFbo[1].Bind();
            bloomBlurShader.SetVec2("uDirection", glm::vec2(step, 0.0f));
            bloomTex[0].BindUnit(0);
            glDrawArrays(GL_TRIANGLES, 0, 3);

            bloomFbo[0].Bind();
            bloomBlurShader.SetVec2("uDirection", glm::vec2(0.0f, step));
            bloomTex[1].BindUnit(0);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }

    if (postFbo.Valid()) {
        postFbo.Bind();
        glViewport(0, 0, width, height);
        postProcessShader.Bind();
        postProcessShader.SetInt("uHdrTex", 0);
        postProcessShader.SetInt("uBloomTex", 1);
        postProcessShader.SetFloat("uExposure", exposure);
        postProcessShader.SetFloat("uBloomIntensity", bloomEnabled ? bloomIntensity : 0.0f);
        postProcessShader.SetInt("uFxaaEnabled", fxaaEnabled ? 1 : 0);
        hdrColorTex.BindUnit(0);
        if (bloomEnabled && bloomTex[0].Valid()) bloomTex[0].BindUnit(1);
        else { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, assets.GetTexture("", false)); }
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glEndQuery(GL_TIME_ELAPSED);

    queryReady[queryWriteIdx] = true;
    queryWriteIdx = (queryWriteIdx + 1) % kGpuQueryRingSize;

    glBindTexture(GL_TEXTURE_2D,0); glUseProgram(0); glBindFramebuffer(GL_FRAMEBUFFER,0);

    const std::chrono::steady_clock::time_point cpuSubmitEnd = std::chrono::steady_clock::now();
    stats.cpuRenderSubmitMs = std::chrono::duration<float, std::milli>(cpuSubmitEnd - cpuSubmitStart).count();
}

VramStats Renderer::QueryVramStats() const {
    VramStats result;
    result.gpuName = capabilities.renderer;
    if (result.gpuName.empty()) {
        const GLubyte* rendererStr = glGetString(GL_RENDERER);
        if (rendererStr != nullptr) {
            result.gpuName = reinterpret_cast<const char*>(rendererStr);
        }
    }

    // Query OpenGL vendor extensions first (NVIDIA / AMD)
    if (GLEW_NVX_gpu_memory_info) {
        GLint totalKb = 0;
        GLint availKb = 0;
        glGetIntegerv(0x9048, &totalKb);
        glGetIntegerv(0x9049, &availKb);
        if (totalKb > 0 && availKb >= 0) {
            result.hardwareSupported = true;
            result.totalBytes = static_cast<std::uint64_t>(totalKb) * 1024ull;
            result.availableBytes = static_cast<std::uint64_t>(availKb) * 1024ull;
            result.usedBytes = result.totalBytes > result.availableBytes ? (result.totalBytes - result.availableBytes) : 0ull;
        }
    } else if (GLEW_ATI_meminfo) {
        GLint freeInfo[4]{};
        glGetIntegerv(0x87FC, freeInfo);
        if (freeInfo[0] > 0) {
            result.hardwareSupported = true;
            result.availableBytes = static_cast<std::uint64_t>(freeInfo[0]) * 1024ull;
        }
    }

    // Complement with OS-level DXGI per-process VRAM telemetry (works on NVIDIA, AMD, and Intel on Windows)
    const Zeal::Platform::GpuMemorySnapshot osGpu = Zeal::Platform::QueryGpuMemorySnapshot();
    if (osGpu.supported) {
        result.hardwareSupported = true;
        result.processUsedBytes = osGpu.processUsedBytes;
        if (result.totalBytes == 0) {
            result.totalBytes = osGpu.dedicatedTotalBytes > 0 ? osGpu.dedicatedTotalBytes : osGpu.budgetBytes;
        }
        if (result.usedBytes == 0) {
            result.usedBytes = osGpu.processUsedBytes;
        }
        if (result.availableBytes == 0 && result.totalBytes > result.usedBytes) {
            result.availableBytes = result.totalBytes - result.usedBytes;
        }
    }
    return result;
}

void Renderer::DrawGameUI(const std::vector<UIDrawCommand>& commands, AssetManager& assets) {
    if (commands.empty() || width <= 0 || height <= 0 || !uiRenderer.IsInitialized()) {
        return;
    }
    if (postFbo.Valid()) {
        postFbo.Bind();
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    }
    glViewport(0, 0, width, height);
    uiRenderer.Render(commands, assets, width, height);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::PresentToBackbuffer(int dstW, int dstH) const {
    if (width <= 0 || height <= 0 || dstW <= 0 || dstH <= 0) {
        return;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, postFbo.Valid() ? postFbo.Handle() : fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    glBlitFramebuffer(0, 0, width, height, 0, 0, dstW, dstH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
uint32_t Renderer::Pick(int x,int y) const {
    if(x<0||y<0||x>=width||y>=height) return 0;
    uint32_t id=0;
    glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo); glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(x,y,1,1,GL_RED_INTEGER,GL_UNSIGNED_INT,&id); glBindFramebuffer(GL_READ_FRAMEBUFFER,0); return id;
}
std::optional<glm::vec3> Renderer::SurfacePoint(int x,int y,const EditorCamera& camera) const {
    if(x<0||y<0||x>=width||y>=height)return {};
    float depthValue=1;
    glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
    glReadPixels(x,y,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depthValue);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    if(depthValue>=1)return {};
    const glm::vec4 clip((x+.5f)/width*2.f-1.f,(y+.5f)/height*2.f-1.f,depthValue*2.f-1.f,1);
    auto world=glm::inverse(camera.Projection(static_cast<float>(width)/height)*camera.View())*clip;
    if(std::abs(world.w)<.000001f)return {};
    return glm::vec3(world)/world.w;
}
void Renderer::Capture(const std::filesystem::path& path,int w,int h) const {
    // Uncompressed TGA screenshot, top-left origin. Used by the executable smoke test.
    std::vector<unsigned char> rgb(static_cast<size_t>(w)*h*3);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0); glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,w,h,GL_BGR,GL_UNSIGNED_BYTE,rgb.data()); glPixelStorei(GL_PACK_ALIGNMENT,4);
    std::ofstream out(path,std::ios::binary);
    const unsigned char header[ZealConstants::Buffers::Renderer::HeaderCapacity]={0,0,2,0,0,0,0,0,0,0,0,0,static_cast<unsigned char>(w&255),
        static_cast<unsigned char>((w>>8)&255),static_cast<unsigned char>(h&255),
        static_cast<unsigned char>((h>>8)&255),24,32};
    out.write(reinterpret_cast<const char*>(header),18);
    for(int y=h-1;y>=0;--y) out.write(reinterpret_cast<const char*>(rgb.data()+static_cast<size_t>(y)*w*3),w*3);
    if(!out) throw std::runtime_error("Could not save the screenshot.");
}

void Renderer::CaptureViewport(const std::filesystem::path& path) const {
    const int w=width,h=height;
    // Uncompressed TGA screenshot, top-left origin. Used by the executable smoke test.
    std::vector<unsigned char> rgb(static_cast<size_t>(w)*h*3);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, postFbo.Valid() ? postFbo.Handle() : fbo); glReadBuffer(GL_COLOR_ATTACHMENT0); glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,w,h,GL_BGR,GL_UNSIGNED_BYTE,rgb.data()); glPixelStorei(GL_PACK_ALIGNMENT,4);
    std::ofstream out(path,std::ios::binary);
    const unsigned char header[ZealConstants::Buffers::Renderer::HeaderCapacity]={0,0,2,0,0,0,0,0,0,0,0,0,static_cast<unsigned char>(w&255),
        static_cast<unsigned char>((w>>8)&255),static_cast<unsigned char>(h&255),
        static_cast<unsigned char>((h>>8)&255),24,32};
    out.write(reinterpret_cast<const char*>(header),18);
    for(int y=h-1;y>=0;--y) out.write(reinterpret_cast<const char*>(rgb.data()+static_cast<size_t>(y)*w*3),w*3);
    if(!out) throw std::runtime_error("Could not save the screenshot.");
}

GLuint Renderer::RenderMeshThumbnail(const std::string& meshKey, const std::string& textureKey,
                                     const glm::vec4& tint, AssetManager& assets, int size) {
    size = std::clamp(size, 64, 256);
    if (!thumbFbo) glGenFramebuffers(1, &thumbFbo);
    if (!thumbDepth) glGenRenderbuffers(1, &thumbDepth);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, thumbFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (thumbSize != size) {
        glBindRenderbuffer(GL_RENDERBUFFER, thumbDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, size, size);
        thumbSize = size;
    }
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, thumbDepth);
    const GLenum drawBuf = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &drawBuf);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteTextures(1, &tex);
        return 0;
    }

    GLint prevViewport[4]{};
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    glViewport(0, 0, size, size);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    // Transparent clear so the 3D object composites cleanly over the card's studio gradient.
    const float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float clearDepth = 1.0f;
    glClearBufferfv(GL_COLOR, 0, clearColor);
    glClearBufferfv(GL_DEPTH, 0, &clearDepth);

    const GpuMesh* gpuMesh = assets.GetGpuMesh(meshKey);
    if (!gpuMesh) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
        glDeleteTextures(1, &tex);
        return 0;
    }
    const glm::vec3 bMin = gpuMesh->BoundsMin();
    const glm::vec3 bMax = gpuMesh->BoundsMax();

    const glm::vec3 center = (bMin + bMax) * 0.5f;
    const glm::vec3 extents = bMax - bMin;
    const float radius = std::max(0.15f, glm::length(extents) * 0.5f);

    // Three-quarter studio camera aligned with Scene.frag's key light direction (-0.5, 1.0, 0.35).
    const glm::vec3 camDir = glm::normalize(glm::vec3(-0.72f, 0.52f, 1.15f));
    const float fov = 36.0f;
    const float dist = (radius / std::sin(glm::radians(fov * 0.5f))) * 1.18f;
    const glm::vec3 camPos = center + camDir * dist;

    const CameraView thumbCam = CameraView::FromPerspective(
        camPos, center - camPos, fov, 1.0f, std::max(0.01f, radius * 0.02f), dist + radius * 4.0f, glm::vec2(size, size));
    const CameraUniformData thumbUbo = CameraUniformData::FromView(thumbCam, 0.0f);
    cameraUbo.Update(0, sizeof(thumbUbo), &thumbUbo);
    cameraUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 0);
    const glm::mat4 model(1.0f);

    std::string resolvedTex = textureKey;
    if (resolvedTex.empty() && meshKey != "builtin:cube") {
        resolvedTex = assets.MatchingTexture(meshKey);
    }

    glUseProgram(modern.program);
    if (modern.skinned >= 0) glUniform1i(modern.skinned, 0);
    if (modern.linearOutput >= 0) glUniform1i(modern.linearOutput, 0);
    if (modern.lodFade >= 0) glUniform1f(modern.lodFade, 0.0f);
    glUniformMatrix4fv(modern.model, 1, GL_FALSE, glm::value_ptr(model));
    glUniform4fv(modern.tint, 1, glm::value_ptr(tint));
    glUniform1f(modern.emission, 0.0f);
    glUniform1f(modern.alphaCutoff, 0.05f);
    glUniform1ui(modern.id, 0);
    glUniform1i(modern.unlit, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, assets.GetTexture(resolvedTex, true));
    gpuMesh->DrawLod(0);

    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    return tex;
}

GLuint Renderer::CaptureViewportThumbnail(int outW, int outH) {
    if (!fbo || !color || width <= 0 || height <= 0) return 0;
    outW = std::clamp(outW, 32, 320);
    outH = std::clamp(outH, 32, 320);
    if (!thumbFbo) glGenFramebuffers(1, &thumbFbo);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, outW, outH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, thumbFbo);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, postFbo.Valid() ? postFbo.Handle() : fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);

    if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        glBlitFramebuffer(0, 0, width, height, 0, 0, outW, outH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    } else {
        glDeleteTextures(1, &tex);
        tex = 0;
    }

    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

bool Renderer::BakeImpostorForMesh(const std::string& meshKey,
                                   AssetManager& assets,
                                   const ImpostorBakeSettings& settings,
                                   ImpostorAsset& outAsset,
                                   const std::vector<MaterialAsset>* slotMaterials) {
    const GpuMesh* gpuMesh = assets.GetGpuMesh(meshKey);
    if (!gpuMesh || !gpuMesh->Valid())
        return false;

    MaterialAsset defaultMat;
    if (meshKey != "builtin:cube") {
        defaultMat.albedoMap = assets.MatchingTexture(meshKey);
    }
    return impostorBaker.Bake(*gpuMesh, defaultMat, assets, meshKey, settings, outAsset, slotMaterials);
}
