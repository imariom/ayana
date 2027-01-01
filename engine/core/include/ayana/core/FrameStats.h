#pragma once

#include "ayana/core/Types.h"

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace ayana {

// The process's resident memory (macOS, Linux; the working set on Windows), in bytes. 0 where unknown.
u64 processMemoryBytes();

// How long ago the system created this process, in milliseconds: dynamic loading before main() included. Negative
// where unknown. Linux counts in the kernel's ticks (usually 10 ms).
f64 processAgeMs();

// Gives memory malloc has freed but kept back to the system (macOS, Linux; Windows' heap does it for large blocks
// itself). For after a big load: reading a scene of 50,000 objects left about 500 MB freed but held (polish 6.5).
void releaseFreedMemory();

// Frame times and memory over a run, for --frame-stats (polish 6.5): call frame() once per frame at the same point
// of the loop. Startup is the process's age when the second frame begins, so the first one has been shown (TODO 4.9,
// D-276). The first warm-up frames (loading, first uploads, shader compiles) aren't counted.
class FrameStats {
public:
    explicit FrameStats(u32 warmupFrames = 30) : m_warmup(warmupFrames) {}

    void frame();

    struct Summary {
        u64 frames = 0; // counted, after the warm-up
        f64 meanMs = 0.0;
        f64 p50Ms = 0.0;
        f64 p99Ms = 0.0;
        f64 worstMs = 0.0;
        f64 fps = 0.0; // from the mean
        u64 peakMemory = 0; // bytes, over the counted frames
        u64 endMemory = 0;
        f64 startupMs = -1.0; // from the process's creation to the end of the first frame; negative if not measured
    };
    Summary summary() const;
    f64 size3D = 0.0; // how large the 3D picture was drawn in the last frame (D-459); 0: not said

    // {"app": ..., "scene": ..., "frames": ..., "meanMs": ..., ..., "startupMs": ...}
    std::string json(std::string_view app, std::string_view scene) const;
    bool write(const std::string& path, std::string_view app, std::string_view scene) const;

private:
    u32 m_warmup;
    u64 m_seen = 0;
    std::chrono::steady_clock::time_point m_last{};
    std::vector<f32> m_ms;
    u64 m_peakMemory = 0;
    u64 m_endMemory = 0;
    f64 m_startupMs = -1.0;
};

} // namespace ayana
