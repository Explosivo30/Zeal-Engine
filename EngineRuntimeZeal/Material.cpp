#include "ZealConstants.h"
#include "Material.h"
#include "Platform.h"

#include <json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace
{
    glm::vec2 ReadVec2(const nlohmann::json& j, const char* key, const glm::vec2& fallback)
    {
        if (!j.contains(key) || !j[key].is_array() || j[key].size() < 2)
            return fallback;
        return glm::vec2(
            j[key][0].get<float>(),
            j[key][1].get<float>());
    }

    glm::vec3 ReadVec3(const nlohmann::json& j, const char* key, const glm::vec3& fallback)
    {
        if (!j.contains(key) || !j[key].is_array() || j[key].size() < 3)
            return fallback;
        return glm::vec3(
            j[key][0].get<float>(),
            j[key][1].get<float>(),
            j[key][2].get<float>());
    }

    glm::vec4 ReadVec4(const nlohmann::json& j, const char* key, const glm::vec4& fallback)
    {
        if (!j.contains(key) || !j[key].is_array() || j[key].size() < 4)
            return fallback;
        return glm::vec4(
            j[key][0].get<float>(),
            j[key][1].get<float>(),
            j[key][2].get<float>(),
            j[key][3].get<float>());
    }
}

const char* MaterialShaderToString(MaterialShader shader)
{
    switch (shader)
    {
    case MaterialShader::StandardPBR:  return "StandardPBR";
    case MaterialShader::StylizedToon: return "StylizedToon";
    case MaterialShader::Unlit:        return "Unlit";
    case MaterialShader::Custom:       return "Custom";
    }
    return "StandardPBR";
}

MaterialShader MaterialShaderFromString(const std::string& text)
{
    if (text == "StylizedToon") return MaterialShader::StylizedToon;
    if (text == "Unlit")        return MaterialShader::Unlit;
    if (text == "Custom")       return MaterialShader::Custom;
    return MaterialShader::StandardPBR;
}

const char* RenderQueueToString(RenderQueue queue)
{
    switch (queue)
    {
    case RenderQueue::Opaque:      return "Opaque";
    case RenderQueue::AlphaCutout: return "AlphaCutout";
    case RenderQueue::Transparent: return "Transparent";
    }
    return "Opaque";
}

RenderQueue RenderQueueFromString(const std::string& text)
{
    if (text == "AlphaCutout") return RenderQueue::AlphaCutout;
    if (text == "Transparent") return RenderQueue::Transparent;
    return RenderQueue::Opaque;
}

void MaterialAsset::Save(const std::filesystem::path& path) const
{
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());

    const nlohmann::json data = {
        { "version", 1 },
        { "name", name },
        { "shader", MaterialShaderToString(shader) },
        { "queue", RenderQueueToString(queue) },
        { "albedoColor", { albedoColor.r, albedoColor.g, albedoColor.b, albedoColor.a } },
        { "albedoMap", albedoMap },
        { "normalMap", normalMap },
        { "metallicRoughnessMap", metallicRoughnessMap },
        { "aoMap", aoMap },
        { "emissiveMap", emissiveMap },
        { "metallic", metallic },
        { "roughness", roughness },
        { "aoStrength", aoStrength },
        { "normalScale", normalScale },
        { "emissiveColor", { emissiveColor.r, emissiveColor.g, emissiveColor.b } },
        { "emissiveIntensity", emissiveIntensity },
        { "alphaCutoff", alphaCutoff },
        { "doubleSided", doubleSided },
        { "uvTiling", { uvTiling.x, uvTiling.y } },
        { "uvOffset", { uvOffset.x, uvOffset.y } },
        { "toonSteps", toonSteps },
        { "toonSmoothness", toonSmoothness },
        { "rimColor", { rimColor.r, rimColor.g, rimColor.b } },
        { "rimStrength", rimStrength },
        { "customVertexShader", customVertexShader },
        { "customFragmentShader", customFragmentShader }
    };

    Zeal::Platform::WriteFileAtomic(path, data.dump(2) + "\n");
}

MaterialAsset MaterialAsset::Load(const std::filesystem::path& path)
{
    std::ifstream in(path);
    if (!in)
        throw std::runtime_error("Could not open material: " + path.string());

    const nlohmann::json data = nlohmann::json::parse(in);
    const int version = data.value("version", 0);
    if (version != 1)
        throw std::runtime_error("Unsupported material version in: " + path.string());

    MaterialAsset mat;
    mat.name = data.value("name", path.stem().string());
    mat.shader = MaterialShaderFromString(data.value("shader", std::string("StandardPBR")));
    mat.queue = RenderQueueFromString(data.value("queue", std::string("Opaque")));
    mat.albedoColor = ReadVec4(data, "albedoColor", mat.albedoColor);
    mat.albedoMap = data.value("albedoMap", std::string());
    mat.normalMap = data.value("normalMap", std::string());
    mat.metallicRoughnessMap = data.value("metallicRoughnessMap", std::string());
    mat.aoMap = data.value("aoMap", std::string());
    mat.emissiveMap = data.value("emissiveMap", std::string());
    mat.metallic = std::clamp(data.value("metallic", ZealConstants::MaterialAsset::DefaultMetallic), ZealConstants::MaterialAsset::MinMetallic, ZealConstants::MaterialAsset::MaxMetallic);
    mat.roughness = std::clamp(data.value("roughness", ZealConstants::MaterialAsset::DefaultRoughness), ZealConstants::MaterialAsset::MinRoughness, ZealConstants::MaterialAsset::MaxRoughness);
    mat.aoStrength = std::clamp(data.value("aoStrength", ZealConstants::MaterialAsset::DefaultAoStrength), ZealConstants::MaterialAsset::MinAoStrength, ZealConstants::MaterialAsset::MaxAoStrength);
    mat.normalScale = std::clamp(data.value("normalScale", ZealConstants::MaterialAsset::DefaultNormalScale), ZealConstants::MaterialAsset::MinNormalScale, ZealConstants::MaterialAsset::MaxNormalScale);
    mat.emissiveColor = ReadVec3(data, "emissiveColor", mat.emissiveColor);
    mat.emissiveIntensity = std::max(data.value("emissiveIntensity", 0.0f), 0.0f);
    mat.alphaCutoff = std::clamp(data.value("alphaCutoff", ZealConstants::MaterialAsset::DefaultAlphaCutoff), ZealConstants::MaterialAsset::MinAlphaCutoff, ZealConstants::MaterialAsset::MaxAlphaCutoff);
    mat.doubleSided = data.value("doubleSided", false);
    mat.uvTiling = ReadVec2(data, "uvTiling", mat.uvTiling);
    mat.uvOffset = ReadVec2(data, "uvOffset", mat.uvOffset);
    mat.toonSteps = std::clamp(data.value("toonSteps", ZealConstants::MaterialAsset::DefaultToonSteps), ZealConstants::MaterialAsset::MinToonSteps, ZealConstants::MaterialAsset::MaxToonSteps);
    mat.toonSmoothness = std::clamp(data.value("toonSmoothness", ZealConstants::MaterialAsset::DefaultToonSmoothness), ZealConstants::MaterialAsset::MinToonSmoothness, ZealConstants::MaterialAsset::MaxToonSmoothness);
    mat.rimColor = ReadVec3(data, "rimColor", mat.rimColor);
    mat.rimStrength = std::clamp(data.value("rimStrength", ZealConstants::MaterialAsset::DefaultRimStrength), ZealConstants::MaterialAsset::MinRimStrength, ZealConstants::MaterialAsset::MaxRimStrength);
    mat.customVertexShader = data.value("customVertexShader", std::string());
    mat.customFragmentShader = data.value("customFragmentShader", std::string());
    return mat;
}