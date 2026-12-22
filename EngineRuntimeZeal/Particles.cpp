#include "ZealConstants.h"
#include "Particles.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kTwoPi = 6.28318530718f;

    glm::vec3 SrgbToLinearRgb(const glm::vec3& c)
    {
        return glm::vec3(std::pow(std::max(c.r, 0.0f), ZealConstants::ParticleSystem::ColorGamma),
                         std::pow(std::max(c.g, 0.0f), ZealConstants::ParticleSystem::ColorGamma),
                         std::pow(std::max(c.b, 0.0f), ZealConstants::ParticleSystem::ColorGamma));
    }
}

const char* EmitterShapeToString(EmitterShape shape)
{
    switch (shape)
    {
    case EmitterShape::Point:  return "Point";
    case EmitterShape::Sphere: return "Sphere";
    case EmitterShape::Cone:   return "Cone";
    case EmitterShape::Box:    return "Box";
    }
    return "Cone";
}

EmitterShape EmitterShapeFromString(const std::string& text)
{
    if (text == "Point")  return EmitterShape::Point;
    if (text == "Sphere") return EmitterShape::Sphere;
    if (text == "Box")    return EmitterShape::Box;
    return EmitterShape::Cone;
}

float ParticleSystemRuntime::NextRand01()
{
    // Fast deterministic xorshift32 PRNG
    std::uint32_t x = rngState ? rngState : 0x12345678u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState = x;
    return static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

void ParticleSystemRuntime::Reset()
{
    particles.clear();
    elapsed = 0.0f;
    emitAccumulator = 0.0f;
}

void ParticleSystemRuntime::SpawnOne(const ParticleSystemComponent& cfg, const glm::mat4& emitterWorld)
{
    const std::size_t cap = static_cast<std::size_t>(std::clamp(cfg.maxParticles, 1, ZealConstants::ParticleSystem::CapacityLimit));
    if (particles.size() >= cap)
        return;

    glm::vec3 localPos(0.0f);
    glm::vec3 localDir(0.0f, 1.0f, 0.0f);

    if (cfg.shape == EmitterShape::Point)
    {
        const float z = NextRand01() * 2.0f - 1.0f;
        const float phi = NextRand01() * kTwoPi;
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        localDir = glm::vec3(r * std::cos(phi), z, r * std::sin(phi));
    }
    else if (cfg.shape == EmitterShape::Sphere)
    {
        const float z = NextRand01() * 2.0f - 1.0f;
        const float phi = NextRand01() * kTwoPi;
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        localDir = glm::vec3(r * std::cos(phi), z, r * std::sin(phi));
        localPos = localDir * (cfg.shapeRadius * std::cbrt(NextRand01()));
    }
    else if (cfg.shape == EmitterShape::Cone)
    {
        const float phi = NextRand01() * kTwoPi;
        const float radial = std::sqrt(NextRand01());
        const float maxAngle = glm::radians(std::clamp(cfg.shapeAngleDegrees, ZealConstants::ParticleSystem::MinShapeAngleDegrees, ZealConstants::ParticleSystem::MaxShapeAngleDegrees));
        const float tilt = maxAngle * radial;
        localPos = glm::vec3(std::cos(phi) * cfg.shapeRadius * radial, 0.0f, std::sin(phi) * cfg.shapeRadius * radial);
        localDir = glm::normalize(glm::vec3(std::sin(tilt) * std::cos(phi), std::cos(tilt), std::sin(tilt) * std::sin(phi)));
    }
    else if (cfg.shape == EmitterShape::Box)
    {
        localPos = glm::vec3(
            (NextRand01() * 2.0f - 1.0f) * cfg.shapeBoxExtents.x,
            (NextRand01() * 2.0f - 1.0f) * cfg.shapeBoxExtents.y,
            (NextRand01() * 2.0f - 1.0f) * cfg.shapeBoxExtents.z);
        localDir = glm::vec3(0.0f, 1.0f, 0.0f);
    }

    const float lifeMin = std::max(cfg.startLifetimeMin, ZealConstants::ParticleSystem::MinLifetimeSeconds);
    const float lifeMax = std::max(cfg.startLifetimeMax, lifeMin);
    const float speedMin = std::min(cfg.startSpeedMin, cfg.startSpeedMax);
    const float speedMax = std::max(cfg.startSpeedMin, cfg.startSpeedMax);

    const float speed = speedMin + (speedMax - speedMin) * NextRand01();
    // Orthonormalize emitter basis so non-uniform scale does not skew emission directions
    glm::mat3 rotMat(1.0f);
    for (int col = 0; col < 3; ++col) {
        const glm::vec3 axis(emitterWorld[col]);
        const float len = glm::length(axis);
        rotMat[col] = (len > 1e-5f) ? (axis / len) : glm::vec3(col == 0 ? 1.f : 0.f, col == 1 ? 1.f : 0.f, col == 2 ? 1.f : 0.f);
    }
    const glm::vec3 rawDir = rotMat * localDir;
    const glm::vec3 worldDir = glm::length(rawDir) > 1e-6f
        ? glm::normalize(rawDir) : glm::vec3(0.0f, 1.0f, 0.0f);

    Particle p;
    p.position = glm::vec3(emitterWorld * glm::vec4(localPos, 1.0f));
    p.velocity = worldDir * speed;
    p.age = 0.0f;
    p.lifetime = lifeMin + (lifeMax - lifeMin) * NextRand01();
    particles.push_back(p);
}

void ParticleSystemRuntime::EmitBurst(const ParticleSystemComponent& cfg, const glm::mat4& emitterWorld, int count)
{
    for (int i = 0; i < count; ++i)
        SpawnOne(cfg, emitterWorld);
}

void ParticleSystemRuntime::Update(const ParticleSystemComponent& cfg, const glm::mat4& emitterWorld, float dt)
{
    if (!cfg.enabled || dt <= 0.0f)
        return;

    // Advance existing particles and swap-remove expired ones
    for (std::size_t i = 0; i < particles.size();)
    {
        Particle& p = particles[i];
        p.age += dt;
        if (p.age >= p.lifetime)
        {
            particles[i] = particles.back();
            particles.pop_back();
            continue;
        }
        p.velocity.y += cfg.gravity * dt;
        p.position += p.velocity * dt;
        ++i;
    }

    if (!cfg.playing)
        return;

    const float prevElapsed = elapsed;
    const float dur = std::max(cfg.duration, ZealConstants::ParticleSystem::MinDuration);
    elapsed += dt;
    bool wrapped = false;
    if (cfg.loop && elapsed >= dur)
    {
        elapsed = std::fmod(elapsed, dur);
        wrapped = true;
    }

    const bool withinDuration = cfg.loop || (prevElapsed < dur);
    if (withinDuration && cfg.emissionRate > 0.0f)
    {
        const float emitDt = cfg.loop ? dt : std::max(0.0f, std::min(elapsed, dur) - prevElapsed);
        emitAccumulator += cfg.emissionRate * emitDt;
        const std::size_t cap = static_cast<std::size_t>(std::max(cfg.maxParticles, 1));
        const int room = (particles.size() < cap) ? static_cast<int>(cap - particles.size()) : 0;
        const int rawSpawn = (emitAccumulator > 0.0f) ? static_cast<int>(std::min(emitAccumulator, ZealConstants::ParticleSystem::MaxSpawnAccumulator)) : 0;
        emitAccumulator = std::max(0.0f, emitAccumulator - static_cast<float>(rawSpawn));
        const int toSpawn = std::min(rawSpawn, room);
        for (int i = 0; i < toSpawn; ++i)
            SpawnOne(cfg, emitterWorld);
    }

    // Trigger timed bursts when playback crosses their timestamp
    for (const ParticleBurst& b : cfg.bursts)
    {
        const bool crossedNormal = (!wrapped && prevElapsed <= b.time && elapsed > b.time);
        const bool crossedWrap = (wrapped && (b.time >= prevElapsed || b.time < elapsed));
        if (crossedNormal || crossedWrap)
            EmitBurst(cfg, emitterWorld, b.count);
    }
}

void ParticleSystemRuntime::BuildInstances(const ParticleSystemComponent& cfg,
                                           const glm::vec3& cameraPos,
                                           std::vector<ParticleInstanceGpu>& outInstances) const
{
    outInstances.clear();
    if (particles.empty())
        return;

    const int cols = std::max(cfg.flipbookCols, 1);
    const int rows = std::max(cfg.flipbookRows, 1);
    const int totalFrames = cols * rows;
    const float invCols = 1.0f / static_cast<float>(cols);
    const float invRows = 1.0f / static_cast<float>(rows);

    const glm::vec3 startLin = SrgbToLinearRgb(glm::vec3(cfg.startColor)) * std::max(cfg.emissiveBoost, 0.0f);
    const glm::vec3 endLin = SrgbToLinearRgb(glm::vec3(cfg.endColor)) * std::max(cfg.emissiveBoost, 0.0f);

    struct SortItem { ParticleInstanceGpu gpu; float distSq; };
    std::vector<SortItem> sorted;
    sorted.reserve(particles.size());

    for (const Particle& p : particles)
    {
        const float t = std::clamp(p.age / std::max(p.lifetime, 0.001f), 0.0f, 1.0f);
        const float size = cfg.startSize + (cfg.endSize - cfg.startSize) * t;
        const glm::vec3 rgb = glm::mix(startLin, endLin, t);
        const float alpha = cfg.startColor.a + (cfg.endColor.a - cfg.startColor.a) * t;

        const int frame = std::min(static_cast<int>(t * static_cast<float>(totalFrames)), totalFrames - 1);
        const int col = frame % cols;
        const int row = frame / cols;

        ParticleInstanceGpu inst;
        inst.posAndSize = glm::vec4(p.position, std::max(size, 0.001f));
        inst.color = glm::vec4(rgb, std::clamp(alpha, 0.0f, 1.0f));
        inst.uvRect = glm::vec4(static_cast<float>(col) * invCols, static_cast<float>(row) * invRows, invCols, invRows);

        const glm::vec3 toCam = p.position - cameraPos;
        sorted.push_back({ inst, glm::dot(toCam, toCam) });
    }

    // Back-to-front sort when using alpha blending (smoke/dust)
    if (!cfg.additiveBlend)
    {
        std::sort(sorted.begin(), sorted.end(),
            [](const SortItem& a, const SortItem& b) { return a.distSq > b.distSq; });
    }

    outInstances.reserve(sorted.size());
    for (const SortItem& item : sorted)
        outInstances.push_back(item.gpu);
}
