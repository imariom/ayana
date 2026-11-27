#include "DockConstraints.h"

#include <imgui_internal.h>

#include <algorithm>

namespace ayana::editor {

namespace {

struct Ctx {
    const WindowLimitsFn& limitsFor;
    float gap;
};

float addMax(float a, float b, float gap) { return (a >= FLT_MAX || b >= FLT_MAX) ? FLT_MAX : a + b + gap; }

// Computes the combined limits of a node (recursively).
SizeLimits nodeLimits(const Ctx& ctx, ImGuiDockNode* node) {
    SizeLimits out;
    if (!node) return out;
    if (node->IsLeafNode()) {
        if (node->IsCentralNode() || node->Windows.empty()) {
            // The viewport area: a sensible floor, never capped.
            out.min = {160.0f, 120.0f};
        }
        bool any = false;
        for (ImGuiWindow* w : node->Windows) {
            const SizeLimits l = ctx.limitsFor(w);
            out.min = ImMax(out.min, l.min);
            if (!any) out.max = l.max;
            else out.max = ImMin(out.max, l.max);
            any = true;
        }
        if (node->IsCentralNode()) out.max = {FLT_MAX, FLT_MAX};
        out.max = ImMax(out.max, out.min);
        return out;
    }
    const SizeLimits a = nodeLimits(ctx, node->ChildNodes[0]);
    const SizeLimits b = nodeLimits(ctx, node->ChildNodes[1]);
    const auto axis = static_cast<std::size_t>(node->SplitAxis);
    const std::size_t other = axis ^ 1u;
    out.min[axis] = a.min[axis] + b.min[axis] + ctx.gap;
    out.max[axis] = addMax(a.max[axis], b.max[axis], ctx.gap);
    out.min[other] = ImMax(a.min[other], b.min[other]);
    out.max[other] = ImMax(ImMin(a.max[other], b.max[other]), out.min[other]);
    return out;
}

bool containsCentral(ImGuiDockNode* node) {
    if (!node) return false;
    if (node->IsCentralNode()) return true;
    return containsCentral(node->ChildNodes[0]) || containsCentral(node->ChildNodes[1]);
}

// Valid size range [lo, hi] of child 0 along the node's split axis, given both
// children's limits. Returns false when the node can't be resized right now.
bool splitRange(const Ctx& ctx, ImGuiDockNode* node, float& lo, float& hi) {
    if (!node || node->IsLeafNode()) return false;
    ImGuiDockNode* c0 = node->ChildNodes[0];
    ImGuiDockNode* c1 = node->ChildNodes[1];
    const auto axis = static_cast<std::size_t>(node->SplitAxis);
    const float avail = c0->Size[axis] + c1->Size[axis];
    if (avail <= 0.0f || c0->Size[axis] <= 0.0f || c1->Size[axis] <= 0.0f) return false;
    const SizeLimits l0 = nodeLimits(ctx, c0);
    const SizeLimits l1 = nodeLimits(ctx, c1);
    lo = ImMax(l0.min[axis], avail - l1.max[axis]);
    hi = ImMin(l0.max[axis], avail - l1.min[axis]);
    if (lo > hi) {
        if (l0.min[axis] + l1.min[axis] > avail) {
            // Too small for both minimums: share the shortfall in proportion to the minimums.
            const float total = ImMax(l0.min[axis] + l1.min[axis], 1.0f);
            lo = hi = ImTrunc(avail * l0.min[axis] / total);
        } else {
            // Too large for both maximums: the side without the viewport keeps its
            // maximum, the other one takes the rest.
            lo = hi = containsCentral(c0) ? avail - l1.max[axis] : l0.max[axis];
        }
    }
    return true;
}

void constrainTree(const Ctx& ctx, ImGuiDockNode* node) {
    if (!node || node->IsLeafNode()) return;
    ImGuiDockNode* c0 = node->ChildNodes[0];
    ImGuiDockNode* c1 = node->ChildNodes[1];
    float lo = 0.0f, hi = 0.0f;
    if (splitRange(ctx, node, lo, hi)) {
        const auto axis = static_cast<std::size_t>(node->SplitAxis);
        const float avail = c0->Size[axis] + c1->Size[axis];
        const float s0 = c0->Size[axis];
        if (s0 < lo - 0.5f || s0 > hi + 0.5f) {
            const float s0New = ImClamp(s0, lo, hi);
            // Lock the side without the viewport, so the viewport absorbs the difference.
            const bool lockFirst = !containsCentral(c0) || containsCentral(c1);
            ImGuiDockNode* lock = lockFirst ? c0 : c1;
            const float lockSize = lockFirst ? s0New : avail - s0New;
            lock->Size[axis] = lock->SizeRef[axis] = ImMax(lockSize, 1.0f);
            lock->WantLockSizeOnce = true;
        }
    }
    constrainTree(ctx, c0);
    constrainTree(ctx, c1);
}

// Limits used by the splitter callback (set by applyDockConstraints each frame).
WindowLimitsFn g_limitsFor;
float g_gap = 0.0f;

// Called by Dear ImGui while it processes a dock splitter (patched ImGui, see
// cmake/patches/imgui-dock-splitter-limits.patch): raising the minimum of each
// side makes the drag itself stop at the limits, with no correction afterwards.
void splitterLimits(ImGuiDockNode* node, ImGuiAxis axis, float* minSize0, float* minSize1, void*) {
    if (!g_limitsFor) return;
    const Ctx ctx{g_limitsFor, g_gap};
    float lo = 0.0f, hi = 0.0f;
    if (!splitRange(ctx, node, lo, hi)) return;
    const auto a = static_cast<std::size_t>(axis);
    const float avail = node->ChildNodes[0]->Size[a] + node->ChildNodes[1]->Size[a];
    *minSize0 = ImMax(*minSize0, lo);
    *minSize1 = ImMax(*minSize1, avail - hi);
}

} // namespace

ImVec2 applyDockConstraints(ImGuiID dockspaceId, const WindowLimitsFn& limitsFor) {
    g_limitsFor = limitsFor;
    g_gap = ImGui::GetStyle().DockingSeparatorSize;
    ImGui::SetDockSplitterLimitsCallback(&splitterLimits, nullptr);
    const Ctx ctx{limitsFor, g_gap};
    // Floating dock nodes (panels dragged out of the main window) too.
    ImGuiContext& g = *GImGui;
    for (int n = 0; n < g.DockContext.Nodes.Data.Size; ++n) {
        auto* node = static_cast<ImGuiDockNode*>(g.DockContext.Nodes.Data[n].val_p);
        if (node && !node->ParentNode && node->ID != dockspaceId) constrainTree(ctx, node);
    }
    ImGuiDockNode* root = ImGui::DockBuilderGetNode(dockspaceId);
    if (!root) return {0.0f, 0.0f};
    constrainTree(ctx, root);
    return nodeLimits(ctx, root).min;
}

ImVec2 dockNodeSize(ImGuiID nodeId) {
    const ImGuiDockNode* n = ImGui::DockBuilderGetNode(nodeId);
    return n ? n->Size : ImVec2{0.0f, 0.0f};
}

} // namespace ayana::editor
