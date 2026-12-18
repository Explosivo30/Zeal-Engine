#pragma once

#include "EngineExport.h"

#include <glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>

enum class MaterialShader : std::uint8_t
{
    StandardPBR,
    StylizedToon,
    Unlit,
    Custom
};

enum class RenderQueue : std::uint8_t
{
    Opaque,
    AlphaCutout,
    Transparent
};

// Reusable material asset serialized as .zealmat JSON
struct MaterialAsset
{
    std::string name = "New Material";
    MaterialShader shader = MaterialShader::StandardPBR;
    RenderQueue queue = RenderQueue::Opaque;

    // Base PBR properties (glTF 2.0 Metallic-Roughness workflow)
    glm::vec4 albedoColor{ 1.0f, 1.0f, 1.0f, 1.0f };
    std::string albedoMap;
    std::string normalMap;
    std::string metallicRoughnessMap;
    std::string aoMap;
    std::string emissiveMap;

    float metallic = 0.0f;
    float roughness = 0.5f;
    float aoStrength = 1.0f;
    float normalScale = 1.0f;
    glm::vec3 emissiveColor{ 0.0f, 0.0f, 0.0f };
    float emissiveIntensity = 0.0f;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;

    // StylizedToon properties
    int toonSteps = 3;
    float toonSmoothness = 0.06f;
    glm::vec3 rimColor{ 1.0f, 1.0f, 1.0f };
    float rimStrength = 0.25f;

    // Custom shader paths (relative to project root or Shaders folder when shader == Custom)
    std::string customVertexShader;
    std::string customFragmentShader;

    ENGINE_API void Save(const std::filesystem::path& path) const;
    ENGINE_API static MaterialAsset Load(const std::filesystem::path& path);
};

ENGINE_API const char* MaterialShaderToString(MaterialShader shader);
ENGINE_API MaterialShader MaterialShaderFromString(const std::string& text);
ENGINE_API const char* RenderQueueToString(RenderQueue queue);
ENGINE_API RenderQueue RenderQueueFromString(const std::string& text);