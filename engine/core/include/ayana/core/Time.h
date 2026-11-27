#pragma once

#include "ayana/core/Types.h"

#include <chrono>

namespace ayana {

// Monotonic high-resolution time in nanoseconds since an arbitrary epoch.
inline u64 nowNanoseconds() {
    using namespace std::chrono;
    return static_cast<u64>(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count());
}

inline f64 nanosecondsToSeconds(u64 ns) { return static_cast<f64>(ns) * 1e-9; }

class Stopwatch {
public:
    Stopwatch() : m_start(nowNanoseconds()) {}
    void reset() { m_start = nowNanoseconds(); }
    u64 elapsedNanoseconds() const { return nowNanoseconds() - m_start; }
    f64 elapsedSeconds() const { return nanosecondsToSeconds(elapsedNanoseconds()); }
    f64 elapsedMilliseconds() const { return elapsedSeconds() * 1000.0; }

private:
    u64 m_start;
};

// Per-frame timing with a smoothed frame time for display.
class FrameTimer {
public:
    // Call once per frame; returns the delta in seconds (clamped to 0.25 s so a
    // debugger pause does not produce a huge simulation step).
    f32 tick();
    f32 deltaSeconds() const { return m_delta; }
    f32 smoothedMilliseconds() const { return m_smoothedMs; }
    f32 framesPerSecond() const { return m_smoothedMs > 0.0f ? 1000.0f / m_smoothedMs : 0.0f; }
    f64 totalSeconds() const { return m_total; }
    u64 frameIndex() const { return m_frame; }

private:
    u64 m_last = 0;
    f32 m_delta = 0.0f;
    f32 m_smoothedMs = 0.0f;
    f64 m_total = 0.0;
    u64 m_frame = 0;
};

} // namespace ayana
