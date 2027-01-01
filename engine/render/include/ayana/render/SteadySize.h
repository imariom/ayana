#pragma once

#include "ayana/core/Types.h"

#include <array>

namespace ayana::render {

// How large a 3D view is drawn so that the GPU keeps up with a frame rate (TODO 9.11, D-459): smaller at once when frames take too long, and larger again,
// step by step, when there has been room for it for a while.
class SteadySize {
public:
    static constexpr float kStep = 0.05f; // of the full width and height

    // `fps`: what to keep up with. `largest`, `smallest`: the limits, 0.5 to 1. `measured`: the frame that `gpuMs` is of, which the GPU has just finished
    // (the same as last time: nothing new). `now`: the frame that's about to be drawn.
    float next(float fps, float largest, float smallest, u64 measured, f64 gpuMs, u64 now);

private:
    static constexpr u32 kLong = 3;       // frames in a row that took too long: one alone is a hiccup
    static constexpr u32 kRoom = 45;      // frames that had room
    static constexpr u32 kLongest = 1440; // the same, once larger has been tried in vain a few times
    // Of a frame's time: what's too long, and what it aims for. Between the two nothing changes.
    static constexpr f64 kTooLong = 0.97, kAim = 0.9;

    u32 m_steps = 0; // below the largest
    u64 m_seen = 0, m_since = 0; // the last frame measured, and the first one drawn at this size
    std::array<f64, kLong> m_last{};
    u32 m_count = 0, m_wait = kRoom;
    u32 m_quiet = 0, m_waited = 0; // how often there was no room since the last change, and frames since it last looked
    f64 m_usual = 0.0;             // what a frame takes at this size
    f64 m_sum = 0.0;
    bool m_tried = false; // the last change was to a larger one
    // The size before this one and its time: how much of a frame goes with the number of pixels.
    f64 m_sizeBefore = 0.0, m_msBefore = 0.0;
};

} // namespace ayana::render
