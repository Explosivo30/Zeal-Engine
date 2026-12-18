#include "Material.h"
#include "Platform.h"

#include <json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace
{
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
    mat.metallic = std::clamp(data.value("metallic", 0.0f), 0.0f, 1.0f);
    mat.roughness = std::clamp(data.value("roughness", 0.5f), 0.04f, 1.0f);
    mat.aoStrength = std::clamp(data.value("aoStrength", 1.0f), 0.0f, 1.0f);
    mat.normalScale = std::clamp(data.value("normalScale", 1.0f), 0.0f, 4.0f);
    mat.emissiveColor = ReadVec3(data, "emissiveColor", mat.emissiveColor);
    mat.emissiveIntensity = std::max(data.value("emissiveIntensity", 0.0f), 0.0f);
    mat.alphaCutoff = std::clamp(data.value("alphaCutoff", 0.5f), 0.0f, 1.0f);
    mat.doubleSided = data.value("doubleSided", false);
    mat.toonSteps = std::clamp(data.value("toonSteps", 3), 1, 12);
    mat.toonSmoothness = std::clamp(data.value("toonSmoothness", 0.06f), 0.001f, 0.5f);
    mat.rimColor = ReadVec3(data, "rimColor", mat.rimColor);
    mat.rimStrength = std::clamp(data.value("rimStrength", 0.25f), 0.0f, 2.0f);
    mat.customVertexShader = data.value("customVertexShader", std::string());
    mat.customFragmentShader = data.value("customFragmentShader", std::string());
    return mat;
}