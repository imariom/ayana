#include "ayana/render/SteadySize.h"

#include <algorithm>
#include <cmath>

namespace ayana::render {

float SteadySize::next(float fps, float largest, float smallest, u64 measured, f64 gpuMs, u64 now) {
    largest = std::clamp(largest, 0.5f, 1.0f);
    smallest = std::clamp(smallest, 0.5f, largest);
    const u32 most = static_cast<u32>(std::ceil((largest - smallest) / kStep - 1e-3f));
    const auto sizeAt = [&](u32 steps) { return std::max(smallest, largest - static_cast<float>(steps) * kStep); };
    const f64 size = static_cast<f64>(sizeAt(m_steps));
    const auto take = [&](u32 steps, f64 ms) {
        m_tried = steps < m_steps;
        m_sizeBefore = size;
        m_msBefore = ms;
        m_steps = steps;
        m_since = now;
        m_count = 0;
        m_sum = 0.0;
        m_quiet = m_waited = 0;
        m_usual = 0.0;
    };
    if (m_steps > most) take(most, 0.0);
    // Not the first one at a new size: it also made its textures.
    if (measured == m_seen || measured <= m_since || !(gpuMs > 0.0) || !(fps > 0.0f)) return sizeAt(m_steps);
    m_seen = measured;
    m_last[m_count % kLong] = gpuMs;
    ++m_count;
    m_sum += gpuMs;
    const f64 whole = 1000.0 / static_cast<f64>(fps);
    const auto pixels = [&](u32 steps) { return static_cast<f64>(sizeAt(steps)) * static_cast<f64>(sizeAt(steps)); };
    if (const f64 least = *std::ranges::min_element(m_last); m_count >= kLong && least > whole * kTooLong) {
        if (m_tried) m_wait = std::min(m_wait * 2, kLongest); // larger, and soon or late too slow
        // As if all of it went with the number of pixels. Less does, so it takes another step down if it must.
        u32 steps = m_steps;
        while (steps < most && (steps == m_steps || least * pixels(steps) / (size * size) > whole * kAim)) ++steps;
        if (steps != m_steps) take(steps, least);
    } else if (m_count >= kRoom) {
        const f64 mean = m_sum / static_cast<f64>(m_count);
        m_count = 0;
        m_sum = 0.0;
        m_waited += kRoom;
        if (m_usual > 0.0 && std::abs(mean / m_usual - 1.0) > 0.15) { // there's more or less to draw than there was: what it knew is of no use
            m_wait = kRoom;
            m_msBefore = 0.0;
            m_usual = mean;
        } else if (m_usual == 0.0) {
            m_usual = mean;
        }
        if (m_steps == 0 || m_waited < m_wait) return sizeAt(m_steps);
        m_waited = 0;
        // What the last change did says how much a larger one will take: where most of a frame has nothing to do with the size, there's room for all of it.
        f64 each = mean / (size * size);
        if (const f64 less = m_sizeBefore * m_sizeBefore - size * size; m_msBefore > 0.0 && std::abs(less) > 1e-6) each = std::clamp((m_msBefore - mean) / less, each * 0.1, each);
        const auto fits = [&](u32 steps, f64 share) { return mean + share * (pixels(steps) - size * size) < whole * kAim; };
        u32 steps = m_steps;
        while (steps > 0 && fits(steps - 1, each)) --steps;
        // What it knows grows old: then it tries one step, and waits for longer if that was in vain.
        if (steps == m_steps && fits(steps - 1, each / (1.0 + 0.25 * static_cast<f64>(m_quiet++)))) --steps;
        if (steps != m_steps) take(steps, mean);
    }
    return sizeAt(m_steps);
}

} // namespace ayana::render
