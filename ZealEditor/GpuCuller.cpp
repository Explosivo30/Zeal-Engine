#include "../EngineRuntimeZeal/ZealConstants.h"
#include "GpuCuller.h"

#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

GpuCuller::~GpuCuller()
{
    Shutdown();
}

bool GpuCuller::Initialize(const std::filesystem::path& shadersRoot)
{
    try
    {
        cullShader.Load(shadersRoot / "GpuCull.comp");
        hiZShader.Load(shadersRoot / "HiZDownsample.comp");

        const GpuCullStats zeros{};
        for (int i = 0; i < 2; ++i)
        {
            statsSsbo[i].Create(sizeof(GpuCullStats), &zeros, Zeal::RHI::BufferUsage::Dynamic);
            statsFence[i] = nullptr;
        }
        return IsInitialized();
    }
    catch (...)
    {
        Shutdown();
        return false;
    }
}

void GpuCuller::Shutdown()
{
    for (int i = 0; i < 2; ++i)
    {
        if (statsFence[i] != nullptr)
        {
            glDeleteSync(statsFence[i]);
            statsFence[i] = nullptr;
        }
        statsSsbo[i].Reset();
    }
    cullShader.Reset();
    hiZShader.Reset();
    hiZPyramidTex.Reset();
    instanceSsbo.Reset();
    drawCmdSsbo.Reset();
    visibleGeometrySsbo.Reset();
    impostorCmdSsbo.Reset();
    visibleImpostorSsbo.Reset();
    hiZWidth = 0;
    hiZHeight = 0;
    hiZMipLevels = 1;
    hiZValid = false;
    hasPrevCamera = false;
    frozenActive = false;
}

void GpuCuller::ResizeHiZ(int width, int height)
{
    const int w = std::max(width, 1);
    const int h = std::max(height, 1);
    if (w == hiZWidth && h == hiZHeight && hiZPyramidTex.Valid())
        return;

    hiZWidth = w;
    hiZHeight = h;
    hiZMipLevels = ComputeHiZMipCount(w, h);
    hiZPyramidTex.Create(w, h, Zeal::RHI::TextureFormat::R32F, true,
        Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);

    // Nearest mip sampling and explicit base/max levels guarantee completeness across NVIDIA, AMD, Intel, and Mesa
    glTextureParameteri(hiZPyramidTex.Handle(), GL_TEXTURE_BASE_LEVEL, 0);
    glTextureParameteri(hiZPyramidTex.Handle(), GL_TEXTURE_MAX_LEVEL, std::max(hiZMipLevels - 1, 0));
    glTextureParameteri(hiZPyramidTex.Handle(), GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTextureParameteri(hiZPyramidTex.Handle(), GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    hiZValid = false;
}

void GpuCuller::InvalidateHiZ()
{
    hiZValid = false;
}

void GpuCuller::BuildHiZPyramid(GLuint depthTexHandle)
{
    // Keep the frozen Hi-Z pyramid intact while inspecting culled geometry
    if (frozenActive)
        return;
    if (!hiZShader.Valid() || !hiZPyramidTex.Valid() || depthTexHandle == 0 || hiZWidth <= 0 || hiZHeight <= 0)
        return;

    hiZShader.Bind();
    hiZShader.SetInt("uSrcDepth", 0);

    // Mip 0: copy current depth pre-pass 1:1 into the Hi-Z pyramid
    glBindTextureUnit(0, depthTexHandle);
    hiZPyramidTex.BindImage(0, 0, false, true);
    hiZShader.SetIVec2("uSrcSize", glm::ivec2(hiZWidth, hiZHeight));
    hiZShader.SetIVec2("uDstSize", glm::ivec2(hiZWidth, hiZHeight));
    hiZShader.SetInt("uSrcMip", -1);
    hiZShader.Dispatch(static_cast<std::uint32_t>((hiZWidth + 7) / 8),
        static_cast<std::uint32_t>((hiZHeight + 7) / 8), 1u);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    // Downsample mip chain via imageLoad -> imageStore (keeps all mip levels complete on NVIDIA/AMD/Intel)
    for (int mip = 1; mip < hiZMipLevels; ++mip)
    {
        const int srcMip = mip - 1;
        const glm::ivec2 srcSize = ComputeHiZMipSize(hiZWidth, hiZHeight, srcMip);
        const glm::ivec2 dstSize = ComputeHiZMipSize(hiZWidth, hiZHeight, mip);

        hiZPyramidTex.BindImage(1, srcMip, true, false);
        hiZPyramidTex.BindImage(0, mip, false, true);
        hiZShader.SetIVec2("uSrcSize", srcSize);
        hiZShader.SetIVec2("uDstSize", dstSize);
        hiZShader.SetInt("uSrcMip", srcMip);
        hiZShader.Dispatch(static_cast<std::uint32_t>((dstSize.x + 7) / 8),
            static_cast<std::uint32_t>((dstSize.y + 7) / 8), 1u);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    }

    hiZValid = true;
}

void GpuCuller::PollStatsReadback()
{
    const int readIdx = 1 - statsWriteIdx;
    if (statsFence[readIdx] == nullptr)
        return;

    // Non-stalling readback: only read once GPU has already completed the previous frame's dispatch
    const GLenum status = glClientWaitSync(statsFence[readIdx], 0, 0);
    if (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED)
    {
        statsSsbo[readIdx].ReadBack(0, sizeof(GpuCullStats), &lastStats);
        glDeleteSync(statsFence[readIdx]);
        statsFence[readIdx] = nullptr;
    }
}

void GpuCuller::BeginFrame()
{
    PollStatsReadback();
    stagedInstances.clear();
    stagedSlotRefs.clear();
    geometryBatches.clear();
    impostorBatches.clear();
    stagedDrawCommands.clear();
    stagedImpostorCommands.clear();
    geometryBatchLookup.clear();
    subMeshSlotLookup.clear();
    impostorBatchLookup.clear();
}

void GpuCuller::SubmitStaticSubmesh(const GameObject& object,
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
    bool skipHiZ)
{
    if (!gpuMesh.Valid() || gpuMesh.Lods().empty())
        return;

    // Group all submeshes sharing the same (VAO, Material) into ONE MultiDrawIndirect batch.
    // This lets a 244-chunk Fracture Atlas render all Outside or Inside shards in 1 single draw call.
    char ptrBuf[ZealConstants::Buffers::GpuCuller::PtrBufCapacity]{};
    std::snprintf(ptrBuf, sizeof(ptrBuf), "%p|", static_cast<const void*>(&gpuMesh));
    const std::string fullBatchKey = std::string(ptrBuf) + materialBatchKey;

    std::uint32_t batchIdx = 0;
    const std::unordered_map<std::string, std::uint32_t>::const_iterator found = geometryBatchLookup.find(fullBatchKey);
    if (found != geometryBatchLookup.end())
    {
        batchIdx = found->second;
    }
    else
    {
        batchIdx = static_cast<std::uint32_t>(geometryBatches.size());
        GpuGeometryBatch batch;
        batch.mesh = &gpuMesh;
        batch.materialKey = materialBatchKey;
        batch.material = material;
        // Untinted default PBR materials carry per-instance color in GpuInstanceData::tint
        if (!hasAssignedMaterial)
            batch.material.albedoColor = glm::vec4(1.0f);
        geometryBatches.push_back(std::move(batch));
        geometryBatchLookup.emplace(fullBatchKey, batchIdx);
    }

    GpuGeometryBatch& batch = geometryBatches[batchIdx];
    ++batch.maxInstances;

    const std::uint64_t slotKey = (static_cast<std::uint64_t>(batchIdx) << 32) | static_cast<std::uint32_t>(subMeshIndex);
    std::uint32_t slotIdx = 0;
    const auto slotIt = subMeshSlotLookup.find(slotKey);
    if (slotIt != subMeshSlotLookup.end())
    {
        slotIdx = slotIt->second;
    }
    else
    {
        slotIdx = static_cast<std::uint32_t>(batch.subMeshSlots.size());
        batch.subMeshSlots.push_back({ subMeshIndex, 0u, 0u });
        subMeshSlotLookup.emplace(slotKey, slotIdx);
    }
    ++batch.subMeshSlots[slotIdx].maxInstances;

    std::uint32_t impBatchIdx = kInvalidGpuBatch;
    if (impostor != nullptr && emitImpostorForThisSubmesh)
    {
        const std::unordered_map<const ImpostorAsset*, std::uint32_t>::const_iterator impIt = impostorBatchLookup.find(impostor);
        if (impIt != impostorBatchLookup.end())
        {
            impBatchIdx = impIt->second;
        }
        else
        {
            impBatchIdx = static_cast<std::uint32_t>(impostorBatches.size());
            GpuImpostorBatch impBatch;
            impBatch.impostor = impostor;
            impBatch.cmdIndex = impBatchIdx;
            impostorBatches.push_back(impBatch);
            impostorBatchLookup.emplace(impostor, impBatchIdx);
        }
        ++impostorBatches[impBatchIdx].maxInstances;
    }

    const std::vector<MeshLod>& lods = gpuMesh.Lods();
    const std::uint32_t lodCount = static_cast<std::uint32_t>(std::min<std::size_t>(lods.size(), 3));
    const std::uint32_t packedLodFlags = lodCount | (skipHiZ ? 0x80000000u : 0u);

    GpuInstanceData inst;
    inst.model = model;
    inst.invModel = invModel;
    inst.boundsSphere = glm::vec4(worldCenter, std::max(worldRadius, 0.001f));
    inst.tint = hasAssignedMaterial ? glm::vec4(1.0f) : object.color;
    inst.meta = glm::uvec4(object.id, 0u, packedLodFlags, impBatchIdx);
    inst.lodThresholds = glm::vec4(
        lodCount >= 2 ? lods[1].screenSizeThreshold : 0.0f,
        lodCount >= 3 ? lods[2].screenSizeThreshold : 0.0f,
        impostor ? impostor->screenSizeThreshold : 0.0f,
        impostor ? 1.0f : 0.0f);
    stagedInstances.push_back(inst);
    stagedSlotRefs.push_back({ batchIdx, slotIdx });
}

void GpuCuller::EnsureBufferCapacity(Zeal::RHI::GpuBuffer& buffer, std::size_t requiredBytes, Zeal::RHI::BufferUsage usage)
{
    if (requiredBytes == 0)
        return;
    if (buffer.Size() < requiredBytes)
    {
        const std::size_t grown = std::max(requiredBytes, std::max(buffer.Size() * 2u, static_cast<std::size_t>(4096u)));
        buffer.Create(grown, nullptr, usage);
    }
}

void GpuCuller::PrepareFrameBuffers()
{
    if (!IsInitialized() || stagedInstances.empty())
        return;

    // Build contiguous indirect draw commands per (VAO, Material) batch across all its submesh slices & LODs
    std::uint32_t runningGeomSlice = 0;
    stagedDrawCommands.clear();
    for (GpuGeometryBatch& batch : geometryBatches)
    {
        const std::vector<MeshLod>& lods = batch.mesh->Lods();
        const std::uint32_t lodCount = static_cast<std::uint32_t>(std::min<std::size_t>(lods.size(), 3));
        batch.firstCmdIndex = static_cast<std::uint32_t>(stagedDrawCommands.size());

        for (GpuSubMeshSlot& slot : batch.subMeshSlots)
        {
            slot.firstCmdIndex = static_cast<std::uint32_t>(stagedDrawCommands.size());
            for (std::uint32_t l = 0; l < lodCount; ++l)
            {
                const std::vector<SubMesh>& subs = lods[l].submeshes;
                const SubMesh& sub = (slot.subMeshIndex < subs.size()) ? subs[slot.subMeshIndex] : lods[0].submeshes[slot.subMeshIndex];
                DrawElementsIndirectCommand cmd;
                cmd.count = sub.indexCount;
                cmd.instanceCount = 0u;
                cmd.firstIndex = sub.indexOffset;
                cmd.baseVertex = sub.baseVertex;
                cmd.baseInstance = runningGeomSlice;
                stagedDrawCommands.push_back(cmd);
                runningGeomSlice += slot.maxInstances;
            }
        }
        batch.cmdCount = static_cast<std::uint32_t>(stagedDrawCommands.size()) - batch.firstCmdIndex;
    }

    // Patch each instance's meta.y to its resolved submesh-slot firstCmdIndex for O(1) GPU lookup
    for (std::size_t i = 0; i < stagedInstances.size(); ++i)
    {
        const StagedSlotRef ref = stagedSlotRefs[i];
        stagedInstances[i].meta.y = geometryBatches[ref.batchIndex].subMeshSlots[ref.slotIndex].firstCmdIndex;
    }

    std::uint32_t runningImpSlice = 0;
    stagedImpostorCommands.clear();
    for (GpuImpostorBatch& impBatch : impostorBatches)
    {
        impBatch.cmdIndex = static_cast<std::uint32_t>(stagedImpostorCommands.size());
        DrawArraysIndirectCommand cmd;
        cmd.count = 6u; // One camera-facing quad (2 triangles)
        cmd.instanceCount = 0u;
        cmd.first = 0u;
        cmd.baseInstance = runningImpSlice;
        stagedImpostorCommands.push_back(cmd);
        runningImpSlice += impBatch.maxInstances;
    }

    EnsureBufferCapacity(instanceSsbo, stagedInstances.size() * sizeof(GpuInstanceData), Zeal::RHI::BufferUsage::Dynamic);
    EnsureBufferCapacity(drawCmdSsbo, stagedDrawCommands.size() * sizeof(DrawElementsIndirectCommand), Zeal::RHI::BufferUsage::Dynamic);
    EnsureBufferCapacity(visibleGeometrySsbo, std::max<std::size_t>(runningGeomSlice, 1u) * sizeof(GpuVisibleEntry), Zeal::RHI::BufferUsage::Dynamic);
    EnsureBufferCapacity(impostorCmdSsbo, std::max<std::size_t>(stagedImpostorCommands.size(), 1u) * sizeof(DrawArraysIndirectCommand), Zeal::RHI::BufferUsage::Dynamic);
    EnsureBufferCapacity(visibleImpostorSsbo, std::max<std::size_t>(runningImpSlice, 1u) * sizeof(GpuVisibleEntry), Zeal::RHI::BufferUsage::Dynamic);

    instanceSsbo.Update(0, stagedInstances.size() * sizeof(GpuInstanceData), stagedInstances.data());
}

void GpuCuller::DispatchShadowCull(const glm::mat4& lightViewProjection, const CameraView& mainCamera,
    const GpuCullConfig& config, float minShadowRadius)
{
    if (!IsInitialized() || stagedInstances.empty())
        return;

    // Reset command instanceCounts to 0 for this shadow map without re-uploading instance data
    drawCmdSsbo.Update(0, stagedDrawCommands.size() * sizeof(DrawElementsIndirectCommand), stagedDrawCommands.data());
    if (!stagedImpostorCommands.empty())
        impostorCmdSsbo.Update(0, stagedImpostorCommands.size() * sizeof(DrawArraysIndirectCommand), stagedImpostorCommands.data());

    instanceSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 4);
    drawCmdSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 5);
    visibleGeometrySsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 6);
    impostorCmdSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 7);
    visibleImpostorSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 8);
    statsSsbo[statsWriteIdx].BindBase(Zeal::RHI::BufferBindTarget::Storage, 9);

    FrustumPlanes lightFrustum = ExtractFrustumPlanes(lightViewProjection);
    // Do not near-cull shadow casters behind the ortho near plane (tall trees/buildings still cast into the frustum).
    lightFrustum.planes[4] = glm::vec4(0.0f, 0.0f, 0.0f, 1e6f);
    const float halfTan = std::tan(glm::radians(std::clamp(mainCamera.fovDegrees, 1.0f, 175.0f)) * 0.5f);

    cullShader.Bind();
    cullShader.SetUInt("uInstanceCount", static_cast<std::uint32_t>(stagedInstances.size()));
    int planesLoc = glGetUniformLocation(cullShader.Handle(), "uFrustumPlanes");
    if (planesLoc < 0)
        planesLoc = glGetUniformLocation(cullShader.Handle(), "uFrustumPlanes[0]");
    if (planesLoc >= 0)
        glProgramUniform4fv(cullShader.Handle(), planesLoc, 6, glm::value_ptr(lightFrustum.planes[0]));
    cullShader.SetVec3("uCullCameraPos", mainCamera.position);
    cullShader.SetFloat("uCullHalfTanFov", halfTan);
    cullShader.SetFloat("uCullNearPlane", mainCamera.nearPlane);
    cullShader.SetInt("uFrustumEnabled", 1);
    cullShader.SetInt("uHiZEnabled", 0); // Never apply camera Hi-Z occlusion to shadow casters
    cullShader.SetInt("uImpostorsEnabled", config.impostorsEnabled ? 1 : 0);
    cullShader.SetInt("uForceImpostors", config.forceImpostors ? 1 : 0);
    cullShader.SetFloat("uImpostorDistanceScale", config.impostorDistanceScale);
    cullShader.SetFloat("uMinShadowRadius", std::max(0.0f, minShadowRadius));
    cullShader.SetInt("uWriteStats", 0);
    cullShader.SetInt("uHiZPyramid", 0);

    const std::uint32_t groups = static_cast<std::uint32_t>((stagedInstances.size() + 63u) / 64u);
    cullShader.Dispatch(groups, 1u, 1u);
    Zeal::RHI::ComputeShader::MemoryBarrier(true, false, true);
}

void GpuCuller::DispatchCull(const CameraView& cameraView, const GpuCullConfig& config)
{
    if (!IsInitialized())
        return;

    // Handle freeze camera debug mode (lets the user fly around and inspect culled objects live)
    if (config.freezeCullingCamera && !frozenActive)
    {
        frozenActive = true;
        frozenCamera = cameraView;
        frozenPrevView = hasPrevCamera ? prevView : cameraView.view;
        frozenPrevProjection = hasPrevCamera ? prevProjection : cameraView.projection;
    }
    else if (!config.freezeCullingCamera && frozenActive)
    {
        frozenActive = false;
        hiZValid = false;
    }

    const CameraView& activeCam = frozenActive ? frozenCamera : cameraView;
    const glm::mat4 activePrevView = frozenActive ? frozenPrevView : (hasPrevCamera ? prevView : cameraView.view);
    const glm::mat4 activePrevProj = frozenActive ? frozenPrevProjection : (hasPrevCamera ? prevProjection : cameraView.projection);

    // Auto-invalidate prev-frame Hi-Z on fast camera turns, jumps, or projection changes to prevent peripheral pop-in
    if (!frozenActive && hasPrevCamera)
    {
        const float moved = glm::length(cameraView.position - prevCamPos);
        const float fwdDot = glm::dot(cameraView.forward, prevCamForward);
        const bool projChanged = std::fabs(cameraView.projection[0][0] - prevProjection[0][0]) > 1e-4f ||
                                 std::fabs(cameraView.projection[1][1] - prevProjection[1][1]) > 1e-4f;
        if (moved > 2.0f || fwdDot < 0.996f || projChanged)
            hiZValid = false;
    }

    if (!frozenActive)
    {
        prevView = cameraView.view;
        prevProjection = cameraView.projection;
        prevCamPos = cameraView.position;
        prevCamForward = cameraView.forward;
        hasPrevCamera = true;
    }

    if (stagedInstances.empty())
    {
        lastStats = GpuCullStats{};
        return;
    }

    drawCmdSsbo.Update(0, stagedDrawCommands.size() * sizeof(DrawElementsIndirectCommand), stagedDrawCommands.data());
    if (!stagedImpostorCommands.empty())
        impostorCmdSsbo.Update(0, stagedImpostorCommands.size() * sizeof(DrawArraysIndirectCommand), stagedImpostorCommands.data());

    const GpuCullStats zeroStats{};
    statsSsbo[statsWriteIdx].Update(0, sizeof(GpuCullStats), &zeroStats);

    instanceSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 4);
    drawCmdSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 5);
    visibleGeometrySsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 6);
    impostorCmdSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 7);
    visibleImpostorSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 8);
    statsSsbo[statsWriteIdx].BindBase(Zeal::RHI::BufferBindTarget::Storage, 9);

    const FrustumPlanes frustum = ExtractFrustumPlanes(activeCam.viewProjection);
    const float halfTan = std::tan(glm::radians(std::clamp(activeCam.fovDegrees, 1.0f, 175.0f)) * 0.5f);
    const bool useHiZ = config.hiZEnabled && hiZValid && hiZPyramidTex.Valid();

    cullShader.Bind();
    cullShader.SetUInt("uInstanceCount", static_cast<std::uint32_t>(stagedInstances.size()));
    int planesLoc = glGetUniformLocation(cullShader.Handle(), "uFrustumPlanes");
    if (planesLoc < 0)
        planesLoc = glGetUniformLocation(cullShader.Handle(), "uFrustumPlanes[0]");
    if (planesLoc >= 0)
        glProgramUniform4fv(cullShader.Handle(), planesLoc, 6, glm::value_ptr(frustum.planes[0]));
    cullShader.SetMat4("uPrevView", activePrevView);
    cullShader.SetMat4("uPrevProjection", activePrevProj);
    cullShader.SetVec3("uCullCameraPos", activeCam.position);
    cullShader.SetFloat("uCullHalfTanFov", halfTan);
    cullShader.SetFloat("uCullNearPlane", activeCam.nearPlane);
    cullShader.SetVec2("uHiZSize", glm::vec2(static_cast<float>(std::max(hiZWidth, 1)), static_cast<float>(std::max(hiZHeight, 1))));
    cullShader.SetInt("uHiZMaxMip", std::max(hiZMipLevels - 1, 0));
    cullShader.SetInt("uFrustumEnabled", config.frustumEnabled ? 1 : 0);
    cullShader.SetInt("uHiZEnabled", useHiZ ? 1 : 0);
    cullShader.SetInt("uImpostorsEnabled", config.impostorsEnabled ? 1 : 0);
    cullShader.SetInt("uForceImpostors", config.forceImpostors ? 1 : 0);
    cullShader.SetFloat("uImpostorDistanceScale", config.impostorDistanceScale);
    cullShader.SetFloat("uMinShadowRadius", 0.0f);
    cullShader.SetInt("uWriteStats", 1);
    cullShader.SetInt("uHiZPyramid", 0);

    if (useHiZ)
        hiZPyramidTex.BindUnit(0);

    const std::uint32_t groups = static_cast<std::uint32_t>((stagedInstances.size() + 63u) / 64u);
    cullShader.Dispatch(groups, 1u, 1u);
    Zeal::RHI::ComputeShader::MemoryBarrier(true, false, true);

    if (statsFence[statsWriteIdx] != nullptr)
        glDeleteSync(statsFence[statsWriteIdx]);
    statsFence[statsWriteIdx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    statsWriteIdx = 1 - statsWriteIdx;
}

void GpuCuller::BindGeometryBuffers() const
{
    instanceSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 4);
    visibleGeometrySsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 6);
    drawCmdSsbo.BindIndirect();
}

void GpuCuller::BindImpostorBuffers() const
{
    instanceSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 4);
    visibleImpostorSsbo.BindBase(Zeal::RHI::BufferBindTarget::Storage, 8);
    impostorCmdSsbo.BindIndirect();
}
