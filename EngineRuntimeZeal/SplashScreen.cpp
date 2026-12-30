#include "SplashScreen.h"
#include "Debug.h"

#include <GL/glew.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;

namespace Zeal {

namespace {

constexpr float kPi = 3.14159265358979323846f;

glm::vec4 ToVec4(const std::array<float, 4>& c) noexcept {
    return glm::vec4(c[0], c[1], c[2], c[3]);
}

fs::path ResolveSplashAssetPath(const fs::path& gameRoot, const std::string& assetPath) {
    if (assetPath.empty()) return {};
    const fs::path raw = fs::u8path(assetPath);
    if (raw.is_absolute()) {
        return fs::is_regular_file(raw) ? raw : fs::path{};
    }
    const fs::path direct = gameRoot / raw;
    if (fs::is_regular_file(direct)) return direct;
    const fs::path underAssets = gameRoot / "Assets" / raw;
    if (fs::is_regular_file(underAssets)) return underAssets;
    return {};
}

} // namespace

SplashRectResult ComputeSplashImageLayout(
    float boxX, float boxY, float boxW, float boxH,
    int imgW, int imgH,
    SplashScaleMode mode) noexcept {
    SplashRectResult r;
    r.x = boxX;
    r.y = boxY;
    r.width = boxW;
    r.height = boxH;

    if (imgW <= 0 || imgH <= 0 || boxW <= 0.0f || boxH <= 0.0f) {
        return r;
    }

    const float imgAspect = static_cast<float>(imgW) / static_cast<float>(imgH);
    const float boxAspect = boxW / boxH;

    switch (mode) {
    case SplashScaleMode::Stretch:
        break;
    case SplashScaleMode::Native: {
        const float w = static_cast<float>(imgW);
        const float h = static_cast<float>(imgH);
        r.x = boxX + (boxW - w) * 0.5f;
        r.y = boxY + (boxH - h) * 0.5f;
        r.width = w;
        r.height = h;
        break;
    }
    case SplashScaleMode::Contain: {
        if (imgAspect > boxAspect) {
            const float h = boxW / imgAspect;
            r.y = boxY + (boxH - h) * 0.5f;
            r.height = h;
        } else {
            const float w = boxH * imgAspect;
            r.x = boxX + (boxW - w) * 0.5f;
            r.width = w;
        }
        break;
    }
    case SplashScaleMode::Cover: {
        if (imgAspect > boxAspect) {
            const float keepU = boxAspect / imgAspect;
            const float margin = (1.0f - keepU) * 0.5f;
            r.u0 = margin;
            r.u1 = 1.0f - margin;
        } else {
            const float keepV = imgAspect / boxAspect;
            const float margin = (1.0f - keepV) * 0.5f;
            r.v0 = margin;
            r.v1 = 1.0f - margin;
        }
        break;
    }
    }
    return r;
}

SplashScreenRenderer::~SplashScreenRenderer() {
    Shutdown();
}

SplashScreenRenderer::LoadedTexture SplashScreenRenderer::LoadImageTexture(
    const fs::path& gameRoot, const std::string& assetPath) {
    LoadedTexture out;
    const fs::path fullPath = ResolveSplashAssetPath(gameRoot, assetPath);
    if (fullPath.empty()) return out;

    int w = 0, h = 0, ch = 0;
    stbi_set_flip_vertically_on_load(0);
    unsigned char* pixels = stbi_load(fullPath.string().c_str(), &w, &h, &ch, STBI_rgb_alpha);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        Debug::LogWarning(("SplashScreen: could not decode image: " + fullPath.u8string()).c_str());
        return out;
    }

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    stbi_image_free(pixels);

    out.handle = id;
    out.width = w;
    out.height = h;
    return out;
}

void SplashScreenRenderer::DestroyTexture(LoadedTexture& tex) {
    if (tex.handle != 0 && glDeleteTextures != nullptr) {
        GLuint id = tex.handle;
        glDeleteTextures(1, &id);
    }
    tex = LoadedTexture{};
}

bool SplashScreenRenderer::Initialize(const fs::path& shadersRoot,
                                      const fs::path& gameRoot,
                                      const SplashScreenConfig& splashConfig) {
    Shutdown();
    config = splashConfig;

    try {
        shader.Load(shadersRoot / "GameUI.vert", shadersRoot / "GameUI.frag");
    } catch (const std::exception& e) {
        Debug::LogWarning((std::string("SplashScreenRenderer shader load failed: ") + e.what()).c_str());
        return false;
    }

    vertexCapacity = 2048;
    vertexBuffer.Create(vertexCapacity * sizeof(Vertex), nullptr, Zeal::RHI::BufferUsage::Stream);

    glCreateVertexArrays(1, &vao);
    glVertexArrayVertexBuffer(vao, 0, vertexBuffer.Handle(), 0, static_cast<GLsizei>(sizeof(Vertex)));

    const auto bindAttr = [&](GLuint idx, GLint count, std::size_t offset) {
        glEnableVertexArrayAttrib(vao, idx);
        glVertexArrayAttribFormat(vao, idx, count, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offset));
        glVertexArrayAttribBinding(vao, idx, 0);
    };

    bindAttr(0, 2, offsetof(Vertex, pos));
    bindAttr(1, 2, offsetof(Vertex, uv));
    bindAttr(2, 4, offsetof(Vertex, color));
    bindAttr(3, 4, offsetof(Vertex, localRect));
    bindAttr(4, 4, offsetof(Vertex, params));
    bindAttr(5, 4, offsetof(Vertex, borderColor));

    font.LoadDefault(48.0f);
    font.UploadGpu();

    if (!config.backgroundImage.empty()) {
        backgroundTex = LoadImageTexture(gameRoot, config.backgroundImage);
    }
    if (!config.logoImage.empty()) {
        logoTex = LoadImageTexture(gameRoot, config.logoImage);
    }

    initialized = true;
    return true;
}

void SplashScreenRenderer::Shutdown() {
    DestroyTexture(backgroundTex);
    DestroyTexture(logoTex);
    if (vao != 0 && glDeleteVertexArrays != nullptr) {
        GLuint id = vao;
        glDeleteVertexArrays(1, &id);
        vao = 0;
    }
    vertexBuffer.Reset();
    shader.Reset();
    font.ResetGpu();
    vertexCapacity = 0;
    initialized = false;
}

void SplashScreenRenderer::EmitQuad(float x, float y, float w, float h,
                                    const glm::vec4& uvRect,
                                    const glm::vec4& color,
                                    float cornerRadius,
                                    float borderWidth,
                                    const glm::vec4& borderColor,
                                    float mode,
                                    std::uint32_t textureHandle) {
    if (w <= 0.0f || h <= 0.0f || color.a <= 0.001f) return;

    const std::size_t startVert = vertices.size();
    const glm::vec4 params(cornerRadius, borderWidth, mode, 0.0f);

    const Vertex v0{ { x,     y     }, { uvRect.x, uvRect.y }, color, { 0.0f, 0.0f, w, h }, params, borderColor };
    const Vertex v1{ { x + w, y     }, { uvRect.z, uvRect.y }, color, { w,    0.0f, w, h }, params, borderColor };
    const Vertex v2{ { x + w, y + h }, { uvRect.z, uvRect.w }, color, { w,    h,    w, h }, params, borderColor };
    const Vertex v3{ { x,     y + h }, { uvRect.x, uvRect.w }, color, { 0.0f, h,    w, h }, params, borderColor };

    vertices.push_back(v0);
    vertices.push_back(v1);
    vertices.push_back(v2);
    vertices.push_back(v0);
    vertices.push_back(v2);
    vertices.push_back(v3);

    if (!batches.empty() && batches.back().texture == textureHandle) {
        batches.back().vertexCount += 6;
    } else {
        batches.push_back({ textureHandle, startVert, 6 });
    }
}

void SplashScreenRenderer::EmitTextCentered(const std::string& text,
                                            float centerX,
                                            float topY,
                                            float fontSize,
                                            const glm::vec4& color) {
    if (text.empty() || !font.HasGpuTexture() || color.a <= 0.001f) return;

    const float scale = fontSize / std::max(1.0f, font.BaseSize());
    const float lineWidth = font.MeasureWidth(text, fontSize);
    float cursorX = centerX - lineWidth * 0.5f;
    const float baselineY = topY + font.Ascent() * scale;
    const std::uint32_t atlasHandle = font.AtlasTexture().Handle();

    std::size_t idx = 0;
    while (idx < text.size()) {
        const std::uint32_t cp = UIFont::DecodeUtf8Next(text, idx);
        const UIGlyph& g = font.Glyph(cp);
        const float gx = cursorX + g.xOff * scale;
        const float gy = baselineY + g.yOff * scale;
        const float gw = g.width * scale;
        const float gh = g.height * scale;
        if (gw > 0.0f && gh > 0.0f) {
            EmitQuad(gx, gy, gw, gh,
                     { g.u0, g.v0, g.u1, g.v1 },
                     color, 0.0f, 0.0f, glm::vec4(0.0f),
                     2.0f, atlasHandle);
        }
        cursorX += g.advance * scale;
    }
}

void SplashScreenRenderer::Flush(int viewportWidth, int viewportHeight) {
    if (!initialized || vertices.empty() || viewportWidth <= 0 || viewportHeight <= 0) {
        vertices.clear();
        batches.clear();
        return;
    }

    if (vertices.size() > vertexCapacity) {
        vertexCapacity = std::max(vertices.size(), vertexCapacity * 2);
        vertexBuffer.Create(vertexCapacity * sizeof(Vertex), nullptr, Zeal::RHI::BufferUsage::Stream);
        glVertexArrayVertexBuffer(vao, 0, vertexBuffer.Handle(), 0, static_cast<GLsizei>(sizeof(Vertex)));
    }
    vertexBuffer.Update(0, vertices.size() * sizeof(Vertex), vertices.data());

    glViewport(0, 0, viewportWidth, viewportHeight);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    shader.Bind();
    shader.SetVec2("uViewport", glm::vec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)));
    shader.SetInt("uTexture", 0);
    glBindVertexArray(vao);

    for (const Batch& b : batches) {
        if (b.texture != 0) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, b.texture);
        }
        glDrawArrays(GL_TRIANGLES, static_cast<GLint>(b.firstVertex), static_cast<GLsizei>(b.vertexCount));
    }

    glBindVertexArray(0);
    glUseProgram(0);
    glEnable(GL_DEPTH_TEST);

    vertices.clear();
    batches.clear();
}

void SplashScreenRenderer::Render(int viewportWidth,
                                  int viewportHeight,
                                  float elapsedSeconds,
                                  float progress,
                                  bool isIndeterminate,
                                  const char* phaseName,
                                  float fadeAlpha) {
    if (viewportWidth <= 0 || viewportHeight <= 0) return;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, viewportWidth, viewportHeight);
    const glm::vec4 bgColor = ToVec4(config.backgroundColor);
    glClearColor(bgColor.r, bgColor.g, bgColor.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!initialized) return;

    vertices.clear();
    batches.clear();

    const float W = static_cast<float>(viewportWidth);
    const float H = static_cast<float>(viewportHeight);
    const float minDim = std::min(W, H);

    // 1. Background image
    if (backgroundTex.handle != 0) {
        const SplashRectResult bg = ComputeSplashImageLayout(
            0.0f, 0.0f, W, H, backgroundTex.width, backgroundTex.height, config.backgroundScaleMode);
        EmitQuad(bg.x, bg.y, bg.width, bg.height,
                 { bg.u0, bg.v0, bg.u1, bg.v1 },
                 glm::vec4(1.0f), 0.0f, 0.0f, glm::vec4(0.0f),
                 1.0f, backgroundTex.handle);
    }

    // 2. Logo image
    if (logoTex.handle != 0) {
        const float boxW = std::clamp(config.logoSize[0], 0.02f, 1.0f) * W;
        const float boxH = std::clamp(config.logoSize[1], 0.02f, 1.0f) * H;
        const float boxX = config.logoPosition[0] * W - boxW * 0.5f;
        const float boxY = config.logoPosition[1] * H - boxH * 0.5f;
        const SplashRectResult lr = ComputeSplashImageLayout(
            boxX, boxY, boxW, boxH, logoTex.width, logoTex.height, config.logoScaleMode);
        EmitQuad(lr.x, lr.y, lr.width, lr.height,
                 { lr.u0, lr.v0, lr.u1, lr.v1 },
                 glm::vec4(1.0f), 0.0f, 0.0f, glm::vec4(0.0f),
                 1.0f, logoTex.handle);
    }

    // 3. Progress bar
    const float barW = std::clamp(config.progressBarSize[0], 0.05f, 0.95f) * W;
    const float barH = std::max(4.0f, std::clamp(config.progressBarSize[1], 0.004f, 0.12f) * H);
    const float barX = config.progressBarPosition[0] * W - barW * 0.5f;
    const float barY = config.progressBarPosition[1] * H - barH * 0.5f;
    const float barRadius = barH * 0.5f;

    if (config.showProgressBar) {
        EmitQuad(barX, barY, barW, barH,
                 { 0.0f, 0.0f, 1.0f, 1.0f },
                 ToVec4(config.progressTrackColor),
                 barRadius, 0.0f, glm::vec4(0.0f), 0.0f, 0);

        const glm::vec4 fillCol = ToVec4(config.progressFillColor);
        if (isIndeterminate) {
            const float segW = barW * 0.28f;
            const float cycle = std::fmod(elapsedSeconds * 0.85f, 1.0f);
            const float segX = barX + (barW - segW) * (0.5f - 0.5f * std::cos(cycle * 2.0f * kPi));
            EmitQuad(segX, barY, segW, barH,
                     { 0.0f, 0.0f, 1.0f, 1.0f },
                     fillCol, barRadius, 0.0f, glm::vec4(0.0f), 0.0f, 0);
        } else {
            const float clamped = std::clamp(progress, 0.0f, 1.0f);
            const float fillW = std::max(clamped > 0.001f ? barH : 0.0f, barW * clamped);
            if (fillW > 0.0f) {
                EmitQuad(barX, barY, std::min(fillW, barW), barH,
                         { 0.0f, 0.0f, 1.0f, 1.0f },
                         fillCol, barRadius, 0.0f, glm::vec4(0.0f), 0.0f, 0);
            }
        }
    }

    // 4. Animated spinner
    const float textScale = std::clamp(minDim / 720.0f, 0.75f, 1.75f);
    const float scaledTextSize = std::clamp(config.textSize * textScale, 12.0f, 72.0f);
    const float spinnerY = barY - scaledTextSize * 2.4f;
    if (config.showSpinner) {
        const glm::vec4 spinCol = ToVec4(config.spinnerColor);
        const float cx = W * 0.5f;
        const float cy = spinnerY;
        const float radius = std::max(10.0f, minDim * 0.022f);

        if (config.spinnerStyle == SplashSpinnerStyle::Ring) {
            constexpr int kSegments = 12;
            const float headAngle = elapsedSeconds * 4.5f;
            for (int i = 0; i < kSegments; ++i) {
                const float angle = headAngle - static_cast<float>(i) * (2.0f * kPi / static_cast<float>(kSegments));
                const float fade = std::pow(1.0f - static_cast<float>(i) / static_cast<float>(kSegments), 1.8f);
                const float dotSize = std::max(3.0f, radius * 0.28f * (0.65f + 0.35f * fade));
                const float dx = cx + std::cos(angle) * radius - dotSize * 0.5f;
                const float dy = cy + std::sin(angle) * radius - dotSize * 0.5f;
                EmitQuad(dx, dy, dotSize, dotSize,
                         { 0.0f, 0.0f, 1.0f, 1.0f },
                         glm::vec4(spinCol.r, spinCol.g, spinCol.b, spinCol.a * (0.12f + 0.88f * fade)),
                         dotSize * 0.5f, 0.0f, glm::vec4(0.0f), 0.0f, 0);
            }
        } else if (config.spinnerStyle == SplashSpinnerStyle::Dots) {
            constexpr int kDots = 3;
            const float spacing = radius * 1.15f;
            for (int i = 0; i < kDots; ++i) {
                const float phase = elapsedSeconds * 5.0f - static_cast<float>(i) * 0.85f;
                const float pulse = 0.5f + 0.5f * std::sin(phase);
                const float dotSize = std::max(5.0f, radius * (0.45f + 0.35f * pulse));
                const float dx = cx + (static_cast<float>(i) - 1.0f) * spacing - dotSize * 0.5f;
                const float dy = cy - pulse * radius * 0.35f - dotSize * 0.5f;
                EmitQuad(dx, dy, dotSize, dotSize,
                         { 0.0f, 0.0f, 1.0f, 1.0f },
                         glm::vec4(spinCol.r, spinCol.g, spinCol.b, spinCol.a * (0.35f + 0.65f * pulse)),
                         dotSize * 0.5f, 0.0f, glm::vec4(0.0f), 0.0f, 0);
            }
        } else {
            // Pulse ring
            const float wave = std::fmod(elapsedSeconds * 1.35f, 1.0f);
            const float r1 = radius * (0.55f + 0.85f * wave);
            const float a1 = (1.0f - wave) * spinCol.a;
            EmitQuad(cx - r1, cy - r1, r1 * 2.0f, r1 * 2.0f,
                     { 0.0f, 0.0f, 1.0f, 1.0f },
                     glm::vec4(spinCol.r, spinCol.g, spinCol.b, a1 * 0.25f),
                     r1, 2.5f, glm::vec4(spinCol.r, spinCol.g, spinCol.b, a1), 0.0f, 0);
            const float core = radius * 0.35f;
            EmitQuad(cx - core, cy - core, core * 2.0f, core * 2.0f,
                     { 0.0f, 0.0f, 1.0f, 1.0f },
                     spinCol, core, 0.0f, glm::vec4(0.0f), 0.0f, 0);
        }
    }

    // 5. Loading text & optional phase subtitle
    const glm::vec4 textCol = ToVec4(config.textColor);
    const float textTopY = barY - scaledTextSize * 1.45f;
    if (!config.loadingText.empty()) {
        EmitTextCentered(config.loadingText, W * 0.5f, textTopY, scaledTextSize, textCol);
    }
    if (config.showPhaseText && phaseName != nullptr && phaseName[0] != '\0') {
        const float subSize = std::max(11.0f, scaledTextSize * 0.68f);
        const float subY = barY + barH + subSize * 0.55f;
        EmitTextCentered(phaseName, W * 0.5f, subY, subSize,
                         glm::vec4(textCol.r, textCol.g, textCol.b, textCol.a * 0.72f));
    }

    // 6. Fade overlay (fade in from black / background tint)
    const float clampedFade = std::clamp(fadeAlpha, 0.0f, 1.0f);
    if (clampedFade > 0.001f) {
        EmitQuad(0.0f, 0.0f, W, H,
                 { 0.0f, 0.0f, 1.0f, 1.0f },
                 glm::vec4(0.0f, 0.0f, 0.0f, clampedFade),
                 0.0f, 0.0f, glm::vec4(0.0f), 0.0f, 0);
    }

    Flush(viewportWidth, viewportHeight);
}

void SplashScreenRenderer::RenderFadeOverlay(int viewportWidth,
                                             int viewportHeight,
                                             float overlayAlpha) {
    const float clamped = std::clamp(overlayAlpha, 0.0f, 1.0f);
    if (!initialized || clamped <= 0.001f || viewportWidth <= 0 || viewportHeight <= 0) return;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    vertices.clear();
    batches.clear();
    const glm::vec4 bg = ToVec4(config.backgroundColor);
    EmitQuad(0.0f, 0.0f, static_cast<float>(viewportWidth), static_cast<float>(viewportHeight),
             { 0.0f, 0.0f, 1.0f, 1.0f },
             glm::vec4(bg.r, bg.g, bg.b, clamped),
             0.0f, 0.0f, glm::vec4(0.0f), 0.0f, 0);
    Flush(viewportWidth, viewportHeight);
}

} // namespace Zeal
