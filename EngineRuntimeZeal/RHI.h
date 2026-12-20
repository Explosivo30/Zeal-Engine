#pragma once

#include "EngineExport.h"

#include <glm.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace Zeal::RHI
{
    enum class BufferUsage : std::uint8_t
    {
        Static,   // Immutable or rarely updated (static meshes, indices)
        Dynamic,  // Updated frequently from CPU (UBO, Cloth, dynamic meshes)
        Stream    // Rewritten every frame (debug lines, particles)
    };

    enum class BufferBindTarget : std::uint8_t
    {
        Uniform,  // (ubo )UniforBufferObject for ZealCamera
        Storage,  // (ssbo)ShaderStorageBufferO examp Lights, Skinning, GPU-Driven instances
        Indirect  // DrawElementsIndirectCommand buffer
    };

    enum class TextureFormat : std::uint8_t
    {
        RGBA8,
        SRGB8_ALPHA8,
        RGBA16F,   // HDR color / normals
        RG16F,     // BRDF LUT / velocity
        R32F,      // Hi-Z depth pyramid
        R8,        // (SSAO) screen space ambient oclusion / masks
        R32UI,     // Viewport picking object IDs
        Depth24,
        Depth32F,
        // Reserved for v0.8 KTX2 / BCn GPU-compressed textures
        BC1,
        BC5,
        BC7
    };

    enum class TextureFilter : std::uint8_t
    {
        Nearest,
        Linear,
        LinearMipmap
    };

    enum class TextureWrap : std::uint8_t
    {
        Repeat,
        ClampToEdge
    };

    // GPU buffer using OpenGL 4.6 DSA
    class GpuBuffer
    {
    public:
        GpuBuffer() = default;
        ENGINE_API ~GpuBuffer();
        GpuBuffer(const GpuBuffer&) = delete;
        GpuBuffer& operator=(const GpuBuffer&) = delete;
        ENGINE_API GpuBuffer(GpuBuffer&& other) noexcept;
        ENGINE_API GpuBuffer& operator=(GpuBuffer&& other) noexcept;

        ENGINE_API void Create(std::size_t sizeBytes, const void* initialData = nullptr, BufferUsage usage = BufferUsage::Static);
        ENGINE_API void Update(std::size_t offsetBytes, std::size_t sizeBytes, const void* data) const;
        ENGINE_API void ReadBack(std::size_t offsetBytes, std::size_t sizeBytes, void* outData) const;
        ENGINE_API void BindBase(BufferBindTarget target, std::uint32_t bindingIndex) const;
        ENGINE_API void BindIndirect() const;
        ENGINE_API void Reset();

        std::uint32_t Handle() const { return handle; }
        std::size_t Size() const { return sizeBytes; }
        bool Valid() const { return handle != 0; }

    private:
        std::uint32_t handle = 0;
        std::size_t sizeBytes = 0;
        BufferUsage usage = BufferUsage::Static;
    };

    // 2D GPU texture or render target attachment using OpenGL 4.6 DSA
    class Texture2D
    {
    public:
        Texture2D() = default;
        ENGINE_API ~Texture2D();
        Texture2D(const Texture2D&) = delete;
        Texture2D& operator=(const Texture2D&) = delete;
        ENGINE_API Texture2D(Texture2D&& other) noexcept;
        ENGINE_API Texture2D& operator=(Texture2D&& other) noexcept;

        ENGINE_API void Create(int width, int height, TextureFormat format,
            bool mipmaps = false,
            TextureFilter filter = TextureFilter::Linear,
            TextureWrap wrap = TextureWrap::ClampToEdge);
        ENGINE_API void Upload(const void* pixels, bool generateMips = false) const;
        ENGINE_API void BindUnit(std::uint32_t unit) const;
        ENGINE_API void BindImage(std::uint32_t unit, int mipLevel = 0, bool readOnly = false, bool writeOnly = true) const;
        ENGINE_API void Reset();

        std::uint32_t Handle() const { return handle; }
        int Width() const { return width; }
        int Height() const { return height; }
        int MipLevels() const { return mipLevels; }
        TextureFormat Format() const { return format; }
        bool Valid() const { return handle != 0; }

    private:
        std::uint32_t handle = 0;
        int width = 0;
        int height = 0;
        int mipLevels = 1;
        TextureFormat format = TextureFormat::RGBA8;
    };

    // Cubemap texture Skybox IBL and future Reflection Probes
    class Cubemap
    {
    public:
        Cubemap() = default;
        ENGINE_API ~Cubemap();
        Cubemap(const Cubemap&) = delete;
        Cubemap& operator=(const Cubemap&) = delete;
        ENGINE_API Cubemap(Cubemap&& other) noexcept;
        ENGINE_API Cubemap& operator=(Cubemap&& other) noexcept;

        ENGINE_API void Create(int size, TextureFormat format, bool mipmaps = true);
        ENGINE_API void UploadFace(int faceIndex, const void* pixels) const;
        ENGINE_API void GenerateMipmaps() const;
        ENGINE_API void BindUnit(std::uint32_t unit) const;
        ENGINE_API void Reset();

        std::uint32_t Handle() const { return handle; }
        int Size() const { return size; }
        bool Valid() const { return handle != 0; }

    private:
        std::uint32_t handle = 0;
        int size = 0;
        int mipLevels = 1;
        TextureFormat format = TextureFormat::RGBA16F;
    };

    // Render target container color attachments + depth using OpenGL 4.6 DSA
    class Framebuffer
    {
    public:
        Framebuffer() = default;
        ENGINE_API ~Framebuffer();
        Framebuffer(const Framebuffer&) = delete;
        Framebuffer& operator=(const Framebuffer&) = delete;
        ENGINE_API Framebuffer(Framebuffer&& other) noexcept;
        ENGINE_API Framebuffer& operator=(Framebuffer&& other) noexcept;

        ENGINE_API void Create();
        ENGINE_API void AttachColor(std::uint32_t slot, const Texture2D& texture, int mipLevel = 0) const;
        ENGINE_API void AttachDepth(const Texture2D& texture, int mipLevel = 0) const;
        ENGINE_API void SetDrawBuffers(std::uint32_t colorAttachmentCount) const;
        ENGINE_API bool IsComplete() const;
        ENGINE_API void Bind() const;
        ENGINE_API static void Unbind();
        ENGINE_API void Reset();

        std::uint32_t Handle() const { return handle; }
        bool Valid() const { return handle != 0; }

    private:
        std::uint32_t handle = 0;
    };

    // Graphics shader program with recursive #include support and cached uniform locations
    class ShaderProgram
    {
    public:
        ShaderProgram() = default;
        ENGINE_API ~ShaderProgram();
        ShaderProgram(const ShaderProgram&) = delete;
        ShaderProgram& operator=(const ShaderProgram&) = delete;
        ENGINE_API ShaderProgram(ShaderProgram&& other) noexcept;
        ENGINE_API ShaderProgram& operator=(ShaderProgram&& other) noexcept;

        ENGINE_API void Load(const std::filesystem::path& vertPath,
            const std::filesystem::path& fragPath,
            const std::filesystem::path& geomPath = {});
        ENGINE_API void Bind() const;
        ENGINE_API static void Unbind();
        ENGINE_API int UniformLocation(const std::string& name) const;

        ENGINE_API void SetInt(const std::string& name, int value) const;
        ENGINE_API void SetUInt(const std::string& name, std::uint32_t value) const;
        ENGINE_API void SetFloat(const std::string& name, float value) const;
        ENGINE_API void SetVec2(const std::string& name, const glm::vec2& value) const;
        ENGINE_API void SetVec3(const std::string& name, const glm::vec3& value) const;
        ENGINE_API void SetVec4(const std::string& name, const glm::vec4& value) const;
        ENGINE_API void SetMat4(const std::string& name, const glm::mat4& value) const;
        ENGINE_API void SetMat4Array(const std::string& name, const glm::mat4* matrices, std::size_t count) const;
        ENGINE_API void Reset();

        std::uint32_t Handle() const { return handle; }
        bool Valid() const { return handle != 0; }

    private:
        std::uint32_t handle = 0;
        mutable std::unordered_map<std::string, int> uniformCache;
    };

    // OpenGL 4.6 Compute Shader wrapper  Hi-Z, GPU culling, Clustered Forward+, Fluids etc
    class ComputeShader
    {
    public:
        ComputeShader() = default;
        ENGINE_API ~ComputeShader();
        ComputeShader(const ComputeShader&) = delete;
        ComputeShader& operator=(const ComputeShader&) = delete;
        ENGINE_API ComputeShader(ComputeShader&& other) noexcept;
        ENGINE_API ComputeShader& operator=(ComputeShader&& other) noexcept;

        ENGINE_API void Load(const std::filesystem::path& compPath);
        ENGINE_API void Bind() const;
        ENGINE_API void Dispatch(std::uint32_t groupsX, std::uint32_t groupsY = 1, std::uint32_t groupsZ = 1) const;
        ENGINE_API static void MemoryBarrier(bool ssbo = true, bool image = false, bool indirect = false);

        ENGINE_API void SetInt(const std::string& name, int value) const;
        ENGINE_API void SetUInt(const std::string& name, std::uint32_t value) const;
        ENGINE_API void SetFloat(const std::string& name, float value) const;
        ENGINE_API void SetVec2(const std::string& name, const glm::vec2& value) const;
        ENGINE_API void SetIVec2(const std::string& name, const glm::ivec2& value) const;
        ENGINE_API void SetVec3(const std::string& name, const glm::vec3& value) const;
        ENGINE_API void SetVec4(const std::string& name, const glm::vec4& value) const;
        ENGINE_API void SetMat4(const std::string& name, const glm::mat4& value) const;
        ENGINE_API void Reset();

        std::uint32_t Handle() const { return handle; }
        bool Valid() const { return handle != 0; }

    private:
        int UniformLocation(const std::string& name) const;
        std::uint32_t handle = 0;
        mutable std::unordered_map<std::string, int> uniformCache;
    };
}