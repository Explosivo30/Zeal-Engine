#include "UIRenderer.h"

#include "Assets.h"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>
#include <sstream>

namespace {

std::vector<std::string> SplitLines(const std::string& text, const UIFont& font, float fontSize, float maxWidth, bool wrap) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string paragraph;

    while (std::getline(stream, paragraph)) {
        if (!paragraph.empty() && paragraph.back() == '\r') {
            paragraph.pop_back();
        }
        if (!wrap || maxWidth <= 8.0f || font.MeasureWidth(paragraph, fontSize) <= maxWidth) {
            lines.push_back(paragraph);
            continue;
        }

        std::istringstream words(paragraph);
        std::string word;
        std::string current;
        while (words >> word) {
            const std::string candidate = current.empty() ? word : (current + " " + word);
            if (!current.empty() && font.MeasureWidth(candidate, fontSize) > maxWidth) {
                lines.push_back(current);
                current = word;
            } else {
                current = candidate;
            }
        }
        if (!current.empty()) {
            lines.push_back(current);
        }
    }

    if (lines.empty() && !text.empty()) {
        lines.push_back(text);
    }
    return lines;
}

} // namespace

UIRenderer::~UIRenderer() {
    Shutdown();
}

bool UIRenderer::Initialize(const std::filesystem::path& shadersRoot) {
    Shutdown();
    try {
        shader.Load(shadersRoot / "GameUI.vert", shadersRoot / "GameUI.frag");
    } catch (...) {
        return false;
    }

    vertexCapacity = 4096;
    vertexBuffer.Create(vertexCapacity * sizeof(UIVertex), nullptr, Zeal::RHI::BufferUsage::Stream);

    glCreateVertexArrays(1, &vao);
    glVertexArrayVertexBuffer(vao, 0, vertexBuffer.Handle(), 0, static_cast<GLsizei>(sizeof(UIVertex)));

    const auto bindAttr = [&](GLuint idx, GLint count, std::size_t offset) {
        glEnableVertexArrayAttrib(vao, idx);
        glVertexArrayAttribFormat(vao, idx, count, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offset));
        glVertexArrayAttribBinding(vao, idx, 0);
    };

    bindAttr(0, 2, offsetof(UIVertex, pos));
    bindAttr(1, 2, offsetof(UIVertex, uv));
    bindAttr(2, 4, offsetof(UIVertex, color));
    bindAttr(3, 4, offsetof(UIVertex, localRect));
    bindAttr(4, 4, offsetof(UIVertex, params));
    bindAttr(5, 4, offsetof(UIVertex, borderColor));

    defaultFont.LoadDefault(48.0f);
    defaultFont.UploadGpu();

    initialized = true;
    return true;
}

void UIRenderer::Shutdown() {
    if (vao != 0) {
        glDeleteVertexArrays(1, &vao);
        vao = 0;
    }
    vertexBuffer.Reset();
    shader.Reset();
    defaultFont.ResetGpu();
    loadedFonts.clear();
    failedFonts.clear();
    vertexCapacity = 0;
    initialized = false;
}

UIFont& UIRenderer::ResolveFont(const std::string& fontAsset, const AssetManager& assets) {
    if (fontAsset.empty()) {
        if (!defaultFont.HasGpuTexture()) {
            defaultFont.UploadGpu();
        }
        return defaultFont;
    }

    auto it = loadedFonts.find(fontAsset);
    if (it != loadedFonts.end()) {
        return *it->second;
    }
    if (failedFonts.find(fontAsset) != failedFonts.end()) {
        if (!defaultFont.HasGpuTexture()) {
            defaultFont.UploadGpu();
        }
        return defaultFont;
    }

    auto font = std::make_unique<UIFont>();
    std::filesystem::path resolved;
    try {
        resolved = assets.Path(fontAsset);
    } catch (const std::exception&) {
        resolved.clear();
    }
    std::error_code ec;
    if (resolved.empty() || !std::filesystem::is_regular_file(resolved, ec)) {
        resolved = std::filesystem::u8path(fontAsset);
    }

    if (font->LoadFromFile(resolved, 48.0f) && font->UploadGpu()) {
        UIFont& ref = *font;
        loadedFonts.emplace(fontAsset, std::move(font));
        return ref;
    }

    failedFonts.insert(fontAsset);
    if (!defaultFont.HasGpuTexture()) {
        defaultFont.UploadGpu();
    }
    return defaultFont;
}

void UIRenderer::EmitQuad(const UIRect& rect,
                          const glm::vec4& uvRect,
                          const glm::vec4& color,
                          float cornerRadius,
                          float borderWidth,
                          const glm::vec4& borderColor,
                          float mode,
                          std::uint32_t textureHandle) {
    if (rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }

    if (batches.empty() || batches.back().textureHandle != textureHandle) {
        batches.push_back({textureHandle, vertices.size(), 0});
    }

    const glm::vec4 params(cornerRadius, borderWidth, mode, 0.0f);
    const float x0 = rect.x;
    const float y0 = rect.y;
    const float x1 = rect.x + rect.width;
    const float y1 = rect.y + rect.height;

    const UIVertex v0{{x0, y0}, {uvRect.x, uvRect.y}, color, {0.0f, 0.0f, rect.width, rect.height}, params, borderColor};
    const UIVertex v1{{x1, y0}, {uvRect.z, uvRect.y}, color, {rect.width, 0.0f, rect.width, rect.height}, params, borderColor};
    const UIVertex v2{{x1, y1}, {uvRect.z, uvRect.w}, color, {rect.width, rect.height, rect.width, rect.height}, params, borderColor};
    const UIVertex v3{{x0, y1}, {uvRect.x, uvRect.w}, color, {0.0f, rect.height, rect.width, rect.height}, params, borderColor};

    vertices.push_back(v0);
    vertices.push_back(v1);
    vertices.push_back(v2);
    vertices.push_back(v0);
    vertices.push_back(v2);
    vertices.push_back(v3);

    batches.back().vertexCount += 6;
}

void UIRenderer::EmitText(const UIDrawCommand& cmd, const AssetManager& assets) {
    UIFont& font = ResolveFont(cmd.fontAsset, assets);
    if (!font.IsLoaded() || !font.HasGpuTexture()) {
        return;
    }

    const float scale = cmd.fontSize / std::max(1.0f, font.BaseSize());
    const float lineH = font.LineHeight(cmd.fontSize);
    const float ascent = font.Ascent() * scale;
    const std::vector<std::string> lines = SplitLines(cmd.text, font, cmd.fontSize, cmd.rect.width, cmd.wordWrap);
    if (lines.empty()) {
        return;
    }

    const float totalH = lineH * static_cast<float>(lines.size());
    float baselineY = cmd.rect.y + (cmd.rect.height - totalH) * 0.5f + ascent;
    const std::uint32_t texHandle = font.AtlasTexture().Handle();

    for (const std::string& line : lines) {
        const float lineW = font.MeasureWidth(line, cmd.fontSize);
        float penX = cmd.rect.x;
        if (cmd.alignment == UITextAlign::Center) {
            penX = cmd.rect.x + (cmd.rect.width - lineW) * 0.5f;
        } else if (cmd.alignment == UITextAlign::Right) {
            penX = cmd.rect.x + cmd.rect.width - lineW;
        }

        std::size_t cursor = 0;
        while (cursor < line.size()) {
            const std::uint32_t cp = UIFont::DecodeUtf8Next(line, cursor);
            if (cp == '\r') {
                continue;
            }
            if (cp == '\t') {
                penX += font.Glyph(static_cast<std::uint32_t>(' ')).advance * 4.0f * scale;
                continue;
            }
            const UIGlyph& g = font.Glyph(cp);
            if (g.width > 0.0f && g.height > 0.0f) {
                const UIRect glyphRect{
                    penX + g.xOff * scale,
                    baselineY + g.yOff * scale,
                    g.width * scale,
                    g.height * scale
                };
                EmitQuad(glyphRect, {g.u0, g.v0, g.u1, g.v1}, cmd.color,
                         0.0f, 0.0f, glm::vec4(0.0f), 2.0f, texHandle);
            }
            penX += g.advance * scale;
        }
        baselineY += lineH;
    }
}

void UIRenderer::Render(const std::vector<UIDrawCommand>& commands,
                        AssetManager& assets,
                        int viewportWidth,
                        int viewportHeight) {
    if (!initialized || commands.empty() || viewportWidth <= 0 || viewportHeight <= 0) {
        return;
    }

    vertices.clear();
    batches.clear();

    for (const UIDrawCommand& cmd : commands) {
        if (cmd.isText) {
            EmitText(cmd, assets);
            continue;
        }

        std::uint32_t texHandle = 0;
        float mode = 0.0f;
        if (!cmd.texture.empty()) {
            // GameUI renders directly into the sRGB post-process target without GL_FRAMEBUFFER_SRGB.
            const GLuint loadedTex = assets.GetTexture(cmd.texture, false);
            if (loadedTex != 0) {
                texHandle = static_cast<std::uint32_t>(loadedTex);
                mode = 1.0f;
            }
        }

        EmitQuad(cmd.rect, cmd.uvRect, cmd.color, cmd.cornerRadius,
                 cmd.borderWidth, cmd.borderColor, mode, texHandle);
    }

    if (vertices.empty()) {
        return;
    }

    // Grow stream VBO dynamically if a complex HUD exceeds initial capacity
    if (vertices.size() > vertexCapacity) {
        vertexCapacity = std::max(vertices.size(), vertexCapacity * 2);
        vertexBuffer.Create(vertexCapacity * sizeof(UIVertex), nullptr, Zeal::RHI::BufferUsage::Stream);
        glVertexArrayVertexBuffer(vao, 0, vertexBuffer.Handle(), 0, static_cast<GLsizei>(sizeof(UIVertex)));
    }
    vertexBuffer.Update(0, vertices.size() * sizeof(UIVertex), vertices.data());

    const GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    shader.Bind();
    shader.SetVec2("uViewport", glm::vec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)));
    shader.SetInt("uTexture", 0);
    glBindVertexArray(vao);

    for (const DrawBatch& batch : batches) {
        if (batch.vertexCount == 0) {
            continue;
        }
        if (batch.textureHandle != 0) {
            glBindTextureUnit(0, batch.textureHandle);
        }
        glDrawArrays(GL_TRIANGLES,
                     static_cast<GLint>(batch.firstVertex),
                     static_cast<GLsizei>(batch.vertexCount));
    }

    glBindVertexArray(0);
    Zeal::RHI::ShaderProgram::Unbind();

    if (prevDepth) glEnable(GL_DEPTH_TEST);
    if (prevCull) glEnable(GL_CULL_FACE);
    if (!prevBlend) glDisable(GL_BLEND);
}
