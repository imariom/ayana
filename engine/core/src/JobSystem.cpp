#include "ayana/core/JobSystem.h"

#include "ayana/core/Assert.h"
#include "ayana/core/Profile.h"

#include <algorithm>
#include <string>

namespace ayana {

JobSystem::JobSystem(u32 workerCount) {
    if (workerCount == 0) {
        const u32 hw = std::thread::hardware_concurrency();
        workerCount = hw > 1 ? hw - 1 : 1;
    }
    m_workers.reserve(workerCount);
    for (u32 i = 0; i < workerCount; ++i) {
        m_workers.emplace_back([this, i](std::stop_token stop) {
            AYANA_PROFILE_THREAD_NAME(("Worker " + std::to_string(i)).c_str());
            workerLoop(stop);
        });
    }
}

JobSystem::~JobSystem() {
    for (auto& w : m_workers) w.request_stop();
    m_cv.notify_all();
    m_workers.clear(); // joins
    AYANA_ASSERT(m_queue.empty(), "JobSystem destroyed with pending jobs");
}

void JobSystem::run(JobCounter& counter, Job job) {
    counter.m_pending.fetch_add(1, std::memory_order_acq_rel);
    {
        std::scoped_lock lock(m_mutex);
        m_queue.push_back({std::move(job), &counter});
    }
    m_cv.notify_one();
}

void JobSystem::execute(Task& task) {
    {
        AYANA_PROFILE_SCOPE("Job");
        task.job();
    }
    task.counter->m_pending.fetch_sub(1, std::memory_order_acq_rel);
}

bool JobSystem::tryRunOne() {
    Task task;
    {
        std::scoped_lock lock(m_mutex);
        if (m_queue.empty()) return false;
        task = std::move(m_queue.front());
        m_queue.pop_front();
    }
    execute(task);
    return true;
}

void JobSystem::wait(JobCounter& counter) {
    while (!counter.done()) {
        if (!tryRunOne()) std::this_thread::yield();
    }
}

void JobSystem::workerLoop(std::stop_token stop) {
    while (true) {
        Task task;
        {
            std::unique_lock lock(m_mutex);
            if (!m_cv.wait(lock, stop, [this] { return !m_queue.empty(); })) return; // stop requested
            task = std::move(m_queue.front());
            m_queue.pop_front();
        }
        execute(task);
    }
}

void JobSystem::parallelFor(u32 count, u32 grain, const std::function<void(u32, u32)>& fn) {
    if (count == 0) return;
    grain = std::max(grain, 1u);
    if (count <= grain) {
        fn(0, count);
        return;
    }
    JobCounter counter;
    // Keep the first chunk for the calling thread.
    for (u32 begin = grain; begin < count; begin += grain) {
        const u32 end = std::min(begin + grain, count);
        run(counter, [&fn, begin, end] { fn(begin, end); });
    }
    fn(0, grain);
    wait(counter);
}

JobSystem& sharedWorkers() {
    static JobSystem jobs;
    return jobs;
}

} // namespace ayana
