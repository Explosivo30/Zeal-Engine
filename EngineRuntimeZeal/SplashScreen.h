#pragma once

#include "EngineExport.h"
#include "RHI.h"
#include "UIFont.h"
#include "ZealBoot.h"

#include <glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Zeal {

struct SplashRectResult {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};

// Computes target screen-space rect and UVs for an image inside a box using SplashScaleMode.
ENGINE_API SplashRectResult ComputeSplashImageLayout(
    float boxX, float boxY, float boxW, float boxH,
    int imgW, int imgH,
    SplashScaleMode mode) noexcept;

// Lightweight standalone OpenGL 4.6 splash screen renderer.
// Initializes in milliseconds before AssetManager/Renderer so ZealPlayer never shows a white window.
class SplashScreenRenderer {
public:
    SplashScreenRenderer() = default;
    ENGINE_API ~SplashScreenRenderer();

    SplashScreenRenderer(const SplashScreenRenderer&) = delete;
    SplashScreenRenderer& operator=(const SplashScreenRenderer&) = delete;

    ENGINE_API bool Initialize(const std::filesystem::path& shadersRoot,
                               const std::filesystem::path& gameRoot,
                               const SplashScreenConfig& config);
    ENGINE_API void Shutdown();
    bool IsInitialized() const noexcept { return initialized; }

    // Renders the complete splash frame to the currently bound framebuffer (default backbuffer).
    // fadeAlpha: 0.0 = fully visible, 1.0 = fully obscured by fade color.
    ENGINE_API void Render(int viewportWidth,
                           int viewportHeight,
                           float elapsedSeconds,
                           float progress,
                           bool isIndeterminate,
                           const char* phaseName,
                           float fadeAlpha = 0.0f);

    // Renders only a full-screen fade overlay on top of the live game scene (used for Fade Out).
    ENGINE_API void RenderFadeOverlay(int viewportWidth,
                                      int viewportHeight,
                                      float overlayAlpha);

private:
    struct Vertex {
        glm::vec2 pos;
        glm::vec2 uv;
        glm::vec4 color;
        glm::vec4 localRect;
        glm::vec4 params;
        glm::vec4 borderColor;
    };

    struct Batch {
        std::uint32_t texture = 0;
        std::size_t firstVertex = 0;
        std::size_t vertexCount = 0;
    };

    struct LoadedTexture {
        std::uint32_t handle = 0;
        int width = 0;
        int height = 0;
    };

    static LoadedTexture LoadImageTexture(const std::filesystem::path& gameRoot, const std::string& assetPath);
    static void DestroyTexture(LoadedTexture& tex);

    void EmitQuad(float x, float y, float w, float h,
                  const glm::vec4& uvRect,
                  const glm::vec4& color,
                  float cornerRadius,
                  float borderWidth,
                  const glm::vec4& borderColor,
                  float mode,
                  std::uint32_t textureHandle);
    void EmitTextCentered(const std::string& text,
                          float centerX,
                          float topY,
                          float fontSize,
                          const glm::vec4& color);
    void Flush(int viewportWidth, int viewportHeight);

    SplashScreenConfig config;
    Zeal::RHI::ShaderProgram shader;
    Zeal::RHI::GpuBuffer vertexBuffer;
    std::uint32_t vao = 0;
    std::size_t vertexCapacity = 0;
    bool initialized = false;

    UIFont font;
    LoadedTexture backgroundTex;
    LoadedTexture logoTex;

    std::vector<Vertex> vertices;
    std::vector<Batch> batches;
};

} // namespace Zeal
