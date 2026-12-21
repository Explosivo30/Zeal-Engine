#pragma once

#include "EngineExport.h"
#include "RHI.h"
#include "UIFont.h"
#include "UISystem.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class AssetManager;

// Batched OpenGL 4.6 DSA renderer for screen-space UI commands (Editor Play + standalone ZealPlayer)
class UIRenderer {
public:
    UIRenderer() = default;
    ENGINE_API ~UIRenderer();

    UIRenderer(const UIRenderer&) = delete;
    UIRenderer& operator=(const UIRenderer&) = delete;

    ENGINE_API bool Initialize(const std::filesystem::path& shadersRoot);
    ENGINE_API void Shutdown();
    bool IsInitialized() const { return initialized; }

    ENGINE_API void Render(const std::vector<UIDrawCommand>& commands,
                           AssetManager& assets,
                           int viewportWidth,
                           int viewportHeight);

private:
    struct UIVertex {
        glm::vec2 pos;
        glm::vec2 uv;
        glm::vec4 color;
        glm::vec4 localRect;
        glm::vec4 params;
        glm::vec4 borderColor;
    };

    struct DrawBatch {
        std::uint32_t textureHandle = 0;
        std::size_t firstVertex = 0;
        std::size_t vertexCount = 0;
    };

    UIFont& ResolveFont(const std::string& fontAsset, const AssetManager& assets);
    void EmitQuad(const UIRect& rect,
                  const glm::vec4& uvRect,
                  const glm::vec4& color,
                  float cornerRadius,
                  float borderWidth,
                  const glm::vec4& borderColor,
                  float mode,
                  std::uint32_t textureHandle);
    void EmitText(const UIDrawCommand& cmd, const AssetManager& assets);

    Zeal::RHI::ShaderProgram shader;
    Zeal::RHI::GpuBuffer vertexBuffer;
    std::uint32_t vao = 0;
    std::size_t vertexCapacity = 0;
    bool initialized = false;

    UIFont defaultFont;
    std::unordered_map<std::string, std::unique_ptr<UIFont>> loadedFonts;
    std::unordered_set<std::string> failedFonts;
    std::vector<UIVertex> vertices;
    std::vector<DrawBatch> batches;
};
