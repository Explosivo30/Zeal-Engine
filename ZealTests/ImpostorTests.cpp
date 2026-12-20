#include "../EngineRuntimeZeal/Impostor.h"
#include "../EngineRuntimeZeal/Assets.h"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("Impostor test failed: ") + message);
    }
}

void TestOctahedralMappingAndBlending() {
    for (int gridSize : { 8, 12 }) {
        // Hemisphere mode: every grid cell maps to y >= 0 and round-trips cleanly
        for (int iy = 0; iy < gridSize; ++iy) {
            for (int ix = 0; ix < gridSize; ++ix) {
                const glm::vec3 dir = OctahedronGridToDir(ix, iy, gridSize, true);
                Require(std::fabs(glm::length(dir) - 1.0f) < 1e-4f, "hemi grid dir unit length");
                Require(dir.y >= -1e-5f, "hemi grid dir stays on upper hemisphere");

                const glm::vec2 uv = DirToOctahedronUv(dir, true);
                const glm::vec2 expected(
                    static_cast<float>(ix) / static_cast<float>(gridSize - 1),
                    static_cast<float>(iy) / static_cast<float>(gridSize - 1));
                Require(glm::length(uv - expected) < 1e-3f, "hemi grid uv roundtrip");
            }
        }

        // Full-sphere mode: verify arbitrary 360 directions including lower hemisphere
        const float pi = 3.14159265359f;
        for (int p = -4; p <= 4; ++p) {
            const float pitch = (static_cast<float>(p) / 5.0f) * (pi * 0.48f);
            for (int y = 0; y < 12; ++y) {
                const float yaw = (static_cast<float>(y) / 12.0f) * (pi * 2.0f);
                const glm::vec3 d(
                    std::cos(pitch) * std::cos(yaw),
                    std::sin(pitch),
                    std::cos(pitch) * std::sin(yaw));

                const glm::vec2 uvFull = DirToOctahedronUv(d, false);
                const glm::vec3 roundFull = OctahedronUvToDir(uvFull, false);
                Require(glm::dot(d, roundFull) > 0.9999f, "full-sphere octahedron roundtrip");

                const OctahedronBlend blendFull = EvaluateOctahedronBlend(d, gridSize, false);
                const float wSum = blendFull.weights.x + blendFull.weights.y + blendFull.weights.z;
                Require(std::fabs(wSum - 1.0f) < 1e-4f, "full-sphere barycentric weights sum to 1");
                Require(blendFull.weights.x >= -1e-5f && blendFull.weights.y >= -1e-5f && blendFull.weights.z >= -1e-5f,
                    "full-sphere barycentric weights non-negative");

                const glm::vec3 d0 = OctahedronGridToDir(blendFull.cell0.x, blendFull.cell0.y, gridSize, false);
                const glm::vec3 d1 = OctahedronGridToDir(blendFull.cell1.x, blendFull.cell1.y, gridSize, false);
                const glm::vec3 d2 = OctahedronGridToDir(blendFull.cell2.x, blendFull.cell2.y, gridSize, false);
                const glm::vec3 approx = glm::normalize(d0 * blendFull.weights.x + d1 * blendFull.weights.y + d2 * blendFull.weights.z);
                Require(glm::dot(d, approx) > 0.93f, "full-sphere blended direction matches query");

                if (d.y >= 0.0f) {
                    const glm::vec2 uvHemi = DirToOctahedronUv(d, true);
                    const glm::vec3 roundHemi = OctahedronUvToDir(uvHemi, true);
                    Require(glm::dot(d, roundHemi) > 0.9999f, "hemi octahedron roundtrip");

                    const OctahedronBlend blendHemi = EvaluateOctahedronBlend(d, gridSize, true);
                    const float hwSum = blendHemi.weights.x + blendHemi.weights.y + blendHemi.weights.z;
                    Require(std::fabs(hwSum - 1.0f) < 1e-4f, "hemi barycentric weights sum to 1");
                }
            }
        }
    }

    // Verify pole & horizon orthonormal bases
    const glm::vec3 testDirs[] = {
        { 0.0f, 1.0f, 0.0f },
        { 0.0f, -1.0f, 0.0f },
        { 1.0f, 0.0f, 0.0f },
        glm::normalize(glm::vec3(0.4f, 0.7f, -0.5f))
    };
    for (const glm::vec3& dir : testDirs) {
        glm::vec3 right(0.0f);
        glm::vec3 up(0.0f);
        ComputeImpostorOrthoBasis(dir, right, up);
        Require(std::fabs(glm::length(right) - 1.0f) < 1e-4f, "basis right unit length");
        Require(std::fabs(glm::length(up) - 1.0f) < 1e-4f, "basis up unit length");
        Require(std::fabs(glm::dot(right, up)) < 1e-4f, "basis right perpendicular to up");
        Require(std::fabs(glm::dot(right, dir)) < 1e-4f, "basis right perpendicular to dir");
        Require(std::fabs(glm::dot(up, dir)) < 1e-4f, "basis up perpendicular to dir");
    }
}

void TestPerCellDilationAndTgaRoundtrip(const std::filesystem::path& folder) {
    // 8x8 image partitioned into a 2x2 grid of 4x4 cells
    const int w = 8;
    const int h = 8;
    std::vector<std::uint8_t> albedo(static_cast<std::size_t>(w * h * 4), 0);
    std::vector<std::uint8_t> normalDepth(static_cast<std::size_t>(w * h * 4), 0);

    // Place a single opaque pixel at (x=3, y=1) on the right inner border of cell (0,0)
    const std::size_t seedIdx = (static_cast<std::size_t>(1) * w + 3) * 4;
    albedo[seedIdx + 0] = 220;
    albedo[seedIdx + 1] = 80;
    albedo[seedIdx + 2] = 40;
    albedo[seedIdx + 3] = 255;

    normalDepth[seedIdx + 0] = 128;
    normalDepth[seedIdx + 1] = 255;
    normalDepth[seedIdx + 2] = 128;
    normalDepth[seedIdx + 3] = 100;

    DilateRgbaImageWithMask(normalDepth, albedo, w, h, 2, 2);
    DilateRgbaImage(albedo, w, h, 2, 2);

    // Neighbor inside the same cell (x=2, y=1) receives RGB dilation while keeping alpha = 0
    const std::size_t insideIdx = (static_cast<std::size_t>(1) * w + 2) * 4;
    Require(albedo[insideIdx + 0] == 220 && albedo[insideIdx + 1] == 80 && albedo[insideIdx + 2] == 40,
        "albedo dilated inside same cell");
    Require(albedo[insideIdx + 3] == 0, "albedo dilation preserves transparent alpha");
    Require(normalDepth[insideIdx + 1] == 255 && normalDepth[insideIdx + 3] == 100,
        "masked normal+depth dilation copies all 4 channels inside same cell");

    // Neighbor across the cell border (x=4, y=1 in cell (1,0)) must remain untouched
    const std::size_t outsideIdx = (static_cast<std::size_t>(1) * w + 4) * 4;
    Require(albedo[outsideIdx + 0] == 0 && albedo[outsideIdx + 3] == 0,
        "dilation does not bleed across octahedral grid cells");
    Require(normalDepth[outsideIdx + 1] == 0 && normalDepth[outsideIdx + 3] == 0,
        "masked normal+depth dilation does not bleed across cells");

    // Verify lossless top-left TGA write + stbi_load readback
    const std::filesystem::path tgaPath = folder / "atlas_check.tga";
    Require(WriteRgbaTga(tgaPath, w, h, albedo), "WriteRgbaTga succeeds");

    int readW = 0, readH = 0;
    std::vector<std::uint8_t> decoded;
    Require(ReadRgbaTga(tgaPath, readW, readH, decoded) && readW == w && readH == h && decoded == albedo,
        "TGA pixel roundtrip exact match via stbi_load");
}

void TestMetadataAndAssetManagerIntegration(const std::filesystem::path& folder) {
    const std::filesystem::path projRoot = folder / "impostor_project";
    std::filesystem::create_directories(projRoot / "Assets/Models");
    std::filesystem::create_directories(projRoot / "Assets/Impostors");

    ImpostorAsset src;
    src.sourceMeshKey = "builtin:cube";
    src.gridSize = 12;
    src.atlasSize = 2048;
    src.hemiOctahedron = false;
    src.boundsCenter = glm::vec3(0.0f, 0.5f, -0.25f);
    src.boundsRadius = 1.25f;
    src.roughness = 0.42f;
    src.metallic = 0.15f;
    src.screenSizeThreshold = 0.11f;
    src.albedoAtlasKey = "Assets/Impostors/builtin_cube_albedo.tga";
    src.normalDepthAtlasKey = "Assets/Impostors/builtin_cube_normaldepth.tga";

    const std::vector<std::uint8_t> pixel = { 255, 128, 64, 255 };
    Require(WriteRgbaTga(projRoot / src.albedoAtlasKey, 1, 1, pixel), "write dummy albedo atlas");
    Require(WriteRgbaTga(projRoot / src.normalDepthAtlasKey, 1, 1, pixel), "write dummy normaldepth atlas");

    const std::filesystem::path metaPath = ImpostorMetadataPathForMesh(projRoot, src.sourceMeshKey);
    Require(SaveImpostorAsset(src, metaPath), "SaveImpostorAsset succeeds");

    const std::optional<ImpostorAsset> loaded = LoadImpostorAsset(metaPath);
    Require(loaded.has_value(), "LoadImpostorAsset restores metadata");
    Require(loaded->gridSize == 12 && loaded->atlasSize == 2048 && !loaded->hemiOctahedron, "grid/atlas/hemi preserved");
    Require(std::fabs(loaded->boundsRadius - 1.25f) < 1e-4f && std::fabs(loaded->roughness - 0.42f) < 1e-4f,
        "bounds and scalar PBR properties preserved");
    Require(loaded->albedoAtlasKey == src.albedoAtlasKey && loaded->normalDepthAtlasKey == src.normalDepthAtlasKey,
        "atlas keys preserved");

    AssetManager assets(projRoot);
    // Generated impostor atlases must not clutter user-facing AssetEntries
    for (const AssetEntry& e : assets.Entries()) {
        Require(e.key.rfind("Assets/Impostors/", 0) != 0, "Assets/Impostors excluded from user entries");
    }

    const ImpostorAsset* cached = assets.GetImpostor("builtin:cube");
    Require(cached != nullptr && cached->gridSize == 12 && cached->atlasSize == 2048,
        "AssetManager::GetImpostor loads cached .zealimp");

    Require(assets.DeleteImpostor("builtin:cube"), "AssetManager::DeleteImpostor removes baked files");
    Require(assets.GetImpostor("builtin:cube") == nullptr, "GetImpostor returns null after delete");
    Require(!std::filesystem::exists(metaPath) && !std::filesystem::exists(projRoot / src.albedoAtlasKey),
        "DeleteImpostor cleaned up disk artifacts");
}

} // namespace

void RunImpostorTests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestOctahedralMappingAndBlending();
    TestPerCellDilationAndTgaRoundtrip(tempRoot);
    TestMetadataAndAssetManagerIntegration(tempRoot);
}
