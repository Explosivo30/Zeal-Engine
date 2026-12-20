#include "../EngineRuntimeZeal/ClusteredLighting.h"
#include "../EngineRuntimeZeal/TextureCompression.h"
#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <gtc/matrix_transform.hpp>

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("RenderV2 test failed: ") + message);
    }
}

void TestClusteredForwardMath() {
    Require(sizeof(ClusterAabb) == 32, "ClusterAabb std430 size");
    Require(sizeof(ClusterLightGridEntry) == 8, "ClusterLightGridEntry std430 size");
    Require(kClusterCount == 16u * 9u * 24u, "cluster count 16x9x24");

    const float zNear = 0.05f;
    const float zFar = 1000.0f;
    Require(ComputeClusterSlice(zNear, zNear, zFar) == 0u, "near plane maps to slice 0");
    Require(ComputeClusterSlice(zFar, zNear, zFar) == kClusterGridZ - 1u, "far plane maps to last slice");

    std::uint32_t prevSlice = 0u;
    for (int i = 1; i <= 50; ++i) {
        const float d = zNear * std::pow(zFar / zNear, static_cast<float>(i) / 50.0f);
        const std::uint32_t s = ComputeClusterSlice(d, zNear, zFar);
        Require(s >= prevSlice && s < kClusterGridZ, "logarithmic cluster slices monotonic");
        prevSlice = s;
    }

    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, zNear, zFar);
    const glm::mat4 invProj = glm::inverse(proj);
    const ClusterAabb midBox = ComputeClusterAabb(8u, 4u, 10u, invProj, zNear, zFar);
    Require(midBox.minPoint.z < midBox.maxPoint.z && midBox.maxPoint.z < 0.0f, "view-space cluster Z negative");
    const glm::vec3 boxCenter = (glm::vec3(midBox.minPoint) + glm::vec3(midBox.maxPoint)) * 0.5f;
    Require(SphereIntersectsClusterAabb(boxCenter, 0.2f, midBox), "light at cluster center intersects");
    Require(!SphereIntersectsClusterAabb(glm::vec3(500.0f, 500.0f, -1.0f), 1.0f, midBox), "far away light rejected");
}

void TestBCnAndKtx2Pipeline(const std::filesystem::path& folder) {
    const int w = 16;
    const int h = 16;

    // 16x16 colorful RGBA gradient with an alpha cutout block
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w * h * 4), 255);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
            rgba[i + 0] = static_cast<std::uint8_t>((x * 255) / (w - 1));
            rgba[i + 1] = static_cast<std::uint8_t>((y * 255) / (h - 1));
            rgba[i + 2] = static_cast<std::uint8_t>(180 - (x * 8));
            rgba[i + 3] = (x < 4 && y < 4) ? 0 : 255;
        }
    }

    // BC7 Mode 6 -> KTX2 save/load/decode
    const Ktx2Texture bc7 = CompressRgbaToKtx2(rgba.data(), w, h, CompressedFormat::BC7, true, true);
    Require(bc7.mips.size() == 5, "16x16 KTX2 generates 5 mip levels");
    Require(bc7.mips[0].data.size() == 256, "BC7 mip 0 is 4x smaller than 1024B RGBA8");

    const std::filesystem::path projRoot = folder / "ktx_proj";
    std::filesystem::create_directories(projRoot / "Assets/Textures");
    const std::filesystem::path bc7Path = projRoot / "Assets/Textures/albedo_bc7.ktx2";
    Require(SaveKtx2(bc7, bc7Path), "SaveKtx2 BC7 succeeds");

    const std::optional<Ktx2HeaderInfo> probedBc7 = ProbeKtx2Header(bc7Path);
    Require(probedBc7.has_value() && probedBc7->format == CompressedFormat::BC7 && probedBc7->sRGB &&
        probedBc7->width == w && probedBc7->height == h && probedBc7->mipCount == 5,
        "ProbeKtx2Header reads BC7 metadata");

    const std::optional<Ktx2Texture> loadedBc7 = LoadKtx2(bc7Path);
    Require(loadedBc7.has_value() && loadedBc7->mips.size() == 5 && loadedBc7->mips[0].data == bc7.mips[0].data,
        "LoadKtx2 BC7 roundtrip exact");

    const std::vector<std::uint8_t> decodedBc7 = DecodeBCnToRgba(loadedBc7->mips[0].data.data(), w, h, CompressedFormat::BC7);
    double bc7ErrSum = 0.0;
    for (std::size_t i = 0; i < rgba.size(); ++i)
        bc7ErrSum += std::abs(static_cast<int>(decodedBc7[i]) - static_cast<int>(rgba[i]));
    Require((bc7ErrSum / static_cast<double>(rgba.size())) < 5.0, "BC7 Mode 6 decoded fidelity high");
    Require(decodedBc7[3] < 8 && decodedBc7[(15 * w + 15) * 4 + 3] > 245, "BC7 preserves alpha channel");

    // BC5 RG Normal Map -> KTX2 save/load/decode + Z reconstruction
    std::vector<std::uint8_t> normalImg(static_cast<std::size_t>(w * h * 4), 255);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float nx = (static_cast<float>(x) / (w - 1) - 0.5f) * 1.2f;
            const float ny = (static_cast<float>(y) / (h - 1) - 0.5f) * 1.2f;
            const glm::vec3 n = glm::normalize(glm::vec3(nx, ny, 1.0f));
            const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
            normalImg[i + 0] = static_cast<std::uint8_t>(std::clamp((n.x * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            normalImg[i + 1] = static_cast<std::uint8_t>(std::clamp((n.y * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            normalImg[i + 2] = static_cast<std::uint8_t>(std::clamp((n.z * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            normalImg[i + 3] = 255;
        }
    }
    const Ktx2Texture bc5 = CompressRgbaToKtx2(normalImg.data(), w, h, CompressedFormat::BC5, false, true);
    const std::filesystem::path bc5Path = projRoot / "Assets/Textures/normal_bc5.ktx2";
    Require(SaveKtx2(bc5, bc5Path), "SaveKtx2 BC5 succeeds");
    const std::optional<Ktx2Texture> loadedBc5 = LoadKtx2(bc5Path);
    Require(loadedBc5.has_value() && loadedBc5->format == CompressedFormat::BC5 && !loadedBc5->sRGB,
        "LoadKtx2 BC5 metadata exact");

    const std::vector<std::uint8_t> decodedBc5 = DecodeBCnToRgba(loadedBc5->mips[0].data.data(), w, h, CompressedFormat::BC5);
    for (int i = 0; i < w * h; ++i) {
        const glm::vec3 orig = glm::normalize(glm::vec3(
            normalImg[i * 4 + 0] / 255.0f * 2.0f - 1.0f,
            normalImg[i * 4 + 1] / 255.0f * 2.0f - 1.0f,
            normalImg[i * 4 + 2] / 255.0f * 2.0f - 1.0f));
        const glm::vec3 dec = glm::normalize(glm::vec3(
            decodedBc5[i * 4 + 0] / 255.0f * 2.0f - 1.0f,
            decodedBc5[i * 4 + 1] / 255.0f * 2.0f - 1.0f,
            decodedBc5[i * 4 + 2] / 255.0f * 2.0f - 1.0f));
        Require(glm::dot(orig, dec) > 0.99f, "BC5 reconstructed tangent normal accurate");
    }

    // BC1 DXT1 -> KTX2 save/load/decode (8x smaller than RGBA8)
    const Ktx2Texture bc1 = CompressRgbaToKtx2(rgba.data(), w, h, CompressedFormat::BC1, true, true);
    Require(bc1.mips[0].data.size() == 128, "BC1 mip 0 is 8x smaller than 1024B RGBA8");
    const std::filesystem::path bc1Path = projRoot / "Assets/Textures/albedo_bc1.ktx2";
    Require(SaveKtx2(bc1, bc1Path), "SaveKtx2 BC1 succeeds");
    const std::optional<Ktx2Texture> loadedBc1 = LoadKtx2(bc1Path);
    Require(loadedBc1.has_value() && loadedBc1->format == CompressedFormat::BC1, "LoadKtx2 BC1 succeeds");
    const std::vector<std::uint8_t> decodedBc1 = DecodeBCnToRgba(loadedBc1->mips[0].data.data(), w, h, CompressedFormat::BC1);
    Require(decodedBc1[3] == 0 && decodedBc1[(15 * w + 15) * 4 + 3] == 255, "BC1 preserves 1-bit punch-through alpha");

    // AssetManager discovers .ktx2 and detects BC5 automatically
    AssetManager assets(projRoot);
    bool foundBc7Entry = false;
    for (const AssetEntry& e : assets.Entries()) {
        if (e.key == "Assets/Textures/albedo_bc7.ktx2" && e.kind == AssetKind::Texture)
            foundBc7Entry = true;
    }
    Require(foundBc7Entry, "AssetManager scans .ktx2 as AssetKind::Texture");
    Require(assets.IsTextureBC5("Assets/Textures/normal_bc5.ktx2"), "AssetManager::IsTextureBC5 true for BC5");
    Require(!assets.IsTextureBC5("Assets/Textures/albedo_bc7.ktx2"), "AssetManager::IsTextureBC5 false for BC7");
}

void TestAtmosphericFogSerialization(const std::filesystem::path& folder) {
    Scene src;
    src.lighting.fog.enabled = true;
    src.lighting.fog.color = { 0.72f, 0.54f, 0.46f };
    src.lighting.fog.sunScatterColor = { 1.0f, 0.75f, 0.40f };
    src.lighting.fog.density = 0.028f;
    src.lighting.fog.startDistance = 15.5f;
    src.lighting.fog.heightFalloff = 0.14f;
    src.lighting.fog.baseHeight = 3.25f;
    src.lighting.fog.maxOpacity = 0.87f;
    src.lighting.fog.sunScatterIntensity = 0.92f;
    src.lighting.fog.skyFogBlend = 0.78f;

    const std::filesystem::path sceneFile = folder / "fog_roundtrip.zealscene";
    src.Save(sceneFile);
    const Scene loaded = Scene::Load(sceneFile);
    Require(loaded.lighting.fog.enabled, "fog.enabled preserved");
    Require(glm::length(loaded.lighting.fog.color - src.lighting.fog.color) < 1e-4f, "fog.color preserved");
    Require(glm::length(loaded.lighting.fog.sunScatterColor - src.lighting.fog.sunScatterColor) < 1e-4f, "fog.sunScatterColor preserved");
    Require(std::fabs(loaded.lighting.fog.density - 0.028f) < 1e-5f, "fog.density preserved");
    Require(std::fabs(loaded.lighting.fog.startDistance - 15.5f) < 1e-4f, "fog.startDistance preserved");
    Require(std::fabs(loaded.lighting.fog.heightFalloff - 0.14f) < 1e-5f, "fog.heightFalloff preserved");
    Require(std::fabs(loaded.lighting.fog.baseHeight - 3.25f) < 1e-4f, "fog.baseHeight preserved");
    Require(std::fabs(loaded.lighting.fog.maxOpacity - 0.87f) < 1e-4f, "fog.maxOpacity preserved");
    Require(std::fabs(loaded.lighting.fog.sunScatterIntensity - 0.92f) < 1e-4f, "fog.sunScatterIntensity preserved");
    Require(std::fabs(loaded.lighting.fog.skyFogBlend - 0.78f) < 1e-4f, "fog.skyFogBlend preserved");
}

} // namespace

void RunRenderV2Tests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestClusteredForwardMath();
    TestBCnAndKtx2Pipeline(tempRoot);
    TestAtmosphericFogSerialization(tempRoot);
}
