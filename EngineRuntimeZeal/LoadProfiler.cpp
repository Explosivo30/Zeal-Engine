#include "LoadProfiler.h"
#include "Debug.h"
#include "Platform.h"

#include <GL/glew.h>

#include <algorithm>
#include <iomanip>
#include <mutex>
#include <sstream>

#if defined(_WIN32)
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
    #include <psapi.h>
#endif

namespace Zeal {

namespace {

constexpr GLenum kGlGpuMemoryInfoDedicatedVidmemNvx = 0x9047;
constexpr GLenum kGlGpuMemoryInfoCurrentAvailableVidmemNvx = 0x9049;
constexpr GLenum kGlTextureFreeMemoryAti = 0x87FC;

struct ProfilerState {
    std::mutex mutex;
    LoadMetrics metrics;
    std::chrono::steady_clock::time_point sessionStart{};
    bool firstVisibleMarked = false;
};

ProfilerState& State() {
    static ProfilerState s;
    return s;
}

std::uint64_t QueryPeakWorkingSetBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<std::uint64_t>(pmc.PeakWorkingSetSize);
    }
#endif
    return 0;
}

void QueryMemoryInto(LoadMetrics& out, bool queryOpenGLVram) {
    const Platform::MemorySnapshot mem = Platform::QueryMemorySnapshot();
    out.currentRamBytes = mem.processWorkingSetBytes;
    const std::uint64_t osPeak = QueryPeakWorkingSetBytes();
    out.peakRamBytes = std::max({ out.peakRamBytes, mem.processWorkingSetBytes, osPeak });

    const Platform::GpuMemorySnapshot dxgiVram = Platform::QueryGpuMemorySnapshot();
    if (dxgiVram.supported) {
        out.vramSupported = true;
        out.vramUsedBytes = std::max(out.vramUsedBytes, dxgiVram.processUsedBytes);
        out.vramBudgetBytes = dxgiVram.budgetBytes > 0 ? dxgiVram.budgetBytes : dxgiVram.dedicatedTotalBytes;
        return;
    }

    if (queryOpenGLVram && glGetIntegerv != nullptr) {
        // Fallback for drivers/platforms where DXGI is unavailable (e.g. Linux or NVX/ATI GL extensions).
        while (glGetError() != GL_NO_ERROR) {}
        GLint totalKb = 0;
        GLint availKb = 0;
        glGetIntegerv(kGlGpuMemoryInfoDedicatedVidmemNvx, &totalKb);
        glGetIntegerv(kGlGpuMemoryInfoCurrentAvailableVidmemNvx, &availKb);
        if (glGetError() == GL_NO_ERROR && totalKb > 0) {
            const std::uint64_t totalBytes = static_cast<std::uint64_t>(totalKb) * 1024ull;
            const std::uint64_t availBytes = static_cast<std::uint64_t>(std::max(0, availKb)) * 1024ull;
            out.vramSupported = true;
            out.vramBudgetBytes = totalBytes;
            out.vramUsedBytes = (totalBytes > availBytes) ? (totalBytes - availBytes) : 0ull;
            return;
        }
        while (glGetError() != GL_NO_ERROR) {}
        GLint atiMem[4] = { 0, 0, 0, 0 };
        glGetIntegerv(kGlTextureFreeMemoryAti, atiMem);
        if (glGetError() == GL_NO_ERROR && atiMem[0] > 0) {
            out.vramSupported = true;
            out.vramBudgetBytes = static_cast<std::uint64_t>(atiMem[0]) * 1024ull;
        }
        while (glGetError() != GL_NO_ERROR) {}
    }
}

double BytesToMiB(std::uint64_t bytes) {
    return static_cast<double>(bytes) / (1024.0 * 1024.0);
}

} // namespace

void LoadProfiler::BeginSession(const char* label) {
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.metrics = LoadMetrics{};
    s.metrics.sessionLabel = (label != nullptr && label[0] != '\0') ? std::string(label) : std::string("Startup");
    s.metrics.sessionActive = true;
    s.sessionStart = std::chrono::steady_clock::now();
    s.firstVisibleMarked = false;
    QueryMemoryInto(s.metrics, false);
}

void LoadProfiler::MarkFirstVisibleFrame() {
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.metrics.sessionActive || s.firstVisibleMarked) return;
    const auto now = std::chrono::steady_clock::now();
    s.metrics.timeToFirstVisibleFrameMs =
        std::chrono::duration<double, std::milli>(now - s.sessionStart).count();
    s.firstVisibleMarked = true;
}

void LoadProfiler::EndSession(bool queryOpenGLVram, bool logSummary) {
    std::string summary;
    {
        ProfilerState& s = State();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.metrics.sessionActive) {
            const auto now = std::chrono::steady_clock::now();
            s.metrics.totalTimeToInteractiveMs =
                std::chrono::duration<double, std::milli>(now - s.sessionStart).count();
            if (!s.firstVisibleMarked) {
                s.metrics.timeToFirstVisibleFrameMs = s.metrics.totalTimeToInteractiveMs;
                s.firstVisibleMarked = true;
            }
            s.metrics.sessionActive = false;
        }
        QueryMemoryInto(s.metrics, queryOpenGLVram);
    }
    if (logSummary) {
        summary = FormatSummary();
        Debug::Log(summary.c_str());
    }
}

void LoadProfiler::Reset() {
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.metrics = LoadMetrics{};
    s.firstVisibleMarked = false;
}

void LoadProfiler::RecordPhase(LoadMetricCategory category, double milliseconds, std::uint32_t itemCount) {
    if (milliseconds < 0.0) milliseconds = 0.0;
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    switch (category) {
    case LoadMetricCategory::EngineInit:
        s.metrics.engineInitMs += milliseconds;
        break;
    case LoadMetricCategory::SceneDeserialize:
        s.metrics.sceneDeserializeMs += milliseconds;
        break;
    case LoadMetricCategory::Textures:
        s.metrics.texturesLoadMs += milliseconds;
        s.metrics.textureCount += itemCount;
        break;
    case LoadMetricCategory::Meshes:
        s.metrics.meshesLoadMs += milliseconds;
        s.metrics.meshCount += itemCount;
        break;
    case LoadMetricCategory::Animations:
        s.metrics.animationsLoadMs += milliseconds;
        s.metrics.animationCount += itemCount;
        break;
    case LoadMetricCategory::Audio:
        s.metrics.audioLoadMs += milliseconds;
        s.metrics.audioCount += itemCount;
        break;
    case LoadMetricCategory::Shaders:
        s.metrics.shadersLoadMs += milliseconds;
        s.metrics.shaderCount += itemCount;
        break;
    case LoadMetricCategory::GpuUpload:
        s.metrics.gpuUploadMs += milliseconds;
        s.metrics.gpuUploadCount += itemCount;
        break;
    case LoadMetricCategory::PhysicsInit:
        s.metrics.physicsInitMs += milliseconds;
        break;
    case LoadMetricCategory::ScriptInit:
        s.metrics.scriptInitMs += milliseconds;
        break;
    }
}

void LoadProfiler::SampleMemory(bool queryOpenGLVram) {
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    QueryMemoryInto(s.metrics, queryOpenGLVram);
}

LoadMetrics LoadProfiler::GetMetrics() {
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.metrics;
}

bool LoadProfiler::IsSessionActive() noexcept {
    ProfilerState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.metrics.sessionActive;
}

std::string LoadProfiler::FormatSummary() {
    const LoadMetrics m = GetMetrics();
    std::ostringstream out;
    out << std::fixed << std::setprecision(1);
    out << "[LoadProfiler] Session=\"" << (m.sessionLabel.empty() ? "Startup" : m.sessionLabel) << "\""
        << " | FirstFrame=" << m.timeToFirstVisibleFrameMs << "ms"
        << " | Interactive=" << m.totalTimeToInteractiveMs << "ms"
        << " | EngineInit=" << m.engineInitMs << "ms"
        << " | Shaders=" << m.shadersLoadMs << "ms"
        << " | SceneParse=" << m.sceneDeserializeMs << "ms"
        << " | Meshes=" << m.meshesLoadMs << "ms(" << m.meshCount << ")"
        << " | Textures=" << m.texturesLoadMs << "ms(" << m.textureCount << ")"
        << " | Animations=" << m.animationsLoadMs << "ms(" << m.animationCount << ")"
        << " | Audio=" << m.audioLoadMs << "ms(" << m.audioCount << ")"
        << " | GpuUpload=" << m.gpuUploadMs << "ms(" << m.gpuUploadCount << ")"
        << " | Physics=" << m.physicsInitMs << "ms"
        << " | Scripts=" << m.scriptInitMs << "ms"
        << " | PeakRAM=" << BytesToMiB(m.peakRamBytes) << "MiB";
    if (m.vramSupported) {
        out << " | VRAM=" << BytesToMiB(m.vramUsedBytes) << "/" << BytesToMiB(m.vramBudgetBytes) << "MiB";
    }
    return out.str();
}

} // namespace Zeal
