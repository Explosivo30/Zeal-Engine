#include "../EngineRuntimeZeal/ClusteredLighting.h"
#include "../EngineRuntimeZeal/CameraView.h"
#include "../EngineRuntimeZeal/Platform.h"
#include "../EngineRuntimeZeal/RHI.h"
#include "../EngineRuntimeZeal/TextureCompression.h"
#include "../EngineRuntimeZeal/Animation.h"
#include "../EngineRuntimeZeal/Material.h"
#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <GL/glew.h>
#include <gtc/matrix_transform.hpp>
#include <gtc/type_ptr.hpp>

#ifdef _WIN32
#include <Windows.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <random>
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

std::string EncodeBase64(const std::vector<std::uint8_t>& data) {
    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const std::uint32_t b0 = data[i];
        const std::uint32_t b1 = (i + 1 < data.size()) ? data[i + 1] : 0u;
        const std::uint32_t b2 = (i + 2 < data.size()) ? data[i + 2] : 0u;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kTable[(triple >> 18) & 0x3F]);
        out.push_back(kTable[(triple >> 12) & 0x3F]);
        out.push_back((i + 1 < data.size()) ? kTable[(triple >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < data.size()) ? kTable[triple & 0x3F] : '=');
    }
    return out;
}

void TestMultiMaterialSkinnedGltfAndZealmat(const std::filesystem::path& tempRoot) {
    // Build a minimal 2-primitive / 2-material glTF with embedded buffer + 1x1 white PNG data URI.
    struct V3 { float x, y, z; };
    struct V2 { float u, v; };
    const V3 positions[6] = {
        { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, { 0.5f, 2.0f, 0.0f }
    };
    const V3 normals[6] = {
        { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }
    };
    const V2 uvs[6] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.5f, 1.0f }
    };
    const std::uint16_t indices[6] = { 0, 1, 2, 0, 1, 2 };

    std::vector<std::uint8_t> bin;
    auto appendRaw = [&](const void* src, std::size_t bytes) -> std::size_t {
        while (bin.size() % 4 != 0) bin.push_back(0);
        const std::size_t offset = bin.size();
        const auto* ptr = static_cast<const std::uint8_t*>(src);
        bin.insert(bin.end(), ptr, ptr + bytes);
        return offset;
    };
    const std::size_t posOff0 = appendRaw(positions, 3 * sizeof(V3));
    const std::size_t posOff1 = appendRaw(positions + 3, 3 * sizeof(V3));
    const std::size_t nrmOff = appendRaw(normals, 3 * sizeof(V3));
    const std::size_t uvOff = appendRaw(uvs, 3 * sizeof(V2));
    const std::size_t idxOff = appendRaw(indices, 3 * sizeof(std::uint16_t));

    // Valid 1x1 white PNG
    const std::string pngDataUri =
        "data:image/png;base64,"
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+X2S0AAAAASUVORK5CYII=";
    const std::string binDataUri = "data:application/octet-stream;base64," + EncodeBase64(bin);

    const std::filesystem::path gltfPath = tempRoot / "multi_char.gltf";
    {
        std::ofstream out(gltfPath, std::ios::binary | std::ios::trunc);
        out << "{\n"
            << "  \"asset\": { \"version\": \"2.0\" },\n"
            << "  \"buffers\": [{ \"uri\": \"" << binDataUri << "\", \"byteLength\": " << bin.size() << " }],\n"
            << "  \"bufferViews\": [\n"
            << "    { \"buffer\": 0, \"byteOffset\": " << posOff0 << ", \"byteLength\": " << (3 * sizeof(V3)) << " },\n"
            << "    { \"buffer\": 0, \"byteOffset\": " << posOff1 << ", \"byteLength\": " << (3 * sizeof(V3)) << " },\n"
            << "    { \"buffer\": 0, \"byteOffset\": " << nrmOff << ", \"byteLength\": " << (3 * sizeof(V3)) << " },\n"
            << "    { \"buffer\": 0, \"byteOffset\": " << uvOff << ", \"byteLength\": " << (3 * sizeof(V2)) << " },\n"
            << "    { \"buffer\": 0, \"byteOffset\": " << idxOff << ", \"byteLength\": " << (3 * sizeof(std::uint16_t)) << " }\n"
            << "  ],\n"
            << "  \"accessors\": [\n"
            << "    { \"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"min\": [0,0,0], \"max\": [1,1,0] },\n"
            << "    { \"bufferView\": 1, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"min\": [0,1,0], \"max\": [1,2,0] },\n"
            << "    { \"bufferView\": 2, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\" },\n"
            << "    { \"bufferView\": 3, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC2\" },\n"
            << "    { \"bufferView\": 4, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\" }\n"
            << "  ],\n"
            << "  \"images\": [{ \"name\": \"HairTex\", \"uri\": \"" << pngDataUri << "\" }],\n"
            << "  \"textures\": [{ \"source\": 0 }],\n"
            << "  \"materials\": [\n"
            << "    {\n"
            << "      \"name\": \"Skin_Opaque\",\n"
            << "      \"pbrMetallicRoughness\": { \"baseColorFactor\": [0.9, 0.7, 0.6, 1.0], \"metallicFactor\": 0.1, \"roughnessFactor\": 0.65 }\n"
            << "    },\n"
            << "    {\n"
            << "      \"name\": \"Hair_Cutout\",\n"
            << "      \"doubleSided\": true,\n"
            << "      \"alphaMode\": \"MASK\",\n"
            << "      \"alphaCutoff\": 0.45,\n"
            << "      \"pbrMetallicRoughness\": { \"baseColorFactor\": [0.2, 0.25, 0.4, 1.0], \"baseColorTexture\": { \"index\": 0 }, \"metallicFactor\": 0.0, \"roughnessFactor\": 0.4 }\n"
            << "    }\n"
            << "  ],\n"
            << "  \"meshes\": [{\n"
            << "    \"name\": \"CharacterMesh\",\n"
            << "    \"primitives\": [\n"
            << "      { \"attributes\": { \"POSITION\": 0, \"NORMAL\": 2, \"TEXCOORD_0\": 3 }, \"indices\": 4, \"material\": 0 },\n"
            << "      { \"attributes\": { \"POSITION\": 1, \"NORMAL\": 2, \"TEXCOORD_0\": 3 }, \"indices\": 4, \"material\": 1 }\n"
            << "    ]\n"
            << "  }]\n"
            << "}\n";
    }

    const SkinnedModelAsset asset = LoadGltfSkinnedAsset(gltfPath);
    Require(asset.vertices.size() == 6u, "multi-material skinned asset loads all 6 vertices");
    Require(asset.indices.size() == 6u, "multi-material skinned asset loads all 6 indices");
    Require(asset.submeshes.size() == 2u, "multi-material skinned asset produces 2 submeshes");
    Require(asset.submeshes[0].indexOffset == 0u && asset.submeshes[0].indexCount == 3u && asset.submeshes[0].materialSlot == 0u,
            "submesh 0 spans indices 0..3 on slot 0");
    Require(asset.submeshes[1].indexOffset == 3u && asset.submeshes[1].indexCount == 3u && asset.submeshes[1].materialSlot == 1u,
            "submesh 1 spans indices 3..6 on slot 1");
    Require(asset.materialNames.size() == 2u && asset.materialNames[0] == "Skin_Opaque" && asset.materialNames[1] == "Hair_Cutout",
            "materialNames preserved in slot order");
    Require(asset.embeddedMaterials.size() == 2u, "embeddedMaterials populated for both slots");
    Require(!asset.embeddedMaterials[0].alphaCutout && std::fabs(asset.embeddedMaterials[0].roughness - 0.65f) < 1e-3f,
            "slot 0 opaque PBR properties parsed");
    Require(asset.embeddedMaterials[1].doubleSided && asset.embeddedMaterials[1].alphaCutout &&
            std::fabs(asset.embeddedMaterials[1].alphaCutoff - 0.45f) < 1e-3f,
            "slot 1 double-sided alpha cutout properties parsed");
    for (const SkinnedVertex& v : asset.vertices) {
        const float tLen = glm::length(glm::vec3(v.tangent));
        Require(std::fabs(tLen - 1.0f) < 1e-3f && std::fabs(std::fabs(v.tangent.w) - 1.0f) < 1e-3f,
                "skinned vertex tangents computed and normalized");
    }

    const std::filesystem::path matOutDir = tempRoot / "Assets" / "Materials" / "multi_char";
    const std::vector<std::string> extracted = ExtractGltfMaterials(gltfPath, matOutDir, tempRoot, true);
    Require(extracted.size() == 2u, "ExtractGltfMaterials outputs 2 .zealmat keys");

    const MaterialAsset m0 = MaterialAsset::Load(tempRoot / extracted[0]);
    const MaterialAsset m1 = MaterialAsset::Load(tempRoot / extracted[1]);
    Require(m0.name == "Skin_Opaque" && m0.queue == RenderQueue::Opaque && std::fabs(m0.albedoColor.r - 0.9f) < 1e-3f,
            "extracted slot 0 .zealmat matches opaque PBR material");
    Require(m1.name == "Hair_Cutout" && m1.queue == RenderQueue::AlphaCutout && m1.doubleSided &&
            std::fabs(m1.alphaCutoff - 0.45f) < 1e-3f && !m1.albedoMap.empty() &&
            std::filesystem::exists(tempRoot / m1.albedoMap),
            "extracted slot 1 .zealmat matches hair alpha cutout with extracted PNG texture");

    // Verify SkinnedMeshRendererComponent::materials serialization round-trip
    Scene scene;
    GameObject ch;
    ch.name = "Aika";
    ch.mesh.clear();
    ch.skinnedMesh = SkinnedMeshRendererComponent{};
    ch.skinnedMesh->modelAsset = "multi_char.gltf";
    ch.skinnedMesh->materials = extracted;
    scene.Add(ch);

    const std::filesystem::path sceneFile = tempRoot / "skinned_multimat.scene.json";
    scene.Save(sceneFile);
    const Scene loadedScene = Scene::Load(sceneFile);
    Require(loadedScene.objects.size() == 1u && loadedScene.objects[0].skinnedMesh.has_value() &&
            loadedScene.objects[0].skinnedMesh->materials.size() == 2u &&
            loadedScene.objects[0].skinnedMesh->materials[0] == extracted[0] &&
            loadedScene.objects[0].skinnedMesh->materials[1] == extracted[1],
            "SkinnedMeshRendererComponent multi-material slots round-trip in Scene JSON");
}

// ============================================================================
// SSAO Regression Tests (CPU Precision Math + Real GPU OpenGL Shader Execution)
// ============================================================================

glm::vec3 ReconstructViewPosEyeSpace(const glm::mat4& p, glm::vec2 uv, float depth) {
    const glm::vec3 ndc = glm::vec3(uv, depth) * 2.0f - 1.0f;
    const float p00 = (std::fabs(p[0].x) > 1e-8f) ? p[0].x : 1.0f;
    const float p11 = (std::fabs(p[1].y) > 1e-8f) ? p[1].y : 1.0f;
    if (std::fabs(p[3].w) > 0.5f) {
        const float p22 = (std::fabs(p[2].z) > 1e-8f) ? p[2].z : -1.0f;
        return glm::vec3(
            (ndc.x - p[3].x) / p00,
            (ndc.y - p[3].y) / p11,
            (ndc.z - p[3].z) / p22);
    }
    const float rawDenom = p[2].w * ndc.z - p[2].z;
    const float denom = (std::fabs(rawDenom) > 1e-8f) ? rawDenom : (rawDenom < 0.0f ? -1e-8f : 1e-8f);
    const float z = p[3].z / denom;
    const float x = ((ndc.x * p[2].w - p[2].x) * z) / p00;
    const float y = ((ndc.y * p[2].w - p[2].y) * z) / p11;
    return glm::vec3(x, y, z);
}

void TestSsaoViewPosReconstructionPrecision() {
    // Verify perspective (standard & jittered) and orthographic reconstruction across origin and large coordinates
    const std::vector<glm::vec3> testViewPoints = {
        { 0.0f, 0.0f, -2.0f },
        { 1.5f, -0.8f, -5.0f },
        { -4.2f, 2.1f, -25.0f },
        { 12.0f, -6.5f, -80.0f }
    };

    auto verifyProjection = [&](const glm::mat4& proj, const char* label) {
        for (const glm::vec3& vp : testViewPoints) {
            const glm::vec4 clip = proj * glm::vec4(vp, 1.0f);
            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
            const glm::vec2 uv = glm::vec2(ndc.x, ndc.y) * 0.5f + 0.5f;
            const float depth = ndc.z * 0.5f + 0.5f;
            const glm::vec3 rec = ReconstructViewPosEyeSpace(proj, uv, depth);
            const float err = glm::length(rec - vp);
            Require(err < 1e-3f, label);
        }
    };

    const glm::mat4 persp = glm::perspective(glm::radians(55.0f), 16.0f / 9.0f, 0.05f, 2000.0f);
    verifyProjection(persp, "Eye-space perspective reconstruction accurate");

    glm::mat4 jitteredPersp = persp;
    jitteredPersp[2].x = 0.004f;
    jitteredPersp[2].y = -0.003f;
    verifyProjection(jitteredPersp, "Eye-space jittered perspective reconstruction accurate");

    const glm::mat4 ortho = glm::ortho(-20.0f, 20.0f, -12.0f, 12.0f, 0.1f, 200.0f);
    verifyProjection(ortho, "Eye-space orthographic reconstruction accurate");

    const glm::mat4 asymOrtho = glm::ortho(-8.0f, 24.0f, -5.0f, 15.0f, 0.5f, 150.0f);
    verifyProjection(asymOrtho, "Eye-space asymmetric orthographic reconstruction accurate");

    // Demonstrate that eye-space reconstruction is completely invariant to large world coordinates (10,000+ units)
    const glm::vec3 farPos(8500.0f, 120.0f, -9200.0f);
    const CameraView farCam = CameraView::FromPerspective(farPos, glm::normalize(glm::vec3(0.4f, -0.25f, -0.88f)),
                                                          55.0f, 16.0f / 9.0f, 0.05f, 2000.0f, { 1280.0f, 720.0f });
    const glm::vec3 sampleViewPos(1.2f, -0.6f, -12.0f);
    const glm::vec4 clip = farCam.projection * glm::vec4(sampleViewPos, 1.0f);
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    const glm::vec3 eyeRec = ReconstructViewPosEyeSpace(farCam.projection,
                                                        glm::vec2(ndc.x, ndc.y) * 0.5f + 0.5f,
                                                        ndc.z * 0.5f + 0.5f);
    Require(glm::length(eyeRec - sampleViewPos) < 1e-3f,
            "Eye-space reconstruction has zero precision loss at 10,000+ world coordinates");
}

#ifdef _WIN32
struct HeadlessGlContext {
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;
    bool valid = false;

    HeadlessGlContext() {
        WNDCLASSA wc{};
        wc.lpfnWndProc = DefWindowProcA;
        wc.hInstance = GetModuleHandleA(nullptr);
        wc.lpszClassName = "ZealSsaoTestGlClass";
        RegisterClassA(&wc);

        hwnd = CreateWindowA(wc.lpszClassName, "ZealSsaoTest", WS_OVERLAPPEDWINDOW,
                             0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd) return;
        hdc = GetDC(hwnd);
        if (!hdc) return;

        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        const int pf = ChoosePixelFormat(hdc, &pfd);
        if (!pf || !SetPixelFormat(hdc, pf, &pfd)) return;

        hglrc = wglCreateContext(hdc);
        if (!hglrc || !wglMakeCurrent(hdc, hglrc)) return;

        glewExperimental = GL_TRUE;
        if (glewInit() != GLEW_OK) return;
        glGetError(); // Clear benign GLEW init flag
        valid = true;
    }

    ~HeadlessGlContext() {
        if (hglrc) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(hglrc);
        }
        if (hdc && hwnd) ReleaseDC(hwnd, hdc);
        if (hwnd) DestroyWindow(hwnd);
    }
};

std::filesystem::path LocateShadersDir() {
    const std::filesystem::path exeDir = Zeal::Platform::ExecutableDirectory();
    if (std::filesystem::is_directory(exeDir / "Shaders"))
        return exeDir / "Shaders";
    std::filesystem::path cur = std::filesystem::current_path();
    for (int i = 0; i < 6; ++i) {
        if (std::filesystem::is_directory(cur / "ZealEditor" / "Shaders"))
            return cur / "ZealEditor" / "Shaders";
        if (!cur.has_parent_path() || cur == cur.parent_path()) break;
        cur = cur.parent_path();
    }
    return {};
}

struct SsaoRegionMetrics {
    float mean = 1.0f;
    float minVal = 1.0f;
    float maxVal = 1.0f;
    float adjDiffStd = 0.0f;
    int count = 0;
};

SsaoRegionMetrics MeasureRegion(const std::vector<float>& img, int w, int h,
                                int x0, int y0, int x1, int y1) {
    SsaoRegionMetrics m;
    double sum = 0.0;
    std::vector<double> diffs;
    for (int y = std::max(0, y0); y < std::min(h, y1); ++y) {
        for (int x = std::max(0, x0); x < std::min(w, x1); ++x) {
            const float v = img[static_cast<std::size_t>(y) * w + x];
            sum += v;
            m.minVal = std::min(m.minVal, v);
            m.maxVal = std::max(m.maxVal, v);
            ++m.count;
            if (x + 1 < std::min(w, x1)) {
                diffs.push_back(static_cast<double>(img[static_cast<std::size_t>(y) * w + (x + 1)] - v));
            }
        }
    }
    if (m.count > 0) m.mean = static_cast<float>(sum / static_cast<double>(m.count));
    if (diffs.size() > 1) {
        double meanD = 0.0;
        for (double d : diffs) meanD += d;
        meanD /= static_cast<double>(diffs.size());
        double var = 0.0;
        for (double d : diffs) var += (d - meanD) * (d - meanD);
        m.adjDiffStd = static_cast<float>(std::sqrt(var / static_cast<double>(diffs.size())));
    }
    return m;
}

void TestSsaoGpuShaders() {
    HeadlessGlContext glCtx;
    if (!glCtx.valid) {
        std::cout << "[SSAO Test] OpenGL context unavailable on this host; skipping GPU shader pass.\n";
        return;
    }

    const std::filesystem::path shadersDir = LocateShadersDir();
    Require(!shadersDir.empty() && std::filesystem::exists(shadersDir / "SSAO.frag"),
            "LocateShadersDir finds ZealEditor/Shaders/SSAO.frag");

    Zeal::RHI::ShaderProgram ssaoShader;
    Zeal::RHI::ShaderProgram ssaoBlurShader;
    ssaoShader.Load(shadersDir / "Fullscreen.vert", shadersDir / "SSAO.frag");
    Require(ssaoShader.Valid(), "SSAO.frag compiles and links cleanly");
    ssaoBlurShader.Load(shadersDir / "Fullscreen.vert", shadersDir / "SSAOBlur.frag");
    Require(ssaoBlurShader.Valid(), "SSAOBlur.frag compiles and links cleanly");

    // Match Renderer.cpp's stratified 16-sample hemisphere kernel and 4x4 noise texture
    std::array<glm::vec3, 16> kernel{};
    constexpr float kGoldenAngle = 2.39996323f;
    for (std::size_t i = 0; i < kernel.size(); ++i) {
        const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(kernel.size());
        const float phi = static_cast<float>(i) * kGoldenAngle;
        const float cosTheta = 0.18f + 0.80f * (1.0f - u);
        const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
        const glm::vec3 dir(std::cos(phi) * sinTheta, std::sin(phi) * sinTheta, cosTheta);
        const float scale = 0.12f + 0.88f * (u * u);
        kernel[i] = dir * scale;
    }

    std::mt19937 rng(1337u);
    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);
    std::array<glm::vec4, 16> noisePixels{};
    for (std::size_t i = 0; i < noisePixels.size(); ++i) {
        const glm::vec3 rot = glm::normalize(glm::vec3(dist01(rng) * 2.0f - 1.0f, dist01(rng) * 2.0f - 1.0f, 0.0f));
        noisePixels[i] = glm::vec4(rot * 0.5f + 0.5f, 1.0f);
    }
    Zeal::RHI::Texture2D noiseTex;
    noiseTex.Create(4, 4, Zeal::RHI::TextureFormat::RGBA16F, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::Repeat);
    noiseTex.Upload(noisePixels.data(), false);

    Zeal::RHI::GpuBuffer cameraUbo;
    cameraUbo.Create(sizeof(CameraUniformData), nullptr, Zeal::RHI::BufferUsage::Dynamic);
    cameraUbo.BindBase(Zeal::RHI::BufferBindTarget::Uniform, 0);

    GLuint fullscreenVao = 0;
    glCreateVertexArrays(1, &fullscreenVao);

    // Helper: raycast synthetic scene (flat plane OR 90-degree concave corner) into Depth32F + ViewNormal RGBA16F,
    // execute SSAO.frag + SSAOBlur.frag on GPU, and return blurred AO float image.
    auto runSsaoCase = [&](const CameraView& cam, int w, int h,
                           bool withCornerWall, float wallZWorld, float planeYWorld,
                           float radius, float bias, float power,
                           std::vector<float>& outRaw, std::vector<float>& outBlur) {
        std::vector<float> depthBuf(static_cast<std::size_t>(w * h), 1.0f);
        std::vector<glm::vec4> normalBuf(static_cast<std::size_t>(w * h), glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));

        const glm::mat4 invView = glm::inverse(cam.view);
        const glm::mat3 viewRot(cam.view);
        const bool isOrtho = std::fabs(cam.projection[3].w) > 0.5f;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const glm::vec2 uv((static_cast<float>(x) + 0.5f) / static_cast<float>(w),
                                   (static_cast<float>(y) + 0.5f) / static_cast<float>(h));
                // Build camera ray in view space using exact eye-space reconstruction
                const glm::vec3 pNear = ReconstructViewPosEyeSpace(cam.projection, uv, 0.0f);
                const glm::vec3 pFar = ReconstructViewPosEyeSpace(cam.projection, uv, 1.0f);
                const glm::vec3 rayOrigView = isOrtho ? pNear : glm::vec3(0.0f);
                const glm::vec3 rayDirView = glm::normalize(pFar - pNear);

                // Transform ray to world space (double precision to generate ground-truth geometry at 10,000+ units)
                const glm::dmat4 dInvView(invView);
                const glm::dvec3 ro = glm::dvec3(dInvView * glm::dvec4(rayOrigView, 1.0));
                const glm::dvec3 rd = glm::normalize(glm::dvec3(dInvView * glm::dvec4(rayDirView, 0.0)));

                double bestT = 1e30;
                glm::vec3 bestWorldN(0.0f, 1.0f, 0.0f);

                // Ground plane y = planeYWorld
                if (std::fabs(rd.y) > 1e-8) {
                    const double t = (static_cast<double>(planeYWorld) - ro.y) / rd.y;
                    if (t > 0.05 && t < bestT) {
                        const glm::dvec3 hit = ro + rd * t;
                        if (!withCornerWall || hit.z >= static_cast<double>(wallZWorld)) {
                            bestT = t;
                            bestWorldN = glm::vec3(0.0f, 1.0f, 0.0f);
                        }
                    }
                }

                // Vertical wall z = wallZWorld (normal +Z) forming a 90-degree concave corner with the ground
                if (withCornerWall && std::fabs(rd.z) > 1e-8) {
                    const double t = (static_cast<double>(wallZWorld) - ro.z) / rd.z;
                    if (t > 0.05 && t < bestT) {
                        const glm::dvec3 hit = ro + rd * t;
                        if (hit.y >= static_cast<double>(planeYWorld)) {
                            bestT = t;
                            bestWorldN = glm::vec3(0.0f, 0.0f, 1.0f);
                        }
                    }
                }

                if (bestT < 1e20) {
                    const glm::dvec3 hitWorld = ro + rd * bestT;
                    const glm::dmat4 dView(cam.view);
                    const glm::vec3 hitView = glm::vec3(dView * glm::dvec4(hitWorld, 1.0));
                    const glm::vec4 clip = cam.projection * glm::vec4(hitView, 1.0f);
                    const float ndcZ = clip.z / clip.w;
                    const float hwDepth = ndcZ * 0.5f + 0.5f;
                    if (hwDepth >= 0.0f && hwDepth < 0.9999f) {
                        const std::size_t idx = static_cast<std::size_t>(y) * w + x;
                        depthBuf[idx] = hwDepth;
                        const glm::vec3 viewN = glm::normalize(viewRot * bestWorldN);
                        normalBuf[idx] = glm::vec4(viewN, 1.0f);
                    }
                }
            }
        }

        Zeal::RHI::Texture2D depthTex;
        depthTex.Create(w, h, Zeal::RHI::TextureFormat::Depth32F, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);
        depthTex.Upload(depthBuf.data(), false);

        Zeal::RHI::Texture2D normalTex;
        normalTex.Create(w, h, Zeal::RHI::TextureFormat::RGBA16F, false, Zeal::RHI::TextureFilter::Nearest, Zeal::RHI::TextureWrap::ClampToEdge);
        normalTex.Upload(normalBuf.data(), false);

        Zeal::RHI::Texture2D rawTex;
        rawTex.Create(w, h, Zeal::RHI::TextureFormat::R8, false, Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
        Zeal::RHI::Framebuffer rawFbo;
        rawFbo.Create();
        rawFbo.AttachColor(0, rawTex);
        rawFbo.SetDrawBuffers(1);

        Zeal::RHI::Texture2D blurTex;
        blurTex.Create(w, h, Zeal::RHI::TextureFormat::R8, false, Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
        Zeal::RHI::Framebuffer blurFbo;
        blurFbo.Create();
        blurFbo.AttachColor(0, blurTex);
        blurFbo.SetDrawBuffers(1);

        const CameraUniformData ubo = CameraUniformData::FromView(cam, 0.0f);
        cameraUbo.Update(0, sizeof(CameraUniformData), &ubo);

        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glBindVertexArray(fullscreenVao);

        rawFbo.Bind();
        glViewport(0, 0, w, h);
        ssaoShader.Bind();
        ssaoShader.SetInt("uDepthTex", 0);
        ssaoShader.SetInt("uNormalTex", 1);
        ssaoShader.SetInt("uNoiseTex", 2);
        ssaoShader.SetFloat("uRadius", radius);
        ssaoShader.SetFloat("uBias", bias);
        ssaoShader.SetFloat("uPower", power);
        const int samplesLoc = ssaoShader.UniformLocation("uSamples");
        Require(samplesLoc >= 0, "uSamples uniform found in SSAO.frag");
        glProgramUniform3fv(ssaoShader.Handle(), samplesLoc, static_cast<GLsizei>(kernel.size()), glm::value_ptr(kernel[0]));
        depthTex.BindUnit(0);
        normalTex.BindUnit(1);
        noiseTex.BindUnit(2);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        blurFbo.Bind();
        glViewport(0, 0, w, h);
        ssaoBlurShader.Bind();
        ssaoBlurShader.SetInt("uSsaoInput", 0);
        ssaoBlurShader.SetInt("uDepthTex", 1);
        ssaoBlurShader.SetInt("uNormalTex", 2);
        rawTex.BindUnit(0);
        depthTex.BindUnit(1);
        normalTex.BindUnit(2);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glFinish();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindVertexArray(0);

        outRaw.resize(static_cast<std::size_t>(w * h));
        outBlur.resize(static_cast<std::size_t>(w * h));
        glGetTextureImage(rawTex.Handle(), 0, GL_RED, GL_FLOAT, static_cast<GLsizei>(outRaw.size() * sizeof(float)), outRaw.data());
        glGetTextureImage(blurTex.Handle(), 0, GL_RED, GL_FLOAT, static_cast<GLsizei>(outBlur.size() * sizeof(float)), outBlur.data());
    };

    const float radius = 0.65f;
    const float bias = 0.025f;
    const float power = 1.4f;

    // 1. Flat terrain far from origin across multiple positions, rotations, distances, and resolutions
    struct FlatCase {
        glm::vec3 pos;
        glm::vec3 fwd;
        int w;
        int h;
        const char* label;
    };
    const std::vector<FlatCase> flatCases = {
        { { 728.0f, 23.4f, -3175.0f },  glm::normalize(glm::vec3(0.95f, -0.18f, -0.25f)), 640, 360, "far-origin yaw~92 grazing" },
        { { 620.0f, 18.0f, -3175.0f },  glm::normalize(glm::vec3(-0.26f, -0.12f, -0.96f)), 640, 360, "far-origin yaw~165 low pitch" },
        { { 8500.0f, 12.0f, -9200.0f }, glm::normalize(glm::vec3(0.55f, -0.22f, -0.80f)), 320, 180, "10km-origin low-res" },
        { { 8500.0f, 45.0f, -9200.0f }, glm::normalize(glm::vec3(-0.60f, -0.35f, 0.72f)), 960, 540, "10km-origin high-res" },
    };

    for (const FlatCase& tc : flatCases) {
        const CameraView cam = CameraView::FromPerspective(tc.pos, tc.fwd, 55.0f,
                                                           static_cast<float>(tc.w) / static_cast<float>(tc.h),
                                                           0.05f, 2000.0f, { static_cast<float>(tc.w), static_cast<float>(tc.h) });
        std::vector<float> raw, blur;
        runSsaoCase(cam, tc.w, tc.h, false, 0.0f, 0.0f, radius, bias, power, raw, blur);
        // Measure lower half (ground plane)
        const SsaoRegionMetrics rawM = MeasureRegion(raw, tc.w, tc.h, tc.w / 8, tc.h / 16, tc.w * 7 / 8, tc.h / 3);
        const SsaoRegionMetrics blurM = MeasureRegion(blur, tc.w, tc.h, tc.w / 8, tc.h / 16, tc.w * 7 / 8, tc.h / 3);
        std::cout << "[SSAO Flat " << tc.label << "] rawMean=" << rawM.mean << " blurMean=" << blurM.mean
                  << " blurMin=" << blurM.minVal << " blurNoiseStd=" << blurM.adjDiffStd << "\n";
        Require(blurM.mean >= 0.99f, "Flat surface far from origin has no self-occlusion darkening");
        Require(blurM.minVal >= 0.95f, "Flat surface far from origin has no black dots");
        Require(blurM.adjDiffStd < 0.005f, "Flat surface far from origin has near-zero spatial noise");
    }

    // 2. Perspective with TAA jitter on flat plane far from origin
    {
        CameraView jitterCam = CameraView::FromPerspective({ 728.0f, 10.0f, -3175.0f },
                                                           glm::normalize(glm::vec3(0.0f, -0.25f, -1.0f)),
                                                           55.0f, 16.0f / 9.0f, 0.05f, 2000.0f, { 640.0f, 360.0f });
        jitterCam.projection[2].x = 0.002f;
        jitterCam.projection[2].y = -0.002f;
        jitterCam.viewProjection = jitterCam.projection * jitterCam.view;
        std::vector<float> raw, blur;
        runSsaoCase(jitterCam, 640, 360, false, 0.0f, 0.0f, radius, bias, power, raw, blur);
        const SsaoRegionMetrics blurM = MeasureRegion(blur, 640, 360, 80, 20, 560, 120);
        Require(blurM.mean >= 0.99f && blurM.adjDiffStd < 0.005f,
                "Jittered perspective flat surface remains artifact-free");
    }

    // 3. Concave 90-degree corner far from origin (verifies strong contact shadows are preserved!)
    {
        const glm::vec3 camPos(8500.0f, 1.5f, -9200.0f);
        const float wallZ = -9204.0f; // 4m in front of camera
        const CameraView cornerCam = CameraView::FromPerspective(camPos, glm::normalize(glm::vec3(0.0f, -0.35f, -1.0f)),
                                                                 55.0f, 16.0f / 9.0f, 0.05f, 2000.0f, { 640.0f, 360.0f });
        std::vector<float> raw, blur;
        runSsaoCase(cornerCam, 640, 360, true, wallZ, 0.0f, radius, bias, power, raw, blur);

        // Entire middle band contains the horizontal 90-degree floor-wall crease
        const SsaoRegionMetrics fullCenter = MeasureRegion(blur, 640, 360, 160, 40, 480, 320);
        // Bottom foreground floor (far from wall) should stay unoccluded
        const SsaoRegionMetrics openFloor = MeasureRegion(blur, 640, 360, 160, 8, 480, 40);
        std::cout << "[SSAO Corner 10km] creaseMinAO=" << fullCenter.minVal
                  << " openFloorMeanAO=" << openFloor.mean << "\n";
        Require(fullCenter.minVal <= 0.65f, "Concave 90-degree corner retains strong contact shadow (AO <= 0.65)");
        Require(openFloor.mean >= 0.98f, "Open floor away from corner stays bright (AO >= 0.98)");
    }

    // 4. Orthographic projection: flat plane + concave 90-degree corner far from origin
    {
        CameraView orthoFlat;
        orthoFlat.position = glm::vec3(5000.0f, 4.0f, -6000.0f);
        orthoFlat.forward = glm::normalize(glm::vec3(0.0f, -0.5f, -0.866f));
        orthoFlat.up = glm::vec3(0.0f, 1.0f, 0.0f);
        orthoFlat.nearPlane = 0.1f;
        orthoFlat.farPlane = 100.0f;
        orthoFlat.viewportSize = { 512.0f, 512.0f };
        orthoFlat.view = glm::lookAt(orthoFlat.position, orthoFlat.position + orthoFlat.forward, orthoFlat.up);
        orthoFlat.projection = glm::ortho(-4.0f, 4.0f, -4.0f, 4.0f, 0.1f, 100.0f);
        orthoFlat.viewProjection = orthoFlat.projection * orthoFlat.view;

        std::vector<float> rawFlat, blurFlat;
        runSsaoCase(orthoFlat, 512, 512, false, 0.0f, 0.0f, radius, bias, power, rawFlat, blurFlat);
        const SsaoRegionMetrics orthoFlatM = MeasureRegion(blurFlat, 512, 512, 64, 64, 448, 448);
        std::cout << "[SSAO Ortho Flat] blurMean=" << orthoFlatM.mean
                  << " blurMin=" << orthoFlatM.minVal << " blurNoiseStd=" << orthoFlatM.adjDiffStd << "\n";
        Require(orthoFlatM.mean >= 0.99f && orthoFlatM.minVal >= 0.95f && orthoFlatM.adjDiffStd < 0.005f,
                "Orthographic flat plane produces valid, artifact-free AO");

        std::vector<float> rawCorner, blurCorner;
        runSsaoCase(orthoFlat, 512, 512, true, -6006.928f, 0.0f, radius, bias, power, rawCorner, blurCorner);
        const SsaoRegionMetrics orthoCornerM = MeasureRegion(blurCorner, 512, 512, 64, 64, 448, 448);
        std::cout << "[SSAO Ortho Corner] creaseMinAO=" << orthoCornerM.minVal << "\n";
        Require(orthoCornerM.minVal <= 0.65f, "Orthographic concave corner retains strong contact shadow");
    }

    glDeleteVertexArrays(1, &fullscreenVao);
}
#endif

} // namespace

void RunRenderV2Tests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestClusteredForwardMath();
    TestBCnAndKtx2Pipeline(tempRoot);
    TestAtmosphericFogSerialization(tempRoot);
    TestMultiMaterialSkinnedGltfAndZealmat(tempRoot);
    TestSsaoViewPosReconstructionPrecision();
#ifdef _WIN32
    TestSsaoGpuShaders();
#endif
}
