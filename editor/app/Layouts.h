#pragma once

#include <imgui.h>
#include <imgui_internal.h> // ImGuiAxis

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

// A dock layout as a tree of splits, independent of Dear ImGui's ini format,
// so built-in presets and user layouts are rebuilt the same way (DockBuilder).
//
// Splits keep side panels at a fixed size in points (the node that holds the
// viewport, i.e. the central node, takes the rest); splits without the central
// node keep a ratio.
struct LayoutNode {
    // Split node
    bool split = false;
    ImGuiAxis axis = ImGuiAxis_X;      // X: children left | right; Y: top / bottom
    enum class Size : unsigned char { First, Second, Ratio } sizeOf = Size::Ratio;
    float size = 0.5f;                 // points of the fixed child, or the first child's ratio
    std::unique_ptr<LayoutNode> first, second;
    // Leaf node
    std::vector<std::string> panels;   // panel ids, tab order
    std::string selected;              // selected tab (panel id)
    bool central = false;              // the viewport node: gets the spare space

    bool containsCentral() const;
};

struct Layout {
    std::string name;
    LayoutNode root;
    std::vector<std::string> closed;   // panel ids that are closed in this layout
};

std::string serializeLayout(const Layout& layout);
std::optional<Layout> parseLayout(const std::string& text);

// The built-in presets: Default, 2D, Animation, Scripting, Profiling.
const std::vector<std::string>& builtinLayoutNames();
Layout builtinLayout(const std::string& name);
// The selected tab of every leaf (to focus after applying, viewport last).
std::vector<std::string> selectedPanels(const Layout& layout);
// Whether a panel has a place in the layout's tree.
bool layoutHasPanel(const Layout& layout, const std::string& id);
// Selects `id` in the viewport (central) node, when it's one of its tabs.
void selectCentralTab(Layout& layout, const std::string& id);

// Captures the dock tree under `dockspace` (panels found by their "###id" window
// names). Closed panels keep their place in the tree and are listed in `closed`.
Layout captureLayout(ImGuiID dockspace, const std::vector<std::string>& closedPanels);

// Rebuilds `dockspace` (of `size` points) from `layout`. Panels not placed in
// the tree are docked into the central node.
void applyLayout(const Layout& layout, ImGuiID dockspace, ImVec2 size, const std::vector<std::string>& panelIds);

// User layouts stored as `<dir>/<name>.layout`.
class LayoutStore {
public:
    void open(std::string directory);
    std::vector<std::string> userLayouts() const;
    std::optional<Layout> load(const std::string& name) const; // built-in or user
    bool save(const Layout& layout) const;
    bool remove(const std::string& name) const;
    bool rename(const std::string& from, const std::string& to) const;
    static bool isBuiltin(const std::string& name);

private:
    std::string m_dir;
};

} // namespace ayana::editor
