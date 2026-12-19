#pragma once

#include "EngineExport.h"
#include "ZealTime.h"

#include <glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

enum class EmitterShape : std::uint8_t
{
    Point,
    Sphere,
    Cone,
    Box
};

struct ParticleBurst
{
    float time = 0.0f;
    int count = 20;
};

// Serializable emitter configuration attached to a GameObject
struct ParticleSystemComponent
{
    bool enabled = true;
    bool playing = true;
    bool loop = true;
    float duration = 5.0f;
    int maxParticles = 256;
    float emissionRate = 25.0f; // Particles per second
    std::vector<ParticleBurst> bursts;

    EmitterShape shape = EmitterShape::Cone;
    float shapeRadius = 0.35f;
    float shapeAngleDegrees = 25.0f; // Used when shape == Cone
    glm::vec3 shapeBoxExtents{ 0.5f, 0.5f, 0.5f };

    float startLifetimeMin = 0.8f;
    float startLifetimeMax = 1.6f;
    float startSpeedMin = 1.5f;
    float startSpeedMax = 3.5f;
    float gravity = -4.5f;

    float startSize = 0.25f;
    float endSize = 0.05f;
    glm::vec4 startColor{ 1.0f, 0.75f, 0.25f, 1.0f };
    glm::vec4 endColor{ 1.0f, 0.15f, 0.02f, 0.0f };
    float emissiveBoost = 2.5f; // Multiplier > 1.0 triggers HDR Bloom on sparks/fire

    std::string texture;
    int flipbookCols = 1;
    int flipbookRows = 1;
    bool additiveBlend = true;
    TimeChannelId timeChannel = TimeChannels::Effects;
};

// Per-instance GPU data uploaded once per frame for instanced billboard rendering
struct alignas(16) ParticleInstanceGpu
{
    glm::vec4 posAndSize{ 0.0f, 0.0f, 0.0f, 0.2f }; // xyz = world pos, w = billboard size
    glm::vec4 color{ 1.0f };                        // linear HDR rgba
    glm::vec4 uvRect{ 0.0f, 0.0f, 1.0f, 1.0f };     // xy = flipbook offset, zw = flipbook scale
};

// Runtime simulation state for one ParticleSystemComponent
class ParticleSystemRuntime
{
public:
    struct Particle
    {
        glm::vec3 position{ 0.0f };
        glm::vec3 velocity{ 0.0f };
        float age = 0.0f;
        float lifetime = 1.0f;
    };

    ENGINE_API void Reset();
    ENGINE_API void EmitBurst(const ParticleSystemComponent& cfg, const glm::mat4& emitterWorld, int count);
    ENGINE_API void Update(const ParticleSystemComponent& cfg, const glm::mat4& emitterWorld, float dt);
    ENGINE_API void BuildInstances(const ParticleSystemComponent& cfg,
                                   const glm::vec3& cameraPos,
                                   std::vector<ParticleInstanceGpu>& outInstances) const;

    std::size_t ActiveCount() const { return particles.size(); }
    float ElapsedTime() const { return elapsed; }

private:
    void SpawnOne(const ParticleSystemComponent& cfg, const glm::mat4& emitterWorld);
    float NextRand01();

    std::vector<Particle> particles;
    float elapsed = 0.0f;
    float emitAccumulator = 0.0f;
    std::uint32_t rngState = 0x12345678u;
};

ENGINE_API const char* EmitterShapeToString(EmitterShape shape);
ENGINE_API EmitterShape EmitterShapeFromString(const std::string& text);
