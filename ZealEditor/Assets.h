#pragma once
#include "Model.h"
#include <filesystem>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum class AssetKind { Mesh, Texture, Prefab, Scene, Script };
struct AssetEntry { std::string key, label; AssetKind kind; };
enum class NormalsMode { Preserve, Smooth };
std::vector<Vertex> ReadOBJ(const std::filesystem::path& path,NormalsMode mode=NormalsMode::Preserve,
                          const std::atomic_bool* cancel=nullptr);

class AssetManager {
public:
    explicit AssetManager(std::filesystem::path root);
    ~AssetManager();
    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;
    const Model& GetModel(const std::string& key);
    GLuint GetTexture(const std::string& key,bool sRGB=true);
    // Decode on a worker; PumpLoading uploads at most one resource on the GL thread.
    void Preload(const std::vector<std::string>& meshes,const std::vector<std::string>& textures,bool sRGB);
    void PumpLoading();
    void CancelLoading();
    bool IsLoading() const;
    float LoadingProgress() const;
    std::string LoadingAsset() const;
    NormalsMode GetNormalsMode(const std::string& mesh);
    void SetNormalsMode(const std::string& mesh,NormalsMode mode);
    std::string MatchingTexture(const std::string& mesh) const;
    void Scan();
    std::filesystem::path Path(const std::string& key) const;
    const std::filesystem::path& Root() const { return root; }
    const std::vector<AssetEntry>& Entries() const { return entries; }
    std::vector<std::string> messages;
private:
    struct Loader;
    std::unique_ptr<Loader> loader;
    std::filesystem::path root;
    std::vector<AssetEntry> entries;
    std::unordered_map<std::string,std::unique_ptr<Model>> meshes;
    std::unordered_map<std::string,GLuint> textures;
    std::unordered_map<std::string,NormalsMode> normalsModes;
    std::unordered_set<std::string> failedMeshes, failedTextures;
};
