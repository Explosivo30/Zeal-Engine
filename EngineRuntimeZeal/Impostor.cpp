#include "ZealConstants.h"
#include "Impostor.h"
#include "Platform.h"

#include <json.hpp>
#include <stb_image.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace
{
    float SignNotZero(float v)
    {
        return v >= 0.0f ? 1.0f : -1.0f;
    }

    std::string SanitizeImpostorToken(const std::string& raw)
    {
        std::string out;
        out.reserve(raw.size());
        for (unsigned char c : raw)
        {
            if (std::isalnum(c) || c == '_' || c == '-')
                out.push_back(static_cast<char>(c));
            else
                out.push_back('_');
        }
        while (!out.empty() && out.back() == '_')
            out.pop_back();
        return out.empty() ? "mesh" : out;
    }

    std::uint32_t Fnv1aHash(const std::string& text)
    {
        std::uint32_t hash = 2166136261u;
        for (unsigned char c : text)
        {
            hash ^= static_cast<std::uint32_t>(c);
            hash *= 16777619u;
        }
        return hash;
    }
}

glm::vec3 OctahedronUvToDir(const glm::vec2& uv, bool hemiOctahedron)
{
    const glm::vec2 oct = glm::clamp(uv, glm::vec2(0.0f), glm::vec2(1.0f)) * 2.0f - 1.0f;
    if (hemiOctahedron)
    {
        glm::vec3 d(0.0f);
        d.x = 0.5f * (oct.x + oct.y);
        d.z = 0.5f * (oct.x - oct.y);
        d.y = std::max(0.0f, 1.0f - std::fabs(d.x) - std::fabs(d.z));
        const float len = glm::length(d);
        return len > 1e-6f ? (d / len) : glm::vec3(0.0f, 1.0f, 0.0f);
    }

    glm::vec3 d(oct.x, 1.0f - std::fabs(oct.x) - std::fabs(oct.y), oct.y);
    if (d.y < 0.0f)
    {
        const float oldX = d.x;
        const float oldZ = d.z;
        d.x = (1.0f - std::fabs(oldZ)) * SignNotZero(oldX);
        d.z = (1.0f - std::fabs(oldX)) * SignNotZero(oldZ);
    }
    const float len = glm::length(d);
    return len > 1e-6f ? (d / len) : glm::vec3(0.0f, 1.0f, 0.0f);
}

glm::vec3 OctahedronGridToDir(int ix, int iy, int gridSize, bool hemiOctahedron)
{
    const int n = std::max(gridSize, 2);
    const float denom = static_cast<float>(n - 1);
    const glm::vec2 uv(
        static_cast<float>(std::clamp(ix, 0, n - 1)) / denom,
        static_cast<float>(std::clamp(iy, 0, n - 1)) / denom);
    return OctahedronUvToDir(uv, hemiOctahedron);
}

glm::vec2 DirToOctahedronUv(const glm::vec3& dir, bool hemiOctahedron)
{
    const float len = glm::length(dir);
    glm::vec3 n = len > 1e-6f ? (dir / len) : glm::vec3(0.0f, 1.0f, 0.0f);

    if (hemiOctahedron)
    {
        n.y = std::max(n.y, 0.0f);
        const float l1 = std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z);
        if (l1 < 1e-6f)
            return glm::vec2(0.5f, 0.5f);
        const float px = n.x / l1;
        const float pz = n.z / l1;
        const glm::vec2 oct(px + pz, px - pz);
        return glm::clamp(oct * 0.5f + 0.5f, glm::vec2(0.0f), glm::vec2(1.0f));
    }

    const float l1 = std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z);
    if (l1 < 1e-6f)
        return glm::vec2(0.5f, 0.5f);
    glm::vec2 oct(n.x / l1, n.z / l1);
    if (n.y < 0.0f)
    {
        const float oldX = oct.x;
        const float oldY = oct.y;
        oct.x = (1.0f - std::fabs(oldY)) * SignNotZero(oldX);
        oct.y = (1.0f - std::fabs(oldX)) * SignNotZero(oldY);
    }
    return glm::clamp(oct * 0.5f + 0.5f, glm::vec2(0.0f), glm::vec2(1.0f));
}

OctahedronBlend EvaluateOctahedronBlend(const glm::vec3& dir, int gridSize, bool hemiOctahedron)
{
    const int n = std::max(gridSize, 2);
    const glm::vec2 uv = DirToOctahedronUv(dir, hemiOctahedron);
    const glm::vec2 scaled = uv * static_cast<float>(n - 1);

    const glm::ivec2 base(
        std::clamp(static_cast<int>(std::floor(scaled.x)), 0, n - 2),
        std::clamp(static_cast<int>(std::floor(scaled.y)), 0, n - 2));
    const glm::vec2 f = glm::clamp(scaled - glm::vec2(base), glm::vec2(0.0f), glm::vec2(1.0f));

    OctahedronBlend result;
    result.cell0 = base;
    result.cell2 = base + glm::ivec2(1, 1);

    // Split each grid quad along the main diagonal so neighboring views blend smoothly
    if (f.x >= f.y)
    {
        result.cell1 = base + glm::ivec2(1, 0);
        result.weights = glm::vec3(1.0f - f.x, f.x - f.y, f.y);
    }
    else
    {
        result.cell1 = base + glm::ivec2(0, 1);
        result.weights = glm::vec3(1.0f - f.y, f.y - f.x, f.x);
    }
    return result;
}

void ComputeImpostorOrthoBasis(const glm::vec3& dir, glm::vec3& outRight, glm::vec3& outUp)
{
    const float len = glm::length(dir);
    const glm::vec3 n = len > 1e-6f ? (dir / len) : glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 worldUp = std::fabs(n.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    outRight = glm::normalize(glm::cross(worldUp, n));
    outUp = glm::cross(n, outRight);
}

std::string ImpostorStemForMesh(const std::string& meshKey)
{
    if (meshKey == "builtin:cube")
        return "builtin_cube";

    const std::filesystem::path p(meshKey);
    const std::string stem = SanitizeImpostorToken(p.stem().string());
    char hashBuf[ZealConstants::Buffers::Impostor::HashBufCapacity]{};
    std::snprintf(hashBuf, sizeof(hashBuf), "%08x", Fnv1aHash(meshKey));
    return stem + "_" + hashBuf;
}

std::string ImpostorRelativePathForMesh(const std::string& meshKey)
{
    return "Assets/Impostors/" + ImpostorStemForMesh(meshKey) + ".zealimp";
}

std::filesystem::path ImpostorMetadataPathForMesh(const std::filesystem::path& projectRoot, const std::string& meshKey)
{
    return projectRoot / ImpostorRelativePathForMesh(meshKey);
}

bool SaveImpostorAsset(const ImpostorAsset& asset, const std::filesystem::path& path)
{
    nlohmann::json doc;
    doc["format"] = "zeal-impostor";
    doc["version"] = 1;
    doc["sourceMeshKey"] = asset.sourceMeshKey;
    doc["gridSize"] = std::clamp(asset.gridSize, 4, 16);
    doc["atlasSize"] = std::clamp(asset.atlasSize, 256, 4096);
    doc["hemiOctahedron"] = asset.hemiOctahedron;
    doc["boundsCenter"] = { asset.boundsCenter.x, asset.boundsCenter.y, asset.boundsCenter.z };
    doc["boundsRadius"] = std::max(asset.boundsRadius, 0.001f);
    doc["roughness"] = std::clamp(asset.roughness, 0.04f, 1.0f);
    doc["metallic"] = std::clamp(asset.metallic, 0.0f, 1.0f);
    doc["screenSizeThreshold"] = std::clamp(asset.screenSizeThreshold, 0.005f, 1.0f);
    doc["albedoAtlasKey"] = asset.albedoAtlasKey;
    doc["normalDepthAtlasKey"] = asset.normalDepthAtlasKey;

    try
    {
        Zeal::Platform::WriteFileAtomic(path, doc.dump(2) + "\n");
        return true;
    }
    catch (...)
    {
        return false;
    }
}

std::optional<ImpostorAsset> LoadImpostorAsset(const std::filesystem::path& path)
{
    if (!std::filesystem::is_regular_file(path))
        return std::nullopt;

    try
    {
        std::ifstream in(path);
        if (!in)
            return std::nullopt;
        const nlohmann::json doc = nlohmann::json::parse(in);
        if (doc.value("format", std::string{}) != "zeal-impostor" || doc.value("version", 0) != 1)
            return std::nullopt;

        ImpostorAsset asset;
        asset.sourceMeshKey = doc.value("sourceMeshKey", std::string{});
        asset.gridSize = std::clamp(doc.value("gridSize", 8), 4, 16);
        asset.atlasSize = std::clamp(doc.value("atlasSize", 1024), 256, 4096);
        asset.hemiOctahedron = doc.value("hemiOctahedron", true);
        if (doc.contains("boundsCenter") && doc["boundsCenter"].is_array() && doc["boundsCenter"].size() == 3)
        {
            asset.boundsCenter.x = doc["boundsCenter"][0].get<float>();
            asset.boundsCenter.y = doc["boundsCenter"][1].get<float>();
            asset.boundsCenter.z = doc["boundsCenter"][2].get<float>();
        }
        asset.boundsRadius = std::max(doc.value("boundsRadius", 0.866f), 0.001f);
        asset.roughness = std::clamp(doc.value("roughness", 0.65f), 0.04f, 1.0f);
        asset.metallic = std::clamp(doc.value("metallic", 0.0f), 0.0f, 1.0f);
        asset.screenSizeThreshold = std::clamp(doc.value("screenSizeThreshold", 0.08f), 0.005f, 1.0f);
        asset.albedoAtlasKey = doc.value("albedoAtlasKey", std::string{});
        asset.normalDepthAtlasKey = doc.value("normalDepthAtlasKey", std::string{});
        return asset;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

void DilateRgbaImageWithMask(std::vector<std::uint8_t>& targetRgba,
    const std::vector<std::uint8_t>& alphaSourceRgba,
    int width,
    int height,
    int iterations,
    int gridSize)
{
    const std::size_t pixelCount = static_cast<std::size_t>(std::max(width, 0)) * static_cast<std::size_t>(std::max(height, 0));
    if (width <= 0 || height <= 0 || iterations <= 0 ||
        targetRgba.size() < pixelCount * 4 || alphaSourceRgba.size() < pixelCount * 4)
        return;

    const int cells = std::max(gridSize, 1);

    std::vector<std::uint8_t> valid(pixelCount, 0);
    for (std::size_t i = 0; i < pixelCount; ++i)
        valid[i] = alphaSourceRgba[i * 4 + 3] > 0 ? 1 : 0;

    std::vector<std::uint8_t> nextRgba = targetRgba;
    std::vector<std::uint8_t> nextValid = valid;
    const bool preserveAlpha = (&targetRgba == &alphaSourceRgba);

    for (int iter = 0; iter < iterations; ++iter)
    {
        bool changed = false;
        for (int y = 0; y < height; ++y)
        {
            const int cellY = (y * cells) / height;
            const int minY = (cellY * height) / cells;
            const int maxY = ((cellY + 1) * height) / cells;

            for (int x = 0; x < width; ++x)
            {
                const std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
                if (valid[idx] != 0)
                    continue;

                const int cellX = (x * cells) / width;
                const int minX = (cellX * width) / cells;
                const int maxX = ((cellX + 1) * width) / cells;

                int sumR = 0, sumG = 0, sumB = 0, sumA = 0, count = 0;
                for (int dy = -1; dy <= 1; ++dy)
                {
                    const int ny = y + dy;
                    if (ny < minY || ny >= maxY)
                        continue;
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        if (dx == 0 && dy == 0)
                            continue;
                        const int nx = x + dx;
                        if (nx < minX || nx >= maxX)
                            continue;
                        const std::size_t nIdx = static_cast<std::size_t>(ny) * static_cast<std::size_t>(width) + static_cast<std::size_t>(nx);
                        if (valid[nIdx] == 0)
                            continue;
                        sumR += targetRgba[nIdx * 4 + 0];
                        sumG += targetRgba[nIdx * 4 + 1];
                        sumB += targetRgba[nIdx * 4 + 2];
                        sumA += targetRgba[nIdx * 4 + 3];
                        ++count;
                    }
                }

                if (count > 0)
                {
                    nextRgba[idx * 4 + 0] = static_cast<std::uint8_t>(sumR / count);
                    nextRgba[idx * 4 + 1] = static_cast<std::uint8_t>(sumG / count);
                    nextRgba[idx * 4 + 2] = static_cast<std::uint8_t>(sumB / count);
                    // Preserve alpha = 0 on the albedo silhouette while dilating depth on normal+depth atlases
                    if (!preserveAlpha)
                        nextRgba[idx * 4 + 3] = static_cast<std::uint8_t>(sumA / count);
                    nextValid[idx] = 1;
                    changed = true;
                }
            }
        }
        targetRgba = nextRgba;
        valid = nextValid;
        if (!changed)
            break;
    }
}

void DilateRgbaImage(std::vector<std::uint8_t>& rgba, int width, int height, int iterations, int gridSize)
{
    DilateRgbaImageWithMask(rgba, rgba, width, height, iterations, gridSize);
}

bool WriteRgbaTga(const std::filesystem::path& path,
    int width,
    int height,
    const std::vector<std::uint8_t>& rgbaTopToBottom)
{
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535)
        return false;
    const std::size_t pixelCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (rgbaTopToBottom.size() < pixelCount * 4)
        return false;

    std::string bytes;
    bytes.resize(18 + pixelCount * 4, '\0');

    // Uncompressed 32-bit BGRA TGA with top-left origin (matches stbi_load without flipping)
    bytes[2] = 2;
    bytes[12] = static_cast<char>(width & 0xFF);
    bytes[13] = static_cast<char>((width >> 8) & 0xFF);
    bytes[14] = static_cast<char>(height & 0xFF);
    bytes[15] = static_cast<char>((height >> 8) & 0xFF);
    bytes[16] = 32;
    bytes[17] = 0x28;

    char* dst = bytes.data() + 18;
    for (std::size_t i = 0; i < pixelCount; ++i)
    {
        dst[i * 4 + 0] = static_cast<char>(rgbaTopToBottom[i * 4 + 2]);
        dst[i * 4 + 1] = static_cast<char>(rgbaTopToBottom[i * 4 + 1]);
        dst[i * 4 + 2] = static_cast<char>(rgbaTopToBottom[i * 4 + 0]);
        dst[i * 4 + 3] = static_cast<char>(rgbaTopToBottom[i * 4 + 3]);
    }

    try
    {
        Zeal::Platform::WriteFileAtomic(path, bytes);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool ReadRgbaTga(const std::filesystem::path& path,
    int& outWidth,
    int& outHeight,
    std::vector<std::uint8_t>& outRgbaTopToBottom)
{
    int w = 0, h = 0, ch = 0;
    unsigned char* pixels = stbi_load(path.string().c_str(), &w, &h, &ch, STBI_rgb_alpha);
    if (!pixels || w <= 0 || h <= 0)
    {
        if (pixels)
            stbi_image_free(pixels);
        return false;
    }
    const std::size_t byteCount = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    outWidth = w;
    outHeight = h;
    outRgbaTopToBottom.resize(byteCount);
    std::memcpy(outRgbaTopToBottom.data(), pixels, byteCount);
    stbi_image_free(pixels);
    return true;
}
