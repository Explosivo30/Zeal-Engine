#pragma once

#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/CameraView.h"
#include "../EngineRuntimeZeal/GpuCulling.h"
#include "../EngineRuntimeZeal/RHI.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <GL/glew.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

struct GpuCullConfig
{
    bool frustumEnabled = true;
    bool hiZEnabled = true;
    bool impostorsEnabled = true;
    bool forceImpostors = false;
    bool freezeCullingCamera = false;
    float impostorDistanceScale = 1.0f;
};

struct GpuSubMeshSlot
{
    std::size_t subMeshIndex = 0;
    std::uint32_t maxInstances = 0;
    std::uint32_t firstCmdIndex = 0;
};

struct GpuGeometryBatch
{
    const GpuMesh* mesh = nullptr;
    std::string materialKey;
    MaterialAsset material;
    std::vector<GpuSubMeshSlot> subMeshSlots;
    std::uint32_t firstCmdIndex = 0;
    std::uint32_t cmdCount = 0;
    std::uint32_t maxInstances = 0;
};

struct GpuImpostorBatch
{
    const ImpostorAsset* impostor = nullptr;
    std::uint32_t cmdIndex = 0;
    std::uint32_t maxInstances = 0;
};

// Persistent SSBO + Compute Frustum/Hi-Z/LOD/Impostor Culler emitting MultiDrawIndirect commands
class GpuCuller
{
public:
    GpuCuller() = default;
    ~GpuCuller();
    GpuCuller(const GpuCuller&) = delete;
    GpuCuller& operator=(const GpuCuller&) = delete;

    bool Initialize(const std::filesystem::path& shadersRoot);
    void Shutdown();
    bool IsInitialized() const { return cullShader.Valid() && hiZShader.Valid(); }

    void ResizeHiZ(int width, int height);
    void InvalidateHiZ();
    void BuildHiZPyramid(GLuint depthTexHandle);

    void BeginFrame();
    void SubmitStaticSubmesh(const GameObject& object,
        const glm::mat4& model,
        const glm::mat4& invModel,
        const glm::vec3& worldCenter,
        float worldRadius,
        const GpuMesh& gpuMesh,
        std::size_t subMeshIndex,
        const MaterialAsset& material,
        const std::string& materialBatchKey,
        bool hasAssignedMaterial,
        const ImpostorAsset* impostor,
        bool emitImpostorForThisSubmesh,
        bool skipHiZ = false);

    void PrepareFrameBuffers();
    void DispatchShadowCull(const glm::mat4& lightViewProjection, const CameraView& mainCamera,
        const GpuCullConfig& config, float minShadowRadius = 0.0f);
    void DispatchCull(const CameraView& cameraView, const GpuCullConfig& config);

    bool HasStagedInstances() const { return !stagedInstances.empty(); }

    void BindGeometryBuffers() const;
    void BindImpostorBuffers() const;

    const std::vector<GpuGeometryBatch>& GeometryBatches() const { return geometryBatches; }
    const std::vector<GpuImpostorBatch>& ImpostorBatches() const { return impostorBatches; }
    const GpuCullStats& Stats() const { return lastStats; }
    bool HasValidHiZ() const { return hiZValid && hiZPyramidTex.Valid(); }
    bool IsFrozen() const { return frozenActive; }

private:
    Zeal::RHI::ComputeShader cullShader;
    Zeal::RHI::ComputeShader hiZShader;
    Zeal::RHI::Texture2D hiZPyramidTex;

    Zeal::RHI::GpuBuffer instanceSsbo;
    Zeal::RHI::GpuBuffer drawCmdSsbo;
    Zeal::RHI::GpuBuffer visibleGeometrySsbo;
    Zeal::RHI::GpuBuffer impostorCmdSsbo;
    Zeal::RHI::GpuBuffer visibleImpostorSsbo;
    Zeal::RHI::GpuBuffer statsSsbo[2];
    GLsync statsFence[2]{ nullptr, nullptr };
    int statsWriteIdx = 0;
    GpuCullStats lastStats;

    int hiZWidth = 0;
    int hiZHeight = 0;
    int hiZMipLevels = 1;
    bool hiZValid = false;

    bool hasPrevCamera = false;
    glm::mat4 prevView{ 1.0f };
    glm::mat4 prevProjection{ 1.0f };
    glm::vec3 prevCamPos{ 0.0f };
    glm::vec3 prevCamForward{ 0.0f, 0.0f, -1.0f };

    bool frozenActive = false;
    CameraView frozenCamera;
    glm::mat4 frozenPrevView{ 1.0f };
    glm::mat4 frozenPrevProjection{ 1.0f };

    struct StagedSlotRef
    {
        std::uint32_t batchIndex = 0;
        std::uint32_t slotIndex = 0;
    };

    std::vector<GpuInstanceData> stagedInstances;
    std::vector<StagedSlotRef> stagedSlotRefs;
    std::vector<GpuGeometryBatch> geometryBatches;
    std::vector<GpuImpostorBatch> impostorBatches;
    std::vector<DrawElementsIndirectCommand> stagedDrawCommands;
    std::vector<DrawArraysIndirectCommand> stagedImpostorCommands;
    std::unordered_map<std::string, std::uint32_t> geometryBatchLookup;
    std::unordered_map<std::uint64_t, std::uint32_t> subMeshSlotLookup;
    std::unordered_map<const ImpostorAsset*, std::uint32_t> impostorBatchLookup;

    void EnsureBufferCapacity(Zeal::RHI::GpuBuffer& buffer, std::size_t requiredBytes, Zeal::RHI::BufferUsage usage);
    void PollStatsReadback();
};
