#pragma once

#include "ayana/core/Types.h"

namespace ayana::audio {

// How a placed sound gets quieter between the two distances of its Range (D-209).
enum class Falloff : u8 {
    Linear,  // evenly
    Natural, // quickly at first, like real sound, and still silent at the outer distance
};

struct Range {
    float inner = 1.0f; // full volume up to here
    float outer = 20.0f; // silent from here on
    Falloff falloff = Falloff::Natural;
    float panStrength = 0.8f; // how far to one side a sound right beside the listener goes: 1 is one ear only
};

struct Placed {
    float gain = 1.0f;
    float pan = 0.0f; // -1 left .. 1 right
};

// What a listener hears of a sound `distance` away, `right` of which is to its right (negative: to its left).
// It pans at most `panStrength` to a side (80% unless set: the other ear hears some of it too; D-273), and moves to
// the middle as the sound comes closer than `inner`, so walking past it doesn't make it jump across.
Placed place(float distance, float right, const Range& range);

} // namespace ayana::audio
