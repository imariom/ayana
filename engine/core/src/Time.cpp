#include "ayana/core/Time.h"

namespace ayana {

f32 FrameTimer::tick() {
    const u64 now = nowNanoseconds();
    if (m_last == 0) m_last = now;
    f64 dt = nanosecondsToSeconds(now - m_last);
    m_last = now;
    if (dt > 0.25) dt = 0.25;
    m_delta = static_cast<f32>(dt);
    m_total += dt;
    ++m_frame;
    const f32 ms = m_delta * 1000.0f;
    m_smoothedMs = m_smoothedMs == 0.0f ? ms : m_smoothedMs * 0.95f + ms * 0.05f;
    return m_delta;
}

} // namespace ayana
