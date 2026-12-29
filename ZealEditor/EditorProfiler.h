#pragma once

#include "../EngineRuntimeZeal/GpuCulling.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

inline constexpr std::size_t kProfilerHistoryCapacity = 240;

// Single-frame CPU, GPU, culling, RAM, and VRAM telemetry sample
struct ProfilerFrameSample {
    std::uint64_t frameIndex = 0;
    float fps = 0.0f;
    float frameTotalMs = 0.0f;
    float cpuActiveMs = 0.0f;
    float simCpuMs = 0.0f;
    float animationCpuMs = 0.0f;
    float studioGpuMs = 0.0f;
    std::uint32_t skinMatrices = 0;
    std::uint32_t activeMorphs = 0;
    float renderCpuMs = 0.0f;
    float uiCpuMs = 0.0f;

    float gpuTotalMs = 0.0f;
    float gpuShadowsMs = 0.0f;
    float gpuPrepassMs = 0.0f;
    float gpuSsaoMs = 0.0f;
    float gpuSceneMs = 0.0f;
    float gpuPostFxMs = 0.0f;

    std::uint32_t drawCalls = 0;
    std::uint32_t impostorDraws = 0;
    std::uint32_t sceneObjects = 0;
    GpuCullStats cullStats;

    float ramProcessMb = 0.0f;
    float ramPrivateMb = 0.0f;
    float ramSystemUsedMb = 0.0f;
    float ramSystemTotalMb = 0.0f;

    float vramProcessMb = 0.0f;
    float vramUsedMb = 0.0f;
    float vramTotalMb = 0.0f;
    float vramAvailableMb = 0.0f;
    bool vramSupported = false;
    bool playMode = false;
};

// Fixed-size ring buffer storing recent frame telemetry for live graphs and spike inspection
class EditorProfiler {
public:
    void PushSample(ProfilerFrameSample sample) {
        if (paused) {
            return;
        }
        ++totalFramesPushed;
        sample.frameIndex = totalFramesPushed;
        ring[head] = sample;
        head = (head + 1) % kProfilerHistoryCapacity;
        if (count < kProfilerHistoryCapacity) {
            ++count;
        } else if (selectedChronoIndex > 0) {
            --selectedChronoIndex;
        }
    }

    void Clear() {
        head = 0;
        count = 0;
        selectedChronoIndex = -1;
    }

    void SetPaused(bool value) {
        paused = value;
    }

    bool IsPaused() const {
        return paused;
    }

    std::size_t SampleCount() const {
        return count;
    }

    const ProfilerFrameSample& SampleAtChronological(std::size_t index) const {
        const std::size_t oldest = (count < kProfilerHistoryCapacity) ? 0 : head;
        const std::size_t slot = (oldest + index) % kProfilerHistoryCapacity;
        return ring[slot];
    }

    const ProfilerFrameSample* Latest() const {
        if (count == 0) {
            return nullptr;
        }
        return &SampleAtChronological(count - 1);
    }

    const ProfilerFrameSample* InspectedSample() const {
        if (count == 0) {
            return nullptr;
        }
        if (selectedChronoIndex >= 0 && static_cast<std::size_t>(selectedChronoIndex) < count) {
            return &SampleAtChronological(static_cast<std::size_t>(selectedChronoIndex));
        }
        return Latest();
    }

    int SelectedIndex() const {
        return selectedChronoIndex;
    }

    void SetSelectedIndex(int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= count) {
            selectedChronoIndex = -1;
            return;
        }
        selectedChronoIndex = index;
    }

    void SelectLatest() {
        selectedChronoIndex = -1;
    }

    void SetGpuName(const std::string& name) {
        gpuName = name;
    }

    const std::string& GpuName() const {
        return gpuName;
    }

private:
    std::array<ProfilerFrameSample, kProfilerHistoryCapacity> ring{};
    std::size_t head = 0;
    std::size_t count = 0;
    std::uint64_t totalFramesPushed = 0;
    bool paused = false;
    int selectedChronoIndex = -1;
    std::string gpuName;
};
