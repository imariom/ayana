#pragma once

#include "ayana/core/JobSystem.h"
#include "ayana/core/Types.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::render {

// Imports running on worker threads for a cache (D-206), by asset path. Every function is called from the main thread;
// only the work given to start() runs elsewhere, and it must use nothing but what it captured.
template <typename T>
class BackgroundImports {
public:
    struct Result {
        std::optional<T> value; // nullopt: it failed, and `error` says why
        std::string error;
    };

    ~BackgroundImports() { clear(); }

    bool pending(const std::string& path) const { return m_tasks.contains(path); }

    void start(const std::string& path, JobSystem& jobs, std::function<std::optional<T>(std::string& error)> work) {
        if (pending(path)) return;
        auto task = std::make_unique<Task>();
        task->jobs = &jobs;
        Task* t = task.get(); // stays put while the map changes
        m_tasks.emplace(path, std::move(task));
        jobs.run(t->counter, [t, work = std::move(work)] { t->result.value = work(t->result.error); });
    }

    // The result, waiting for it if it isn't ready. `path` must be pending.
    Result take(const std::string& path) {
        const auto it = m_tasks.find(path);
        it->second->jobs->wait(it->second->counter);
        Result result = std::move(it->second->result);
        m_tasks.erase(it);
        return result;
    }

    std::vector<std::string> finished() const {
        std::vector<std::string> out;
        for (const auto& [path, task] : m_tasks)
            if (task->counter.done()) out.push_back(path);
        return out;
    }

    // Waits for everything and drops the results.
    void clear() {
        for (auto& [path, task] : m_tasks) task->jobs->wait(task->counter);
        m_tasks.clear();
    }

private:
    struct Task {
        JobCounter counter;
        JobSystem* jobs = nullptr;
        Result result;
    };
    std::unordered_map<std::string, std::unique_ptr<Task>> m_tasks;
};

} // namespace ayana::render
