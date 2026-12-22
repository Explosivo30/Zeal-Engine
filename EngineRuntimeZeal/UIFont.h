#pragma once

#include "ZealConstants.h"
#include "EngineExport.h"
#include "RHI.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

struct UIGlyph {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    float xOff = 0.0f;
    float yOff = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float advance = 0.0f;
};

// Baked UTF-8 glyph atlas (ASCII + Latin-1 Supplement + common punctuation) using stb_truetype
// with an embedded bitmap fallback for headless or fontless runs.
class UIFont {
public:
    ENGINE_API bool LoadFromFile(const std::filesystem::path& ttfPath, float pixelHeight = 48.0f);
    ENGINE_API bool LoadDefault(float pixelHeight = 48.0f);
    ENGINE_API void LoadFallbackBitmap();

    ENGINE_API bool UploadGpu();
    ENGINE_API void ResetGpu();

    ENGINE_API const UIGlyph& Glyph(unsigned char ch) const;
    ENGINE_API const UIGlyph& Glyph(std::uint32_t codepoint) const;
    ENGINE_API bool HasGlyph(std::uint32_t codepoint) const;
    ENGINE_API static std::uint32_t DecodeUtf8Next(const std::string& text, std::size_t& cursor);

    ENGINE_API float MeasureWidth(const std::string& text, float fontSize) const;
    ENGINE_API float LineHeight(float fontSize) const;

    float BaseSize() const { return basePixelHeight; }
    float Ascent() const { return ascentPixels; }
    bool IsLoaded() const { return loaded; }
    bool HasGpuTexture() const { return atlasTexture.Valid(); }
    const Zeal::RHI::Texture2D& AtlasTexture() const { return atlasTexture; }

private:
    static constexpr int kFirstChar = 32;
    static constexpr int kCharCount = 96;

    std::array<UIGlyph, kCharCount> glyphs{};
    std::unordered_map<std::uint32_t, UIGlyph> extendedGlyphs;
    std::vector<std::uint8_t> atlasPixels;
    int atlasWidth = 0;
    int atlasHeight = 0;
    float basePixelHeight = ZealConstants::UIFont::DefaultBasePixelHeight;
    float ascentPixels = ZealConstants::UIFont::DefaultAscentPixels;
    float lineStepPixels = ZealConstants::UIFont::DefaultLineStepPixels;
    bool loaded = false;
    bool gpuDirty = false;
    Zeal::RHI::Texture2D atlasTexture;
};
