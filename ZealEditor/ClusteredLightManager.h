#pragma once

#include "../EngineRuntimeZeal/CameraView.h"
#include "../EngineRuntimeZeal/ClusteredLighting.h"
#include "../EngineRuntimeZeal/RHI.h"

#include <glm.hpp>

#include <filesystem>

// GPU Clustered Forward+ subsystem (16x9x24 frustum clusters with compute light culling)
class ClusteredLightManager
{
public:
    ClusteredLightManager() = default;
    ~ClusteredLightManager();
    ClusteredLightManager(const ClusteredLightManager&) = delete;
    ClusteredLightManager& operator=(const ClusteredLightManager&) = delete;

    bool Initialize(const std::filesystem::path& shadersRoot);
    void Shutdown();
    bool IsInitialized() const { return boundsShader.Valid() && cullShader.Valid(); }

    // Rebuilds cluster AABBs when projection changes and culls all scene lights into clusters
    void Update(const CameraView& cameraView);

    void BindForShading() const;
    void SetShaderUniforms(const Zeal::RHI::ShaderProgram& shader, bool enabled, bool heatmap) const;

private:
    Zeal::RHI::ComputeShader boundsShader;
    Zeal::RHI::ComputeShader cullShader;

    Zeal::RHI::GpuBuffer boundsSsbo;
    Zeal::RHI::GpuBuffer gridSsbo;
    Zeal::RHI::GpuBuffer indicesSsbo;
    Zeal::RHI::GpuBuffer counterSsbo;

    bool boundsValid = false;
    glm::mat4 cachedProjection{ 0.0f };
    float cachedNear = 0.0f;
    float cachedFar = 0.0f;
    glm::vec2 zParams{ 1.0f, 0.0f };
};
