#pragma once

#include <chrono>

// How long this thread has spent on reading and importing files that something needed at once. A script's time limit leaves it out: it's
// there for endless loops, not for a large model on a slow computer.

namespace ayana {

class LoadTime {
public:
    LoadTime() : m_outer(s_depth++ == 0), m_start(m_outer ? Clock::now() : Clock::time_point{}) {}
    ~LoadTime() {
        --s_depth;
        if (m_outer) s_seconds += std::chrono::duration<double>(Clock::now() - m_start).count();
    }
    LoadTime(const LoadTime&) = delete;
    LoadTime& operator=(const LoadTime&) = delete;

    static double seconds() { return s_seconds; }

private:
    using Clock = std::chrono::steady_clock;
    bool m_outer; // one within another counts once
    Clock::time_point m_start;
    inline static thread_local int s_depth = 0;
    inline static thread_local double s_seconds = 0.0;
};

} // namespace ayana
