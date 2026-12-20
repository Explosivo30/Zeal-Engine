#include "ClusteredLightManager.h"

#include <GL/glew.h>

#include <cmath>
#include <cstdint>

ClusteredLightManager::~ClusteredLightManager()
{
    Shutdown();
}

bool ClusteredLightManager::Initialize(const std::filesystem::path& shadersRoot)
{
    try
    {
        boundsShader.Load(shadersRoot / "ClusterBounds.comp");
        cullShader.Load(shadersRoot / "ClusterCullLights.comp");

        boundsSsbo.Create(kClusterCount * sizeof(ClusterAabb), nullptr, Zeal::RHI::BufferUsage::Dynamic);
        gridSsbo.Create(kClusterCount * sizeof(ClusterLightGridEntry), nullptr, Zeal::RHI::BufferUsage::Dynamic);
        indicesSsbo.Create(kMaxClusterLightIndices * sizeof(std::uint32_t), nullptr, Zeal::RHI::BufferUsage::Dynamic);
        const std::uint32_t zero = 0u;
        counterSsbo.Create(sizeof(std::uint32_t), &zero, Zeal::RHI::BufferUsage::Dynamic);
        boundsValid = false;
        return IsInitialized();
    }
    catch (...)
    {
        Shutdown();
        return false;
    }
}

void ClusteredLightManager::Shutdown()
{
    boundsShader.Reset();
    cullShader.Reset();
    boundsSsbo.Reset();
    gridSsbo.Reset();
    indicesSsbo.Reset();
    counterSsbo.Reset();
    boundsValid = false;
}

void ClusteredLightManager::Update(const CameraView& cameraView)
{
    if (!IsInitialized())
        return;

    const bool projChanged = !boundsValid ||
        std::fabs(cameraView.nearPlane - cachedNear) > 1e-5f ||
        std::fabs(cameraView.farPlane - cachedFar) > 1e-3f ||
        cameraView.projection != cachedProjection;

    if (projChanged)
    {
        cachedProjection = cameraView.projection;
        cachedNear = cameraView.nearPlane;
        cachedFar = cameraView.farPlane;
        zParams = ComputeClusterZParams(cameraView.nearPlane, cameraView.farPlane, kClusterGridZ);

        boundsSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 10);
        boundsShader.Bind();
        boundsShader.SetMat4("uInvProjection", glm::inverse(cameraView.projection));
        const int dimsLoc = glGetUniformLocation(boundsShader.Handle(), "uGridDims");
        if (dimsLoc >= 0)
            glProgramUniform3ui(boundsShader.Handle(), dimsLoc, kClusterGridX, kClusterGridY, kClusterGridZ);
        boundsShader.SetFloat("uNearPlane", cameraView.nearPlane);
        boundsShader.SetFloat("uFarPlane", cameraView.farPlane);
        boundsShader.Dispatch(1u, 1u, kClusterGridZ);
        Zeal::RHI::ComputeShader::MemoryBarrier(true, false, false);
        boundsValid = true;
    }

    // Reset atomic light-index allocator and cull all scene lights against the 3456 cluster AABBs
    const std::uint32_t zero = 0u;
    counterSsbo.Update(0, sizeof(zero), &zero);

    boundsSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 10);
    gridSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 11);
    indicesSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 12);
    counterSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 13);

    cullShader.Bind();
    cullShader.SetMat4("uViewMatrix", cameraView.view);
    cullShader.SetUInt("uClusterCount", kClusterCount);
    cullShader.SetUInt("uMaxClusterIndices", kMaxClusterLightIndices);
    cullShader.Dispatch((kClusterCount + 63u) / 64u, 1u, 1u);
    Zeal::RHI::ComputeShader::MemoryBarrier(true, false, false);
}

void ClusteredLightManager::BindForShading() const
{
    if (!IsInitialized())
        return;
    gridSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 11);
    indicesSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 12);
}

void ClusteredLightManager::SetShaderUniforms(const Zeal::RHI::ShaderProgram& shader, bool enabled, bool heatmap) const
{
    const bool active = enabled && IsInitialized();
    shader.SetInt("uClusteredEnabled", active ? 1 : 0);
    shader.SetInt("uClusterHeatmap", (active && heatmap) ? 1 : 0);
    const int dimsLoc = shader.UniformLocation("uClusterDims");
    if (dimsLoc >= 0)
        glProgramUniform3ui(shader.Handle(), dimsLoc, kClusterGridX, kClusterGridY, kClusterGridZ);
    shader.SetVec2("uClusterZParams", zParams);
}
