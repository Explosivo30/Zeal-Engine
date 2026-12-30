#pragma once

#include "EngineExport.h"

#include <chrono>
#include <cstdint>
#include <string>

namespace Zeal {

enum class LoadMetricCategory {
    EngineInit = 0,
    SceneDeserialize,
    Textures,
    Meshes,
    Animations,
    Audio,
    Shaders,
    GpuUpload,
    PhysicsInit,
    ScriptInit
};

struct LoadMetrics {
    std::string sessionLabel;

    double engineInitMs = 0.0;
    double sceneDeserializeMs = 0.0;

    double texturesLoadMs = 0.0;
    std::uint32_t textureCount = 0;

    double meshesLoadMs = 0.0;
    std::uint32_t meshCount = 0;

    double animationsLoadMs = 0.0;
    std::uint32_t animationCount = 0;

    double audioLoadMs = 0.0;
    std::uint32_t audioCount = 0;

    double shadersLoadMs = 0.0;
    std::uint32_t shaderCount = 0;

    double gpuUploadMs = 0.0;
    std::uint32_t gpuUploadCount = 0;

    double physicsInitMs = 0.0;
    double scriptInitMs = 0.0;

    double timeToFirstVisibleFrameMs = 0.0;
    double totalTimeToInteractiveMs = 0.0;

    std::uint64_t peakRamBytes = 0;
    std::uint64_t currentRamBytes = 0;
    std::uint64_t vramUsedBytes = 0;
    std::uint64_t vramBudgetBytes = 0;
    bool vramSupported = false;
    bool sessionActive = false;
};

// Thread-safe load-time profiler and memory instrumentation system.
class LoadProfiler {
public:
    LoadProfiler() = delete;

    ENGINE_API static void BeginSession(const char* label = "Startup");
    ENGINE_API static void MarkFirstVisibleFrame();
    ENGINE_API static void EndSession(bool queryOpenGLVram = false, bool logSummary = true);
    ENGINE_API static void Reset();

    // Thread-safe phase accumulation (safe to call from JobSystem workers).
    ENGINE_API static void RecordPhase(LoadMetricCategory category,
                                       double milliseconds,
                                       std::uint32_t itemCount = 1);

    // Samples process RAM (including OS PeakWorkingSetSize) and GPU VRAM.
    ENGINE_API static void SampleMemory(bool queryOpenGLVram = false);

    ENGINE_API static LoadMetrics GetMetrics();
    ENGINE_API static std::string FormatSummary();
    ENGINE_API static bool IsSessionActive() noexcept;
};

// RAII scoped timer that records elapsed milliseconds into LoadProfiler.
class ScopedLoadTimer {
public:
    explicit ScopedLoadTimer(LoadMetricCategory cat, std::uint32_t count = 1) noexcept
        : category(cat), itemCount(count), start(std::chrono::steady_clock::now()) {}

    ~ScopedLoadTimer() {
        const auto end = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(end - start).count();
        LoadProfiler::RecordPhase(category, ms, itemCount);
    }

    ScopedLoadTimer(const ScopedLoadTimer&) = delete;
    ScopedLoadTimer& operator=(const ScopedLoadTimer&) = delete;

private:
    LoadMetricCategory category;
    std::uint32_t itemCount;
    std::chrono::steady_clock::time_point start;
};

} // namespace Zeal
