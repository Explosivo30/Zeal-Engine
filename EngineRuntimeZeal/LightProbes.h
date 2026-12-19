#pragma once

#include "EngineExport.h"

#include <glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

//The idea is intead of storing a photo every 360 angle too heavy we are goint to add the ambient light in 360 with 9 colors vec3
// 9 colors 1 constant 3 linear and 5 cuadratics.

// 9 RGB coefficients for 2nd-order Spherical Harmonics L2 diffuse the irradiance , I try to match Unity Light Probes
struct SphericalHarmonicsL2
{
    std::array<glm::vec3, 9> coeff{};

    ENGINE_API void Clear();
    ENGINE_API void AddDirectionalSample(const glm::vec3& dir, const glm::vec3& radiance, float weight);
    ENGINE_API glm::vec3 Evaluate(const glm::vec3& normal) const;

    // Bakes a procedural sky + sun + ground hemisphere directly into L2 SH coefficients
    ENGINE_API static SphericalHarmonicsL2 BakeSkyAndSun(const glm::vec3& skyZenith,
        const glm::vec3& skyHorizon,
        const glm::vec3& groundColor,
        const glm::vec3& sunDir,
        const glm::vec3& sunColor);
};

// GPU std140 UBO layout at binding = 3 (matches ZealProbes.glsl)
struct alignas(16) ProbeUniformData
{
    glm::vec4 sh[9]{};       // xyz = SH L2 RGB coefficient, w = unused
    glm::vec4 skyParams{};   // xyz = sunDir, w = useSH (1.0 when baked probe active)

    static ProbeUniformData FromSH(const SphericalHarmonicsL2& probe, const glm::vec3& sunDir, bool active = true)
    {
        ProbeUniformData ubo;
        for (int i = 0; i < 9; ++i)
            ubo.sh[i] = glm::vec4(probe.coeff[static_cast<std::size_t>(i)], 0.0f);
        ubo.skyParams = glm::vec4(sunDir, active ? 1.0f : 0.0f);
        return ubo;
    }
};

// Scene component of a 3D grid of baked Light Probes
struct LightProbeGroupComponent
{
    bool enabled = true;
    glm::ivec3 gridSize{ 2, 2, 2 };
    glm::vec3 spacing{ 4.0f, 3.0f, 4.0f };
    SphericalHarmonicsL2 bakedIrradiance;
    bool baked = false;
};