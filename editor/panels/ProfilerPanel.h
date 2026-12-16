#pragma once

#include "Panel.h"

#include <ayana/core/Types.h>

namespace ayana::editor {

struct ProfilerData;

// Where the frame's time goes (mockup 06, D-208): the last 60 frames as bars, and the chosen frame's scopes (CPU) or
// render passes (GPU); memory has its own view. Clicking a bar stops recording, so the frame stays.
class ProfilerPanel final : public Panel {
public:
    ProfilerPanel();
    SizeLimits sizeLimits() const override { return {{300.0f, 140.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

    enum View : int { kCpu, kGpu, kMemory };
    int view = kCpu;

private:
    void drawToolbar(ProfilerData& data);
    void drawChart(ProfilerData& data, ImVec2 size);
    void drawFrameTable(const ProfilerData& data, bool gpuSupported);
    void drawMemory(const ProfilerData& data);

    u64 m_selected = 0; // frame number; 0: the newest
};

} // namespace ayana::editor
