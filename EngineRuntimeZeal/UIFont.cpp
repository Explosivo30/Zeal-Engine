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

    stbtt_fontinfo info{};
    if (!stbtt_InitFont(&info, ttfData.data(), stbtt_GetFontOffsetForIndex(ttfData.data(), 0))) {
        return false;
    }

    const int width = 512;
    const int height = 512;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width * height), 0);
    std::array<stbtt_bakedchar, kCharCount> baked{};

    const float clampedHeight = std::clamp(pixelHeight, 12.0f, 96.0f);
    const int bakeRes = stbtt_BakeFontBitmap(ttfData.data(), 0, clampedHeight,
                                             pixels.data(), width, height,
                                             kFirstChar, kCharCount, baked.data());
    if (bakeRes == 0) {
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

    for (int i = 0; i < kCharCount; ++i) {
        const stbtt_bakedchar& b = baked[static_cast<std::size_t>(i)];
        UIGlyph& g = glyphs[static_cast<std::size_t>(i)];
        g.u0 = static_cast<float>(b.x0) / static_cast<float>(width);
        g.v0 = static_cast<float>(b.y0) / static_cast<float>(height);
        g.u1 = static_cast<float>(b.x1) / static_cast<float>(width);
        g.v1 = static_cast<float>(b.y1) / static_cast<float>(height);
        g.xOff = b.xoff;
        g.yOff = b.yoff;
        g.width = static_cast<float>(b.x1 - b.x0);
        g.height = static_cast<float>(b.y1 - b.y0);
        g.advance = b.xadvance;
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
    if (ch < kFirstChar || ch >= (kFirstChar + kCharCount)) {
        return glyphs[static_cast<std::size_t>('?' - kFirstChar)];
    }
    return glyphs[static_cast<std::size_t>(ch - kFirstChar)];
}

float UIFont::MeasureWidth(const std::string& text, float fontSize) const {
    if (!loaded || basePixelHeight <= 0.0f) {
        return 0.0f;
    }
    const float scale = fontSize / basePixelHeight;
    float width = 0.0f;
    for (unsigned char ch : text) {
        if (ch == '\n') {
            break;
        }
        width += Glyph(ch).advance * scale;
    }
    return width;
}

float UIFont::LineHeight(float fontSize) const {
    if (!loaded || basePixelHeight <= 0.0f) {
        return fontSize;
    }
    return lineStepPixels * (fontSize / basePixelHeight);
}
