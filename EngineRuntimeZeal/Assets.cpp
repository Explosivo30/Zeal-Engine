#include "Assets.h"
#include "JobSystem.h"
#include "LoadProfiler.h"
#include "Platform.h"
#include <stb_image.h>
#include <json.hpp>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <future>
#include <deque>
#include <chrono>
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace {
std::string Lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
int Index(const std::string& value, size_t count) {
    size_t used = 0;
    const int raw = std::stoi(value,&used);
    if (used != value.size() || raw == 0) throw std::runtime_error("Invalid OBJ index.");
    const auto resolved = raw > 0 ? static_cast<long long>(raw)-1 : static_cast<long long>(count)+raw;
    if (resolved < 0 || resolved >= static_cast<long long>(count)) throw std::runtime_error("OBJ index out of range.");
    return static_cast<int>(resolved);
}
std::vector<Vertex> Cube() {
    const std::array<glm::vec3,8> p = {{{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f},
                                      {-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}}};
    const int faces[6][4] = {{4,5,6,7},{1,0,3,2},{0,4,7,3},{5,1,2,6},{3,7,6,2},{0,1,5,4}};
    const glm::vec3 normals[6] = {{0,0,1},{0,0,-1},{-1,0,0},{1,0,0},{0,1,0},{0,-1,0}};
    const glm::vec2 uv[4] = {{0,0},{1,0},{1,1},{0,1}};
    const int order[6] = {0,1,2,0,2,3};
    std::vector<Vertex> vertices;
    for (int f=0;f<6;++f) for(int k : order) vertices.push_back({p[faces[f][k]],uv[k],normals[f]});
    return vertices;
}
std::vector<Vertex> Plane() {
    const glm::vec3 n(0.0f, 1.0f, 0.0f);
    const Vertex v0{{-0.5f, 0.0f,  0.5f}, {0.0f, 0.0f}, n};
    const Vertex v1{{ 0.5f, 0.0f,  0.5f}, {1.0f, 0.0f}, n};
    const Vertex v2{{ 0.5f, 0.0f, -0.5f}, {1.0f, 1.0f}, n};
    const Vertex v3{{-0.5f, 0.0f, -0.5f}, {0.0f, 1.0f}, n};
    return {v0, v1, v2, v0, v2, v3};
}
std::vector<Vertex> Sphere() {
    constexpr int kSectors = 24;
    constexpr int kRings = 16;
    constexpr float kRadius = 0.5f;
    constexpr float kPi = 3.14159265358979323846f;
    std::vector<Vertex> grid((kRings + 1) * (kSectors + 1));
    for (int r = 0; r <= kRings; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(kRings);
        const float phi = kPi * v;
        const float sinPhi = std::sin(phi);
        const float cosPhi = std::cos(phi);
        for (int s = 0; s <= kSectors; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(kSectors);
            const float theta = 2.0f * kPi * u;
            const glm::vec3 n(sinPhi * std::cos(theta), cosPhi, sinPhi * std::sin(theta));
            grid[static_cast<std::size_t>(r * (kSectors + 1) + s)] = {n * kRadius, {u, 1.0f - v}, n};
        }
    }
    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<std::size_t>(kRings * kSectors * 6));
    for (int r = 0; r < kRings; ++r) {
        for (int s = 0; s < kSectors; ++s) {
            const std::size_t i00 = static_cast<std::size_t>(r * (kSectors + 1) + s);
            const std::size_t i01 = i00 + 1;
            const std::size_t i10 = static_cast<std::size_t>((r + 1) * (kSectors + 1) + s);
            const std::size_t i11 = i10 + 1;
            if (r > 0) {
                vertices.push_back(grid[i00]);
                vertices.push_back(grid[i01]);
                vertices.push_back(grid[i11]);
            }
            if (r + 1 < kRings) {
                vertices.push_back(grid[i00]);
                vertices.push_back(grid[i11]);
                vertices.push_back(grid[i10]);
            }
        }
    }
    return vertices;
}
std::vector<Vertex> Cylinder() {
    constexpr int kSegments = 24;
    constexpr float kRadius = 0.5f;
    constexpr float kHalfH = 0.5f;
    constexpr float kTwoPi = 6.28318530717958647692f;
    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<std::size_t>(kSegments * 12));
    for (int i = 0; i < kSegments; ++i) {
        const float u0 = static_cast<float>(i) / static_cast<float>(kSegments);
        const float u1 = static_cast<float>(i + 1) / static_cast<float>(kSegments);
        const float a0 = kTwoPi * u0;
        const float a1 = kTwoPi * u1;
        const float c0 = std::cos(a0), s0 = std::sin(a0);
        const float c1 = std::cos(a1), s1 = std::sin(a1);
        const glm::vec3 n0(c0, 0.0f, s0);
        const glm::vec3 n1(c1, 0.0f, s1);
        const Vertex b0{{c0 * kRadius, -kHalfH, s0 * kRadius}, {u0, 0.0f}, n0};
        const Vertex t0{{c0 * kRadius,  kHalfH, s0 * kRadius}, {u0, 1.0f}, n0};
        const Vertex b1{{c1 * kRadius, -kHalfH, s1 * kRadius}, {u1, 0.0f}, n1};
        const Vertex t1{{c1 * kRadius,  kHalfH, s1 * kRadius}, {u1, 1.0f}, n1};
        // Side wall (outward CCW)
        vertices.push_back(b0); vertices.push_back(t0); vertices.push_back(t1);
        vertices.push_back(b0); vertices.push_back(t1); vertices.push_back(b1);
        // Top cap (+Y)
        const glm::vec3 topN(0.0f, 1.0f, 0.0f);
        const Vertex topC{{0.0f, kHalfH, 0.0f}, {0.5f, 0.5f}, topN};
        const Vertex top0{{c0 * kRadius, kHalfH, s0 * kRadius}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, topN};
        const Vertex top1{{c1 * kRadius, kHalfH, s1 * kRadius}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1}, topN};
        vertices.push_back(topC); vertices.push_back(top1); vertices.push_back(top0);
        // Bottom cap (-Y)
        const glm::vec3 botN(0.0f, -1.0f, 0.0f);
        const Vertex botC{{0.0f, -kHalfH, 0.0f}, {0.5f, 0.5f}, botN};
        const Vertex bot0{{c0 * kRadius, -kHalfH, s0 * kRadius}, {0.5f + 0.5f * c0, 0.5f - 0.5f * s0}, botN};
        const Vertex bot1{{c1 * kRadius, -kHalfH, s1 * kRadius}, {0.5f + 0.5f * c1, 0.5f - 0.5f * s1}, botN};
        vertices.push_back(botC); vertices.push_back(bot0); vertices.push_back(bot1);
    }
    return vertices;
}
std::vector<Vertex> Capsule() {
    constexpr int kSectors = 24;
    constexpr int kHemiRings = 8;
    constexpr float kRadius = 0.5f;
    constexpr float kHalfCyl = 0.5f; // Total height = 2 * kHalfCyl + 2 * kRadius = 2.0m
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kTotalH = 2.0f * (kHalfCyl + kRadius);

    struct RingSpec { float y; float ringRadius; float ny; float nRad; };
    std::vector<RingSpec> rings;
    rings.reserve(static_cast<std::size_t>(kHemiRings * 2 + 2));
    for (int r = 0; r <= kHemiRings; ++r) {
        const float phi = (0.5f * kPi) * static_cast<float>(r) / static_cast<float>(kHemiRings);
        const float s = std::sin(phi), c = std::cos(phi);
        rings.push_back({kHalfCyl + kRadius * c, kRadius * s, c, s});
    }
    for (int r = 0; r <= kHemiRings; ++r) {
        const float phi = 0.5f * kPi + (0.5f * kPi) * static_cast<float>(r) / static_cast<float>(kHemiRings);
        const float s = std::sin(phi), c = std::cos(phi);
        rings.push_back({-kHalfCyl + kRadius * c, kRadius * s, c, s});
    }

    const int ringCount = static_cast<int>(rings.size());
    std::vector<Vertex> grid(static_cast<std::size_t>(ringCount * (kSectors + 1)));
    for (int r = 0; r < ringCount; ++r) {
        const RingSpec& spec = rings[static_cast<std::size_t>(r)];
        const float v = (spec.y + kTotalH * 0.5f) / kTotalH;
        for (int s = 0; s <= kSectors; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(kSectors);
            const float theta = 2.0f * kPi * u;
            const float ct = std::cos(theta), st = std::sin(theta);
            const glm::vec3 pos(spec.ringRadius * ct, spec.y, spec.ringRadius * st);
            const glm::vec3 n = glm::normalize(glm::vec3(spec.nRad * ct, spec.ny, spec.nRad * st));
            grid[static_cast<std::size_t>(r * (kSectors + 1) + s)] = {pos, {u, v}, n};
        }
    }

    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<std::size_t>((ringCount - 1) * kSectors * 6));
    for (int r = 0; r + 1 < ringCount; ++r) {
        for (int s = 0; s < kSectors; ++s) {
            const std::size_t i00 = static_cast<std::size_t>(r * (kSectors + 1) + s);
            const std::size_t i01 = i00 + 1;
            const std::size_t i10 = static_cast<std::size_t>((r + 1) * (kSectors + 1) + s);
            const std::size_t i11 = i10 + 1;
            if (r > 0) {
                vertices.push_back(grid[i00]);
                vertices.push_back(grid[i01]);
                vertices.push_back(grid[i11]);
            }
            if (r + 2 < ringCount) {
                vertices.push_back(grid[i00]);
                vertices.push_back(grid[i11]);
                vertices.push_back(grid[i10]);
            }
        }
    }
    return vertices;
}
std::vector<Vertex> Ramp() {
    // 1x1x1m wedge rising along +Z from y = -0.5 (at z = -0.5) to y = +0.5 (at z = +0.5)
    const glm::vec3 b0(-0.5f, -0.5f, -0.5f);
    const glm::vec3 b1( 0.5f, -0.5f, -0.5f);
    const glm::vec3 b2( 0.5f, -0.5f,  0.5f);
    const glm::vec3 b3(-0.5f, -0.5f,  0.5f);
    const glm::vec3 t2( 0.5f,  0.5f,  0.5f);
    const glm::vec3 t3(-0.5f,  0.5f,  0.5f);
    const glm::vec3 nBot(0.0f, -1.0f, 0.0f);
    const glm::vec3 nBack(0.0f, 0.0f, 1.0f);
    const glm::vec3 nSlope = glm::normalize(glm::vec3(0.0f, 1.0f, -1.0f));
    const glm::vec3 nLeft(-1.0f, 0.0f, 0.0f);
    const glm::vec3 nRight(1.0f, 0.0f, 0.0f);
    return {
        // Bottom (-Y)
        {b0, {0,0}, nBot}, {b1, {1,0}, nBot}, {b2, {1,1}, nBot},
        {b0, {0,0}, nBot}, {b2, {1,1}, nBot}, {b3, {0,1}, nBot},
        // Back (+Z)
        {b3, {0,0}, nBack}, {b2, {1,0}, nBack}, {t2, {1,1}, nBack},
        {b3, {0,0}, nBack}, {t2, {1,1}, nBack}, {t3, {0,1}, nBack},
        // Slope (+Y / -Z)
        {b0, {0,0}, nSlope}, {t3, {0,1}, nSlope}, {t2, {1,1}, nSlope},
        {b0, {0,0}, nSlope}, {t2, {1,1}, nSlope}, {b1, {1,0}, nSlope},
        // Left (-X)
        {b0, {0,0}, nLeft}, {b3, {1,0}, nLeft}, {t3, {1,1}, nLeft},
        // Right (+X)
        {b1, {0,0}, nRight}, {t2, {1,1}, nRight}, {b2, {1,0}, nRight}
    };
}
bool IsBuiltinPrimitiveKey(const std::string& key) {
    return key == "builtin:cube" || key == "builtin:plane" || key == "builtin:sphere" ||
           key == "builtin:cylinder" || key == "builtin:capsule" || key == "builtin:ramp";
}
std::vector<Vertex> BuildBuiltinVertices(const std::string& key) {
    if (key == "builtin:plane") return Plane();
    if (key == "builtin:sphere") return Sphere();
    if (key == "builtin:cylinder") return Cylinder();
    if (key == "builtin:capsule") return Capsule();
    if (key == "builtin:ramp") return Ramp();
    return Cube();
}
std::string BuiltinPrimitiveLabel(const std::string& key) {
    if (key == "builtin:plane") return "Plane";
    if (key == "builtin:sphere") return "Sphere";
    if (key == "builtin:cylinder") return "Cylinder";
    if (key == "builtin:capsule") return "Capsule";
    if (key == "builtin:ramp") return "Ramp";
    return "Cube";
}
bool Finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
GLuint UploadTexture(int w, int h, const unsigned char* pixels,bool sRGB) {
    GLuint id=0; glGenTextures(1,&id); glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,sRGB?GL_SRGB8_ALPHA8:GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    glGenerateMipmap(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D,0); return id;
}
GLuint UploadCompressedKtx2(const Ktx2Texture& ktx, bool sRGB) {
    GLenum glFmt = GL_COMPRESSED_RGBA_BPTC_UNORM;
    if (ktx.format == CompressedFormat::BC1)
        glFmt = (sRGB && ktx.sRGB) ? GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT : GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
    else if (ktx.format == CompressedFormat::BC5)
        glFmt = GL_COMPRESSED_RG_RGTC2;
    else
        glFmt = (sRGB && ktx.sRGB) ? GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM : GL_COMPRESSED_RGBA_BPTC_UNORM;

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, ktx.mips.size() > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(std::max<std::size_t>(ktx.mips.size(), 1u) - 1u));
    for (std::size_t m = 0; m < ktx.mips.size(); ++m) {
        const Ktx2MipLevel& mip = ktx.mips[m];
        glCompressedTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(m), glFmt,
            mip.width, mip.height, 0, static_cast<GLsizei>(mip.data.size()), mip.data.data());
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}
}
std::vector<Vertex> ReadOBJ(const std::filesystem::path& path,NormalsMode mode,const std::atomic_bool* cancel) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Could not open model: "+path.string());
    std::vector<glm::vec3> positions,normals;
    std::vector<glm::vec2> uvs;
    std::vector<Vertex> vertices;
    std::vector<int> sourcePositions;
    std::string line; size_t lineNumber=0;
    while (std::getline(in,line)) {
        ++lineNumber; std::istringstream stream(line); std::string tag; stream>>tag;
        if(cancel&&lineNumber%1024==0&&cancel->load())throw std::runtime_error("Loading cancelled.");
        try {
            if (tag=="v" || tag=="vn") {
                glm::vec3 v;
                if (!(stream>>v.x>>v.y>>v.z) || !Finite(v)) throw std::runtime_error("Invalid vector.");
                if (tag=="v") positions.push_back(v); else normals.push_back(v);
            } else if (tag=="vt") {
                glm::vec2 uv;
                if (!(stream>>uv.x>>uv.y) || !std::isfinite(uv.x) || !std::isfinite(uv.y))
                    throw std::runtime_error("Invalid UV coordinates.");
                uvs.push_back(uv);
            } else if (tag=="f") {
                std::vector<Vertex> face; std::vector<int> facePositions; std::string token;
                while (stream>>token) {
                    if (token[0]=='#') break;
                    const auto slash=token.find('/');
                    const auto second=slash==std::string::npos ? slash : token.find('/',slash+1);
                    Vertex v{};
                    const int sourcePosition=Index(token.substr(0,slash),positions.size());
                    v.position=positions.at(sourcePosition);
                    facePositions.push_back(sourcePosition);
                    if (slash!=std::string::npos) {
                        const std::string uv=token.substr(slash+1,second==std::string::npos ? second : second-slash-1);
                        if (!uv.empty()) v.uv=uvs.at(Index(uv,uvs.size()));
                        if (second!=std::string::npos && second+1<token.size())
                            v.normal=normals.at(Index(token.substr(second+1),normals.size()));
                    }
                    face.push_back(v);
                }
                if (face.size()<3) throw std::runtime_error("Face has fewer than three vertices.");
                // Fan triangulation supports triangles and convex polygons.
                for (size_t i=1;i+1<face.size();++i) {
                    Vertex triangle[3]={face[0],face[i],face[i+1]};
                    const int positionIndices[3]={facePositions[0],facePositions[i],facePositions[i+1]};
                    auto normal=glm::cross(triangle[1].position-triangle[0].position,triangle[2].position-triangle[0].position);
                    const float length=glm::length(normal);
                    if (length<1e-8f) continue;
                    normal/=length;
                    for (int corner=0;corner<3;++corner) {
                        auto& v=triangle[corner];
                        v.normal=glm::length(v.normal)<1e-8f ? normal : glm::normalize(v.normal);
                        vertices.push_back(v);
                        if(mode==NormalsMode::Smooth)sourcePositions.push_back(positionIndices[corner]);
                    }
                }
            }
        } catch (const std::exception& e) {
            throw std::runtime_error(path.filename().string()+" line "+std::to_string(lineNumber)+": "+e.what());
        }
    }
    if (vertices.empty()) throw std::runtime_error("The model contains no triangles.");
    if(mode==NormalsMode::Smooth) {
        // Area-weighted normals share the original position index, including across UV seams.
        // Separate OBJ positions remain separate: do not weld intentionally disconnected geometry.
        std::vector<glm::vec3> sums(positions.size(),glm::vec3(0));
        for(size_t i=0;i<vertices.size();i+=3) {
            const auto areaNormal=glm::cross(vertices[i+1].position-vertices[i].position,
                                             vertices[i+2].position-vertices[i].position);
            for(size_t k=0;k<3;++k)sums[sourcePositions[i+k]]+=areaNormal;
        }
        for(size_t i=0;i<vertices.size();++i) {
            const auto sum=sums[sourcePositions[i]];
            if(glm::length(sum)>1e-8f)vertices[i].normal=glm::normalize(sum);
        }
    }
    return vertices;
}
struct AssetManager::Loader {
    struct Job { std::string key;std::filesystem::path path;bool texture=false,sRGB=true;NormalsMode normals=NormalsMode::Preserve; };
    struct Prepared {
        std::vector<Vertex> vertices;
        std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels{nullptr,stbi_image_free};
        int width=0,height=0;
    };
    std::deque<Job> jobs;
    Job current;
    std::atomic_bool cancel{false};
    std::future<Prepared> pending;
    size_t total=0,completed=0;
    ~Loader(){cancel=true;if(pending.valid())pending.wait();}
};

void AssetManager::Preload(const std::vector<std::string>& meshKeys,const std::vector<std::string>& textureKeys,bool sRGB) {
    CancelLoading();loader=std::make_unique<Loader>();
    std::unordered_set<std::string> seen;
    for(const auto& key:meshKeys) {
        if(key.empty()||meshes.count(key)||failedMeshes.count(key)||!seen.insert(key).second)continue;
        try {loader->jobs.push_back({key,Path(key),false,sRGB,GetNormalsMode(key)});}
        catch(const std::exception& e){failedMeshes.insert(key);messages.push_back(e.what());}
    }
    seen.clear();
    for(const auto& key:textureKeys) {
        const auto cacheKey=std::string(sRGB?"srgb:":"raw:")+key;
        if(key.empty()||textures.count(cacheKey)||failedTextures.count(cacheKey)||!seen.insert(key).second)continue;
        try {loader->jobs.push_back({key,Path(key),true,sRGB});}
        catch(const std::exception& e){failedTextures.insert(cacheKey);messages.push_back(e.what());}
    }
    loader->total=loader->jobs.size();
}
bool AssetManager::IsLoading() const {return loader&&(!loader->jobs.empty()||loader->pending.valid());}
float AssetManager::LoadingProgress() const {return loader&&loader->total?float(loader->completed)/float(loader->total):1.f;}
std::string AssetManager::LoadingAsset() const {
    if(!IsLoading())return {};
    return loader->pending.valid()?loader->current.key:loader->jobs.front().key;
}
void AssetManager::CancelLoading(){loader.reset();}
void AssetManager::PumpLoading() {
    if(!IsLoading())return;
    auto& load=*loader;
    if(load.pending.valid()) {
        if(load.pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        const auto& job=load.current;
        const auto cacheKey=std::string(job.sRGB?"srgb:":"raw:")+job.key;
        try {
            auto result=load.pending.get();
            if(job.texture) {
                if(!textures.count(cacheKey)) {
                    textures.emplace(cacheKey,UploadTexture(result.width,result.height,result.pixels.get(),job.sRGB));
                }
            } else {
                if(!meshes.count(job.key)) {
                    meshes.emplace(job.key,std::make_unique<Model>(result.vertices));
                }
            }
        }catch(const std::exception& e) {
            if(job.texture)failedTextures.insert(cacheKey);else failedMeshes.insert(job.key);
            messages.push_back(e.what());
        }
        ++load.completed;
    }
    if(!load.jobs.empty()) {
        load.current=std::move(load.jobs.front());load.jobs.pop_front();
        // Worker captures values and its cancellation token, never mutable GPU caches.
        load.pending=std::async(std::launch::async,[job=load.current,cancel=&load.cancel] {
            Loader::Prepared result;
            if(job.texture) {
                int channels=0;
                result.pixels.reset(stbi_load(job.path.string().c_str(),&result.width,&result.height,&channels,STBI_rgb_alpha));
                if(!result.pixels)throw std::runtime_error("Could not load texture: "+job.key);
            }else result.vertices=ReadOBJ(job.path,job.normals,cancel);
            return result;
        });
    }
}
AssetManager::AssetManager(std::filesystem::path base, bool scanImmediately) : root(std::move(base)) {
    if (glGenVertexArrays != nullptr && glGenTextures != nullptr) {
        meshes.emplace("builtin:cube", std::make_unique<Model>(Cube()));
        meshes.emplace("builtin:plane", std::make_unique<Model>(Plane()));
        meshes.emplace("builtin:sphere", std::make_unique<Model>(Sphere()));
        meshes.emplace("builtin:cylinder", std::make_unique<Model>(Cylinder()));
        meshes.emplace("builtin:capsule", std::make_unique<Model>(Capsule()));
        meshes.emplace("builtin:ramp", std::make_unique<Model>(Ramp()));
        const unsigned char white[] = {255, 255, 255, 255};
        textures.emplace("", UploadTexture(1, 1, white, false));
    }
    if (scanImmediately) {
        Scan();
    }
}
AssetManager::~AssetManager() {
    CancelLoading();
    if (glDeleteTextures != nullptr) {
        for (const std::pair<const std::string, GLuint>& pair : textures) {
            glDeleteTextures(1, &pair.second);
        }
    }
}

std::filesystem::path AssetManager::Path(const std::string& key) const {
    const std::string resolvedKey = registry.ResolveKey(key);
    const std::filesystem::path relative(resolvedKey);
    if (relative.is_absolute() || relative.has_root_name()) throw std::runtime_error("The path must be relative to the project folder.");
    for (const std::filesystem::path& part : relative) if (part=="..") throw std::runtime_error("Path is outside the project folder.");
    return root/relative;
}
const Model& AssetManager::GetModel(const std::string& key) {
    const std::string resolved = (IsBuiltinPrimitiveKey(key) || key.empty()) ? key : ResolveKey(key);
    const std::unordered_map<std::string, std::unique_ptr<Model>>::iterator found = meshes.find(resolved);
    if (found != meshes.end()) return *found->second;
    if (IsBuiltinPrimitiveKey(resolved)) {
        std::unique_ptr<Model> model = std::make_unique<Model>(BuildBuiltinVertices(resolved));
        const Model& reference = *model;
        meshes.emplace(resolved, std::move(model));
        return reference;
    }
    if (!failedMeshes.count(resolved)) {
        try {
            std::unique_ptr<Model> model = std::make_unique<Model>(ReadOBJ(Path(resolved), GetNormalsMode(resolved)));
            const Model& reference = *model;
            meshes.emplace(resolved, std::move(model));
            return reference;
        } catch (const std::exception& e) { failedMeshes.insert(resolved); messages.push_back(e.what()); }
    }
    return *meshes.at("builtin:cube"); // Missing external assets never prevent editing.
}

const MeshAsset* AssetManager::GetMeshAsset(const std::string& key)
{
    const bool isBuiltinOrRuntime = (IsBuiltinPrimitiveKey(key) || key == "builtin:cloth_plane" || key.rfind("runtime:", 0) == 0);
    const std::string resolved = isBuiltinOrRuntime ? key : ResolveKey(key);
    if (resolved.empty())
        return nullptr;

    const std::unordered_map<std::string, std::unique_ptr<MeshAsset>>::const_iterator found = meshAssets.find(resolved);
    if (found != meshAssets.end())
        return found->second.get();

    if (key.rfind("runtime:", 0) == 0)
        return nullptr;

    if (!failedGpuMeshes.count(resolved))
    {
        try
        {
            MeshAsset loaded;
            if (IsBuiltinPrimitiveKey(resolved))
            {
                loaded = BuildMeshAssetFromVertices(BuildBuiltinVertices(resolved), BuiltinPrimitiveLabel(resolved));
            }
            else if (resolved == "builtin:cloth_plane")
            {
                // Default 2x2m subdivided cloth preview plane in XY (local Y top = +1, bottom = -1)
                constexpr int kCols = 16;
                constexpr int kRows = 16;
                constexpr float kW = 2.0f;
                constexpr float kH = 2.0f;
                loaded.vertices.reserve(static_cast<std::size_t>((kCols + 1) * (kRows + 1)));
                loaded.indices.reserve(static_cast<std::size_t>(kCols * kRows * 6));
                for (int r = 0; r <= kRows; ++r)
                {
                    const float v = static_cast<float>(r) / static_cast<float>(kRows);
                    for (int c = 0; c <= kCols; ++c)
                    {
                        const float u = static_cast<float>(c) / static_cast<float>(kCols);
                        MeshVertex mv{};
                        mv.position = glm::vec3((u - 0.5f) * kW, (v - 0.5f) * kH, 0.0f);
                        mv.uv = glm::vec2(u, v);
                        mv.normal = glm::vec3(0.0f, 0.0f, 1.0f);
                        mv.tangent = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
                        loaded.vertices.push_back(mv);
                    }
                }
                for (int r = 0; r < kRows; ++r)
                {
                    for (int c = 0; c < kCols; ++c)
                    {
                        const std::uint32_t i0 = static_cast<std::uint32_t>(r * (kCols + 1) + c);
                        const std::uint32_t i1 = i0 + 1;
                        const std::uint32_t i2 = i0 + static_cast<std::uint32_t>(kCols + 1);
                        const std::uint32_t i3 = i2 + 1;
                        loaded.indices.push_back(i0); loaded.indices.push_back(i1); loaded.indices.push_back(i3);
                        loaded.indices.push_back(i0); loaded.indices.push_back(i3); loaded.indices.push_back(i2);
                    }
                }
                loaded.materialNames = { "Cloth" };
                SubMesh sub{};
                sub.name = "Cloth";
                sub.indexOffset = 0;
                sub.indexCount = static_cast<std::uint32_t>(loaded.indices.size());
                sub.baseVertex = 0;
                sub.materialSlot = 0;
                MeshLod lod0{};
                lod0.submeshes.push_back(std::move(sub));
                loaded.lods.push_back(std::move(lod0));
                ComputeMeshBounds(loaded);
            }
            else
            {
                const Zeal::ScopedLoadTimer meshTimer(Zeal::LoadMetricCategory::Meshes, 1);
                const std::filesystem::path fullPath = Path(resolved);
                const std::string ext = Lower(fullPath.extension().string());
                if (ext == ".glb" || ext == ".gltf")
                    loaded = LoadGltfMeshAsset(fullPath);
                else
                    loaded = BuildMeshAssetFromVertices(ReadOBJ(fullPath, GetNormalsMode(resolved)), fullPath.stem().string());
            }

            std::unique_ptr<MeshAsset> asset = std::make_unique<MeshAsset>(std::move(loaded));
            if (resolved != "builtin:cloth_plane")
            {
                GenerateMeshLods(*asset);
            }
            const MeshAsset* ptr = asset.get();
            meshAssets.emplace(resolved, std::move(asset));
            return ptr;
        }
        catch (const std::exception& e)
        {
            failedGpuMeshes.insert(resolved);
            messages.push_back(e.what());
        }
    }
    return nullptr;
}

const GpuMesh* AssetManager::GetGpuMesh(const std::string& key)
{
    const bool isBuiltinOrRuntime = (IsBuiltinPrimitiveKey(key) || key == "builtin:cloth_plane" || key.rfind("runtime:", 0) == 0);
    const std::string resolved = isBuiltinOrRuntime ? key : ResolveKey(key);
    if (resolved.empty())
        return nullptr;

    const std::unordered_map<std::string, std::unique_ptr<GpuMesh>>::const_iterator found = gpuMeshes.find(resolved);
    if (found != gpuMeshes.end())
        return found->second.get();

    const MeshAsset* asset = GetMeshAsset(resolved);
    if (!asset)
        return (resolved == "builtin:cube") ? nullptr : GetGpuMesh("builtin:cube");

    try
    {
        const Zeal::ScopedLoadTimer uploadTimer(Zeal::LoadMetricCategory::GpuUpload, 1);
        std::unique_ptr<GpuMesh> gpu = std::make_unique<GpuMesh>();
        const bool isDynamic = (dynamicRuntimeMeshes.count(resolved) > 0);
        gpu->Upload(*asset, isDynamic);
        const GpuMesh* ptr = gpu.get();
        gpuMeshes.emplace(resolved, std::move(gpu));
        return ptr;
    }
    catch (const std::exception& e)
    {
        failedGpuMeshes.insert(resolved);
        messages.push_back(e.what());
        return nullptr;
    }
}

void AssetManager::RegisterRuntimeMesh(const std::string& key, MeshAsset asset, bool dynamic)
{
    if (key.empty()) return;
    fractureHulls.erase(key);
    runtimeChunkSlices.erase(key);
    gpuMeshes.erase(key);
    failedGpuMeshes.erase(key);
    if (dynamic) dynamicRuntimeMeshes.insert(key);
    else dynamicRuntimeMeshes.erase(key);
    meshAssets[key] = std::make_unique<MeshAsset>(std::move(asset));
}

void AssetManager::UpdateRuntimeMeshVertices(const std::string& key,
                                             const std::vector<MeshVertex>& vertices,
                                             const glm::vec3& boundsMin,
                                             const glm::vec3& boundsMax)
{
    if (key.empty() || vertices.empty()) return;
    const auto assetIt = meshAssets.find(key);
    if (assetIt == meshAssets.end() || !assetIt->second) return;

    MeshAsset& asset = *assetIt->second;
    asset.boundsMin = boundsMin;
    asset.boundsMax = boundsMax;
    asset.boundsCenter = (boundsMin + boundsMax) * 0.5f;
    asset.boundsRadius = std::max(glm::length(boundsMax - asset.boundsCenter), 0.001f);

    const auto gpuIt = gpuMeshes.find(key);
    if (gpuIt != gpuMeshes.end() && gpuIt->second && gpuIt->second->Valid())
    {
        if (gpuIt->second->VertexCount() == vertices.size() && gpuIt->second->IsDynamic())
        {
            // Fast GPU path: upload directly into the dynamic VBO without a redundant CPU vertex copy.
            gpuIt->second->UpdateVertices(vertices.data(), vertices.size(), 0);
            gpuIt->second->SetBounds(boundsMin, boundsMax);
            return;
        }
        gpuMeshes.erase(gpuIt);
    }

    // Headless / first-upload fallback keeps CPU MeshAsset vertices synchronized.
    asset.vertices = vertices;
}

void AssetManager::RegisterFractureMesh(const std::string& key, const MeshAsset& mesh, const std::vector<glm::vec3>& points)
{
    RegisterRuntimeMesh(key, mesh);
    if (points.size() >= 4) fractureHulls.emplace(key, points);
}

void AssetManager::RegisterRuntimeChunkSlice(const std::string& chunkKey,
                                             RuntimeSubMeshSlice slice,
                                             const std::vector<glm::vec3>& hullPoints)
{
    if (chunkKey.empty()) return;
    fractureHulls.erase(chunkKey);
    gpuMeshes.erase(chunkKey);
    meshAssets.erase(chunkKey);
    failedGpuMeshes.erase(chunkKey);
    runtimeChunkSlices[chunkKey] = std::move(slice);
    if (hullPoints.size() >= 4) fractureHulls.emplace(chunkKey, hullPoints);
}

const RuntimeSubMeshSlice* AssetManager::ResolveRuntimeChunkSlice(const std::string& key) const
{
    const auto it = runtimeChunkSlices.find(key);
    return it == runtimeChunkSlices.end() ? nullptr : &it->second;
}

const std::vector<glm::vec3>* AssetManager::FractureHull(const std::string& key) const
{
    const auto it = fractureHulls.find(key);
    return it == fractureHulls.end() ? nullptr : &it->second;
}

void AssetManager::UnregisterRuntimeMesh(const std::string& key)
{
    if (key.empty()) return;
    fractureHulls.erase(key);
    runtimeChunkSlices.erase(key);
    dynamicRuntimeMeshes.erase(key);
    gpuMeshes.erase(key);
    meshAssets.erase(key);
    failedGpuMeshes.erase(key);
}

const SkinnedModelAsset* AssetManager::GetSkinnedAsset(const std::string& key) {
    const std::string resolved = ResolveKey(key);
    if (resolved.empty()) return nullptr;
    const std::unordered_map<std::string, std::unique_ptr<SkinnedModelAsset>>::const_iterator found = skinnedAssets.find(resolved);
    if (found != skinnedAssets.end()) return found->second.get();
    if (!failedSkinned.count(resolved)) {
        try {
            const Zeal::ScopedLoadTimer animTimer(Zeal::LoadMetricCategory::Animations, 1);
            std::unique_ptr<SkinnedModelAsset> asset = std::make_unique<SkinnedModelAsset>(LoadGltfSkinnedAsset(Path(resolved)));
            const SkinnedModelAsset* ptr = asset.get();
            skinnedAssets.emplace(resolved, std::move(asset));
            return ptr;
        } catch (const std::exception& e) {
            failedSkinned.insert(resolved);
            messages.push_back(e.what());
        }
    }
    return nullptr;
}
const Model* AssetManager::GetSkinnedModel(const std::string& key) {
    const std::string resolved = ResolveKey(key);
    if (resolved.empty()) return nullptr;
    const std::unordered_map<std::string, std::unique_ptr<Model>>::const_iterator found = skinnedModels.find(resolved);
    if (found != skinnedModels.end()) return found->second.get();
    const SkinnedModelAsset* asset = GetSkinnedAsset(resolved);
    if (!asset || asset->vertices.empty()) return nullptr;
    try {
        std::unique_ptr<Model> model = std::make_unique<Model>(asset->vertices, asset->indices, asset->submeshes);
        if (!asset->deltas.empty()) {
            GLint64 maxBytes = 0;
            glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxBytes);
            const size_t bytes = asset->deltas.size() * sizeof(MorphDelta);
            if (bytes > static_cast<size_t>(maxBytes)) throw std::runtime_error("Morphs exceed GPU buffer limit: " + resolved);
            model->shapeDeltas.Create(bytes, asset->deltas.data());
        }
        const Model* ptr = model.get();
        skinnedModels.emplace(resolved, std::move(model));
        return ptr;
    } catch (const std::exception& e) {
        failedSkinned.insert(resolved);
        messages.push_back(e.what());
        return nullptr;
    }
}

const MaterialAsset* AssetManager::GetMaterial(const std::string& key)
{
    const std::string resolved = ResolveKey(key);
    if (resolved.empty())
        return nullptr;

    const std::unordered_map<std::string, std::unique_ptr<MaterialAsset>>::const_iterator found = materials.find(resolved);
    if (found != materials.end())
        return found->second.get();

    if (!failedMaterials.count(resolved))
    {
        try
        {
            std::unique_ptr<MaterialAsset> mat = std::make_unique<MaterialAsset>(MaterialAsset::Load(Path(resolved)));
            const MaterialAsset* ptr = mat.get();
            materials.emplace(resolved, std::move(mat));
            return ptr;
        }
        catch (const std::exception& e)
        {
            failedMaterials.insert(resolved);
            messages.push_back(e.what());
        }
    }
    return nullptr;
}

void AssetManager::ReloadMaterial(const std::string& key)
{
    const std::string resolved = ResolveKey(key);
    materials.erase(resolved);
    failedMaterials.erase(resolved);
}

const ImpostorAsset* AssetManager::GetImpostor(const std::string& meshKey)
{
    if (meshKey.empty() || meshKey.rfind("runtime:", 0) == 0)
        return nullptr;
    const std::string resolved = (meshKey == "builtin:cube") ? meshKey : ResolveKey(meshKey);
    if (resolved.empty())
        return nullptr;

    const std::unordered_map<std::string, std::optional<ImpostorAsset>>::const_iterator found = impostors.find(resolved);
    if (found != impostors.end())
        return found->second ? &(*found->second) : nullptr;

    std::optional<ImpostorAsset> loaded = LoadImpostorAsset(ImpostorMetadataPathForMesh(root, resolved));
    if (!loaded && resolved != "builtin:cube")
    {
        try
        {
            std::filesystem::path sidecar = Path(resolved);
            sidecar += ".zealimp";
            loaded = LoadImpostorAsset(sidecar);
        }
        catch (...)
        {
        }
    }

    const std::pair<std::unordered_map<std::string, std::optional<ImpostorAsset>>::iterator, bool> inserted =
        impostors.emplace(resolved, std::move(loaded));
    return inserted.first->second ? &(*inserted.first->second) : nullptr;
}

void AssetManager::ReloadImpostor(const std::string& meshKey)
{
    const std::string resolved = (meshKey == "builtin:cube") ? meshKey : ResolveKey(meshKey);
    impostors.erase(resolved);
}

bool AssetManager::DeleteImpostor(const std::string& meshKey)
{
    if (meshKey.empty())
        return false;
    const std::string resolved = (meshKey == "builtin:cube") ? meshKey : ResolveKey(meshKey);
    const ImpostorAsset* existing = GetImpostor(resolved);
    std::string albedoKey;
    std::string normalDepthKey;
    if (existing)
    {
        albedoKey = existing->albedoAtlasKey;
        normalDepthKey = existing->normalDepthAtlasKey;
    }

    bool removedAny = false;
    std::error_code ec;
    const std::filesystem::path metaPath = ImpostorMetadataPathForMesh(root, resolved);
    if (std::filesystem::remove(metaPath, ec))
        removedAny = true;
    if (!albedoKey.empty())
    {
        ReloadTexture(albedoKey);
        if (std::filesystem::remove(root / albedoKey, ec))
            removedAny = true;
        std::filesystem::remove(AssetRegistry::MetaPathFor(root / albedoKey), ec);
    }
    if (!normalDepthKey.empty())
    {
        ReloadTexture(normalDepthKey);
        if (std::filesystem::remove(root / normalDepthKey, ec))
            removedAny = true;
        std::filesystem::remove(AssetRegistry::MetaPathFor(root / normalDepthKey), ec);
    }
    impostors.erase(resolved);
    return removedAny;
}

void AssetManager::ReloadTexture(const std::string& key)
{
    if (key.empty())
        return;
    const std::string resolved = ResolveKey(key);
    const std::string keys[2] = { "srgb:" + resolved, "raw:" + resolved };
    for (const std::string& cacheKey : keys)
    {
        const std::unordered_map<std::string, GLuint>::iterator it = textures.find(cacheKey);
        if (it != textures.end())
        {
            if (glDeleteTextures != nullptr && it->second != 0)
                glDeleteTextures(1, &it->second);
            textures.erase(it);
        }
        failedTextures.erase(cacheKey);
    }
    textureInfo.erase(resolved);
}

bool AssetManager::IsTextureBC5(const std::string& key)
{
    if (key.empty())
        return false;
    const std::optional<Ktx2HeaderInfo> info = GetTextureInfo(key);
    return info.has_value() && info->format == CompressedFormat::BC5;
}

std::optional<Ktx2HeaderInfo> AssetManager::GetTextureInfo(const std::string& key)
{
    if (key.empty())
        return std::nullopt;
    const std::string resolved = ResolveKey(key);
    if (resolved.empty())
        return std::nullopt;
    const std::unordered_map<std::string, Ktx2HeaderInfo>::const_iterator it = textureInfo.find(resolved);
    if (it != textureInfo.end())
        return it->second;

    try
    {
        const std::filesystem::path fullPath = Path(resolved);
        const std::string ext = Lower(fullPath.extension().string());
        if (ext == ".ktx2")
        {
            const std::optional<Ktx2HeaderInfo> probed = ProbeKtx2Header(fullPath);
            if (probed)
            {
                textureInfo.emplace(resolved, *probed);
                return probed;
            }
            return std::nullopt;
        }
        int w = 0, h = 0, ch = 0;
        if (stbi_info(fullPath.string().c_str(), &w, &h, &ch) && w > 0 && h > 0)
        {
            Ktx2HeaderInfo info;
            info.format = CompressedFormat::None;
            info.sRGB = true;
            info.width = w;
            info.height = h;
            info.mipCount = 1 + static_cast<int>(std::floor(std::log2(static_cast<double>(std::max(w, h)))));
            // Full RGBA8 mip chain consumes ~4/3 of mip 0 size
            info.vramBytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u * 4u / 3u;
            textureInfo.emplace(resolved, info);
            return info;
        }
    }
    catch (...)
    {
    }
    return std::nullopt;
}

GLuint AssetManager::GetTexture(const std::string& key,bool sRGB) {
    if(key.empty())return textures.at("");
    const std::string resolved = ResolveKey(key);
    if (resolved.empty()) return textures.at("");
    const std::string cacheKey = std::string(sRGB ? "srgb:" : "raw:") + resolved;
    const std::unordered_map<std::string, GLuint>::iterator found = textures.find(cacheKey);
    if (found != textures.end()) return found->second;
    if (!failedTextures.count(cacheKey)) {
        try {
            const auto decodeStart = std::chrono::steady_clock::now();
            const std::filesystem::path fullPath = Path(resolved);
            if (Lower(fullPath.extension().string()) == ".ktx2") {
                const std::optional<Ktx2Texture> ktx = LoadKtx2(fullPath);
                if (!ktx) throw std::runtime_error("Could not load KTX2 texture: " + resolved);
                const auto uploadStart = std::chrono::steady_clock::now();
                Zeal::LoadProfiler::RecordPhase(
                    Zeal::LoadMetricCategory::Textures,
                    std::chrono::duration<double, std::milli>(uploadStart - decodeStart).count(), 1);
                const GLuint id = UploadCompressedKtx2(*ktx, sRGB);
                Zeal::LoadProfiler::RecordPhase(
                    Zeal::LoadMetricCategory::GpuUpload,
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - uploadStart).count(), 1);
                Ktx2HeaderInfo info;
                info.format = ktx->format;
                info.sRGB = ktx->sRGB;
                info.width = ktx->width;
                info.height = ktx->height;
                info.mipCount = static_cast<int>(ktx->mips.size());
                info.vramBytes = ktx->TotalByteSize();
                textureInfo[resolved] = info;
                textures.emplace(cacheKey, id);
                return id;
            }
            int w=0,h=0,channels=0;
            const std::string path = fullPath.string();
            unsigned char* pixels=stbi_load(path.c_str(),&w,&h,&channels,STBI_rgb_alpha);
            if (!pixels) throw std::runtime_error("Could not load texture: "+resolved);
            const auto uploadStart = std::chrono::steady_clock::now();
            Zeal::LoadProfiler::RecordPhase(
                Zeal::LoadMetricCategory::Textures,
                std::chrono::duration<double, std::milli>(uploadStart - decodeStart).count(), 1);
            const GLuint id=UploadTexture(w,h,pixels,sRGB); stbi_image_free(pixels);
            Zeal::LoadProfiler::RecordPhase(
                Zeal::LoadMetricCategory::GpuUpload,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - uploadStart).count(), 1);
            textures.emplace(cacheKey,id); return id;
        } catch (const std::exception& e) { failedTextures.insert(cacheKey); messages.push_back(e.what()); }
    }
    return textures.at("");
}
NormalsMode AssetManager::GetNormalsMode(const std::string& mesh) {
    const std::string resolved = IsBuiltinPrimitiveKey(mesh) ? mesh : ResolveKey(mesh);
    if (IsBuiltinPrimitiveKey(resolved)) return NormalsMode::Preserve;
    const std::unordered_map<std::string, NormalsMode>::const_iterator found = normalsModes.find(resolved);
    if(found!=normalsModes.end())return found->second;
    NormalsMode mode=NormalsMode::Preserve;
    std::filesystem::path path=Path(resolved);path+=".import";
    if(std::filesystem::exists(path)) {
        std::ifstream in(path);
        const nlohmann::json data=nlohmann::json::parse(in);
        if(data.value("version",0)!=1)throw std::runtime_error("Unsupported import version.");
        const std::string setting=data.value("normals",std::string("preserve"));
        if(setting=="smooth")mode=NormalsMode::Smooth;
        else if(setting!="preserve")throw std::runtime_error("Unknown normals mode.");
    }
    normalsModes.emplace(resolved,mode);return mode;
}
void AssetManager::SetNormalsMode(const std::string& mesh,NormalsMode mode) {
    const std::string resolved = ResolveKey(mesh);
    const std::filesystem::path modelPath=Path(resolved);
    if(Lower(modelPath.extension().string())!=".obj"||!std::filesystem::is_regular_file(modelPath))
        throw std::runtime_error("Select an existing OBJ model.");
    std::filesystem::path path=modelPath;path+=".import";
    const nlohmann::json data={{"version",1},{"normals",mode==NormalsMode::Smooth?"smooth":"preserve"}};
    Zeal::Platform::WriteFileAtomic(path, data.dump(2) + "\n");
    meshes.erase(resolved);
    meshAssets.erase(resolved);
    gpuMeshes.erase(resolved);
    failedMeshes.erase(resolved);
    failedGpuMeshes.erase(resolved);
    normalsModes[resolved] = mode;
}



void AssetManager::Scan() {
    entries = {
        {"builtin:cube", "Cube", AssetKind::Mesh},
        {"builtin:plane", "Plane", AssetKind::Mesh},
        {"builtin:sphere", "Sphere", AssetKind::Mesh},
        {"builtin:cylinder", "Cylinder", AssetKind::Mesh},
        {"builtin:capsule", "Capsule", AssetKind::Mesh},
        {"builtin:ramp", "Ramp", AssetKind::Mesh},
    };
    const std::size_t builtinCount = entries.size();
    registry.Clear();
    const auto scripts=root/"Scripts";
    if(std::filesystem::is_directory(scripts)) {
        for(const auto& entry:std::filesystem::recursive_directory_iterator(scripts)) {

            if(!entry.is_regular_file()||Lower(entry.path().extension().string())!=".cpp")continue;
            std::string name=entry.path().stem().string();
            if(name.rfind("Script_",0)==0)name.erase(0,7);
            const std::string key = std::filesystem::relative(entry.path(), root).generic_string();
            const std::string guid = registry.EnsureMetaAndRegister(key, entry.path());
            entries.push_back({ key, name, AssetKind::Script, guid });
        }
    }
    const auto folder=root/"Assets";
    if (!std::filesystem::exists(folder)) return;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
        if (!entry.is_regular_file()) continue;
        const std::string relPreview = std::filesystem::relative(entry.path(), root).generic_string();
        // Keep auto-baked octahedral impostor atlases out of the user-facing asset list
        if (relPreview.rfind("Assets/Impostors/", 0) == 0) continue;
        const std::string ext=Lower(entry.path().extension().string());
        AssetKind kind;
        if (ext == ".obj" || ext == ".glb" || ext == ".gltf") kind = AssetKind::Mesh;
        else if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".ktx2") kind = AssetKind::Texture;
        else if (ext == ".zealanim") kind = AssetKind::Clip;
        else if (ext == ".zealgraph") kind = AssetKind::AnimatorGraph;
        else if (ext == ".zealrig") kind = AssetKind::ControlRig;
        else if (ext == ".zealface") kind = AssetKind::Expressions;
        else if (ext == ".zealmat") kind = AssetKind::Material;
        else if(ext==".prefab") kind=AssetKind::Prefab;
        else if(ext==".zealscene" || ext==".scene") kind=AssetKind::Scene;
        else if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac") kind = AssetKind::Audio;
        else if (ext == ".zealcue") kind = AssetKind::SoundCue;
        else continue;
        const std::string key = std::filesystem::relative(entry.path(), root).generic_string();
        const std::string guid = registry.EnsureMetaAndRegister(key, entry.path());
        entries.push_back({ key, entry.path().stem().string(), kind, guid });
    }
    std::sort(entries.begin() + static_cast<std::ptrdiff_t>(builtinCount), entries.end(),
              [](const auto& a, const auto& b) { return a.key < b.key; });
    failedMeshes.clear();
    failedSkinned.clear();
    failedTextures.clear();
    failedGpuMeshes.clear();
    failedMaterials.clear();
    impostors.clear();
}

std::string AssetManager::MatchingTexture(const std::string& mesh) const {
    const std::string resolved = ResolveKey(mesh);
    const std::string stem = Lower(std::filesystem::path(resolved).stem().string());
    for (const AssetEntry& e : entries)
        if (e.kind==AssetKind::Texture && Lower(std::filesystem::path(e.key).stem().string())==stem) return e.key;
    return "";
}

std::string AssetManager::ResolveKey(const std::string& keyOrGuid) const
{
    if (keyOrGuid.rfind("builtin:", 0) == 0)
        return keyOrGuid;
    return registry.ResolveKey(keyOrGuid);
}

std::string AssetManager::GuidFor(const std::string& key) const
{
    return registry.FindGuid(key);
}

struct PreparedAssetBatch {
    struct MaterialTask {
        std::string key;
        std::filesystem::path fullPath;
        std::unique_ptr<MaterialAsset> decoded;
        std::string error;
    };
    struct MeshTask {
        std::string key;
        std::filesystem::path fullPath;
        NormalsMode normalsMode = NormalsMode::Preserve;
        std::unique_ptr<MeshAsset> decoded;
        std::string error;
    };
    struct SkinnedTask {
        std::string key;
        std::filesystem::path fullPath;
        std::unique_ptr<SkinnedModelAsset> decoded;
        std::string error;
    };
    struct TextureTask {
        std::string key;
        std::string cacheKey;
        std::filesystem::path fullPath;
        bool sRGB = true;
        bool isKtx2 = false;
        std::optional<Ktx2Texture> ktx2;
        std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels{ nullptr, stbi_image_free };
        int width = 0;
        int height = 0;
        std::string error;
    };

    std::filesystem::path projectRoot;
    std::unordered_set<std::string> alreadyCachedTextures;
    std::unordered_set<std::string> alreadyFailedTextures;

    std::vector<MaterialTask> materials;
    std::vector<MeshTask> meshes;
    std::vector<SkinnedTask> skinned;
    std::vector<TextureTask> textures;

    std::size_t commitMatCursor = 0;
    std::size_t commitMeshCursor = 0;
    std::size_t commitSkinnedCursor = 0;
    std::size_t commitTexCursor = 0;
};

std::shared_ptr<PreparedAssetBatch> AssetManager::CreatePreparedBatch(
    const std::vector<std::string>& meshKeys,
    const std::vector<std::string>& skinnedMeshKeys,
    const std::vector<std::string>& materialKeys,
    const std::vector<std::pair<std::string, bool>>& textureKeys) const
{
    auto batch = std::make_shared<PreparedAssetBatch>();
    batch->projectRoot = root;

    for (const auto& kv : textures) batch->alreadyCachedTextures.insert(kv.first);
    for (const auto& fk : failedTextures) batch->alreadyFailedTextures.insert(fk);

    auto resolveSafePath = [this](const std::string& rawKey, std::string& outResolved, std::filesystem::path& outFull) -> bool {
        if (rawKey.empty() || IsBuiltinPrimitiveKey(rawKey) || rawKey == "builtin:cloth_plane" ||
            rawKey.rfind("runtime:", 0) == 0) {
            return false;
        }
        outResolved = ResolveKey(rawKey);
        if (outResolved.empty()) return false;
        try {
            outFull = Path(outResolved);
            return std::filesystem::is_regular_file(outFull);
        } catch (...) {
            return false;
        }
    };

    // 1. Materials
    {
        std::unordered_set<std::string> seen;
        for (const std::string& k : materialKeys) {
            std::string resolved;
            std::filesystem::path full;
            if (!resolveSafePath(k, resolved, full)) continue;
            if (materials.count(resolved) || failedMaterials.count(resolved) || !seen.insert(resolved).second) continue;
            PreparedAssetBatch::MaterialTask task;
            task.key = std::move(resolved);
            task.fullPath = std::move(full);
            batch->materials.push_back(std::move(task));
        }
    }

    // 2. Static meshes
    {
        std::unordered_set<std::string> seen;
        for (const std::string& k : meshKeys) {
            std::string resolved;
            std::filesystem::path full;
            if (!resolveSafePath(k, resolved, full)) continue;
            if ((meshAssets.count(resolved) && gpuMeshes.count(resolved)) ||
                failedGpuMeshes.count(resolved) || !seen.insert(resolved).second) {
                continue;
            }
            PreparedAssetBatch::MeshTask task;
            task.key = resolved;
            task.fullPath = std::move(full);
            const auto modeIt = normalsModes.find(resolved);
            task.normalsMode = (modeIt != normalsModes.end()) ? modeIt->second : NormalsMode::Preserve;
            batch->meshes.push_back(std::move(task));
        }
    }

    // 3. Skinned meshes
    {
        std::unordered_set<std::string> seen;
        for (const std::string& k : skinnedMeshKeys) {
            std::string resolved;
            std::filesystem::path full;
            if (!resolveSafePath(k, resolved, full)) continue;
            if ((skinnedAssets.count(resolved) && skinnedModels.count(resolved)) ||
                failedSkinned.count(resolved) || !seen.insert(resolved).second) {
                continue;
            }
            PreparedAssetBatch::SkinnedTask task;
            task.key = std::move(resolved);
            task.fullPath = std::move(full);
            batch->skinned.push_back(std::move(task));
        }
    }

    // 4. Textures (deduplicated by srgb:/raw: cache key)
    {
        std::unordered_set<std::string> seen;
        for (const auto& [k, sRGB] : textureKeys) {
            std::string resolved;
            std::filesystem::path full;
            if (!resolveSafePath(k, resolved, full)) continue;
            const std::string cacheKey = std::string(sRGB ? "srgb:" : "raw:") + resolved;
            if (textures.count(cacheKey) || failedTextures.count(cacheKey) || !seen.insert(cacheKey).second) continue;
            PreparedAssetBatch::TextureTask task;
            task.key = std::move(resolved);
            task.cacheKey = cacheKey;
            task.fullPath = std::move(full);
            task.sRGB = sRGB;
            task.isKtx2 = (Lower(task.fullPath.extension().string()) == ".ktx2");
            batch->textures.push_back(std::move(task));
        }
    }

    return batch;
}

std::size_t AssetManager::PreparedBatchTotalItems(const PreparedAssetBatch& batch) noexcept
{
    return batch.materials.size() + batch.meshes.size() + batch.skinned.size() + batch.textures.size();
}

void AssetManager::DecodePreparedBatch(
    PreparedAssetBatch& batch,
    std::atomic<std::size_t>* completedCounter,
    std::atomic<std::size_t>* totalCounter,
    const std::atomic<bool>* cancel)
{
    auto updateTotal = [&]() {
        if (totalCounter) {
            totalCounter->store(PreparedBatchTotalItems(batch), std::memory_order_release);
        }
    };
    updateTotal();

    // Stage A: Decode materials in parallel and discover any material texture dependencies.
    if (!batch.materials.empty()) {
        Zeal::JobSystem::ParallelFor(batch.materials.size(), 1, [&](std::size_t idx, std::size_t) {
            if (cancel && cancel->load(std::memory_order_acquire)) return;
            auto& task = batch.materials[idx];
            try {
                task.decoded = std::make_unique<MaterialAsset>(MaterialAsset::Load(task.fullPath));
            } catch (const std::exception& e) {
                task.error = e.what();
            }
            if (completedCounter) completedCounter->fetch_add(1, std::memory_order_release);
        });

        // Append newly discovered material textures (deduplicated against existing tasks and cache).
        std::unordered_set<std::string> existingCacheKeys = batch.alreadyCachedTextures;
        for (const auto& fk : batch.alreadyFailedTextures) existingCacheKeys.insert(fk);
        for (const auto& t : batch.textures) existingCacheKeys.insert(t.cacheKey);

        auto tryAddMatTex = [&](const std::string& texKey, bool sRGB) {
            if (texKey.empty()) return;
            const std::string cacheKey = std::string(sRGB ? "srgb:" : "raw:") + texKey;
            if (!existingCacheKeys.insert(cacheKey).second) return;
            const std::filesystem::path rel = std::filesystem::u8path(texKey);
            if (rel.is_absolute() || rel.has_root_name()) return;
            const std::filesystem::path full = batch.projectRoot / rel;
            std::error_code ec;
            if (!std::filesystem::is_regular_file(full, ec)) return;
            PreparedAssetBatch::TextureTask task;
            task.key = texKey;
            task.cacheKey = cacheKey;
            task.fullPath = full;
            task.sRGB = sRGB;
            task.isKtx2 = (Lower(full.extension().string()) == ".ktx2");
            batch.textures.push_back(std::move(task));
        };

        for (const auto& matTask : batch.materials) {
            if (!matTask.decoded) continue;
            const MaterialAsset& m = *matTask.decoded;
            tryAddMatTex(m.albedoMap, true);
            tryAddMatTex(m.normalMap, false);
            tryAddMatTex(m.metallicRoughnessMap, false);
            tryAddMatTex(m.aoMap, false);
            tryAddMatTex(m.emissiveMap, true);
        }
        updateTotal();
    }

    if (cancel && cancel->load(std::memory_order_acquire)) return;

    // Stage B: Decode static meshes + generate LODs, skinned meshes, and textures in parallel across JobSystem workers.
    const std::size_t meshCount = batch.meshes.size();
    const std::size_t skinnedCount = batch.skinned.size();
    const std::size_t texCount = batch.textures.size();
    const std::size_t combinedCount = meshCount + skinnedCount + texCount;

    if (combinedCount > 0) {
        Zeal::JobSystem::ParallelFor(combinedCount, 1, [&](std::size_t idx, std::size_t) {
            if (cancel && cancel->load(std::memory_order_acquire)) return;

            if (idx < meshCount) {
                auto& task = batch.meshes[idx];
                const auto t0 = std::chrono::steady_clock::now();
                try {
                    const std::string ext = Lower(task.fullPath.extension().string());
                    MeshAsset loaded;
                    if (ext == ".glb" || ext == ".gltf") {
                        loaded = LoadGltfMeshAsset(task.fullPath);
                    } else {
                        loaded = BuildMeshAssetFromVertices(
                            ReadOBJ(task.fullPath, task.normalsMode, cancel),
                            task.fullPath.stem().string());
                    }
                    auto ptr = std::make_unique<MeshAsset>(std::move(loaded));
                    GenerateMeshLods(*ptr);
                    task.decoded = std::move(ptr);
                } catch (const std::exception& e) {
                    task.error = e.what();
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                Zeal::LoadProfiler::RecordPhase(Zeal::LoadMetricCategory::Meshes, ms, 1);
            } else if (idx < meshCount + skinnedCount) {
                auto& task = batch.skinned[idx - meshCount];
                const auto t0 = std::chrono::steady_clock::now();
                try {
                    task.decoded = std::make_unique<SkinnedModelAsset>(LoadGltfSkinnedAsset(task.fullPath));
                } catch (const std::exception& e) {
                    task.error = e.what();
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                Zeal::LoadProfiler::RecordPhase(Zeal::LoadMetricCategory::Animations, ms, 1);
            } else {
                auto& task = batch.textures[idx - meshCount - skinnedCount];
                const auto t0 = std::chrono::steady_clock::now();
                try {
                    if (task.isKtx2) {
                        task.ktx2 = LoadKtx2(task.fullPath);
                        if (!task.ktx2) task.error = "Could not load KTX2 texture: " + task.key;
                    } else {
                        int ch = 0;
                        task.pixels.reset(stbi_load(task.fullPath.string().c_str(),
                                                    &task.width, &task.height, &ch, STBI_rgb_alpha));
                        if (!task.pixels) task.error = "Could not load texture: " + task.key;
                    }
                } catch (const std::exception& e) {
                    task.error = e.what();
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                Zeal::LoadProfiler::RecordPhase(Zeal::LoadMetricCategory::Textures, ms, 1);
            }

            if (completedCounter) completedCounter->fetch_add(1, std::memory_order_release);
        });
    }
}

bool AssetManager::CommitPreparedBatchSlice(
    PreparedAssetBatch& batch,
    double maxBudgetMs,
    std::size_t* outCommitted,
    std::size_t* outTotal)
{
    const bool hasGl = (glGenVertexArrays != nullptr && glGenTextures != nullptr);
    const auto sliceStart = std::chrono::steady_clock::now();
    std::size_t itemsThisSlice = 0;

    auto budgetExceeded = [&]() -> bool {
        if (itemsThisSlice == 0 || maxBudgetMs <= 0.0) return false;
        const double elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - sliceStart).count();
        return elapsed >= maxBudgetMs;
    };

    // 1. Commit materials (CPU-only, negligible cost)
    while (batch.commitMatCursor < batch.materials.size() && !budgetExceeded()) {
        auto& task = batch.materials[batch.commitMatCursor++];
        if (task.decoded) {
            if (!materials.count(task.key)) {
                materials.emplace(task.key, std::move(task.decoded));
            }
        } else if (!task.error.empty()) {
            failedMaterials.insert(task.key);
            messages.push_back(task.error);
        }
        ++itemsThisSlice;
    }

    // 2. Commit static meshes + GPU upload
    while (batch.commitMeshCursor < batch.meshes.size() && !budgetExceeded()) {
        auto& task = batch.meshes[batch.commitMeshCursor++];
        if (task.decoded) {
            const MeshAsset* assetPtr = nullptr;
            auto it = meshAssets.find(task.key);
            if (it == meshAssets.end()) {
                assetPtr = task.decoded.get();
                meshAssets.emplace(task.key, std::move(task.decoded));
            } else {
                assetPtr = it->second.get();
                task.decoded.reset();
            }
            if (hasGl && assetPtr && !gpuMeshes.count(task.key)) {
                try {
                    const Zeal::ScopedLoadTimer gpuTimer(Zeal::LoadMetricCategory::GpuUpload, 1);
                    auto gpu = std::make_unique<GpuMesh>();
                    gpu->Upload(*assetPtr, false);
                    gpuMeshes.emplace(task.key, std::move(gpu));
                } catch (const std::exception& e) {
                    failedGpuMeshes.insert(task.key);
                    messages.push_back(e.what());
                }
            }
        } else if (!task.error.empty()) {
            failedGpuMeshes.insert(task.key);
            messages.push_back(task.error);
        }
        ++itemsThisSlice;
    }

    // 3. Commit skinned meshes + GPU upload
    while (batch.commitSkinnedCursor < batch.skinned.size() && !budgetExceeded()) {
        auto& task = batch.skinned[batch.commitSkinnedCursor++];
        if (task.decoded) {
            const SkinnedModelAsset* assetPtr = nullptr;
            auto it = skinnedAssets.find(task.key);
            if (it == skinnedAssets.end()) {
                assetPtr = task.decoded.get();
                skinnedAssets.emplace(task.key, std::move(task.decoded));
            } else {
                assetPtr = it->second.get();
                task.decoded.reset();
            }
            if (hasGl && assetPtr && !assetPtr->vertices.empty() && !skinnedModels.count(task.key)) {
                try {
                    const Zeal::ScopedLoadTimer gpuTimer(Zeal::LoadMetricCategory::GpuUpload, 1);
                    auto model = std::make_unique<Model>(assetPtr->vertices, assetPtr->indices, assetPtr->submeshes);
                    if (!assetPtr->deltas.empty()) {
                        GLint64 maxBytes = 0;
                        glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxBytes);
                        const size_t bytes = assetPtr->deltas.size() * sizeof(MorphDelta);
                        if (bytes <= static_cast<size_t>(maxBytes)) {
                            model->shapeDeltas.Create(bytes, assetPtr->deltas.data());
                        }
                    }
                    skinnedModels.emplace(task.key, std::move(model));
                } catch (const std::exception& e) {
                    failedSkinned.insert(task.key);
                    messages.push_back(e.what());
                }
            }
        } else if (!task.error.empty()) {
            failedSkinned.insert(task.key);
            messages.push_back(task.error);
        }
        ++itemsThisSlice;
    }

    // 4. Commit textures + GPU upload (free CPU buffers immediately after upload)
    while (batch.commitTexCursor < batch.textures.size() && !budgetExceeded()) {
        auto& task = batch.textures[batch.commitTexCursor++];
        if (hasGl) {
            if (!textures.count(task.cacheKey)) {
                if (task.isKtx2 && task.ktx2) {
                    const Zeal::ScopedLoadTimer gpuTimer(Zeal::LoadMetricCategory::GpuUpload, 1);
                    const GLuint id = UploadCompressedKtx2(*task.ktx2, task.sRGB);
                    Ktx2HeaderInfo info;
                    info.format = task.ktx2->format;
                    info.sRGB = task.ktx2->sRGB;
                    info.width = task.ktx2->width;
                    info.height = task.ktx2->height;
                    info.mipCount = static_cast<int>(task.ktx2->mips.size());
                    info.vramBytes = task.ktx2->TotalByteSize();
                    textureInfo[task.key] = info;
                    textures.emplace(task.cacheKey, id);
                } else if (task.pixels && task.width > 0 && task.height > 0) {
                    const Zeal::ScopedLoadTimer gpuTimer(Zeal::LoadMetricCategory::GpuUpload, 1);
                    const GLuint id = UploadTexture(task.width, task.height, task.pixels.get(), task.sRGB);
                    textures.emplace(task.cacheKey, id);
                } else if (!task.error.empty()) {
                    failedTextures.insert(task.cacheKey);
                    messages.push_back(task.error);
                }
            }
        } else if (!task.error.empty()) {
            failedTextures.insert(task.cacheKey);
            messages.push_back(task.error);
        }
        task.pixels.reset();
        task.ktx2.reset();
        ++itemsThisSlice;
    }

    const std::size_t committed =
        batch.commitMatCursor + batch.commitMeshCursor + batch.commitSkinnedCursor + batch.commitTexCursor;
    const std::size_t total = PreparedBatchTotalItems(batch);
    if (outCommitted) *outCommitted = committed;
    if (outTotal) *outTotal = total;
    return committed >= total;
}
