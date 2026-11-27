#pragma once

#include <imgui.h>

#include <cfloat>
#include <functional>

struct ImGuiWindow;

namespace ayana::editor {

// Size limits for a dock node, in points. max = FLT_MAX means unbounded.
struct SizeLimits {
    ImVec2 min{0.0f, 0.0f};
    ImVec2 max{FLT_MAX, FLT_MAX};
};

// Returns the limits for a docked window (looked up by the caller's panels).
using WindowLimitsFn = std::function<SizeLimits(const ImGuiWindow* window)>;

// Enforces per-panel minimum and maximum sizes on every split of the dock
// tree rooted at `dockspaceId`. Dear ImGui only has one global minimum and no
// maximum; this keeps each splitter inside the range allowed by both sides:
//
//   * A leaf node's limits combine its tabs: min = largest tab minimum (every
//     tab must fit), max = smallest tab maximum.
//   * Split along the axis: min/max add up (plus the gap); across the axis
//     the node must satisfy both children (largest min, smallest max).
//   * The node that holds the viewport (central node) is never capped, so
//     extra window space always goes to the Scene view.
//
// When a split is outside its range, its child size is locked to the nearest
// valid value (ImGui's WantLockSizeOnce). Call each frame before DockSpace().
// Returns the minimum size of the whole dock tree, so the caller can keep the
// OS window at least that large.
ImVec2 applyDockConstraints(ImGuiID dockspaceId, const WindowLimitsFn& limitsFor);

ImVec2 dockNodeSize(ImGuiID nodeId);

} // namespace ayana::editor
