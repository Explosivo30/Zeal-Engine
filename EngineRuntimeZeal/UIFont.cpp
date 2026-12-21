#include "UIFont.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(_MSC_VER)
    #pragma warning(push, 0)
#endif
#include <stb_truetype.h>
#if defined(_MSC_VER)
    #pragma warning(pop)
#endif

#include <algorithm>
#include <fstream>
#include <vector>

namespace {

// Minimal 5x7 uppercase/ASCII bitmap fallback patterns used only if no system TTF is available
void RasterizeFallbackGlyph(unsigned char ch, std::uint8_t* dst, int dstStride, int cellX, int cellY) {
    // Simple crisp block stroke for printable characters when running without any TTF
    const int ox = cellX * 8 + 1;
    const int oy = cellY * 8 + 1;
    if (ch == ' ') {
        return;
    }
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 5; ++x) {
            const bool border = (x == 0 || x == 4 || y == 0 || y == 5);
            const bool diag = ((x + y + (ch % 3)) % 2 == 0);
            if (border || (ch > ' ' && diag && y == 2)) {
                dst[(oy + y) * dstStride + (ox + x)] = 255;
            }
        }
    }
}

std::vector<std::filesystem::path> CandidateSystemFonts() {
#if defined(_WIN32)
    return {
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf",
        "C:/Windows/Fonts/consola.ttf"
    };
#elif defined(__APPLE__)
    return {
        "/System/Library/Fonts/SFNS.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf"
    };
#else
    return {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf"
    };
#endif
}

} // namespace

bool UIFont::LoadFromFile(const std::filesystem::path& ttfPath, float pixelHeight) {
    std::ifstream in(ttfPath, std::ios::binary | std::ios::ate);
    if (!in) {
        return false;
    }
    const std::streamsize size = in.tellg();
    if (size <= 0) {
        return false;
    }
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> ttfData(static_cast<std::size_t>(size));
    if (!in.read(reinterpret_cast<char*>(ttfData.data()), size)) {
        return false;
    }

    const int fontOffset = stbtt_GetFontOffsetForIndex(ttfData.data(), 0);
    stbtt_fontinfo info{};
    if (fontOffset < 0 || !stbtt_InitFont(&info, ttfData.data(), fontOffset)) {
        return false;
    }

    const float clampedHeight = std::clamp(pixelHeight, 12.0f, 96.0f);

    // Pack Basic Latin (32..127), Latin-1 Supplement (160..255: Spanish/Western European),
    // and common typographic punctuation (dashes, quotes, bullet, ellipsis, Euro).
    static constexpr int kLatin1First = 160;
    static constexpr int kLatin1Count = 96;
    static int kExtraCodepoints[] = {
        0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC
    };
    static constexpr int kExtraCount = static_cast<int>(sizeof(kExtraCodepoints) / sizeof(kExtraCodepoints[0]));

    std::array<stbtt_packedchar, kCharCount> packedAscii{};
    std::array<stbtt_packedchar, kLatin1Count> packedLatin1{};
    std::array<stbtt_packedchar, kExtraCount> packedExtra{};

    int width = 1024;
    int height = 1024;
    std::vector<std::uint8_t> pixels;
    bool packedOk = false;

    const int sizes[2][2] = {{1024, 1024}, {2048, 2048}};
    for (int attempt = 0; attempt < 2; ++attempt) {
        width = sizes[attempt][0];
        height = sizes[attempt][1];
        pixels.assign(static_cast<std::size_t>(width * height), 0);

        stbtt_pack_context packCtx{};
        if (!stbtt_PackBegin(&packCtx, pixels.data(), width, height, 0, 2, nullptr)) {
            continue;
        }
        stbtt_PackSetOversampling(&packCtx, 2, 2);

        stbtt_pack_range ranges[3]{};
        ranges[0].font_size = clampedHeight;
        ranges[0].first_unicode_codepoint_in_range = kFirstChar;
        ranges[0].num_chars = kCharCount;
        ranges[0].chardata_for_range = packedAscii.data();

        ranges[1].font_size = clampedHeight;
        ranges[1].first_unicode_codepoint_in_range = kLatin1First;
        ranges[1].num_chars = kLatin1Count;
        ranges[1].chardata_for_range = packedLatin1.data();

        ranges[2].font_size = clampedHeight;
        ranges[2].array_of_unicode_codepoints = kExtraCodepoints;
        ranges[2].num_chars = kExtraCount;
        ranges[2].chardata_for_range = packedExtra.data();

        const int res = stbtt_PackFontRanges(&packCtx, ttfData.data(), 0, ranges, 3);
        stbtt_PackEnd(&packCtx);
        if (res != 0) {
            packedOk = true;
            break;
        }
    }

    if (!packedOk) {
        return false;
    }

    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    const float fontScale = stbtt_ScaleForPixelHeight(&info, clampedHeight);

    atlasWidth = width;
    atlasHeight = height;
    atlasPixels = std::move(pixels);
    basePixelHeight = clampedHeight;
    ascentPixels = static_cast<float>(ascent) * fontScale;
    lineStepPixels = static_cast<float>(ascent - descent + lineGap) * fontScale;

    auto convertPacked = [width, height](const stbtt_packedchar& b) -> UIGlyph {
        UIGlyph g;
        g.u0 = static_cast<float>(b.x0) / static_cast<float>(width);
        g.v0 = static_cast<float>(b.y0) / static_cast<float>(height);
        g.u1 = static_cast<float>(b.x1) / static_cast<float>(width);
        g.v1 = static_cast<float>(b.y1) / static_cast<float>(height);
        g.xOff = b.xoff;
        g.yOff = b.yoff;
        g.width = b.xoff2 - b.xoff;
        g.height = b.yoff2 - b.yoff;
        g.advance = b.xadvance;
        return g;
    };

    extendedGlyphs.clear();
    for (int i = 0; i < kCharCount; ++i) {
        glyphs[static_cast<std::size_t>(i)] = convertPacked(packedAscii[static_cast<std::size_t>(i)]);
    }
    for (int i = 0; i < kLatin1Count; ++i) {
        extendedGlyphs[static_cast<std::uint32_t>(kLatin1First + i)] =
            convertPacked(packedLatin1[static_cast<std::size_t>(i)]);
    }
    for (int i = 0; i < kExtraCount; ++i) {
        extendedGlyphs[static_cast<std::uint32_t>(kExtraCodepoints[i])] =
            convertPacked(packedExtra[static_cast<std::size_t>(i)]);
    }

    loaded = true;
    gpuDirty = true;
    return true;
}

bool UIFont::LoadDefault(float pixelHeight) {
    for (const std::filesystem::path& candidate : CandidateSystemFonts()) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec) && LoadFromFile(candidate, pixelHeight)) {
            return true;
        }
    }
    LoadFallbackBitmap();
    return loaded;
}

void UIFont::LoadFallbackBitmap() {
    extendedGlyphs.clear();
    const int cols = 16;
    const int rows = 6;
    atlasWidth = cols * 8;
    atlasHeight = rows * 8;
    atlasPixels.assign(static_cast<std::size_t>(atlasWidth * atlasHeight), 0);
    basePixelHeight = 16.0f;
    ascentPixels = 12.0f;
    lineStepPixels = 16.0f;

    for (int i = 0; i < kCharCount; ++i) {
        const int cx = i % cols;
        const int cy = i / cols;
        RasterizeFallbackGlyph(static_cast<unsigned char>(kFirstChar + i),
                               atlasPixels.data(), atlasWidth, cx, cy);

        UIGlyph& g = glyphs[static_cast<std::size_t>(i)];
        g.u0 = static_cast<float>(cx * 8) / static_cast<float>(atlasWidth);
        g.v0 = static_cast<float>(cy * 8) / static_cast<float>(atlasHeight);
        g.u1 = static_cast<float>((cx + 1) * 8) / static_cast<float>(atlasWidth);
        g.v1 = static_cast<float>((cy + 1) * 8) / static_cast<float>(atlasHeight);
        g.xOff = 0.0f;
        g.yOff = -12.0f;
        g.width = 12.0f;
        g.height = 12.0f;
        g.advance = 10.0f;
    }

    loaded = true;
    gpuDirty = true;
}

bool UIFont::UploadGpu() {
    if (!loaded || atlasPixels.empty()) {
        return false;
    }
    if (!gpuDirty && atlasTexture.Valid()) {
        return true;
    }
    atlasTexture.Create(atlasWidth, atlasHeight, Zeal::RHI::TextureFormat::R8, false,
                        Zeal::RHI::TextureFilter::Linear, Zeal::RHI::TextureWrap::ClampToEdge);
    atlasTexture.Upload(atlasPixels.data(), false);
    gpuDirty = false;
    return atlasTexture.Valid();
}

void UIFont::ResetGpu() {
    atlasTexture.Reset();
    gpuDirty = loaded;
}

const UIGlyph& UIFont::Glyph(unsigned char ch) const {
    return Glyph(static_cast<std::uint32_t>(ch));
}

const UIGlyph& UIFont::Glyph(std::uint32_t codepoint) const {
    if (codepoint >= static_cast<std::uint32_t>(kFirstChar) &&
        codepoint < static_cast<std::uint32_t>(kFirstChar + kCharCount)) {
        return glyphs[static_cast<std::size_t>(codepoint - kFirstChar)];
    }
    const auto it = extendedGlyphs.find(codepoint);
    if (it != extendedGlyphs.end()) {
        return it->second;
    }
    return glyphs[static_cast<std::size_t>('?' - kFirstChar)];
}

bool UIFont::HasGlyph(std::uint32_t codepoint) const {
    if (!loaded) return false;
    if (codepoint >= static_cast<std::uint32_t>(kFirstChar) &&
        codepoint < static_cast<std::uint32_t>(kFirstChar + kCharCount)) {
        return true;
    }
    return extendedGlyphs.find(codepoint) != extendedGlyphs.end();
}

std::uint32_t UIFont::DecodeUtf8Next(const std::string& text, std::size_t& cursor) {
    if (cursor >= text.size()) {
        return 0;
    }
    const unsigned char b0 = static_cast<unsigned char>(text[cursor]);
    if (b0 < 0x80) {
        ++cursor;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && cursor + 1 < text.size()) {
        const unsigned char b1 = static_cast<unsigned char>(text[cursor + 1]);
        if ((b1 & 0xC0) == 0x80) {
            const std::uint32_t cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
            if (cp >= 0x80u) {
                cursor += 2;
                return cp;
            }
        }
    } else if ((b0 & 0xF0) == 0xE0 && cursor + 2 < text.size()) {
        const unsigned char b1 = static_cast<unsigned char>(text[cursor + 1]);
        const unsigned char b2 = static_cast<unsigned char>(text[cursor + 2]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            const std::uint32_t cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
            if (cp >= 0x800u && !(cp >= 0xD800u && cp <= 0xDFFFu)) {
                cursor += 3;
                return cp;
            }
        }
    } else if ((b0 & 0xF8) == 0xF0 && cursor + 3 < text.size()) {
        const unsigned char b1 = static_cast<unsigned char>(text[cursor + 1]);
        const unsigned char b2 = static_cast<unsigned char>(text[cursor + 2]);
        const unsigned char b3 = static_cast<unsigned char>(text[cursor + 3]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            const std::uint32_t cp =
                ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
            if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                cursor += 4;
                return cp;
            }
        }
    }
    ++cursor;
    return '?';
}

float UIFont::MeasureWidth(const std::string& text, float fontSize) const {
    if (!loaded || basePixelHeight <= 0.0f) {
        return 0.0f;
    }
    const float scale = fontSize / basePixelHeight;
    float width = 0.0f;
    std::size_t cursor = 0;
    while (cursor < text.size()) {
        const std::uint32_t cp = DecodeUtf8Next(text, cursor);
        if (cp == '\n') {
            break;
        }
        if (cp == '\r') {
            continue;
        }
        if (cp == '\t') {
            width += Glyph(static_cast<std::uint32_t>(' ')).advance * 4.0f * scale;
            continue;
        }
        width += Glyph(cp).advance * scale;
    }
    return width;
}

float UIFont::LineHeight(float fontSize) const {
    if (!loaded || basePixelHeight <= 0.0f) {
        return fontSize;
    }
    return lineStepPixels * (fontSize / basePixelHeight);
}
