#include "TextureCompression.h"
#include "Platform.h"

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace
{
    constexpr std::uint8_t kKtx2Magic[12] = {
        0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
    };

    // Khronos Vulkan format enums stored in KTX2 header
    constexpr std::uint32_t kVkFormatBC1RgbaUnorm = 133u;
    constexpr std::uint32_t kVkFormatBC1RgbaSrgb  = 134u;
    constexpr std::uint32_t kVkFormatBC5Unorm     = 141u;
    constexpr std::uint32_t kVkFormatBC7Unorm     = 145u;
    constexpr std::uint32_t kVkFormatBC7Srgb      = 146u;

    // Exact Khronos BC7 4-bit index interpolation weights
    constexpr int kBc7Weights4[16] = {
        0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64
    };

    std::uint32_t ToVkFormat(CompressedFormat fmt, bool sRGB)
    {
        switch (fmt)
        {
        case CompressedFormat::BC1: return sRGB ? kVkFormatBC1RgbaSrgb : kVkFormatBC1RgbaUnorm;
        case CompressedFormat::BC5: return kVkFormatBC5Unorm;
        case CompressedFormat::BC7: return sRGB ? kVkFormatBC7Srgb : kVkFormatBC7Unorm;
        case CompressedFormat::None: break;
        }
        return 0u;
    }

    bool FromVkFormat(std::uint32_t vkFmt, CompressedFormat& outFmt, bool& outSrgb)
    {
        switch (vkFmt)
        {
        case kVkFormatBC1RgbaUnorm: outFmt = CompressedFormat::BC1; outSrgb = false; return true;
        case kVkFormatBC1RgbaSrgb:  outFmt = CompressedFormat::BC1; outSrgb = true;  return true;
        case kVkFormatBC5Unorm:     outFmt = CompressedFormat::BC5; outSrgb = false; return true;
        case kVkFormatBC7Unorm:     outFmt = CompressedFormat::BC7; outSrgb = false; return true;
        case kVkFormatBC7Srgb:      outFmt = CompressedFormat::BC7; outSrgb = true;  return true;
        default: return false;
        }
    }

    std::uint16_t PackRgb565(std::uint8_t r, std::uint8_t g, std::uint8_t b)
    {
        return static_cast<std::uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }

    void UnpackRgb565(std::uint16_t c, std::uint8_t out[3])
    {
        const int r = (c >> 11) & 31;
        const int g = (c >> 5) & 63;
        const int b = c & 31;
        out[0] = static_cast<std::uint8_t>((r << 3) | (r >> 2));
        out[1] = static_cast<std::uint8_t>((g << 2) | (g >> 4));
        out[2] = static_cast<std::uint8_t>((b << 3) | (b >> 2));
    }

    void ExtractBlock4x4(const std::uint8_t* rgba, int w, int h, int bx, int by, std::uint8_t block[16][4])
    {
        for (int ty = 0; ty < 4; ++ty)
        {
            const int py = std::min(by * 4 + ty, h - 1);
            for (int tx = 0; tx < 4; ++tx)
            {
                const int px = std::min(bx * 4 + tx, w - 1);
                const std::size_t idx = (static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px)) * 4u;
                std::memcpy(block[ty * 4 + tx], rgba + idx, 4u);
            }
        }
    }

    void EncodeBc1Block(const std::uint8_t block[16][4], std::uint8_t out[8])
    {
        bool hasTransparent = false;
        std::uint8_t minC[3] = { 255, 255, 255 };
        std::uint8_t maxC[3] = { 0, 0, 0 };
        bool anyOpaque = false;

        for (int i = 0; i < 16; ++i)
        {
            if (block[i][3] < 128)
            {
                hasTransparent = true;
                continue;
            }
            anyOpaque = true;
            for (int c = 0; c < 3; ++c)
            {
                minC[c] = std::min(minC[c], block[i][c]);
                maxC[c] = std::max(maxC[c], block[i][c]);
            }
        }

        if (!anyOpaque)
        {
            // All transparent block (c0 <= c1, every index = 3)
            std::memset(out, 0, 4);
            std::memset(out + 4, 0xFF, 4);
            return;
        }

        // Mild bounding-box inset reduces quantization error on gradients
        for (int c = 0; c < 3; ++c)
        {
            const int inset = (static_cast<int>(maxC[c]) - static_cast<int>(minC[c])) >> 4;
            minC[c] = static_cast<std::uint8_t>(std::min(255, static_cast<int>(minC[c]) + inset));
            maxC[c] = static_cast<std::uint8_t>(std::max(0, static_cast<int>(maxC[c]) - inset));
        }

        std::uint16_t c0 = PackRgb565(maxC[0], maxC[1], maxC[2]);
        std::uint16_t c1 = PackRgb565(minC[0], minC[1], minC[2]);

        if (hasTransparent)
        {
            if (c0 > c1) std::swap(c0, c1);
        }
        else
        {
            if (c0 < c1) std::swap(c0, c1);
        }

        std::uint8_t pal[4][3]{};
        UnpackRgb565(c0, pal[0]);
        UnpackRgb565(c1, pal[1]);
        const int opaqueCount = hasTransparent ? 3 : 4;
        if (hasTransparent || c0 <= c1)
        {
            for (int c = 0; c < 3; ++c)
            {
                pal[2][c] = static_cast<std::uint8_t>((static_cast<int>(pal[0][c]) + static_cast<int>(pal[1][c])) / 2);
                pal[3][c] = 0;
            }
        }
        else
        {
            for (int c = 0; c < 3; ++c)
            {
                pal[2][c] = static_cast<std::uint8_t>((2 * static_cast<int>(pal[0][c]) + static_cast<int>(pal[1][c]) + 1) / 3);
                pal[3][c] = static_cast<std::uint8_t>((static_cast<int>(pal[0][c]) + 2 * static_cast<int>(pal[1][c]) + 1) / 3);
            }
        }

        std::uint32_t indices = 0u;
        for (int i = 0; i < 16; ++i)
        {
            std::uint32_t best = 0u;
            if (hasTransparent && block[i][3] < 128)
            {
                best = 3u;
            }
            else if (c0 == c1 && !hasTransparent)
            {
                best = 0u;
            }
            else
            {
                int bestErr = std::numeric_limits<int>::max();
                for (int p = 0; p < opaqueCount; ++p)
                {
                    const int dr = static_cast<int>(block[i][0]) - static_cast<int>(pal[p][0]);
                    const int dg = static_cast<int>(block[i][1]) - static_cast<int>(pal[p][1]);
                    const int db = static_cast<int>(block[i][2]) - static_cast<int>(pal[p][2]);
                    const int err = dr * dr + dg * dg + db * db;
                    if (err < bestErr)
                    {
                        bestErr = err;
                        best = static_cast<std::uint32_t>(p);
                    }
                }
            }
            indices |= (best << (i * 2));
        }

        std::memcpy(out + 0, &c0, 2);
        std::memcpy(out + 2, &c1, 2);
        std::memcpy(out + 4, &indices, 4);
    }

    void DecodeBc1Block(const std::uint8_t in[8], std::uint8_t out[16][4])
    {
        std::uint16_t c0 = 0, c1 = 0;
        std::uint32_t indices = 0;
        std::memcpy(&c0, in + 0, 2);
        std::memcpy(&c1, in + 2, 2);
        std::memcpy(&indices, in + 4, 4);

        std::uint8_t pal[4][4]{};
        UnpackRgb565(c0, pal[0]); pal[0][3] = 255;
        UnpackRgb565(c1, pal[1]); pal[1][3] = 255;
        if (c0 > c1)
        {
            for (int c = 0; c < 3; ++c)
            {
                pal[2][c] = static_cast<std::uint8_t>((2 * static_cast<int>(pal[0][c]) + static_cast<int>(pal[1][c]) + 1) / 3);
                pal[3][c] = static_cast<std::uint8_t>((static_cast<int>(pal[0][c]) + 2 * static_cast<int>(pal[1][c]) + 1) / 3);
            }
            pal[2][3] = 255;
            pal[3][3] = 255;
        }
        else
        {
            for (int c = 0; c < 3; ++c)
                pal[2][c] = static_cast<std::uint8_t>((static_cast<int>(pal[0][c]) + static_cast<int>(pal[1][c])) / 2);
            pal[2][3] = 255;
            std::memset(pal[3], 0, 4);
        }

        for (int i = 0; i < 16; ++i)
        {
            const std::uint32_t idx = (indices >> (i * 2)) & 3u;
            std::memcpy(out[i], pal[idx], 4);
        }
    }

    void EncodeBc4Channel(const std::uint8_t values[16], std::uint8_t out[8])
    {
        std::uint8_t minV = 255;
        std::uint8_t maxV = 0;
        for (int i = 0; i < 16; ++i)
        {
            minV = std::min(minV, values[i]);
            maxV = std::max(maxV, values[i]);
        }

        out[0] = maxV;
        out[1] = minV;
        if (maxV == minV)
        {
            std::memset(out + 2, 0, 6);
            return;
        }

        int pal[8];
        pal[0] = maxV;
        pal[1] = minV;
        for (int k = 1; k <= 6; ++k)
            pal[k + 1] = ((7 - k) * static_cast<int>(maxV) + k * static_cast<int>(minV) + 3) / 7;

        std::uint64_t bits = 0u;
        for (int i = 0; i < 16; ++i)
        {
            int bestIdx = 0;
            int bestErr = std::numeric_limits<int>::max();
            for (int p = 0; p < 8; ++p)
            {
                const int err = std::abs(static_cast<int>(values[i]) - pal[p]);
                if (err < bestErr)
                {
                    bestErr = err;
                    bestIdx = p;
                }
            }
            bits |= (static_cast<std::uint64_t>(bestIdx) << (i * 3));
        }

        for (int b = 0; b < 6; ++b)
            out[2 + b] = static_cast<std::uint8_t>((bits >> (b * 8)) & 0xFFu);
    }

    void DecodeBc4Channel(const std::uint8_t in[8], std::uint8_t out[16])
    {
        const int r0 = in[0];
        const int r1 = in[1];
        int pal[8];
        pal[0] = r0;
        pal[1] = r1;
        if (r0 > r1)
        {
            for (int k = 1; k <= 6; ++k)
                pal[k + 1] = ((7 - k) * r0 + k * r1 + 3) / 7;
        }
        else
        {
            for (int k = 1; k <= 4; ++k)
                pal[k + 1] = ((5 - k) * r0 + k * r1 + 2) / 5;
            pal[6] = 0;
            pal[7] = 255;
        }

        std::uint64_t bits = 0u;
        for (int b = 0; b < 6; ++b)
            bits |= (static_cast<std::uint64_t>(in[2 + b]) << (b * 8));

        for (int i = 0; i < 16; ++i)
            out[i] = static_cast<std::uint8_t>(pal[(bits >> (i * 3)) & 7u]);
    }

    void EncodeBc5Block(const std::uint8_t block[16][4], std::uint8_t out[16])
    {
        std::uint8_t r[16], g[16];
        for (int i = 0; i < 16; ++i)
        {
            r[i] = block[i][0];
            g[i] = block[i][1];
        }
        EncodeBc4Channel(r, out + 0);
        EncodeBc4Channel(g, out + 8);
    }

    void DecodeBc5Block(const std::uint8_t in[16], std::uint8_t out[16][4])
    {
        std::uint8_t r[16], g[16];
        DecodeBc4Channel(in + 0, r);
        DecodeBc4Channel(in + 8, g);
        for (int i = 0; i < 16; ++i)
        {
            const float nx = (static_cast<float>(r[i]) / 255.0f) * 2.0f - 1.0f;
            const float ny = (static_cast<float>(g[i]) / 255.0f) * 2.0f - 1.0f;
            const float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
            out[i][0] = r[i];
            out[i][1] = g[i];
            out[i][2] = static_cast<std::uint8_t>(std::clamp((nz * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            out[i][3] = 255;
        }
    }

    struct BitWriter
    {
        std::uint8_t* dst = nullptr;
        int pos = 0;

        void Write(std::uint32_t value, int count)
        {
            for (int b = 0; b < count; ++b)
            {
                if ((value >> b) & 1u)
                    dst[pos >> 3] |= static_cast<std::uint8_t>(1u << (pos & 7));
                ++pos;
            }
        }
    };

    struct BitReader
    {
        const std::uint8_t* src = nullptr;
        int pos = 0;

        std::uint32_t Read(int count)
        {
            std::uint32_t val = 0u;
            for (int b = 0; b < count; ++b)
            {
                if ((src[pos >> 3] >> (pos & 7)) & 1u)
                    val |= (1u << b);
                ++pos;
            }
            return val;
        }
    };

    void QuantizeMode6Endpoint(const std::uint8_t target[4], std::uint32_t outQ7[4], std::uint32_t& outPbit, int outRec[4])
    {
        int bestErr = std::numeric_limits<int>::max();
        std::uint32_t bestP = 0u;
        std::uint32_t bestQ[4]{};
        int bestRec[4]{};

        for (std::uint32_t p = 0u; p <= 1u; ++p)
        {
            int err = 0;
            std::uint32_t q[4]{};
            int rec[4]{};
            for (int c = 0; c < 4; ++c)
            {
                const int shifted = std::clamp((static_cast<int>(target[c]) - static_cast<int>(p) + 1) >> 1, 0, 127);
                q[c] = static_cast<std::uint32_t>(shifted);
                rec[c] = (shifted << 1) | static_cast<int>(p);
                const int d = rec[c] - static_cast<int>(target[c]);
                err += d * d;
            }
            if (err < bestErr)
            {
                bestErr = err;
                bestP = p;
                std::memcpy(bestQ, q, sizeof(bestQ));
                std::memcpy(bestRec, rec, sizeof(bestRec));
            }
        }

        outPbit = bestP;
        std::memcpy(outQ7, bestQ, sizeof(bestQ));
        std::memcpy(outRec, bestRec, sizeof(bestRec));
    }

    // Encodes a 4x4 RGBA block into BC7 Mode 6 (single subset, RGBA 7.7.7.7 + p-bits + 4-bit indices)
    void EncodeBc7Mode6Block(const std::uint8_t block[16][4], std::uint8_t out[16])
    {
        std::memset(out, 0, 16);

        // Compute 4D mean and covariance principal axis (handles arbitrary negative channel correlations)
        float mean[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        for (int i = 0; i < 16; ++i)
            for (int c = 0; c < 4; ++c)
                mean[c] += static_cast<float>(block[i][c]);
        for (int c = 0; c < 4; ++c)
            mean[c] *= (1.0f / 16.0f);

        float cov[4][4]{};
        for (int i = 0; i < 16; ++i)
        {
            float d[4];
            for (int c = 0; c < 4; ++c)
                d[c] = static_cast<float>(block[i][c]) - mean[c];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    cov[r][c] += d[r] * d[c];
        }

        // Seed power iteration with the highest-variance channel vector
        float axis[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
        float maxDiag = -1.0f;
        int bestSeed = 0;
        for (int c = 0; c < 4; ++c)
        {
            if (cov[c][c] > maxDiag)
            {
                maxDiag = cov[c][c];
                bestSeed = c;
            }
        }
        if (maxDiag > 1e-4f)
        {
            for (int c = 0; c < 4; ++c)
                axis[c] = cov[bestSeed][c];
            for (int iter = 0; iter < 4; ++iter)
            {
                float next[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        next[r] += cov[r][c] * axis[c];
                float lenSq = 0.0f;
                for (int c = 0; c < 4; ++c) lenSq += next[c] * next[c];
                if (lenSq < 1e-6f) break;
                const float invLen = 1.0f / std::sqrt(lenSq);
                for (int c = 0; c < 4; ++c) axis[c] = next[c] * invLen;
            }
        }

        std::uint8_t end0[4]{};
        std::uint8_t end1[4]{};
        if (maxDiag < 1e-4f)
        {
            std::memcpy(end0, block[0], 4);
            std::memcpy(end1, block[0], 4);
        }
        else
        {
            float minProj = std::numeric_limits<float>::max();
            float maxProj = std::numeric_limits<float>::lowest();
            for (int i = 0; i < 16; ++i)
            {
                float proj = 0.0f;
                for (int c = 0; c < 4; ++c)
                    proj += (static_cast<float>(block[i][c]) - mean[c]) * axis[c];
                minProj = std::min(minProj, proj);
                maxProj = std::max(maxProj, proj);
            }
            for (int c = 0; c < 4; ++c)
            {
                end0[c] = static_cast<std::uint8_t>(std::clamp(std::round(mean[c] + axis[c] * minProj), 0.0f, 255.0f));
                end1[c] = static_cast<std::uint8_t>(std::clamp(std::round(mean[c] + axis[c] * maxProj), 0.0f, 255.0f));
            }
        }

        std::uint32_t q0[4]{}, q1[4]{}, p0 = 0u, p1 = 0u;
        int rec0[4]{}, rec1[4]{};
        std::uint32_t indices[16]{};

        // Quantize endpoints, assign indices, and perform one least-squares endpoint refinement pass
        for (int pass = 0; pass < 2; ++pass)
        {
            QuantizeMode6Endpoint(end0, q0, p0, rec0);
            QuantizeMode6Endpoint(end1, q1, p1, rec1);

            int pal[16][4]{};
            for (int m = 0; m < 16; ++m)
            {
                const int w = kBc7Weights4[m];
                for (int c = 0; c < 4; ++c)
                    pal[m][c] = ((64 - w) * rec0[c] + w * rec1[c] + 32) >> 6;
            }

            for (int i = 0; i < 16; ++i)
            {
                int bestErr = std::numeric_limits<int>::max();
                std::uint32_t best = 0u;
                for (int m = 0; m < 16; ++m)
                {
                    int err = 0;
                    for (int c = 0; c < 4; ++c)
                    {
                        const int d = static_cast<int>(block[i][c]) - pal[m][c];
                        err += d * d;
                    }
                    if (err < bestErr)
                    {
                        bestErr = err;
                        best = static_cast<std::uint32_t>(m);
                    }
                }
                indices[i] = best;
            }

            if (pass == 0)
            {
                float aa = 0.0f, ab = 0.0f, bb = 0.0f;
                float ax[4]{}, bx[4]{};
                for (int i = 0; i < 16; ++i)
                {
                    const float w1 = static_cast<float>(kBc7Weights4[indices[i]]) * (1.0f / 64.0f);
                    const float w0 = 1.0f - w1;
                    aa += w0 * w0;
                    ab += w0 * w1;
                    bb += w1 * w1;
                    for (int c = 0; c < 4; ++c)
                    {
                        const float v = static_cast<float>(block[i][c]);
                        ax[c] += w0 * v;
                        bx[c] += w1 * v;
                    }
                }
                const float det = aa * bb - ab * ab;
                if (std::fabs(det) > 1e-4f)
                {
                    const float invDet = 1.0f / det;
                    for (int c = 0; c < 4; ++c)
                    {
                        const float e0f = (bb * ax[c] - ab * bx[c]) * invDet;
                        const float e1f = (aa * bx[c] - ab * ax[c]) * invDet;
                        end0[c] = static_cast<std::uint8_t>(std::clamp(std::round(e0f), 0.0f, 255.0f));
                        end1[c] = static_cast<std::uint8_t>(std::clamp(std::round(e1f), 0.0f, 255.0f));
                    }
                }
            }
        }

        // Anchor index 0 omits its MSB (must be 0..7); swap endpoints and flip indices if >= 8
        if (indices[0] >= 8u)
        {
            for (int c = 0; c < 4; ++c)
                std::swap(q0[c], q1[c]);
            std::swap(p0, p1);
            for (int i = 0; i < 16; ++i)
                indices[i] = 15u - indices[i];
        }

        BitWriter w{ out, 0 };
        w.Write(0x40u, 7); // Mode 6 identifier (bits 0..5 = 0, bit 6 = 1)
        for (int c = 0; c < 4; ++c)
        {
            w.Write(q0[c], 7);
            w.Write(q1[c], 7);
        }
        w.Write(p0, 1);
        w.Write(p1, 1);
        w.Write(indices[0], 3);
        for (int i = 1; i < 16; ++i)
            w.Write(indices[i], 4);
    }

    void DecodeBc7Mode6Block(const std::uint8_t in[16], std::uint8_t out[16][4])
    {
        BitReader r{ in, 0 };
        const std::uint32_t mode = r.Read(7);
        if (mode != 0x40u)
        {
            std::memset(out, 0, 64);
            return;
        }

        int e0[4]{}, e1[4]{};
        for (int c = 0; c < 4; ++c)
        {
            e0[c] = static_cast<int>(r.Read(7)) << 1;
            e1[c] = static_cast<int>(r.Read(7)) << 1;
        }
        const int p0 = static_cast<int>(r.Read(1));
        const int p1 = static_cast<int>(r.Read(1));
        for (int c = 0; c < 4; ++c)
        {
            e0[c] |= p0;
            e1[c] |= p1;
        }

        std::uint32_t indices[16]{};
        indices[0] = r.Read(3);
        for (int i = 1; i < 16; ++i)
            indices[i] = r.Read(4);

        for (int i = 0; i < 16; ++i)
        {
            const int w = kBc7Weights4[indices[i]];
            for (int c = 0; c < 4; ++c)
                out[i][c] = static_cast<std::uint8_t>(((64 - w) * e0[c] + w * e1[c] + 32) >> 6);
        }
    }

    std::vector<std::uint8_t> DownsampleMip2x(const std::uint8_t* src, int srcW, int srcH, int& dstW, int& dstH, bool isNormalMap)
    {
        dstW = std::max(srcW >> 1, 1);
        dstH = std::max(srcH >> 1, 1);
        std::vector<std::uint8_t> dst(static_cast<std::size_t>(dstW) * static_cast<std::size_t>(dstH) * 4u, 0);

        for (int y = 0; y < dstH; ++y)
        {
            const int sy0 = std::min(y * 2, srcH - 1);
            const int sy1 = std::min(y * 2 + 1, srcH - 1);
            for (int x = 0; x < dstW; ++x)
            {
                const int sx0 = std::min(x * 2, srcW - 1);
                const int sx1 = std::min(x * 2 + 1, srcW - 1);
                const int coords[4][2] = { { sx0, sy0 }, { sx1, sy0 }, { sx0, sy1 }, { sx1, sy1 } };

                const std::size_t dIdx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(dstW) + static_cast<std::size_t>(x)) * 4u;
                if (isNormalMap)
                {
                    float nx = 0.0f, ny = 0.0f, nz = 0.0f;
                    for (int k = 0; k < 4; ++k)
                    {
                        const std::size_t sIdx = (static_cast<std::size_t>(coords[k][1]) * static_cast<std::size_t>(srcW) + static_cast<std::size_t>(coords[k][0])) * 4u;
                        nx += (static_cast<float>(src[sIdx + 0]) / 255.0f) * 2.0f - 1.0f;
                        ny += (static_cast<float>(src[sIdx + 1]) / 255.0f) * 2.0f - 1.0f;
                        nz += (static_cast<float>(src[sIdx + 2]) / 255.0f) * 2.0f - 1.0f;
                    }
                    const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len > 1e-5f) { nx /= len; ny /= len; nz /= len; }
                    else { nx = 0.0f; ny = 0.0f; nz = 1.0f; }
                    dst[dIdx + 0] = static_cast<std::uint8_t>(std::clamp((nx * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                    dst[dIdx + 1] = static_cast<std::uint8_t>(std::clamp((ny * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                    dst[dIdx + 2] = static_cast<std::uint8_t>(std::clamp((nz * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                    dst[dIdx + 3] = 255;
                }
                else
                {
                    int sum[4] = { 0, 0, 0, 0 };
                    for (int k = 0; k < 4; ++k)
                    {
                        const std::size_t sIdx = (static_cast<std::size_t>(coords[k][1]) * static_cast<std::size_t>(srcW) + static_cast<std::size_t>(coords[k][0])) * 4u;
                        for (int c = 0; c < 4; ++c)
                            sum[c] += src[sIdx + c];
                    }
                    for (int c = 0; c < 4; ++c)
                        dst[dIdx + c] = static_cast<std::uint8_t>((sum[c] + 2) >> 2);
                }
            }
        }
        return dst;
    }

    struct Ktx2RawHeader
    {
        std::uint8_t identifier[12];
        std::uint32_t vkFormat;
        std::uint32_t typeSize;
        std::uint32_t pixelWidth;
        std::uint32_t pixelHeight;
        std::uint32_t pixelDepth;
        std::uint32_t layerCount;
        std::uint32_t faceCount;
        std::uint32_t levelCount;
        std::uint32_t supercompressionScheme;
        std::uint32_t dfdByteOffset;
        std::uint32_t dfdByteLength;
        std::uint32_t kvdByteOffset;
        std::uint32_t kvdByteLength;
        std::uint64_t sgdByteOffset;
        std::uint64_t sgdByteLength;
    };
    static_assert(sizeof(Ktx2RawHeader) == 80, "KTX2 binary header must be 80 bytes");

    struct Ktx2LevelIndexEntry
    {
        std::uint64_t byteOffset;
        std::uint64_t byteLength;
        std::uint64_t uncompressedByteLength;
    };
    static_assert(sizeof(Ktx2LevelIndexEntry) == 24, "KTX2 level index entry must be 24 bytes");

    std::size_t AlignUp16(std::size_t v)
    {
        return (v + 15u) & ~static_cast<std::size_t>(15u);
    }
}

std::size_t ComputeCompressedMipByteSize(int width, int height, CompressedFormat format)
{
    const std::size_t bw = static_cast<std::size_t>((std::max(width, 1) + 3) / 4);
    const std::size_t bh = static_cast<std::size_t>((std::max(height, 1) + 3) / 4);
    const std::size_t blockBytes = (format == CompressedFormat::BC1) ? 8u
        : (format == CompressedFormat::BC5 || format == CompressedFormat::BC7) ? 16u
        : 0u;
    return bw * bh * blockBytes;
}

const char* CompressedFormatName(CompressedFormat format)
{
    switch (format)
    {
    case CompressedFormat::BC1: return "BC1 (DXT1)";
    case CompressedFormat::BC5: return "BC5 (RG Normal)";
    case CompressedFormat::BC7: return "BC7 (RGBA)";
    case CompressedFormat::None: break;
    }
    return "RGBA8";
}

std::vector<std::uint8_t> EncodeRgbaToBCn(const std::uint8_t* rgba, int width, int height, CompressedFormat format)
{
    if (!rgba || width <= 0 || height <= 0 || format == CompressedFormat::None)
        return {};

    const int blocksX = (width + 3) / 4;
    const int blocksY = (height + 3) / 4;
    const std::size_t blockBytes = (format == CompressedFormat::BC1) ? 8u : 16u;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(blocksX) * static_cast<std::size_t>(blocksY) * blockBytes, 0);

    std::uint8_t block[16][4]{};
    for (int by = 0; by < blocksY; ++by)
    {
        for (int bx = 0; bx < blocksX; ++bx)
        {
            ExtractBlock4x4(rgba, width, height, bx, by, block);
            std::uint8_t* dst = out.data() + (static_cast<std::size_t>(by) * static_cast<std::size_t>(blocksX) + static_cast<std::size_t>(bx)) * blockBytes;
            if (format == CompressedFormat::BC1)
                EncodeBc1Block(block, dst);
            else if (format == CompressedFormat::BC5)
                EncodeBc5Block(block, dst);
            else if (format == CompressedFormat::BC7)
                EncodeBc7Mode6Block(block, dst);
        }
    }
    return out;
}

std::vector<std::uint8_t> DecodeBCnToRgba(const std::uint8_t* blocks, int width, int height, CompressedFormat format)
{
    if (!blocks || width <= 0 || height <= 0 || format == CompressedFormat::None)
        return {};

    const int blocksX = (width + 3) / 4;
    const int blocksY = (height + 3) / 4;
    const std::size_t blockBytes = (format == CompressedFormat::BC1) ? 8u : 16u;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 0);

    std::uint8_t decoded[16][4]{};
    for (int by = 0; by < blocksY; ++by)
    {
        for (int bx = 0; bx < blocksX; ++bx)
        {
            const std::uint8_t* src = blocks + (static_cast<std::size_t>(by) * static_cast<std::size_t>(blocksX) + static_cast<std::size_t>(bx)) * blockBytes;
            if (format == CompressedFormat::BC1)
                DecodeBc1Block(src, decoded);
            else if (format == CompressedFormat::BC5)
                DecodeBc5Block(src, decoded);
            else if (format == CompressedFormat::BC7)
                DecodeBc7Mode6Block(src, decoded);

            for (int ty = 0; ty < 4; ++ty)
            {
                const int py = by * 4 + ty;
                if (py >= height) break;
                for (int tx = 0; tx < 4; ++tx)
                {
                    const int px = bx * 4 + tx;
                    if (px >= width) break;
                    const std::size_t dIdx = (static_cast<std::size_t>(py) * static_cast<std::size_t>(width) + static_cast<std::size_t>(px)) * 4u;
                    std::memcpy(out.data() + dIdx, decoded[ty * 4 + tx], 4u);
                }
            }
        }
    }
    return out;
}

Ktx2Texture CompressRgbaToKtx2(const std::uint8_t* rgba,
    int width,
    int height,
    CompressedFormat format,
    bool sRGB,
    bool generateMipmaps)
{
    Ktx2Texture tex;
    if (!rgba || width <= 0 || height <= 0 || format == CompressedFormat::None)
        return tex;

    tex.format = format;
    tex.sRGB = (format == CompressedFormat::BC5) ? false : sRGB;
    tex.width = width;
    tex.height = height;

    const bool isNormalMap = (format == CompressedFormat::BC5);
    std::vector<std::uint8_t> curPixels(rgba, rgba + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    int curW = width;
    int curH = height;

    while (true)
    {
        Ktx2MipLevel mip;
        mip.width = curW;
        mip.height = curH;
        mip.data = EncodeRgbaToBCn(curPixels.data(), curW, curH, format);
        tex.mips.push_back(std::move(mip));

        if (!generateMipmaps || (curW == 1 && curH == 1))
            break;

        int nextW = 1, nextH = 1;
        curPixels = DownsampleMip2x(curPixels.data(), curW, curH, nextW, nextH, isNormalMap);
        curW = nextW;
        curH = nextH;
    }

    return tex;
}

bool SaveKtx2(const Ktx2Texture& texture, const std::filesystem::path& path)
{
    if (texture.width <= 0 || texture.height <= 0 || texture.mips.empty() || texture.format == CompressedFormat::None)
        return false;

    const std::uint32_t vkFmt = ToVkFormat(texture.format, texture.sRGB);
    if (vkFmt == 0u)
        return false;

    const std::size_t levelCount = texture.mips.size();
    const std::size_t indexOffset = sizeof(Ktx2RawHeader);
    const std::size_t indexBytes = levelCount * sizeof(Ktx2LevelIndexEntry);
    std::size_t cursor = AlignUp16(indexOffset + indexBytes);

    // KTX2 stores level index mip 0..N-1 with mip images 16-byte aligned
    std::vector<Ktx2LevelIndexEntry> levelIndex(levelCount);
    for (std::size_t i = 0; i < levelCount; ++i)
    {
        const std::size_t len = texture.mips[i].data.size();
        levelIndex[i].byteOffset = static_cast<std::uint64_t>(cursor);
        levelIndex[i].byteLength = static_cast<std::uint64_t>(len);
        levelIndex[i].uncompressedByteLength = static_cast<std::uint64_t>(len);
        cursor = AlignUp16(cursor + len);
    }

    Ktx2RawHeader header{};
    std::memcpy(header.identifier, kKtx2Magic, 12);
    header.vkFormat = vkFmt;
    header.typeSize = 1u;
    header.pixelWidth = static_cast<std::uint32_t>(texture.width);
    header.pixelHeight = static_cast<std::uint32_t>(texture.height);
    header.pixelDepth = 0u;
    header.layerCount = 0u;
    header.faceCount = 1u;
    header.levelCount = static_cast<std::uint32_t>(levelCount);
    header.supercompressionScheme = 0u;

    std::string bytes(cursor, '\0');
    std::memcpy(bytes.data(), &header, sizeof(header));
    std::memcpy(bytes.data() + indexOffset, levelIndex.data(), indexBytes);
    for (std::size_t i = 0; i < levelCount; ++i)
    {
        if (!texture.mips[i].data.empty())
            std::memcpy(bytes.data() + levelIndex[i].byteOffset, texture.mips[i].data.data(), texture.mips[i].data.size());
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

std::optional<Ktx2HeaderInfo> ProbeKtx2Header(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;

    Ktx2RawHeader header{};
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in || std::memcmp(header.identifier, kKtx2Magic, 12) != 0)
        return std::nullopt;

    CompressedFormat fmt = CompressedFormat::None;
    bool sRGB = false;
    if (!FromVkFormat(header.vkFormat, fmt, sRGB) || header.supercompressionScheme != 0u)
        return std::nullopt;
    if (header.pixelWidth == 0u || header.pixelHeight == 0u || header.levelCount == 0u || header.levelCount > 16u)
        return std::nullopt;

    std::vector<Ktx2LevelIndexEntry> levelIndex(header.levelCount);
    in.read(reinterpret_cast<char*>(levelIndex.data()), static_cast<std::streamsize>(levelIndex.size() * sizeof(Ktx2LevelIndexEntry)));
    if (!in)
        return std::nullopt;

    Ktx2HeaderInfo info;
    info.format = fmt;
    info.sRGB = sRGB;
    info.width = static_cast<int>(header.pixelWidth);
    info.height = static_cast<int>(header.pixelHeight);
    info.mipCount = static_cast<int>(header.levelCount);
    for (const Ktx2LevelIndexEntry& entry : levelIndex)
        info.vramBytes += static_cast<std::size_t>(entry.byteLength);
    return info;
}

std::optional<Ktx2Texture> LoadKtx2(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;

    Ktx2RawHeader header{};
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in || std::memcmp(header.identifier, kKtx2Magic, 12) != 0)
        return std::nullopt;

    CompressedFormat fmt = CompressedFormat::None;
    bool sRGB = false;
    if (!FromVkFormat(header.vkFormat, fmt, sRGB) || header.supercompressionScheme != 0u)
        return std::nullopt;
    if (header.pixelWidth == 0u || header.pixelHeight == 0u || header.levelCount == 0u || header.levelCount > 16u)
        return std::nullopt;

    std::vector<Ktx2LevelIndexEntry> levelIndex(header.levelCount);
    in.read(reinterpret_cast<char*>(levelIndex.data()), static_cast<std::streamsize>(levelIndex.size() * sizeof(Ktx2LevelIndexEntry)));
    if (!in)
        return std::nullopt;

    Ktx2Texture tex;
    tex.format = fmt;
    tex.sRGB = sRGB;
    tex.width = static_cast<int>(header.pixelWidth);
    tex.height = static_cast<int>(header.pixelHeight);
    tex.mips.reserve(header.levelCount);

    for (std::uint32_t m = 0; m < header.levelCount; ++m)
    {
        const int mw = std::max(tex.width >> static_cast<int>(m), 1);
        const int mh = std::max(tex.height >> static_cast<int>(m), 1);
        const std::size_t expectedBytes = ComputeCompressedMipByteSize(mw, mh, fmt);
        if (levelIndex[m].byteLength != expectedBytes)
            return std::nullopt;

        Ktx2MipLevel mip;
        mip.width = mw;
        mip.height = mh;
        mip.data.resize(expectedBytes);
        in.seekg(static_cast<std::streamoff>(levelIndex[m].byteOffset), std::ios::beg);
        in.read(reinterpret_cast<char*>(mip.data.data()), static_cast<std::streamsize>(expectedBytes));
        if (!in)
            return std::nullopt;
        tex.mips.push_back(std::move(mip));
    }
    return tex;
}

bool CompressImageFileToKtx2(const std::filesystem::path& srcImagePath,
    const std::filesystem::path& dstKtx2Path,
    CompressedFormat format,
    bool sRGB,
    bool generateMipmaps)
{
    int w = 0, h = 0, ch = 0;
    unsigned char* pixels = stbi_load(srcImagePath.string().c_str(), &w, &h, &ch, STBI_rgb_alpha);
    if (!pixels || w <= 0 || h <= 0)
    {
        if (pixels) stbi_image_free(pixels);
        return false;
    }

    const Ktx2Texture compressed = CompressRgbaToKtx2(pixels, w, h, format, sRGB, generateMipmaps);
    stbi_image_free(pixels);
    return SaveKtx2(compressed, dstKtx2Path);
}
