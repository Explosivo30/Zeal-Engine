#include "ImpostorBaker.h"
#include "Assets.h"
#include "TextureCompression.h"

#include <GL/glew.h>
#include <gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace
{
    void FlipRgbaRowsInPlace(std::vector<std::uint8_t>& rgba, int width, int height)
    {
        if (width <= 0 || height <= 1)
            return;
        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4u;
        std::vector<std::uint8_t> tmp(rowBytes);
        for (int y = 0; y < height / 2; ++y)
        {
            std::uint8_t* top = rgba.data() + static_cast<std::size_t>(y) * rowBytes;
            std::uint8_t* bot = rgba.data() + static_cast<std::size_t>(height - 1 - y) * rowBytes;
            std::memcpy(tmp.data(), top, rowBytes);
            std::memcpy(top, bot, rowBytes);
            std::memcpy(bot, tmp.data(), rowBytes);
        }
    }
}

ImpostorBaker::~ImpostorBaker()
{
    Shutdown();
}

bool ImpostorBaker::Initialize(const std::filesystem::path& shadersRoot)
{
    try
    {
        bakeShader.Load(shadersRoot / "ImpostorBake.vert", shadersRoot / "ImpostorBake.frag");
        return bakeShader.Valid();
    }
    catch (...)
    {
        bakeShader.Reset();
        return false;
    }
}

void ImpostorBaker::Shutdown()
{
    bakeShader.Reset();
    bakeFbo.Reset();
    albedoTex.Reset();
    normalDepthTex.Reset();
    depthTex.Reset();
    allocatedSize = 0;
}

bool ImpostorBaker::EnsureTargets(int atlasSize)
{
    if (allocatedSize == atlasSize && bakeFbo.Valid())
        return true;

    albedoTex.Create(atlasSize, atlasSize, Zeal::RHI::TextureFormat::RGBA8, false,
        Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
    normalDepthTex.Create(atlasSize, atlasSize, Zeal::RHI::TextureFormat::RGBA8, false,
        Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
    depthTex.Create(atlasSize, atlasSize, Zeal::RHI::TextureFormat::Depth24, false,
        Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);

    bakeFbo.Create();
    bakeFbo.AttachColor(0, albedoTex);
    bakeFbo.AttachColor(1, normalDepthTex);
    bakeFbo.AttachDepth(depthTex);
    bakeFbo.SetDrawBuffers(2);

    if (!bakeFbo.IsComplete())
    {
        bakeFbo.Reset();
        allocatedSize = 0;
        return false;
    }

    allocatedSize = atlasSize;
    return true;
}

bool ImpostorBaker::Bake(const GpuMesh& gpuMesh,
    const MaterialAsset& defaultMaterial,
    AssetManager& assets,
    const std::string& meshKey,
    const ImpostorBakeSettings& settings,
    ImpostorAsset& outAsset,
    const std::vector<MaterialAsset>* slotMaterials)
{
    if (!bakeShader.Valid() || !gpuMesh.Valid() || gpuMesh.Lods().empty() || meshKey.empty())
        return false;

    const int gridSize = std::clamp(settings.gridSize, 4, 16);
    const int atlasSize = std::clamp(settings.atlasSize, 256, 4096);
    const int dilationPixels = std::clamp(settings.dilationPixels, 0, 16);

    if (!EnsureTargets(atlasSize))
        return false;

    // Save current GL state so baking from the Editor UI never disrupts the frame
    GLint prevFbo = 0;
    GLint prevViewport[4]{ 0, 0, 0, 0 };
    GLint prevProgram = 0;
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);
    const GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);

    bakeFbo.Bind();
    glViewport(0, 0, atlasSize, atlasSize);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    const float clearAlbedo[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    const float clearNormalDepth[4] = { 0.5f, 0.5f, 1.0f, 1.0f };
    const float clearDepth = 1.0f;
    glClearBufferfv(GL_COLOR, 0, clearAlbedo);
    glClearBufferfv(GL_COLOR, 1, clearNormalDepth);
    glClearBufferfv(GL_DEPTH, 0, &clearDepth);

    const glm::vec3 center = gpuMesh.BoundsCenter();
    const float radius = std::max(gpuMesh.BoundsRadius(), 0.001f);
    const glm::mat4 orthoProj = glm::ortho(-radius, radius, -radius, radius, 0.0f, radius * 4.0f);

    bakeShader.Bind();
    bakeShader.SetVec3("uBoundsCenter", center);
    bakeShader.SetFloat("uBoundsRadius", radius);
    bakeShader.SetInt("uAlbedoMap", 0);
    bakeShader.SetInt("uNormalMap", 1);

    const std::vector<SubMesh>& lod0Submeshes = gpuMesh.Lods()[0].submeshes;

    float roughnessSum = 0.0f;
    float metallicSum = 0.0f;
    int materialCount = 0;
    for (const SubMesh& sub : lod0Submeshes)
    {
        const MaterialAsset& mat = (slotMaterials && sub.materialSlot < slotMaterials->size())
            ? (*slotMaterials)[sub.materialSlot]
            : defaultMaterial;
        roughnessSum += mat.roughness;
        metallicSum += mat.metallic;
        ++materialCount;
    }

    for (int iy = 0; iy < gridSize; ++iy)
    {
        const int y0 = (iy * atlasSize) / gridSize;
        const int y1 = ((iy + 1) * atlasSize) / gridSize;
        for (int ix = 0; ix < gridSize; ++ix)
        {
            const int x0 = (ix * atlasSize) / gridSize;
            const int x1 = ((ix + 1) * atlasSize) / gridSize;
            glViewport(x0, y0, std::max(x1 - x0, 1), std::max(y1 - y0, 1));

            const glm::vec3 dir = OctahedronGridToDir(ix, iy, gridSize, settings.hemiOctahedron);
            const glm::vec3 worldUp = std::fabs(dir.y) > 0.99f
                ? glm::vec3(0.0f, 0.0f, 1.0f)
                : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::mat4 view = glm::lookAt(center + dir * (radius * 2.0f), center, worldUp);
            const glm::mat4 bakeVP = orthoProj * view;

            bakeShader.SetMat4("uBakeVP", bakeVP);
            bakeShader.SetVec3("uBakeDir", dir);

            for (std::size_t s = 0; s < lod0Submeshes.size(); ++s)
            {
                const SubMesh& sub = lod0Submeshes[s];
                const MaterialAsset& mat = (slotMaterials && sub.materialSlot < slotMaterials->size())
                    ? (*slotMaterials)[sub.materialSlot]
                    : defaultMaterial;

                if (mat.doubleSided)
                {
                    glDisable(GL_CULL_FACE);
                }
                else
                {
                    glEnable(GL_CULL_FACE);
                    glCullFace(GL_BACK);
                }

                bakeShader.SetVec4("uAlbedoColor", mat.albedoColor);
                bakeShader.SetFloat("uAlphaCutoff", mat.queue == RenderQueue::AlphaCutout ? mat.alphaCutoff : 0.0f);
                bakeShader.SetFloat("uNormalScale", mat.normalScale);
                bakeShader.SetInt("uHasNormalMap", mat.normalMap.empty() ? 0 : 1);
                bakeShader.SetInt("uNormalMapIsBC5", (!mat.normalMap.empty() && assets.IsTextureBC5(mat.normalMap)) ? 1 : 0);

                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.albedoMap, true));
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, assets.GetTexture(mat.normalMap, false));

                gpuMesh.DrawSubMesh(0, s);
            }
        }
    }

    const std::size_t totalBytes = static_cast<std::size_t>(atlasSize) * static_cast<std::size_t>(atlasSize) * 4u;
    std::vector<std::uint8_t> albedoPixels(totalBytes, 0);
    std::vector<std::uint8_t> normalDepthPixels(totalBytes, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(albedoTex.Handle(), 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(totalBytes), albedoPixels.data());
    glGetTextureImage(normalDepthTex.Handle(), 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(totalBytes), normalDepthPixels.data());

    // Restore GL state before disk I/O
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    glUseProgram(static_cast<GLuint>(prevProgram));
    if (prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (prevDepthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prevCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);

    // Flip OpenGL bottom-left image to top-left so TGA displays upright and matches stbi_load
    FlipRgbaRowsInPlace(albedoPixels, atlasSize, atlasSize);
    FlipRgbaRowsInPlace(normalDepthPixels, atlasSize, atlasSize);

    // Dilate each cell independently so silhouette borders never bleed across grid cells or form dark halos
    if (dilationPixels > 0)
    {
        DilateRgbaImageWithMask(normalDepthPixels, albedoPixels, atlasSize, atlasSize, dilationPixels, gridSize);
        DilateRgbaImage(albedoPixels, atlasSize, atlasSize, dilationPixels, gridSize);
    }

    const std::string resolvedMeshKey = (meshKey == "builtin:cube") ? meshKey : assets.ResolveKey(meshKey);
    const std::string stem = ImpostorStemForMesh(resolvedMeshKey);
    const std::string ext = settings.compressKtx2 ? ".ktx2" : ".tga";
    const std::string albedoRelKey = "Assets/Impostors/" + stem + "_albedo" + ext;
    const std::string normalDepthRelKey = "Assets/Impostors/" + stem + "_normaldepth" + ext;
    const std::filesystem::path metaPath = ImpostorMetadataPathForMesh(assets.Root(), resolvedMeshKey);

    if (settings.compressKtx2)
    {
        const Ktx2Texture albedoKtx = CompressRgbaToKtx2(albedoPixels.data(), atlasSize, atlasSize, CompressedFormat::BC7, true, true);
        const Ktx2Texture normalKtx = CompressRgbaToKtx2(normalDepthPixels.data(), atlasSize, atlasSize, CompressedFormat::BC7, false, true);
        if (!SaveKtx2(albedoKtx, assets.Root() / albedoRelKey))
            return false;
        if (!SaveKtx2(normalKtx, assets.Root() / normalDepthRelKey))
            return false;
    }
    else
    {
        if (!WriteRgbaTga(assets.Root() / albedoRelKey, atlasSize, atlasSize, albedoPixels))
            return false;
        if (!WriteRgbaTga(assets.Root() / normalDepthRelKey, atlasSize, atlasSize, normalDepthPixels))
            return false;
    }

    ImpostorAsset result;
    result.sourceMeshKey = resolvedMeshKey;
    result.gridSize = gridSize;
    result.atlasSize = atlasSize;
    result.hemiOctahedron = settings.hemiOctahedron;
    result.boundsCenter = center;
    result.boundsRadius = radius;
    result.roughness = materialCount > 0 ? std::clamp(roughnessSum / static_cast<float>(materialCount), 0.04f, 1.0f) : 0.65f;
    result.metallic = materialCount > 0 ? std::clamp(metallicSum / static_cast<float>(materialCount), 0.0f, 1.0f) : 0.0f;
    result.screenSizeThreshold = std::clamp(settings.screenSizeThreshold, 0.005f, 1.0f);
    result.albedoAtlasKey = albedoRelKey;
    result.normalDepthAtlasKey = normalDepthRelKey;

    if (!SaveImpostorAsset(result, metaPath))
        return false;

    assets.Scan();
    assets.ReloadTexture(albedoRelKey);
    assets.ReloadTexture(normalDepthRelKey);
    assets.ReloadImpostor(resolvedMeshKey);
    outAsset = std::move(result);
    return true;
}
