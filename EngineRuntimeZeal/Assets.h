#pragma once
#include "EngineExport.h"
#include "Model.h"
#include "Mesh.h"
#include "Material.h"
#include "Impostor.h"
#include "TextureCompression.h"

#include <filesystem>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "AssetRegistry.h"

enum class AssetKind { Mesh, Texture, Material, Prefab, Scene, Script, Audio, Clip, AnimatorGraph, ControlRig, Expressions, SoundCue };
struct AssetEntry 
{
    std::string key, label; 
    AssetKind kind;
    std::string guid;
};
enum class NormalsMode { Preserve, Smooth };
ENGINE_API std::vector<Vertex> ReadOBJ(const std::filesystem::path& path,NormalsMode mode=NormalsMode::Preserve,
                          const std::atomic_bool* cancel=nullptr);

// Maps a runtime chunk key (e.g. "runtime:fracture/10/4") to its submesh range inside a shared Mega-VAO atlas.
struct RuntimeSubMeshSlice {
    std::string atlasKey;
    std::vector<std::size_t> subMeshIndices;
    glm::vec3 boundsMin{ -0.5f };
    glm::vec3 boundsMax{ 0.5f };
};

struct PreparedAssetBatch;

class AssetManager {
public:
    ENGINE_API explicit AssetManager(std::filesystem::path root, bool scanImmediately = true);
    ENGINE_API ~AssetManager();
    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;
    ENGINE_API const Model& GetModel(const std::string& key);
    ENGINE_API const MeshAsset* GetMeshAsset(const std::string& key);
    ENGINE_API const GpuMesh* GetGpuMesh(const std::string& key);
    ENGINE_API void RegisterRuntimeMesh(const std::string& key, MeshAsset asset, bool dynamic = false);
    ENGINE_API void UpdateRuntimeMeshVertices(const std::string& key,
                                              const std::vector<MeshVertex>& vertices,
                                              const glm::vec3& boundsMin,
                                              const glm::vec3& boundsMax);
    void RegisterFractureMesh(const std::string& key, const MeshAsset& mesh, const std::vector<glm::vec3>& points);
    ENGINE_API void RegisterRuntimeChunkSlice(const std::string& chunkKey,
                                              RuntimeSubMeshSlice slice,
                                              const std::vector<glm::vec3>& hullPoints);
    ENGINE_API const RuntimeSubMeshSlice* ResolveRuntimeChunkSlice(const std::string& key) const;
    const std::vector<glm::vec3>* FractureHull(const std::string& key) const;
    ENGINE_API void UnregisterRuntimeMesh(const std::string& key);
    ENGINE_API const SkinnedModelAsset* GetSkinnedAsset(const std::string& key);
    ENGINE_API const Model* GetSkinnedModel(const std::string& key);
    ENGINE_API const MaterialAsset* GetMaterial(const std::string& key);
    ENGINE_API void ReloadMaterial(const std::string& key);
    ENGINE_API const ImpostorAsset* GetImpostor(const std::string& meshKey);
    ENGINE_API void ReloadImpostor(const std::string& meshKey);
    ENGINE_API bool DeleteImpostor(const std::string& meshKey);
    ENGINE_API GLuint GetTexture(const std::string& key,bool sRGB=true);
    ENGINE_API void ReloadTexture(const std::string& key);
    ENGINE_API bool IsTextureBC5(const std::string& key);
    ENGINE_API std::optional<Ktx2HeaderInfo> GetTextureInfo(const std::string& key);
    // Decode on a worker; PumpLoading uploads at most one resource on the GL thread
    ENGINE_API void Preload(const std::vector<std::string>& meshes,const std::vector<std::string>& textures,bool sRGB);
    ENGINE_API void PumpLoading();
    ENGINE_API void CancelLoading();
    ENGINE_API bool IsLoading() const;
    ENGINE_API float LoadingProgress() const;
    ENGINE_API std::string LoadingAsset() const;

    // Parallel background CPU decode + main-thread time-sliced GPU upload pipeline.
    ENGINE_API std::shared_ptr<PreparedAssetBatch> CreatePreparedBatch(
        const std::vector<std::string>& meshKeys,
        const std::vector<std::string>& skinnedMeshKeys,
        const std::vector<std::string>& materialKeys,
        const std::vector<std::pair<std::string, bool>>& textureKeys) const;
    ENGINE_API static void DecodePreparedBatch(
        PreparedAssetBatch& batch,
        std::atomic<std::size_t>* completedCounter = nullptr,
        std::atomic<std::size_t>* totalCounter = nullptr,
        const std::atomic<bool>* cancel = nullptr);
    // Commits decoded CPU assets and time-sliced GPU uploads on the main thread.
    // Returns true when the entire batch has been committed.
    ENGINE_API bool CommitPreparedBatchSlice(
        PreparedAssetBatch& batch,
        double maxBudgetMs,
        std::size_t* outCommitted = nullptr,
        std::size_t* outTotal = nullptr);
    ENGINE_API static std::size_t PreparedBatchTotalItems(const PreparedAssetBatch& batch) noexcept;
    ENGINE_API NormalsMode GetNormalsMode(const std::string& mesh);
    ENGINE_API void SetNormalsMode(const std::string& mesh,NormalsMode mode);
    ENGINE_API std::string MatchingTexture(const std::string& mesh) const;
    ENGINE_API void Scan();
    ENGINE_API std::filesystem::path Path(const std::string& key) const;
    const std::filesystem::path& Root() const { return root; }
    const std::vector<AssetEntry>& Entries() const { return entries; }
    std::vector<std::string> messages;

    ENGINE_API std::string ResolveKey(const std::string& keyOrGuid) const;
    ENGINE_API std::string GuidFor(const std::string& key) const;

    

private:
    struct Loader;
    std::unique_ptr<Loader> loader;
    std::filesystem::path root;
    std::vector<AssetEntry> entries;
    std::unordered_map<std::string,std::unique_ptr<Model>> meshes;
    std::unordered_map<std::string, std::unique_ptr<MeshAsset>> meshAssets;
    std::unordered_set<std::string> dynamicRuntimeMeshes;
    std::unordered_map<std::string, std::vector<glm::vec3>> fractureHulls;
    std::unordered_map<std::string, RuntimeSubMeshSlice> runtimeChunkSlices;
    std::unordered_map<std::string, std::unique_ptr<GpuMesh>> gpuMeshes;
    std::unordered_map<std::string,std::unique_ptr<SkinnedModelAsset>> skinnedAssets;
    std::unordered_map<std::string,std::unique_ptr<Model>> skinnedModels;
    std::unordered_map<std::string, std::unique_ptr<MaterialAsset>> materials;
    std::unordered_map<std::string, std::optional<ImpostorAsset>> impostors;
    std::unordered_map<std::string,GLuint> textures;
    std::unordered_map<std::string, Ktx2HeaderInfo> textureInfo;
    std::unordered_map<std::string,NormalsMode> normalsModes;
    std::unordered_set<std::string> failedMeshes, failedGpuMeshes, failedSkinned, failedTextures, failedMaterials;

    AssetRegistry registry;
};
