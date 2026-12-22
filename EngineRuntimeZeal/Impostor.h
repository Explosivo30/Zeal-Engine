#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"

#include <glm.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct ImpostorBakeSettings
{
    int gridSize = ZealConstants::ImpostorBakeSettings::DefaultGridSize;
    int atlasSize = ZealConstants::ImpostorBakeSettings::DefaultAtlasSize;
    bool hemiOctahedron = true;
    bool compressKtx2 = false;
    int dilationPixels = ZealConstants::ImpostorBakeSettings::DefaultDilationPixels;
    float screenSizeThreshold = ZealConstants::ImpostorBakeSettings::DefaultScreenSizeThreshold;
};

struct ImpostorAsset
{
    std::string sourceMeshKey;
    int gridSize = ZealConstants::ImpostorAsset::DefaultGridSize;
    int atlasSize = ZealConstants::ImpostorAsset::DefaultAtlasSize;
    bool hemiOctahedron = true;
    glm::vec3 boundsCenter{ 0.0f };
    float boundsRadius = ZealConstants::ImpostorAsset::DefaultBoundsRadius;
    float roughness = ZealConstants::ImpostorAsset::DefaultRoughness;
    float metallic = 0.0f;
    float screenSizeThreshold = ZealConstants::ImpostorAsset::DefaultScreenSizeThreshold;
    std::string albedoAtlasKey;
    std::string normalDepthAtlasKey;
};

// Three enclosing octahedral grid cells and barycentric weights summing to 1
struct OctahedronBlend
{
    glm::ivec2 cell0{ 0, 0 };
    glm::ivec2 cell1{ 0, 0 };
    glm::ivec2 cell2{ 0, 0 };
    glm::vec3 weights{ 1.0f, 0.0f, 0.0f };
};

ENGINE_API glm::vec3 OctahedronUvToDir(const glm::vec2& uv, bool hemiOctahedron);
ENGINE_API glm::vec3 OctahedronGridToDir(int ix, int iy, int gridSize, bool hemiOctahedron);
ENGINE_API glm::vec2 DirToOctahedronUv(const glm::vec3& dir, bool hemiOctahedron);
ENGINE_API OctahedronBlend EvaluateOctahedronBlend(const glm::vec3& dir, int gridSize, bool hemiOctahedron);

// Deterministic orthonormal basis matching glm::lookAt and ImpostorCommon.glsl
ENGINE_API void ComputeImpostorOrthoBasis(const glm::vec3& dir, glm::vec3& outRight, glm::vec3& outUp);

// Canonical relative key and disk path for a mesh's .zealimp metadata
ENGINE_API std::string ImpostorStemForMesh(const std::string& meshKey);
ENGINE_API std::string ImpostorRelativePathForMesh(const std::string& meshKey);
ENGINE_API std::filesystem::path ImpostorMetadataPathForMesh(const std::filesystem::path& projectRoot, const std::string& meshKey);

ENGINE_API bool SaveImpostorAsset(const ImpostorAsset& asset, const std::filesystem::path& path);
ENGINE_API std::optional<ImpostorAsset> LoadImpostorAsset(const std::filesystem::path& path);

// Alpha-aware edge dilation to prevent dark halos when mipmapping atlases
ENGINE_API void DilateRgbaImage(std::vector<std::uint8_t>& rgba, int width, int height, int iterations, int gridSize = 1);
ENGINE_API void DilateRgbaImageWithMask(std::vector<std::uint8_t>& targetRgba,
    const std::vector<std::uint8_t>& alphaSourceRgba,
    int width,
    int height,
    int iterations,
    int gridSize = 1);

// Writes and reads lossless top-left 32-bit RGBA TGA files
ENGINE_API bool WriteRgbaTga(const std::filesystem::path& path,
    int width,
    int height,
    const std::vector<std::uint8_t>& rgbaTopToBottom);
ENGINE_API bool ReadRgbaTga(const std::filesystem::path& path,
    int& outWidth,
    int& outHeight,
    std::vector<std::uint8_t>& outRgbaTopToBottom);
