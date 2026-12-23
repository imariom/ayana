#pragma once

#include "Panel.h"

#include "../app/ProfilerData.h"

#include <ayana/core/Types.h>

#include <set>
#include <string>

namespace ayana::editor {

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
    void drawStats(const ProfilerData& data);
    void drawChart(ProfilerData& data, ImVec2 size);
    void drawFrameTable(const ProfilerData& data, bool gpuSupported);
    void drawMemory(const ProfilerData& data);

    double total(const ProfilerData::Frame& f) const;
    const ProfilerData::Frame* shown(const ProfilerData& data) const;
    void step(ProfilerData& data, int by); // and stops recording

    u64 m_selected = 0; // frame number; 0: the newest
    bool m_sorted = true; // the slowest first
    std::set<std::string> m_closed; // the scopes that are folded
};

} // namespace ayana::editor
