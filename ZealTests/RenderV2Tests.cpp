#include "../EngineRuntimeZeal/ClusteredLighting.h"
#include "../EngineRuntimeZeal/TextureCompression.h"
#include "../EngineRuntimeZeal/Animation.h"
#include "../EngineRuntimeZeal/Material.h"
#include "../EngineRuntimeZeal/Assets.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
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

} // namespace

void RunRenderV2Tests(const std::filesystem::path& tempRoot) {
    std::filesystem::create_directories(tempRoot);
    TestClusteredForwardMath();
    TestBCnAndKtx2Pipeline(tempRoot);
    TestAtmosphericFogSerialization(tempRoot);
    TestMultiMaterialSkinnedGltfAndZealmat(tempRoot);
}
