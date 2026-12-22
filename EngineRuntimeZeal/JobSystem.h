#pragma once

#include "EngineExport.h"

#include <cstddef>
#include <cstdint>

namespace Zeal {

// Shared multithreaded worker pool (DEC04: single pool shared by Jolt Physics, future Voronoi & Cloth).
// All DLL-exported entry points use ABI-safe C function pointers + void* context (zero std::function across DLL boundary).
class JobSystem {
public:
    using JobFn = void (*)(void* userData);
    using ParallelRangeFn = void (*)(std::size_t begin, std::size_t end, std::size_t workerIndex, void* userData);

    // Initializes or reconfigures the global worker pool.
    // workerThreads == 0 && !explicitSingleThread -> auto-detect max(1, hardware_concurrency - 1).
    // explicitSingleThread == true -> 0 background workers (inline execution on caller thread).
    ENGINE_API static void Initialize(std::uint32_t workerThreads = 0, bool explicitSingleThread = false);
    ENGINE_API static void Shutdown();
    ENGINE_API static bool IsInitialized() noexcept;
    ENGINE_API static std::uint32_t WorkerCount() noexcept;
    ENGINE_API static std::uint32_t TotalConcurrency() noexcept;

    // Submits a single fire-and-forget job (or runs inline when WorkerCount() == 0).
    ENGINE_API static void Submit(JobFn fn, void* userData);

    // Submits N jobs under a single queue lock + wake signal (optimized for Jolt QueueJobs).
    ENGINE_API static void SubmitBatch(JobFn fn, void* const* userDataItems, std::size_t count);

    // Executes [0, count) in chunks of at least grainSize across workers AND the caller thread.
    // Safe for nested ParallelFor calls (caller thread actively participates, preventing deadlocks).
    ENGINE_API static void ParallelFor(std::size_t count,
                                       std::size_t grainSize,
                                       ParallelRangeFn fn,
                                       void* userData);

    // Blocks until all queued and currently running jobs have completed.
    ENGINE_API static void WaitIdle();

    // Header-only C++ convenience wrapper for lambdas: fn(std::size_t index, std::size_t workerIndex).
    template <typename Fn>
    static void ParallelFor(std::size_t count, std::size_t grainSize, Fn&& fn) {
        struct Context {
            Fn* callable;
        };
        Context ctx{ &fn };
        ParallelFor(
            count,
            grainSize,
            [](std::size_t begin, std::size_t end, std::size_t workerIndex, void* userData) {
                auto* c = static_cast<Context*>(userData);
                for (std::size_t i = begin; i < end; ++i) {
                    (*c->callable)(i, workerIndex);
                }
            },
            &ctx);
    }
};

} // namespace Zeal
