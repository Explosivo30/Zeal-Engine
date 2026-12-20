#pragma once

#include "EngineExport.h"
#include "Impostor.h"
#include "Material.h"
#include "Mesh.h"
#include "RHI.h"

#include <filesystem>
#include <string>
#include <vector>

class AssetManager;

// Offscreen OpenGL 4.6 MRT baker that renders octahedral views into Albedo and Normal+Depth atlases
class ImpostorBaker
{
public:
    ImpostorBaker() = default;
    ENGINE_API ~ImpostorBaker();
    ImpostorBaker(const ImpostorBaker&) = delete;
    ImpostorBaker& operator=(const ImpostorBaker&) = delete;

    ENGINE_API bool Initialize(const std::filesystem::path& shadersRoot);
    ENGINE_API void Shutdown();
    bool IsInitialized() const { return bakeShader.Valid(); }

    ENGINE_API bool Bake(const GpuMesh& gpuMesh,
        const MaterialAsset& defaultMaterial,
        AssetManager& assets,
        const std::string& meshKey,
        const ImpostorBakeSettings& settings,
        ImpostorAsset& outAsset,
        const std::vector<MaterialAsset>* slotMaterials = nullptr);

private:
    Zeal::RHI::ShaderProgram bakeShader;
    Zeal::RHI::Framebuffer bakeFbo;
    Zeal::RHI::Texture2D albedoTex;
    Zeal::RHI::Texture2D normalDepthTex;
    Zeal::RHI::Texture2D depthTex;
    int allocatedSize = 0;

    bool EnsureTargets(int atlasSize);
};
