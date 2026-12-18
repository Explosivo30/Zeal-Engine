#include "Renderer.h"
#include "../EngineRuntimeZeal/Debug.h"
#include "../EngineRuntimeZeal/ZealTime.h"

#include <gtc/matrix_transform.hpp>
#include <gtc/type_ptr.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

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

glm::mat4 EditorCamera::View() const { return glm::lookAt(position,position+Forward(),glm::vec3(0,1,0)); }
glm::mat4 EditorCamera::Projection(float aspect) const { return glm::perspective(glm::radians(fov),aspect,nearPlane,farPlane); }

void EditorCamera::LookAt(const glm::vec3& target) {
    const auto delta=target-position;
    if (glm::length(delta)<.001f) return;
    const auto dir=glm::normalize(delta);
    yaw=glm::degrees(std::atan2(dir.z,dir.x)); pitch=glm::degrees(std::asin(std::clamp(dir.y,-1.f,1.f)));
}

CameraView EditorCamera::ToCameraView(float aspect, const glm::vec2& viewport, const glm::mat4& prevVP) const {
    return CameraView::FromPerspective(position, Forward(), fov, aspect, nearPlane, farPlane, viewport, prevVP);
}

Renderer::Renderer(const std::filesystem::path& root) {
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
        result.rotation=glGetUniformLocation(program,"rotationMatrix");result.light=glGetUniformLocation(program,"sourceLight");
        result.alphaCutoff=glGetUniformLocation(program,"alphaCutoff");
        result.skinned=glGetUniformLocation(program,"uSkinned");
        result.joints=glGetUniformLocation(program,"uJoints");
        result.skinned = glGetUniformLocation(program, "uLodFade");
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
}
Renderer::~Renderer() {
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
}

void Renderer::UploadLightsSSBO(const Scene& scene, const CameraView& cameraView) {
    std::vector<GpuLight> gpuLights;
    for (const GameObject& object : scene.objects) {
        if (!object.light || !object.light->enabled || !scene.IsVisible(object.id))
            continue;

        const LightComponent& light = *object.light;
        const glm::mat4 world = scene.WorldMatrix(object.id);
        glm::vec3 pos = glm::vec3(world[3]);
        glm::vec3 dir = glm::normalize(glm::mat3(world) * glm::vec3(0.0f, 0.0f, -1.0f));
        if (light.followCamera) {
            pos = cameraView.position;
            dir = cameraView.forward;
        }

        GpuLight g;
        g.positionAndType = glm::vec4(pos, static_cast<float>(light.type));
        g.directionAndRange = glm::vec4(dir, light.range);
        g.colorAndIntensity = glm::vec4(light.color, light.intensity);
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
        const glm::vec3 sunDir = glm::length(scene.lighting.position) > 0.001f
            ? glm::normalize(-scene.lighting.position)
            : glm::normalize(glm::vec3(0.5f, -1.0f, -0.35f));
        sun.positionAndType = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);
        sun.directionAndRange = glm::vec4(sunDir, 1000.0f);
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
    w=std::clamp(w,1,std::min(limit,4096)); h=std::clamp(h,1,std::min(limit,4096));
    if(w==width&&h==height) return;
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glBindTexture(GL_TEXTURE_2D,color); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
    glBindTexture(GL_TEXTURE_2D,ids); glTexImage2D(GL_TEXTURE_2D,0,GL_R32UI,w,h,0,GL_RED_INTEGER,GL_UNSIGNED_INT,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,ids,0);
    glBindRenderbuffer(GL_RENDERBUFFER,depth); glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
    const GLenum buffers[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1}; glDrawBuffers(2,buffers);
    const bool complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER,0); glBindTexture(GL_TEXTURE_2D,0);
    if(!complete) throw std::runtime_error("Could not create the 3D viewport.");
    width=w; height=h;
}
void Renderer::Draw(const Scene& scene, AssetManager& assets, const EditorCamera& camera, uint32_t selected, bool grid,
    const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes) {
    if (!width || !height) return;
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const CameraView view = camera.ToCameraView(aspect, glm::vec2(width, height), prevViewProjection);

    Draw(scene, assets, view, selected, grid, skinPalettes);
}

void Renderer::Draw(const Scene& scene, AssetManager& assets, const CameraView& cameraView, uint32_t selected, bool grid,
    const std::unordered_map<uint32_t, std::vector<glm::mat4>>* skinPalettes) {
    if (!width || !height) return;

    // Upload shared ZealCamera UBO once for all shaders (binding = 0)
    const CameraUniformData camUbo = CameraUniformData::FromView(cameraView, Time::ElapsedTime());
    cameraUbo.Update(0, sizeof(camUbo), &camUbo);
    cameraUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 0);
    prevViewProjection = cameraView.viewProjection;
    UploadLightsSSBO(scene, cameraView);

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
    const auto& pipeline = modern;
    glUseProgram(pipeline.program);
    glUniform3fv(pipeline.light, 1, glm::value_ptr(scene.lighting.position));
    glActiveTexture(GL_TEXTURE0);
    std::array<glm::mat4, kMaxSkinJoints> jointBuffer{};

    struct RenderItem {
        const GpuMesh* mesh = nullptr;
        std::size_t lodIndex = 0;
        std::size_t subMeshIndex = 0;
        glm::mat4 model{ 1.0f };
        uint32_t objectId = 0;
        float lodFade = 0.0f;
        float distanceSq = 0.0f;
        bool selectedOutline = false;
        MaterialAsset material;
    };
    std::vector<RenderItem> opaqueQueue;
    std::vector<RenderItem> cutoutQueue;
    std::vector<RenderItem> transparentQueue;

    for(const auto& object : scene.objects) {
        if(!scene.IsVisible(object.id))continue;
        if(!object.doubleSided){glEnable(GL_CULL_FACE);glCullFace(GL_BACK);}
        else glDisable(GL_CULL_FACE);
        const auto model=scene.WorldMatrix(object.id);
        auto rotation=object.transform;rotation.position=glm::vec3(0);rotation.scale=glm::vec3(1);
        const auto rotationMatrix=rotation.Matrix();

        // Queue static mesh submeshes by material RenderQueue (Opaque / AlphaCutout / Transparent)
        if (!object.mesh.empty() && object.meshVisible) {
            if (const GpuMesh* gpuMesh = assets.GetGpuMesh(object.mesh)) {
                const glm::vec3 worldCenter = glm::vec3(model * glm::vec4(gpuMesh->BoundsCenter(), 1.0f));
                const float maxScale = std::max({
                    glm::length(glm::vec3(model[0])),
                    glm::length(glm::vec3(model[1])),
                    glm::length(glm::vec3(model[2])),
                    0.001f
                    });
                const float worldRadius = gpuMesh->BoundsRadius() * maxScale;
                const LodSelection lodSel = SelectLodForCamera(
                    gpuMesh->Lods(), worldCenter, worldRadius, cameraView.position, cameraView.fovDegrees);
                const glm::vec3 toCam = worldCenter - cameraView.position;
                const float distSq = glm::dot(toCam, toCam);
                const bool isSelected = (object.id == selected && scene.view.highlightSelection);

                std::size_t lodCountToDraw = 1;
                std::size_t drawLods[2] = { lodSel.primaryLod, lodSel.secondaryLod };
                float drawFades[2] = { 0.0f, 0.0f };
                if (lodSel.blend > 0.001f && lodSel.secondaryLod != lodSel.primaryLod) {
                    lodCountToDraw = 2;
                    drawFades[0] = lodSel.blend;
                    drawFades[1] = -lodSel.blend;
                }

                for (std::size_t p = 0; p < lodCountToDraw; ++p) {
                    const std::size_t lodIdx = drawLods[p];
                    const std::vector<SubMesh>& subs = gpuMesh->Lods()[lodIdx].submeshes;
                    for (std::size_t s = 0; s < subs.size(); ++s) {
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
                            mat.queue = (object.color.a < 0.999f) ? RenderQueue::Transparent
                                : (object.alphaCutoff > 0.001f) ? RenderQueue::AlphaCutout
                                : RenderQueue::Opaque;
                        }

                        RenderItem item;
                        item.mesh = gpuMesh;
                        item.lodIndex = lodIdx;
                        item.subMeshIndex = s;
                        item.model = model;
                        item.objectId = object.id;
                        item.lodFade = drawFades[p];
                        item.distanceSq = distSq;
                        item.selectedOutline = (isSelected && p == 0);
                        item.material = std::move(mat);

                        if (item.material.queue == RenderQueue::Transparent)      transparentQueue.push_back(std::move(item));
                        else if (item.material.queue == RenderQueue::AlphaCutout) cutoutQueue.push_back(std::move(item));
                        else opaqueQueue.push_back(std::move(item));
                    }
                }
            }
        }

        // Skinned glTF/GLB mesh pass
        if(object.skinnedMesh && object.skinnedMesh->enabled && !object.skinnedMesh->modelAsset.empty()) {
            const Model* skinnedModel = assets.GetSkinnedModel(object.skinnedMesh->modelAsset);
            if(skinnedModel) {
                jointBuffer.fill(glm::mat4(1.0f));
                if(skinPalettes) {
                    const auto it = skinPalettes->find(object.id);
                    if(it != skinPalettes->end()) {
                        const std::size_t count = std::min(it->second.size(), kMaxSkinJoints);
                        for(std::size_t j = 0; j < count; ++j) jointBuffer[j] = it->second[j];
                    }
                }
                if(pipeline.skinned>=0) glUniform1i(pipeline.skinned,1);
                if(pipeline.joints>=0) glUniformMatrix4fv(pipeline.joints,static_cast<GLsizei>(kMaxSkinJoints),GL_FALSE,glm::value_ptr(jointBuffer[0]));
                glUniformMatrix4fv(pipeline.rotation,1,GL_FALSE,glm::value_ptr(rotationMatrix));
                glUniformMatrix4fv(pipeline.model,1,GL_FALSE,glm::value_ptr(model));
                glUniform1f(pipeline.emission,object.emission);
                glUniform1f(pipeline.alphaCutoff,object.alphaCutoff);
                glUniform4fv(pipeline.tint,1,glm::value_ptr(object.skinnedMesh->color)); glUniform1ui(pipeline.id,object.id);
                glUniform1i(pipeline.unlit,0); glBindTexture(GL_TEXTURE_2D,assets.GetTexture(object.skinnedMesh->texture,true));
                skinnedModel->Render();
                if(object.id==selected&&scene.view.highlightSelection) {
                    glPolygonMode(GL_FRONT_AND_BACK,GL_LINE); glEnable(GL_POLYGON_OFFSET_LINE); glPolygonOffset(-1.f,-1.f);
                    glUniform4f(pipeline.tint,1.f,.64f,.20f,1.f); glUniform1i(pipeline.unlit,1); skinnedModel->Render();
                    glDisable(GL_POLYGON_OFFSET_LINE); glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
                }
                if(pipeline.skinned>=0) glUniform1i(pipeline.skinned,0);
            }
        }
    }
    //Ends for scene.objects


    const glm::vec3 ambientSky = glm::max(scene.lighting.background * 0.65f + glm::vec3(0.18f), glm::vec3(0.12f));
    const glm::vec3 ambientGround = glm::vec3(0.08f, 0.07f, 0.07f);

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

        for (const RenderItem& item : queue) {
            const MaterialAsset& mat = item.material;
            if (mat.doubleSided) glDisable(GL_CULL_FACE);
            else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }

            const Zeal::RHI::ShaderProgram* shader = ResolveMaterialShader(mat, assets.Root());
            shader->Bind();
            shader->SetMat4("uModel", item.model);
            shader->SetVec4("uAlbedoColor", mat.albedoColor);
            shader->SetVec3("uEmissiveColor", mat.emissiveColor);
            shader->SetFloat("uMetallic", mat.metallic);
            shader->SetFloat("uRoughness", mat.roughness);
            shader->SetFloat("uAoStrength", mat.aoStrength);
            shader->SetFloat("uNormalScale", mat.normalScale);
            shader->SetFloat("uEmissiveIntensity", mat.emissiveIntensity);
            shader->SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
            shader->SetInt("uHasNormalMap", mat.normalMap.empty() ? 0 : 1);
            shader->SetInt("uToonSteps", mat.toonSteps);
            shader->SetFloat("uToonSmoothness", mat.toonSmoothness);
            shader->SetVec3("uRimColor", mat.rimColor);
            shader->SetFloat("uRimStrength", mat.rimStrength);
            shader->SetFloat("uLodFade", item.lodFade);
            shader->SetUInt("uObjectId", item.objectId);
            shader->SetVec3("uAmbientSky", ambientSky);
            shader->SetVec3("uAmbientGround", ambientGround);

            shader->SetInt("uAlbedoMap", 0);
            shader->SetInt("uNormalMap", 1);
            shader->SetInt("uMetallicRoughnessMap", 2);
            shader->SetInt("uAoMap", 3);
            shader->SetInt("uEmissiveMap", 4);

            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.albedoMap, true));
            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.normalMap, false));
            glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.metallicRoughnessMap, false));
            glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.aoMap, false));
            glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.emissiveMap, true));

            item.mesh->DrawSubMesh(item.lodIndex, item.subMeshIndex);

            if (item.selectedOutline) {
                unlitShader.Bind();
                unlitShader.SetMat4("uModel", item.model);
                unlitShader.SetVec4("uAlbedoColor", glm::vec4(1.0f, 0.64f, 0.20f, 1.0f));
                unlitShader.SetFloat("uEmissiveIntensity", 0.0f);
                unlitShader.SetFloat("uAlphaCutoff", 0.0f);
                unlitShader.SetFloat("uLodFade", 0.0f);
                unlitShader.SetUInt("uObjectId", item.objectId);
                unlitShader.SetInt("uAlbedoMap", 0);
                glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, assets.GetTexture("", true));
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                glEnable(GL_POLYGON_OFFSET_LINE);
                glPolygonOffset(-1.0f, -1.0f);
                item.mesh->DrawSubMesh(item.lodIndex, item.subMeshIndex);
                glDisable(GL_POLYGON_OFFSET_LINE);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            }
        }
        };

    drawQueue(opaqueQueue, false);
    drawQueue(cutoutQueue, false);
    std::sort(transparentQueue.begin(), transparentQueue.end(),
        [](const RenderItem& a, const RenderItem& b) { return a.distanceSq > b.distanceSq; });
    drawQueue(transparentQueue, true);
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
    }
    glBindTexture(GL_TEXTURE_2D,0); glUseProgram(0); glBindFramebuffer(GL_FRAMEBUFFER,0);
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
    const unsigned char header[18]={0,0,2,0,0,0,0,0,0,0,0,0,static_cast<unsigned char>(w&255),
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
    glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo); glReadBuffer(GL_COLOR_ATTACHMENT0); glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,w,h,GL_BGR,GL_UNSIGNED_BYTE,rgb.data()); glPixelStorei(GL_PACK_ALIGNMENT,4);
    std::ofstream out(path,std::ios::binary);
    const unsigned char header[18]={0,0,2,0,0,0,0,0,0,0,0,0,static_cast<unsigned char>(w&255),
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
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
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
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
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
