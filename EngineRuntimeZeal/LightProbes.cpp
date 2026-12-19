#include "LightProbes.h"


#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kPi = 3.14159265359f;

    // Evaluates the 9 real Spherical Harmonics basis functions Y_l^m(dir)
    void EvalShBasis(const glm::vec3& d, float outBasis[9])
    {
        outBasis[0] = 0.282095f;
        outBasis[1] = 0.488603f * d.y;
        outBasis[2] = 0.488603f * d.z;
        outBasis[3] = 0.488603f * d.x;
        outBasis[4] = 1.092548f * d.x * d.y;
        outBasis[5] = 1.092548f * d.y * d.z;
        outBasis[6] = 0.315392f * (3.0f * d.z * d.z - 1.0f);
        outBasis[7] = 1.092548f * d.x * d.z;
        outBasis[8] = 0.546274f * (d.x * d.x - d.y * d.y);
    }
}

void SphericalHarmonicsL2::Clear()
{
    for (std::size_t i = 0; i < coeff.size(); ++i)
        coeff[i] = glm::vec3(0.0f);
}

void SphericalHarmonicsL2::AddDirectionalSample(const glm::vec3& dir, const glm::vec3& radiance, float weight)
{
    const float len = glm::length(dir);
    if (len < 1e-6f)
        return;
    const glm::vec3 n = dir / len;
    float basis[9]{};
    EvalShBasis(n, basis);

    // Cosine lobe convolution weights for diffuse irradiance (Ramamoorthi & Hanrahan)
    const float bandWeight[9] = {
        kPi,
        2.0f * kPi / 3.0f, 2.0f * kPi / 3.0f, 2.0f * kPi / 3.0f,
        kPi / 4.0f, kPi / 4.0f, kPi / 4.0f, kPi / 4.0f, kPi / 4.0f
    };

    for (std::size_t i = 0; i < 9; ++i)
        coeff[i] += radiance * (basis[i] * bandWeight[i] * weight);
}

glm::vec3 SphericalHarmonicsL2::Evaluate(const glm::vec3& normal) const
{
    const float len = glm::length(normal);
    const glm::vec3 n = len > 1e-6f ? (normal / len) : glm::vec3(0.0f, 1.0f, 0.0f);
    float basis[9]{};
    EvalShBasis(n, basis);

    glm::vec3 irradiance(0.0f);
    for (std::size_t i = 0; i < 9; ++i)
        irradiance += coeff[i] * basis[i];
    return glm::max(irradiance, glm::vec3(0.0f));
}

SphericalHarmonicsL2 SphericalHarmonicsL2::BakeSkyAndSun(const glm::vec3& skyZenith,
    const glm::vec3& skyHorizon,
    const glm::vec3& groundColor,
    const glm::vec3& sunDir,
    const glm::vec3& sunColor)
{
    SphericalHarmonicsL2 sh;
    sh.Clear();

    const glm::vec3 safeSun = glm::length(sunDir) > 1e-6f ? glm::normalize(sunDir) : glm::normalize(glm::vec3(0.5f, 0.8f, 0.35f));

    // Fibonacci sphere integration (256 uniform directions over 4*pi steradians)
    constexpr int kSamples = 256;
    const float dOmega = (4.0f * kPi) / static_cast<float>(kSamples);
    const float goldenAngle = kPi * (3.0f - std::sqrt(5.0f));

    for (int i = 0; i < kSamples; ++i)
    {
        const float y = 1.0f - (static_cast<float>(i) + 0.5f) * (2.0f / static_cast<float>(kSamples));
        const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float theta = goldenAngle * static_cast<float>(i);
        const glm::vec3 dir(std::cos(theta) * radius, y, std::sin(theta) * radius);

        glm::vec3 radiance;
        if (dir.y >= 0.0f)
        {
            const float t = std::pow(dir.y, 0.6f);
            radiance = glm::mix(skyHorizon, skyZenith, t);
        }
        else
        {
            const float t = std::clamp(-dir.y * 2.0f, 0.0f, 1.0f);
            radiance = glm::mix(skyHorizon * 0.5f, groundColor, t);
        }

        // Subtle warm bounce around the sun direction
        const float sunDot = std::max(glm::dot(dir, safeSun), 0.0f);
        radiance += sunColor * (std::pow(sunDot, 8.0f) * 0.35f);

        sh.AddDirectionalSample(dir, radiance, dOmega / kPi);
    }

    return sh;
}