#include "RHI.h"


#include <GL/glew.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Zeal::RHI
{
    namespace
    {
        struct GlFormatInfo
        {
            GLenum internalFormat;
            GLenum uploadFormat;
            GLenum uploadType;
        };

        GlFormatInfo ToGlFormat(TextureFormat format)
        {
            switch (format)
            {
            case TextureFormat::RGBA8:        return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE };
            case TextureFormat::SRGB8_ALPHA8: return { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE };
            case TextureFormat::RGBA16F:      return { GL_RGBA16F, GL_RGBA, GL_FLOAT };
            case TextureFormat::RG16F:        return { GL_RG16F, GL_RG, GL_FLOAT };
            case TextureFormat::R32F:         return { GL_R32F, GL_RED, GL_FLOAT };
            case TextureFormat::R8:           return { GL_R8, GL_RED, GL_UNSIGNED_BYTE };
            case TextureFormat::R32UI:        return { GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT };
            case TextureFormat::Depth24:      return { GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT };
            case TextureFormat::Depth32F:     return { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT };
            case TextureFormat::BC1:          return { GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, GL_RGBA, GL_UNSIGNED_BYTE };
            case TextureFormat::BC5:          return { GL_COMPRESSED_RG_RGTC2, GL_RG, GL_UNSIGNED_BYTE };
            case TextureFormat::BC7:          return { GL_COMPRESSED_RGBA_BPTC_UNORM, GL_RGBA, GL_UNSIGNED_BYTE };
            }
            return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE };
        }

        GLenum ToGlUsage(BufferUsage usage)
        {
            switch (usage)
            {
            case BufferUsage::Static:  return GL_STATIC_DRAW;
            case BufferUsage::Dynamic: return GL_DYNAMIC_DRAW;
            case BufferUsage::Stream:  return GL_STREAM_DRAW;
            }
            return GL_STATIC_DRAW;
        }

        GLenum ToGlBindTarget(BufferBindTarget target)
        {
            switch (target)
            {
            case BufferBindTarget::Uniform:  return GL_UNIFORM_BUFFER;
            case BufferBindTarget::Storage:  return GL_SHADER_STORAGE_BUFFER;
            case BufferBindTarget::Indirect: return GL_DRAW_INDIRECT_BUFFER;
            }
            return GL_UNIFORM_BUFFER;
        }

        GLint ToGlWrap(TextureWrap wrap)
        {
            return wrap == TextureWrap::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        }

        int CalcMipLevels(int w, int h)
        {
            const int maxDim = std::max({ w, h, 1 });
            return 1 + static_cast<int>(std::floor(std::log2(static_cast<double>(maxDim))));
        }

        std::string ReadShaderWithIncludes(const std::filesystem::path& path, int depth = 0)
        {
            if (depth > 8)
                throw std::runtime_error("Shader includes are circular or nested too deeply.");

            std::ifstream in(path);
            if (!in)
                throw std::runtime_error("Shader not found: " + path.string());

            std::ostringstream source;
            std::string line;
            int lineNumber = 0;

            while (std::getline(in, line))
            {
                ++lineNumber;
                const std::size_t first = line.find_first_not_of(" \t");
                if (first != std::string::npos && line.compare(first, 8, "#include") == 0)
                {
                    const std::size_t quote = line.find('"', first + 8);
                    const std::size_t end = quote == std::string::npos ? quote : line.find('"', quote + 1);
                    if (quote == std::string::npos || end == std::string::npos)
                        throw std::runtime_error("Invalid shader include in: " + path.string());

                    const std::filesystem::path includePath(line.substr(quote + 1, end - quote - 1));
                    if (includePath.empty() || includePath.has_parent_path() || includePath.is_absolute() || includePath.has_root_name())
                        throw std::runtime_error("Shader include must be in the shader folder: " + includePath.string());

                    source << "#line 1\n"
                        << ReadShaderWithIncludes(path.parent_path() / includePath, depth + 1)
                        << "\n#line " << (lineNumber + 1) << "\n";
                }
                else
                {
                    source << line << '\n';
                }
            }
            return source.str();
        }

        GLuint CompileStage(GLenum stageType, const std::filesystem::path& path)
        {
            const std::string text = ReadShaderWithIncludes(path);
            const char* ptr = text.c_str();
            const GLuint shader = glCreateShader(stageType);
            glShaderSource(shader, 1, &ptr, nullptr);
            glCompileShader(shader);

            GLint ok = 0;
            glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (!ok)
            {
                GLint length = 0;
                glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
                std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
                glGetShaderInfoLog(shader, length, nullptr, log.data());
                glDeleteShader(shader);
                throw std::runtime_error(path.filename().string() + ": " + log);
            }
            return shader;
        }
    } 
    // End namespace

    
    // GpuBuffer
    
    GpuBuffer::~GpuBuffer()
    {
        Reset();
    }

    GpuBuffer::GpuBuffer(GpuBuffer&& other) noexcept
        : handle(std::exchange(other.handle, 0))
        , sizeBytes(std::exchange(other.sizeBytes, 0))
        , usage(other.usage)
    {
    }

    GpuBuffer& GpuBuffer::operator=(GpuBuffer&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            handle = std::exchange(other.handle, 0);
            sizeBytes = std::exchange(other.sizeBytes, 0);
            usage = other.usage;
        }
        return *this;
    }

    void GpuBuffer::Create(std::size_t bytes, const void* initialData, BufferUsage bufferUsage)
    {
        Reset();
        sizeBytes = bytes;
        usage = bufferUsage;
        if (sizeBytes == 0)
            return;

        glCreateBuffers(1, &handle);
        glNamedBufferData(handle, static_cast<GLsizeiptr>(sizeBytes), initialData, ToGlUsage(usage));
    }

    void GpuBuffer::Update(std::size_t offsetBytes, std::size_t bytes, const void* data) const
    {
        if (!handle || !data || bytes == 0 || offsetBytes + bytes > sizeBytes)
            return;
        if (offsetBytes == 0 && bytes == sizeBytes && usage != BufferUsage::Static)
        {
            // Full-buffer orphan avoids GPU-in-flight CPU stalls on dynamic/stream VBOs.
            glNamedBufferData(handle, static_cast<GLsizeiptr>(sizeBytes), data, ToGlUsage(usage));
            return;
        }
        glNamedBufferSubData(handle, static_cast<GLintptr>(offsetBytes), static_cast<GLsizeiptr>(bytes), data);
    }

    void GpuBuffer::ReadBack(std::size_t offsetBytes, std::size_t bytes, void* outData) const
    {
        if (!handle || !outData || bytes == 0 || offsetBytes + bytes > sizeBytes)
            return;
        glGetNamedBufferSubData(handle, static_cast<GLintptr>(offsetBytes), static_cast<GLsizeiptr>(bytes), outData);
    }

    void GpuBuffer::BindBase(BufferBindTarget target, std::uint32_t bindingIndex) const
    {
        if (!handle)
            return;
        glBindBufferBase(ToGlBindTarget(target), bindingIndex, handle);
    }

    void GpuBuffer::BindIndirect() const
    {
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, handle);
    }

    void GpuBuffer::Reset()
    {
        if (handle != 0)
        {
            glDeleteBuffers(1, &handle);
            handle = 0;
        }
        sizeBytes = 0;
    }

    // Texture2D
    

    Texture2D::~Texture2D()
    {
        Reset();
    }

    Texture2D::Texture2D(Texture2D&& other) noexcept
        : handle(std::exchange(other.handle, 0))
        , width(std::exchange(other.width, 0))
        , height(std::exchange(other.height, 0))
        , mipLevels(std::exchange(other.mipLevels, 1))
        , format(other.format)
    {
    }

    Texture2D& Texture2D::operator=(Texture2D&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            handle = std::exchange(other.handle, 0);
            width = std::exchange(other.width, 0);
            height = std::exchange(other.height, 0);
            mipLevels = std::exchange(other.mipLevels, 1);
            format = other.format;
        }
        return *this;
    }

    void Texture2D::Create(int w, int h, TextureFormat texFormat, bool mipmaps, TextureFilter filter, TextureWrap wrap)
    {
        Reset();
        width = std::max(w, 1);
        height = std::max(h, 1);
        format = texFormat;
        mipLevels = mipmaps ? CalcMipLevels(width, height) : 1;

        const GlFormatInfo info = ToGlFormat(format);
        glCreateTextures(GL_TEXTURE_2D, 1, &handle);
        glTextureStorage2D(handle, mipLevels, info.internalFormat, width, height);

        const GLint minFilter = (filter == TextureFilter::Nearest) ? GL_NEAREST
            : (filter == TextureFilter::LinearMipmap) ? GL_LINEAR_MIPMAP_LINEAR
            : GL_LINEAR;
        const GLint magFilter = (filter == TextureFilter::Nearest) ? GL_NEAREST : GL_LINEAR;
        const GLint glWrap = ToGlWrap(wrap);

        glTextureParameteri(handle, GL_TEXTURE_MIN_FILTER, minFilter);
        glTextureParameteri(handle, GL_TEXTURE_MAG_FILTER, magFilter);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_S, glWrap);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_T, glWrap);
    }

    void Texture2D::Upload(const void* pixels, bool generateMips) const
    {
        if (!handle || !pixels)
            return;
        const GlFormatInfo info = ToGlFormat(format);
        glTextureSubImage2D(handle, 0, 0, 0, width, height, info.uploadFormat, info.uploadType, pixels);
        if (generateMips && mipLevels > 1)
            glGenerateTextureMipmap(handle);
    }

    void Texture2D::BindUnit(std::uint32_t unit) const
    {
        glBindTextureUnit(unit, handle);
    }

    void Texture2D::BindImage(std::uint32_t unit, int mipLevel, bool readOnly, bool writeOnly) const
    {
        if (!handle)
            return;
        const GlFormatInfo info = ToGlFormat(format);
        const GLenum access = (readOnly && !writeOnly) ? GL_READ_ONLY
            : (!readOnly && writeOnly) ? GL_WRITE_ONLY
            : GL_READ_WRITE;
        glBindImageTexture(unit, handle, std::clamp(mipLevel, 0, std::max(mipLevels - 1, 0)), GL_FALSE, 0, access, info.internalFormat);
    }

    void Texture2D::Reset()
    {
        if (handle != 0)
        {
            glDeleteTextures(1, &handle);
            handle = 0;
        }
        width = 0;
        height = 0;
        mipLevels = 1;
    }

    // Cubemap

    Cubemap::~Cubemap()
    {
        Reset();
    }

    Cubemap::Cubemap(Cubemap&& other) noexcept
        : handle(std::exchange(other.handle, 0))
        , size(std::exchange(other.size, 0))
        , mipLevels(std::exchange(other.mipLevels, 1))
        , format(other.format)
    {
    }

    Cubemap& Cubemap::operator=(Cubemap&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            handle = std::exchange(other.handle, 0);
            size = std::exchange(other.size, 0);
            mipLevels = std::exchange(other.mipLevels, 1);
            format = other.format;
        }
        return *this;
    }

    void Cubemap::Create(int faceSize, TextureFormat texFormat, bool mipmaps)
    {
        Reset();
        size = std::max(faceSize, 1);
        format = texFormat;
        mipLevels = mipmaps ? CalcMipLevels(size, size) : 1;

        const GlFormatInfo info = ToGlFormat(format);
        glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &handle);
        glTextureStorage2D(handle, mipLevels, info.internalFormat, size, size);
        glTextureParameteri(handle, GL_TEXTURE_MIN_FILTER, mipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTextureParameteri(handle, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }

    void Cubemap::UploadFace(int faceIndex, const void* pixels) const
    {
        if (!handle || !pixels || faceIndex < 0 || faceIndex >= 6)
            return;
        const GlFormatInfo info = ToGlFormat(format);
        glTextureSubImage3D(handle, 0, 0, 0, faceIndex, size, size, 1, info.uploadFormat, info.uploadType, pixels);
    }

    void Cubemap::GenerateMipmaps() const
    {
        if (handle && mipLevels > 1)
            glGenerateTextureMipmap(handle);
    }

    void Cubemap::BindUnit(std::uint32_t unit) const
    {
        glBindTextureUnit(unit, handle);
    }

    void Cubemap::Reset()
    {
        if (handle != 0)
        {
            glDeleteTextures(1, &handle);
            handle = 0;
        }
        size = 0;
        mipLevels = 1;
    }


    // Framebuffer


    Framebuffer::~Framebuffer()
    {
        Reset();
    }

    Framebuffer::Framebuffer(Framebuffer&& other) noexcept
        : handle(std::exchange(other.handle, 0))
    {
    }

    Framebuffer& Framebuffer::operator=(Framebuffer&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            handle = std::exchange(other.handle, 0);
        }
        return *this;
    }

    void Framebuffer::Create()
    {
        Reset();
        glCreateFramebuffers(1, &handle);
    }

    void Framebuffer::AttachColor(std::uint32_t slot, const Texture2D& texture, int mipLevel) const
    {
        if (!handle || !texture.Valid())
            return;
        glNamedFramebufferTexture(handle, GL_COLOR_ATTACHMENT0 + slot, texture.Handle(), mipLevel);
    }

    void Framebuffer::AttachDepth(const Texture2D& texture, int mipLevel) const
    {
        if (!handle || !texture.Valid())
            return;
        glNamedFramebufferTexture(handle, GL_DEPTH_ATTACHMENT, texture.Handle(), mipLevel);
    }

    void Framebuffer::SetDrawBuffers(std::uint32_t colorAttachmentCount) const
    {
        if (!handle)
            return;
        if (colorAttachmentCount == 0)
        {
            glNamedFramebufferDrawBuffer(handle, GL_NONE);
            glNamedFramebufferReadBuffer(handle, GL_NONE);
            return;
        }
        std::vector<GLenum> buffers(colorAttachmentCount);
        for (std::uint32_t i = 0; i < colorAttachmentCount; ++i)
            buffers[i] = GL_COLOR_ATTACHMENT0 + i;
        glNamedFramebufferDrawBuffers(handle, static_cast<GLsizei>(buffers.size()), buffers.data());
    }

    bool Framebuffer::IsComplete() const
    {
        if (!handle)
            return false;
        return glCheckNamedFramebufferStatus(handle, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    void Framebuffer::Bind() const
    {
        glBindFramebuffer(GL_FRAMEBUFFER, handle);
    }

    void Framebuffer::Unbind()
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void Framebuffer::Reset()
    {
        if (handle != 0)
        {
            glDeleteFramebuffers(1, &handle);
            handle = 0;
        }
    }


    // ShaderProgram


    ShaderProgram::~ShaderProgram()
    {
        Reset();
    }

    ShaderProgram::ShaderProgram(ShaderProgram&& other) noexcept
        : handle(std::exchange(other.handle, 0))
        , uniformCache(std::move(other.uniformCache))
    {
    }

    ShaderProgram& ShaderProgram::operator=(ShaderProgram&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            handle = std::exchange(other.handle, 0);
            uniformCache = std::move(other.uniformCache);
        }
        return *this;
    }

    void ShaderProgram::Load(const std::filesystem::path& vertPath,
        const std::filesystem::path& fragPath,
        const std::filesystem::path& geomPath)
    {
        GLuint vs = 0, fs = 0, gs = 0, prog = 0;
        try
        {
            vs = CompileStage(GL_VERTEX_SHADER, vertPath);
            fs = CompileStage(GL_FRAGMENT_SHADER, fragPath);
            if (!geomPath.empty())
                gs = CompileStage(GL_GEOMETRY_SHADER, geomPath);

            prog = glCreateProgram();
            glAttachShader(prog, vs);
            glAttachShader(prog, fs);
            if (gs)
                glAttachShader(prog, gs);
            glLinkProgram(prog);

            GLint ok = 0;
            glGetProgramiv(prog, GL_LINK_STATUS, &ok);
            if (!ok)
            {
                GLint length = 0;
                glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &length);
                std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
                glGetProgramInfoLog(prog, length, nullptr, log.data());
                throw std::runtime_error("ShaderProgram link failed: " + log);
            }

            glDetachShader(prog, vs);
            glDetachShader(prog, fs);
            glDeleteShader(vs);
            glDeleteShader(fs);
            if (gs)
            {
                glDetachShader(prog, gs);
                glDeleteShader(gs);
            }

            Reset();
            handle = prog;
        }
        catch (...)
        {
            if (vs) glDeleteShader(vs);
            if (fs) glDeleteShader(fs);
            if (gs) glDeleteShader(gs);
            if (prog) glDeleteProgram(prog);
            throw;
        }
    }

    void ShaderProgram::Bind() const
    {
        glUseProgram(handle);
    }

    void ShaderProgram::Unbind()
    {
        glUseProgram(0);
    }

    int ShaderProgram::UniformLocation(const std::string& name) const
    {
        if (!handle)
            return -1;
        const std::unordered_map<std::string, int>::const_iterator it = uniformCache.find(name);
        if (it != uniformCache.end())
            return it->second;
        const int loc = glGetUniformLocation(handle, name.c_str());
        uniformCache.emplace(name, loc);
        return loc;
    }

    void ShaderProgram::SetInt(const std::string& name, int value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform1i(handle, loc, value);
    }

    void ShaderProgram::SetUInt(const std::string& name, std::uint32_t value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform1ui(handle, loc, value);
    }

    void ShaderProgram::SetFloat(const std::string& name, float value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform1f(handle, loc, value);
    }

    void ShaderProgram::SetVec2(const std::string& name, const glm::vec2& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform2fv(handle, loc, 1, glm::value_ptr(value));
    }

    void ShaderProgram::SetVec3(const std::string& name, const glm::vec3& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform3fv(handle, loc, 1, glm::value_ptr(value));
    }

    void ShaderProgram::SetVec4(const std::string& name, const glm::vec4& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform4fv(handle, loc, 1, glm::value_ptr(value));
    }

    void ShaderProgram::SetMat4(const std::string& name, const glm::mat4& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniformMatrix4fv(handle, loc, 1, GL_FALSE, glm::value_ptr(value));
    }

    void ShaderProgram::SetMat4Array(const std::string& name, const glm::mat4* matrices, std::size_t count) const
    {
        if (!matrices || count == 0)
            return;
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniformMatrix4fv(handle, loc, static_cast<GLsizei>(count), GL_FALSE, glm::value_ptr(matrices[0]));
    }

    void ShaderProgram::Reset()
    {
        if (handle != 0)
        {
            glDeleteProgram(handle);
            handle = 0;
        }
        uniformCache.clear();
    }

   
    // ComputeShader
    
    ComputeShader::~ComputeShader()
    {
        Reset();
    }

    ComputeShader::ComputeShader(ComputeShader&& other) noexcept
        : handle(std::exchange(other.handle, 0))
        , uniformCache(std::move(other.uniformCache))
    {
    }

    ComputeShader& ComputeShader::operator=(ComputeShader&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            handle = std::exchange(other.handle, 0);
            uniformCache = std::move(other.uniformCache);
        }
        return *this;
    }

    void ComputeShader::Load(const std::filesystem::path& compPath)
    {
        GLuint cs = 0, prog = 0;
        try
        {
            cs = CompileStage(GL_COMPUTE_SHADER, compPath);
            prog = glCreateProgram();
            glAttachShader(prog, cs);
            glLinkProgram(prog);

            GLint ok = 0;
            glGetProgramiv(prog, GL_LINK_STATUS, &ok);
            if (!ok)
            {
                GLint length = 0;
                glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &length);
                std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
                glGetProgramInfoLog(prog, length, nullptr, log.data());
                throw std::runtime_error("ComputeShader link failed: " + log);
            }

            glDetachShader(prog, cs);
            glDeleteShader(cs);

            Reset();
            handle = prog;
        }
        catch (...)
        {
            if (cs) glDeleteShader(cs);
            if (prog) glDeleteProgram(prog);
            throw;
        }
    }

    void ComputeShader::Bind() const
    {
        glUseProgram(handle);
    }

    void ComputeShader::Dispatch(std::uint32_t groupsX, std::uint32_t groupsY, std::uint32_t groupsZ) const
    {
        if (!handle)
            return;
        glUseProgram(handle);
        glDispatchCompute(groupsX, groupsY, groupsZ);
    }

    void ComputeShader::MemoryBarrier(bool ssbo, bool image, bool indirect)
    {
        GLbitfield bits = 0;
        if (ssbo)     bits |= GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT;
        if (image)    bits |= GL_SHADER_IMAGE_ACCESS_BARRIER_BIT;
        if (indirect) bits |= GL_COMMAND_BARRIER_BIT;
        if (bits != 0)
            glMemoryBarrier(bits);
    }

    int ComputeShader::UniformLocation(const std::string& name) const
    {
        if (!handle)
            return -1;
        const std::unordered_map<std::string, int>::const_iterator it = uniformCache.find(name);
        if (it != uniformCache.end())
            return it->second;
        const int loc = glGetUniformLocation(handle, name.c_str());
        uniformCache.emplace(name, loc);
        return loc;
    }

    void ComputeShader::SetInt(const std::string& name, int value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform1i(handle, loc, value);
    }

    void ComputeShader::SetUInt(const std::string& name, std::uint32_t value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform1ui(handle, loc, value);
    }

    void ComputeShader::SetFloat(const std::string& name, float value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform1f(handle, loc, value);
    }

    void ComputeShader::SetVec2(const std::string& name, const glm::vec2& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform2fv(handle, loc, 1, glm::value_ptr(value));
    }

    void ComputeShader::SetIVec2(const std::string& name, const glm::ivec2& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform2iv(handle, loc, 1, glm::value_ptr(value));
    }

    void ComputeShader::SetVec3(const std::string& name, const glm::vec3& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform3fv(handle, loc, 1, glm::value_ptr(value));
    }

    void ComputeShader::SetVec4(const std::string& name, const glm::vec4& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniform4fv(handle, loc, 1, glm::value_ptr(value));
    }

    void ComputeShader::SetMat4(const std::string& name, const glm::mat4& value) const
    {
        const int loc = UniformLocation(name);
        if (loc >= 0) glProgramUniformMatrix4fv(handle, loc, 1, GL_FALSE, glm::value_ptr(value));
    }

    void ComputeShader::Reset()
    {
        if (handle != 0)
        {
            glDeleteProgram(handle);
            handle = 0;
        }
        uniformCache.clear();
    }


}


