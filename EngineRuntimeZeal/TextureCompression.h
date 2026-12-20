#pragma once

#include "EngineExport.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

enum class CompressedFormat : std::uint8_t
{
    None = 0,
    BC1, // 6:1 opaque / 1-bit alpha (8 bytes per 4x4 block)
    BC5, // 4:1 vs RGBA8 two-channel normal map RG (16 bytes per 4x4 block)
    BC7  // 4:1 high-quality RGBA (16 bytes per 4x4 block)
};

struct Ktx2MipLevel
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> data;
};

struct Ktx2Texture
{
    CompressedFormat format = CompressedFormat::BC7;
    bool sRGB = true;
    int width = 0;
    int height = 0;
    std::vector<Ktx2MipLevel> mips;

    std::size_t TotalByteSize() const
    {
        std::size_t total = 0;
        for (const Ktx2MipLevel& m : mips)
            total += m.data.size();
        return total;
    }
};

struct Ktx2HeaderInfo
{
    CompressedFormat format = CompressedFormat::None;
    bool sRGB = false;
    int width = 0;
    int height = 0;
    int mipCount = 0;
    std::size_t vramBytes = 0;
};

ENGINE_API std::size_t ComputeCompressedMipByteSize(int width, int height, CompressedFormat format);
ENGINE_API const char* CompressedFormatName(CompressedFormat format);

// Encodes and decodes single RGBA8 mip surfaces using BC1, BC5, or BC7 (Mode 6)
ENGINE_API std::vector<std::uint8_t> EncodeRgbaToBCn(const std::uint8_t* rgba, int width, int height, CompressedFormat format);
ENGINE_API std::vector<std::uint8_t> DecodeBCnToRgba(const std::uint8_t* blocks, int width, int height, CompressedFormat format);

// Builds a complete mipmap chain compressed to BC1, BC5, or BC7
ENGINE_API Ktx2Texture CompressRgbaToKtx2(const std::uint8_t* rgba,
    int width,
    int height,
    CompressedFormat format,
    bool sRGB,
    bool generateMipmaps = true);

// Khronos KTX2 binary file I/O (atomic write)
ENGINE_API bool SaveKtx2(const Ktx2Texture& texture, const std::filesystem::path& path);
ENGINE_API std::optional<Ktx2Texture> LoadKtx2(const std::filesystem::path& path);
ENGINE_API std::optional<Ktx2HeaderInfo> ProbeKtx2Header(const std::filesystem::path& path);

// Convenience pipeline: loads a PNG/JPG/TGA/BMP image from disk and writes a compressed .ktx2 file
ENGINE_API bool CompressImageFileToKtx2(const std::filesystem::path& srcImagePath,
    const std::filesystem::path& dstKtx2Path,
    CompressedFormat format,
    bool sRGB,
    bool generateMipmaps = true);
