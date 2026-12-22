#include "JobSystem.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace Zeal {

namespace {

struct QueuedJob {
    JobSystem::JobFn fn = nullptr;
    void* userData = nullptr;
};

struct JobSystemState {
    std::mutex mutex;
    std::condition_variable workCv;
    std::condition_variable idleCv;
    std::deque<QueuedJob> queue;
    std::vector<std::thread> workers;
    std::atomic<std::uint32_t> workerCount{ 0 };
    std::atomic<bool> initialized{ false };
    std::atomic<bool> shuttingDown{ false };
    std::size_t activeJobs = 0;

    ~JobSystemState() {
        StopWorkers();
    }

    void StartWorkers(std::uint32_t count) {
        StopWorkers();

        {
            std::lock_guard<std::mutex> lock(mutex);
            shuttingDown.store(false, std::memory_order_release);
            workerCount.store(count, std::memory_order_release);
            initialized.store(true, std::memory_order_release);
        }

        workers.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            workers.emplace_back([this, i]() { WorkerLoop(i); });
        }
    }

    void StopWorkers() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!initialized.load(std::memory_order_acquire) && workers.empty()) {
                return;
            }
            shuttingDown.store(true, std::memory_order_release);
        }
        workCv.notify_all();

        for (std::thread& t : workers) {
            if (t.joinable()) {
                t.join();
            }
        }
        workers.clear();

        // Drain any remaining jobs on shutdown so callers never leak resources.
        std::deque<QueuedJob> leftover;
        {
            std::lock_guard<std::mutex> lock(mutex);
            leftover.swap(queue);
            workerCount.store(0, std::memory_order_release);
            initialized.store(false, std::memory_order_release);
            activeJobs = 0;
        }
        for (const QueuedJob& job : leftover) {
            if (job.fn) {
                job.fn(job.userData);
            }
        }
    }

    void EnsureInitialized() {
        if (!initialized.load(std::memory_order_acquire)) {
            static std::mutex initMutex;
            std::lock_guard<std::mutex> lock(initMutex);
            if (!initialized.load(std::memory_order_acquire)) {
                const unsigned int hw = std::thread::hardware_concurrency();
                const std::uint32_t autoWorkers = (hw > 1u) ? static_cast<std::uint32_t>(hw - 1u) : 1u;
                StartWorkers(autoWorkers);
            }
        }
    }

    void WorkerLoop(std::uint32_t /*workerIndex*/) {
        for (;;) {
            QueuedJob job;
            {
                std::unique_lock<std::mutex> lock(mutex);
                workCv.wait(lock, [this]() {
                    return shuttingDown.load(std::memory_order_acquire) || !queue.empty();
                });
                if (shuttingDown.load(std::memory_order_acquire) && queue.empty()) {
                    return;
                }
                job = queue.front();
                queue.pop_front();
                ++activeJobs;
            }

            if (job.fn) {
                job.fn(job.userData);
            }

            {
                std::lock_guard<std::mutex> lock(mutex);
                --activeJobs;
                if (activeJobs == 0 && queue.empty()) {
                    idleCv.notify_all();
                }
            }
        }
    }
};

JobSystemState& GlobalState() {
    static JobSystemState state;
    return state;
}

struct ParallelForWork {
    std::size_t count = 0;
    std::size_t grainSize = 1;
    JobSystem::ParallelRangeFn fn = nullptr;
    void* userData = nullptr;
    std::atomic<std::size_t> nextIndex{ 0 };
    std::atomic<std::size_t> activeHelpers{ 0 };
};

void ExecuteParallelForChunks(ParallelForWork* work, std::size_t workerSlot) {
    for (;;) {
        const std::size_t begin = work->nextIndex.fetch_add(work->grainSize, std::memory_order_relaxed);
        if (begin >= work->count) {
            break;
        }
        const std::size_t end = std::min(work->count, begin + work->grainSize);
        work->fn(begin, end, workerSlot, work->userData);
    }
}

void ParallelForWorkerTrampoline(void* ud) {
    auto* work = static_cast<ParallelForWork*>(ud);
    static thread_local std::size_t tlsWorkerId = 0;
    if (tlsWorkerId == 0) {
        static std::atomic<std::size_t> nextWorkerSlot{ 1 };
        tlsWorkerId = nextWorkerSlot.fetch_add(1, std::memory_order_relaxed);
    }
    ExecuteParallelForChunks(work, tlsWorkerId);
    work->activeHelpers.fetch_sub(1, std::memory_order_release);
}

} // namespace

void JobSystem::Initialize(std::uint32_t workerThreads, bool explicitSingleThread) {
    JobSystemState& state = GlobalState();
    std::uint32_t target = 0;
    if (!explicitSingleThread) {
        if (workerThreads == 0) {
            const unsigned int hw = std::thread::hardware_concurrency();
            target = (hw > 1u) ? static_cast<std::uint32_t>(hw - 1u) : 1u;
        } else {
            target = workerThreads;
        }
    }
    state.StartWorkers(target);
}

void JobSystem::Shutdown() {
    GlobalState().StopWorkers();
}

bool JobSystem::IsInitialized() noexcept {
    return GlobalState().initialized.load(std::memory_order_acquire);
}

std::uint32_t JobSystem::WorkerCount() noexcept {
    JobSystemState& state = GlobalState();
    if (!state.initialized.load(std::memory_order_acquire)) {
        state.EnsureInitialized();
    }
    return state.workerCount.load(std::memory_order_acquire);
}

std::uint32_t JobSystem::TotalConcurrency() noexcept {
    return WorkerCount() + 1u;
}

void JobSystem::Submit(JobFn fn, void* userData) {
    if (!fn) return;
    JobSystemState& state = GlobalState();
    state.EnsureInitialized();

    if (state.workerCount.load(std::memory_order_acquire) == 0) {
        fn(userData);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.queue.push_back({ fn, userData });
    }
    state.workCv.notify_one();
}

void JobSystem::SubmitBatch(JobFn fn, void* const* userDataItems, std::size_t count) {
    if (!fn || !userDataItems || count == 0) return;
    JobSystemState& state = GlobalState();
    state.EnsureInitialized();

    if (state.workerCount.load(std::memory_order_acquire) == 0) {
        for (std::size_t i = 0; i < count; ++i) {
            fn(userDataItems[i]);
        }
        return;
    }

    {
        std::lock_guard<std::mutex> lock(state.mutex);
        for (std::size_t i = 0; i < count; ++i) {
            state.queue.push_back({ fn, userDataItems[i] });
        }
    }
    if (count == 1) {
        state.workCv.notify_one();
    } else {
        state.workCv.notify_all();
    }
}

void JobSystem::ParallelFor(std::size_t count,
                            std::size_t grainSize,
                            ParallelRangeFn fn,
                            void* userData) {
    if (count == 0 || !fn) return;
    const std::size_t safeGrain = std::max<std::size_t>(1, grainSize);

    JobSystemState& state = GlobalState();
    state.EnsureInitialized();
    const std::uint32_t workers = state.workerCount.load(std::memory_order_acquire);

    const std::size_t numChunks = (count + safeGrain - 1) / safeGrain;
    if (workers == 0 || numChunks <= 1) {
        fn(0, count, 0, userData);
        return;
    }

    const std::size_t helperCount = std::min<std::size_t>(workers, numChunks - 1);

    ParallelForWork work;
    work.count = count;
    work.grainSize = safeGrain;
    work.fn = fn;
    work.userData = userData;
    work.nextIndex.store(0, std::memory_order_relaxed);
    work.activeHelpers.store(helperCount, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(state.mutex);
        for (std::size_t i = 0; i < helperCount; ++i) {
            state.queue.push_back({ &ParallelForWorkerTrampoline, &work });
        }
    }
    if (helperCount == 1) {
        state.workCv.notify_one();
    } else {
        state.workCv.notify_all();
    }

    // Caller thread participates as workerSlot 0
    ExecuteParallelForChunks(&work, 0);

    // Wait for any helper workers still finishing their final chunk
    while (work.activeHelpers.load(std::memory_order_acquire) > 0) {
        std::this_thread::yield();
    }
}

void JobSystem::WaitIdle() {
    JobSystemState& state = GlobalState();
    if (!state.initialized.load(std::memory_order_acquire)) return;
    std::unique_lock<std::mutex> lock(state.mutex);
    state.idleCv.wait(lock, [&state]() {
        return state.activeJobs == 0 && state.queue.empty();
    });
}

} // namespace Zeal
