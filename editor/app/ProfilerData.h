#pragma once

#include <ayana/core/Profiler.h>
#include <ayana/rhi/Device.h>

#include <deque>
#include <optional>

namespace ayana::editor {

// The frames the Profiler panel shows (D-208). EditorApp records them while the panel is on screen and Record is on.
struct ProfilerData {
    static constexpr usize kFrames = 60;

    struct Frame {
        ProfileFrame cpu;
        u64 deviceFrame = 0;                   // Device::frameNumber(), to match the GPU's times
        std::optional<rhi::GpuFrameTimes> gpu; // arrives a few frames later
    };

    bool record = true;
    bool visible = false; // the panel was drawn this frame
    std::deque<Frame> frames; // oldest first
    rhi::GpuMemory gpuMemory;
    u64 processMemory = 0;
};

} // namespace ayana::editor
