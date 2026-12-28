#pragma once

#include "ayana/core/Types.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace ayana {

// Counts outstanding jobs. A group of jobs shares one counter; wait() on it
// returns when every job in the group has finished.
class JobCounter {
public:
    bool done() const { return m_pending.load(std::memory_order_acquire) == 0; }
    u32 pending() const { return m_pending.load(std::memory_order_acquire); }

private:
    friend class JobSystem;
    std::atomic<u32> m_pending{0};
};

// Fixed-size pool of worker threads fed from one shared queue.
//
// wait() does not block idly: the waiting thread executes queued jobs until
// its counter reaches zero. This makes nested parallelism (a job that itself
// calls parallelFor) deadlock-free.
class JobSystem {
public:
    using Job = std::function<void()>;

    // workerCount == 0 picks hardware_concurrency() - 1 (at least 1).
    explicit JobSystem(u32 workerCount = 0);
    ~JobSystem();
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    u32 workerCount() const { return static_cast<u32>(m_workers.size()); }

    void run(JobCounter& counter, Job job);
    void wait(JobCounter& counter);

    // Calls fn(begin, end) over [0, count) split into chunks of at most
    // `grain` items, in parallel, and returns when all chunks are done.
    // The calling thread participates.
    void parallelFor(u32 count, u32 grain, const std::function<void(u32 begin, u32 end)>& fn);

private:
    struct Task {
        Job job;
        JobCounter* counter;
    };

    void workerLoop(std::stop_token stop);
    bool tryRunOne();
    static void execute(Task& task);

    std::mutex m_mutex;
    std::condition_variable_any m_cv;
    std::deque<Task> m_queue;
    std::vector<std::jthread> m_workers;
};

// The pool that the engine's own systems share, for what they do in a frame: pixel worlds, animated characters. Started when it's first used.
JobSystem& sharedWorkers();

} // namespace ayana
