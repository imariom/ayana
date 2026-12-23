#include "ayana/audio/Placement.h"

#include <algorithm>
#include <cmath>

namespace ayana::audio {

Placed place(float distance, float right, const Range& range) {
    Placed out;
    if (!std::isfinite(distance) || !std::isfinite(right)) return {.gain = 0.0f, .pan = 0.0f};
    const float inner = std::max(0.0f, range.inner);
    const float outer = std::max(inner, range.outer);
    distance = std::max(0.0f, distance);
    if (distance >= outer && distance > inner) {
        out.gain = 0.0f;
    } else if (distance > inner) {
        const float t = (distance - inner) / (outer - inner);
        // Natural: inner / distance, the way sound spreads, eased to nothing at the outer distance. An inner distance of 0
        // would make that 0 everywhere, so it counts as a little more.
        const float from = std::max(inner, (outer - inner) * 0.05f);
        out.gain = range.falloff == Falloff::Linear ? 1.0f - t : from / (from + distance - inner) * (1.0f - t * t);
    }
    const float side = std::max({distance, inner, 0.001f});
    out.pan = std::clamp(right / side, -1.0f, 1.0f) * std::clamp(std::isfinite(range.panStrength) ? range.panStrength : 0.0f, 0.0f, 1.0f);
    return out;
}

} // namespace ayana::audio
