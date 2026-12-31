#include "Layouts.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <unordered_map>

namespace ayana::editor {

namespace fs = std::filesystem;

bool LayoutNode::containsCentral() const {
    if (!split) return central;
    return (first && first->containsCentral()) || (second && second->containsCentral());
}

// --- Text format --------------------------------------------------------------------------
//
//   ayana-layout 1
//   closed Profiler Animation
//   S x second 320          split along x; the second child is 320 pt wide
//   S y second 240
//   S x first 260
//   L Hierarchy Hierarchy   leaf: selected tab, then the tabs
//   L* Scene Scene Game     "*": the central (viewport) node
//   ...
//   F 120 80 340 600        undocked panels: position from the main window's corner, and size; then their own nodes
//   L Inspector Inspector
// Nodes are written in pre-order (split, its first child, its second child).

namespace {

void writeNode(std::ostringstream& out, const LayoutNode& n) {
    if (n.split) {
        const char* kind = n.sizeOf == LayoutNode::Size::First ? "first" : n.sizeOf == LayoutNode::Size::Second ? "second" : "ratio";
        out << "S " << (n.axis == ImGuiAxis_X ? 'x' : 'y') << ' ' << kind << ' ' << n.size << '\n';
        writeNode(out, *n.first);
        writeNode(out, *n.second);
        return;
    }
    out << (n.central ? "L*" : "L") << ' ' << (n.selected.empty() ? "-" : n.selected);
    for (const std::string& p : n.panels) out << ' ' << p;
    out << '\n';
}

// Split sizes are pixels (First / Second) or a fraction (Ratio). A hand-edited or damaged file can say anything, so
// sizes are checked and nesting is limited: real layouts are a handful of splits deep (polish 6.1).
constexpr int kMaxLayoutDepth = 32;
constexpr std::size_t kMaxFloating = 64;

bool readNode(std::istringstream& in, LayoutNode& n, int depth = 0) {
    if (depth > kMaxLayoutDepth) return false;
    std::string line;
    while (std::getline(in, line) && line.empty()) {}
    std::istringstream ls(line);
    std::string tag;
    ls >> tag;
    if (tag == "S") {
        char axis = 'x';
        std::string kind;
        ls >> axis >> kind >> n.size;
        if (!ls) return false;
        n.split = true;
        n.axis = axis == 'y' ? ImGuiAxis_Y : ImGuiAxis_X;
        n.sizeOf = kind == "first" ? LayoutNode::Size::First : kind == "second" ? LayoutNode::Size::Second : LayoutNode::Size::Ratio;
        const float most = n.sizeOf == LayoutNode::Size::Ratio ? 1.0f : 100000.0f;
        if (!std::isfinite(n.size) || n.size < 0.0f || n.size > most) return false;
        n.first = std::make_unique<LayoutNode>();
        n.second = std::make_unique<LayoutNode>();
        return readNode(in, *n.first, depth + 1) && readNode(in, *n.second, depth + 1);
    }
    if (tag == "L" || tag == "L*") {
        n.central = tag == "L*";
        ls >> n.selected;
        if (n.selected == "-") n.selected.clear();
        for (std::string p; ls >> p;) n.panels.push_back(p);
        return true;
    }
    return false;
}

} // namespace

std::string serializeLayout(const Layout& layout) {
    std::ostringstream out;
    out << "ayana-layout 1\n";
    out << "closed";
    for (const std::string& c : layout.closed) out << ' ' << c;
    out << '\n';
    writeNode(out, layout.root);
    for (const FloatingLayout& f : layout.floating) {
        out << "F " << f.pos.x << ' ' << f.pos.y << ' ' << f.size.x << ' ' << f.size.y << '\n';
        writeNode(out, f.root);
    }
    return out.str();
}

std::optional<Layout> parseLayout(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line.rfind("ayana-layout 1", 0) != 0) return std::nullopt;
    Layout layout;
    if (!std::getline(in, line) || line.rfind("closed", 0) != 0) return std::nullopt;
    std::istringstream cs(line.substr(6));
    for (std::string c; cs >> c;) layout.closed.push_back(c);
    if (!readNode(in, layout.root) || !layout.root.containsCentral()) return std::nullopt;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string tag;
        FloatingLayout f;
        ls >> tag >> f.pos.x >> f.pos.y >> f.size.x >> f.size.y;
        const auto within = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
        if (!ls || tag != "F" || layout.floating.size() >= kMaxFloating || !within(f.pos.x, -100000.0f, 100000.0f) ||
            !within(f.pos.y, -100000.0f, 100000.0f) || !within(f.size.x, 1.0f, 100000.0f) || !within(f.size.y, 1.0f, 100000.0f))
            return std::nullopt;
        if (!readNode(in, f.root) || f.root.containsCentral()) return std::nullopt;
        layout.floating.push_back(std::move(f));
    }
    return layout;
}

// --- Built-in presets -----------------------------------------------------------------------

namespace {

std::unique_ptr<LayoutNode> leaf(std::vector<std::string> panels, bool central = false) {
    auto n = std::make_unique<LayoutNode>();
    n->selected = panels.empty() ? std::string() : panels.front();
    n->panels = std::move(panels);
    n->central = central;
    return n;
}

std::unique_ptr<LayoutNode> split(ImGuiAxis axis, LayoutNode::Size sizeOf, float size, std::unique_ptr<LayoutNode> a,
                                  std::unique_ptr<LayoutNode> b) {
    auto n = std::make_unique<LayoutNode>();
    n->split = true;
    n->axis = axis;
    n->sizeOf = sizeOf;
    n->size = size;
    n->first = std::move(a);
    n->second = std::move(b);
    return n;
}

using S = LayoutNode::Size;

} // namespace

const std::vector<std::string>& builtinLayoutNames() {
    static const std::vector<std::string> names = {"Default", "2D", "Scripting", "UI", "2 by 3", "Tall", "Wide"};
    return names;
}

// Default (D-081): the Hierarchy (236) and the Inspector (314, with History and Assist) run the full height; under
// the viewport a 216 strip with FileSystem / Assets / Tile Palette (45%) and the Console (55%).
Layout builtinLayout(const std::string& name) {
    Layout l;
    l.name = name;
    auto viewport = [] { return leaf({"Scene", "Game", "UiDesigner", "SpriteSlicer", "MaterialGraph", "Behavior", "Flow", "Code"}, true); };
    // The right column of the other presets: the Inspector, with the Assist panel behind it.
    const auto side = [] {
        auto n = leaf({"Inspector", "Assist"});
        n->selected = "Inspector";
        return n;
    };
    std::unique_ptr<LayoutNode> root;
    // The UI workspace's panels (polish 3.13) sit behind the Hierarchy in the other presets, closed.
    const auto hierarchy = [] {
        auto n = leaf({"Hierarchy", "UiElements", "AddElement"});
        n->selected = "Hierarchy";
        return n;
    };
    if (name == "UI") {
        // Mockup 09: UI Elements over Add Element on the left, the designer, Assets and the Console below it.
        auto elements = leaf({"UiElements", "Hierarchy"});
        auto left = split(ImGuiAxis_Y, S::Second, 282.0f, std::move(elements), leaf({"AddElement"}));
        auto view = viewport();
        view->selected = "UiDesigner";
        auto files = leaf({"Assets", "FileSystem", "Console", "TilePalette", "Animator", "Timeline", "Profiler", "Network"});
        l.closed = {"TilePalette", "Animator", "Timeline", "Profiler", "Network", "SourceControl", "Packages", "SpriteSlicer", "MaterialGraph", "Behavior", "Flow", "Code"}; // tiles and animation aren't UI: kept in place, closed
        auto inspector = leaf({"Inspector", "History", "Assist", "SourceControl", "Packages"});
        auto center = split(ImGuiAxis_Y, S::Second, 216.0f, std::move(view), std::move(files));
        root = split(ImGuiAxis_X, S::First, 236.0f, std::move(left),
                     split(ImGuiAxis_X, S::Second, 314.0f, std::move(center), std::move(inspector)));
        l.root = std::move(*root);
        return l;
    }
    // The Animator (D-190) and the Profiler (D-208): next to the Console, opened from Window. The Sprite
    // Slicer (D-213) has the viewport's place, where a sheet has room.
    l.closed = {"UiElements", "AddElement", "Animator", "Timeline", "Profiler", "Network", "SourceControl", "Packages", "SpriteSlicer", "MaterialGraph", "Behavior", "Flow", "Code"};
    if (name == "2D") {
        // Tile painting: the Tile Palette under the Hierarchy, Assets and Console below.
        auto left = split(ImGuiAxis_Y, S::Ratio, 0.48f, hierarchy(), leaf({"TilePalette"}));
        auto top = split(ImGuiAxis_X, S::First, 280.0f, std::move(left), viewport());
        auto bottom = split(ImGuiAxis_X, S::Ratio, 0.64f, leaf({"Assets", "FileSystem"}), leaf({"Console", "History", "Animator", "Timeline", "Profiler", "Network"}));
        root = split(ImGuiAxis_X, S::Second, 320.0f, split(ImGuiAxis_Y, S::Second, 220.0f, std::move(top), std::move(bottom)),
                     side());
    } else if (name == "Scripting") {
        // Writing (D-433): the script in the middle, the files beside it, the Console under it and Assist at the right. What the scene
        // needs is one tab away.
        std::erase(l.closed, "Code");
        auto files = leaf({"FileSystem", "Assets", "Hierarchy", "UiElements", "AddElement", "TilePalette"});
        files->selected = "FileSystem";
        auto code = viewport();
        code->selected = "Code";
        auto console = leaf({"Console", "History", "Animator", "Timeline", "Profiler", "Network"});
        console->selected = "Console";
        auto assist = leaf({"Assist", "Inspector", "SourceControl", "Packages"});
        assist->selected = "Assist";
        root = split(ImGuiAxis_X, S::First, 260.0f, std::move(files),
                     split(ImGuiAxis_X, S::Second, 330.0f, split(ImGuiAxis_Y, S::Second, 230.0f, std::move(code), std::move(console)), std::move(assist)));
    } else if (name == "2 by 3") {
        // The Scene view over the Game view, then a column each for the Hierarchy, the files and the Inspector.
        auto views = split(ImGuiAxis_Y, S::Ratio, 0.5f, leaf({"Scene", "UiDesigner", "SpriteSlicer", "MaterialGraph", "Behavior", "Flow", "Code"}, true), leaf({"Game"}));
        auto files = leaf({"Assets", "FileSystem", "Console", "TilePalette", "Animator", "Timeline", "Profiler", "Network"});
        auto inspector = leaf({"Inspector", "History", "Assist", "SourceControl", "Packages"});
        root = split(ImGuiAxis_X, S::Second, 314.0f,
                     split(ImGuiAxis_X, S::Second, 270.0f, split(ImGuiAxis_X, S::Second, 230.0f, std::move(views), hierarchy()),
                           std::move(files)),
                     std::move(inspector));
    } else if (name == "Tall") {
        // The viewport at full height; the Hierarchy over the files beside it.
        auto column = split(ImGuiAxis_Y, S::Ratio, 0.5f, hierarchy(),
                            leaf({"Assets", "FileSystem", "Console", "TilePalette", "Animator", "Timeline", "Profiler", "Network"}));
        root = split(ImGuiAxis_X, S::Second, 314.0f, split(ImGuiAxis_X, S::Second, 280.0f, viewport(), std::move(column)),
                     leaf({"Inspector", "History", "Assist", "SourceControl", "Packages"}));
    } else if (name == "Wide") {
        // The viewport as wide as it can be; the Hierarchy and the files under it.
        auto below = split(ImGuiAxis_X, S::Ratio, 0.35f, hierarchy(),
                           leaf({"Assets", "FileSystem", "Console", "TilePalette", "Animator", "Timeline", "Profiler", "Network"}));
        root = split(ImGuiAxis_X, S::Second, 314.0f, split(ImGuiAxis_Y, S::Second, 280.0f, viewport(), std::move(below)),
                     leaf({"Inspector", "History", "Assist", "SourceControl", "Packages"}));
    } else { // Default (mockup 01)
        l.name = "Default";
        // The owner's layout (D-081): under the viewport, the files (FileSystem first) next to the Console.
        auto files = leaf({"FileSystem", "Assets", "TilePalette"});
        files->selected = "FileSystem";
        auto inspector = leaf({"Inspector", "History", "Assist", "SourceControl", "Packages"});
        inspector->selected = "Inspector";
        auto center = split(ImGuiAxis_Y, S::Second, 216.0f, viewport(),
                            split(ImGuiAxis_X, S::Ratio, 0.45f, std::move(files), leaf({"Console", "Animator", "Timeline", "Profiler", "Network"})));
        root = split(ImGuiAxis_X, S::First, 236.0f, hierarchy(),
                     split(ImGuiAxis_X, S::Second, 314.0f, std::move(center), std::move(inspector)));
    }
    l.root = std::move(*root);
    return l;
}

std::vector<std::string> selectedPanels(const Layout& layout) {
    std::vector<std::string> out;
    std::string central;
    std::function<void(const LayoutNode&)> walk = [&](const LayoutNode& n) {
        if (n.split) {
            walk(*n.first);
            walk(*n.second);
        } else if (!n.selected.empty()) {
            if (n.central) central = n.selected;
            else out.push_back(n.selected);
        }
    };
    for (const FloatingLayout& f : layout.floating) walk(f.root);
    walk(layout.root);
    if (!central.empty()) out.push_back(central);
    return out;
}

bool layoutHasPanel(const Layout& layout, const std::string& id) {
    std::function<bool(const LayoutNode&)> walk = [&](const LayoutNode& n) {
        if (n.split) return walk(*n.first) || walk(*n.second);
        return std::find(n.panels.begin(), n.panels.end(), id) != n.panels.end();
    };
    return walk(layout.root) || std::ranges::any_of(layout.floating, [&](const FloatingLayout& f) { return walk(f.root); });
}

bool selectCentralTab(Layout& layout, const std::string& id) {
    bool found = false;
    std::function<void(LayoutNode&)> walk = [&](LayoutNode& n) {
        if (n.split) {
            walk(*n.first);
            walk(*n.second);
        } else if (n.central && std::find(n.panels.begin(), n.panels.end(), id) != n.panels.end()) {
            n.selected = id;
            found = true;
        }
    };
    walk(layout.root);
    return found;
}

// --- Capture / apply ------------------------------------------------------------------------

namespace {

std::string panelIdOf(const ImGuiWindow* w) {
    const char* hash = w ? std::strstr(w->Name, "###") : nullptr;
    return hash ? std::string(hash + 3) : std::string();
}

void captureNode(const ImGuiDockNode* node, LayoutNode& out,
                 const std::unordered_map<ImGuiID, std::vector<std::string>>& closedByNode) {
    if (node->IsSplitNode()) {
        out.split = true;
        out.axis = node->SplitAxis;
        const ImGuiDockNode* a = node->ChildNodes[0];
        const ImGuiDockNode* b = node->ChildNodes[1];
        out.first = std::make_unique<LayoutNode>();
        out.second = std::make_unique<LayoutNode>();
        captureNode(a, *out.first, closedByNode);
        captureNode(b, *out.second, closedByNode);
        const float sa = node->SplitAxis == ImGuiAxis_X ? a->SizeRef.x : a->SizeRef.y;
        const float sb = node->SplitAxis == ImGuiAxis_X ? b->SizeRef.x : b->SizeRef.y;
        if (out.first->containsCentral()) {
            out.sizeOf = LayoutNode::Size::Second;
            out.size = sb;
        } else if (out.second->containsCentral()) {
            out.sizeOf = LayoutNode::Size::First;
            out.size = sa;
        } else {
            out.sizeOf = LayoutNode::Size::Ratio;
            out.size = sa + sb > 0.0f ? sa / (sa + sb) : 0.5f;
        }
        return;
    }
    out.central = node->IsCentralNode();
    if (node->TabBar) { // tab order
        for (const ImGuiTabItem& tab : node->TabBar->Tabs)
            if (tab.Window) out.panels.push_back(panelIdOf(tab.Window));
    } else {
        for (const ImGuiWindow* w : node->Windows) out.panels.push_back(panelIdOf(w));
    }
    if (node->VisibleWindow) out.selected = panelIdOf(node->VisibleWindow);
    if (const auto it = closedByNode.find(node->ID); it != closedByNode.end())
        for (const std::string& id : it->second)
            if (std::find(out.panels.begin(), out.panels.end(), id) == out.panels.end()) out.panels.push_back(id);
    if (out.selected.empty() && !out.panels.empty()) out.selected = out.panels.front();
}

} // namespace

Layout captureLayout(ImGuiID dockspace, const std::vector<std::string>& panelIds, const std::vector<std::string>& closedPanels) {
    Layout layout;
    layout.closed = closedPanels;
    // Closed panels are not in their node's window list; they still remember the node.
    std::unordered_map<ImGuiID, std::vector<std::string>> closedByNode;
    for (const std::string& id : closedPanels)
        if (const ImGuiWindow* w = ImGui::FindWindowByName(("###" + id).c_str()); w && w->DockId)
            closedByNode[w->DockId].push_back(id);
    if (const ImGuiDockNode* root = ImGui::DockBuilderGetNode(dockspace)) captureNode(root, layout.root, closedByNode);
    const ImVec2 corner = ImGui::GetMainViewport()->Pos;
    std::vector<const ImGuiDockNode*> seen;
    for (const std::string& id : panelIds) {
        const ImGuiWindow* w = ImGui::FindWindowByName(("###" + id).c_str());
        if (!w || std::find(closedPanels.begin(), closedPanels.end(), id) != closedPanels.end()) continue;
        const ImGuiDockNode* node = w->DockId ? ImGui::DockBuilderGetNode(w->DockId) : nullptr;
        if (node) node = ImGui::DockNodeGetRootNode(const_cast<ImGuiDockNode*>(node));
        if (node && (node->ID == dockspace || std::find(seen.begin(), seen.end(), node) != seen.end())) continue;
        FloatingLayout f;
        if (node) {
            seen.push_back(node);
            f.pos = node->Pos;
            f.size = node->Size;
            captureNode(node, f.root, closedByNode);
        } else {
            f.pos = w->Pos;
            f.size = w->SizeFull;
            f.root.panels = {id};
            f.root.selected = id;
        }
        f.pos = {f.pos.x - corner.x, f.pos.y - corner.y};
        if (f.size.x >= 1.0f && f.size.y >= 1.0f) layout.floating.push_back(std::move(f));
    }
    return layout;
}

namespace {

void buildNode(const LayoutNode& n, ImGuiID id, ImVec2 size, ImGuiID& centralId, ImGuiID& assetsId) {
    if (!n.split) {
        if (n.central) centralId = id;
        if (std::find(n.panels.begin(), n.panels.end(), "Assets") != n.panels.end()) assetsId = id;
        for (const std::string& p : n.panels) ImGui::DockBuilderDockWindow(("###" + p).c_str(), id);
        if (!n.selected.empty())
            if (ImGuiDockNode* node = ImGui::DockBuilderGetNode(id))
                node->SelectedTabId = ImHashStr("#TAB", 4, ImHashStr(("###" + n.selected).c_str()));
        return;
    }
    const bool xAxis = n.axis == ImGuiAxis_X;
    // What the two share, without the splitter between them: a size that was captured then comes back exactly (D-389).
    const float total = ImMax(1.0f, (xAxis ? size.x : size.y) - ImGui::GetStyle().DockingSeparatorSize);
    float firstSize = n.sizeOf == LayoutNode::Size::First    ? n.size
                      : n.sizeOf == LayoutNode::Size::Second ? total - n.size
                                                             : total * n.size;
    firstSize = std::round(ImClamp(firstSize, total * 0.05f, total * 0.95f));
    ImGuiID a = 0, b = 0;
    // The child holding the viewport must be the one DockBuilder keeps as
    // central: split the *other* child off.
    if (n.first->containsCentral()) {
        const ImGuiDir dir = n.axis == ImGuiAxis_X ? ImGuiDir_Right : ImGuiDir_Down;
        ImGui::DockBuilderSplitNode(id, dir, (total - firstSize) / total, &b, &a);
    } else {
        const ImGuiDir dir = n.axis == ImGuiAxis_X ? ImGuiDir_Left : ImGuiDir_Up;
        ImGui::DockBuilderSplitNode(id, dir, firstSize / total, &a, &b);
    }
    ImVec2 sa = size, sb = size;
    (xAxis ? sa.x : sa.y) = firstSize;
    (xAxis ? sb.x : sb.y) = total - firstSize;
    for (const auto& [child, its] : {std::pair{a, sa}, std::pair{b, sb}}) // splitting by a ratio rounds down
        if (ImGuiDockNode* node = ImGui::DockBuilderGetNode(child)) node->Size = node->SizeRef = its;
    buildNode(*n.first, a, sa, centralId, assetsId);
    buildNode(*n.second, b, sb, centralId, assetsId);
}

void collectPanels(const LayoutNode& n, std::vector<std::string>& out) {
    if (n.split) {
        collectPanels(*n.first, out);
        collectPanels(*n.second, out);
    } else {
        out.insert(out.end(), n.panels.begin(), n.panels.end());
    }
}

} // namespace

void applyLayout(const Layout& layout, ImGuiID dockspace, ImVec2 size, const std::vector<std::string>& panelIds) {
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, size);
    ImGuiID central = dockspace, assets = 0;
    buildNode(layout.root, dockspace, size, central, assets);
    // Panels the layout doesn't mention (newer panels, older saved layouts) go with the viewport; the FileSystem
    // panel goes next to Assets when the layout has it.
    std::vector<std::string> placed;
    collectPanels(layout.root, placed);
    for (const FloatingLayout& f : layout.floating) collectPanels(f.root, placed);
    for (const std::string& id : panelIds)
        if (std::find(placed.begin(), placed.end(), id) == placed.end())
            ImGui::DockBuilderDockWindow(("###" + id).c_str(), id == "FileSystem" && assets ? assets : central);
    ImGui::DockBuilderFinish(dockspace);
    const ImVec2 corner = ImGui::GetMainViewport()->Pos;
    for (const FloatingLayout& f : layout.floating) {
        if (f.single()) continue;
        const ImGuiID id = ImGui::DockBuilderAddNode(0, ImGuiDockNodeFlags_None);
        ImGui::DockBuilderSetNodePos(id, {corner.x + f.pos.x, corner.y + f.pos.y});
        ImGui::DockBuilderSetNodeSize(id, f.size);
        ImGuiID none = 0;
        buildNode(f.root, id, f.size, none, none);
        ImGui::DockBuilderFinish(id);
    }
}

void keepFloating(Layout& to, const Layout& from) {
    std::vector<std::string> was, now;
    for (const FloatingLayout& f : to.floating) collectPanels(f.root, was);
    for (const FloatingLayout& f : from.floating) collectPanels(f.root, now);
    const auto has = [](const std::vector<std::string>& in, const std::string& id) { return std::find(in.begin(), in.end(), id) != in.end(); };
    for (const std::string& id : now)
        if (!has(from.closed, id)) std::erase(to.closed, id);
    for (const std::string& id : was) // closed in the meantime
        if (!has(now, id) && has(from.closed, id) && !has(to.closed, id)) to.closed.push_back(id);
    to.floating.clear();
    if (std::optional<Layout> copy = parseLayout(serializeLayout(from))) to.floating = std::move(copy->floating);
}

namespace {
// The splits whose first or second child is an area beside the viewport: left, right and under it. The outermost of each.
std::array<LayoutNode*, 3> sideSplits(LayoutNode& root) {
    std::array<LayoutNode*, 3> out{};
    for (LayoutNode* n = &root; n->split;) {
        const bool first = n->first->containsCentral(), x = n->axis == ImGuiAxis_X;
        if (!first && !n->second->containsCentral()) break;
        const int side = x ? (first ? 1 : 0) : first ? 2 : -1;
        const LayoutNode::Size wanted = first ? LayoutNode::Size::Second : LayoutNode::Size::First;
        if (side >= 0 && n->sizeOf == wanted && !out[static_cast<std::size_t>(side)]) out[static_cast<std::size_t>(side)] = n;
        n = first ? n->first.get() : n->second.get();
    }
    return out;
}
} // namespace

void keepSideSizes(Layout& to, const Layout& from) {
    std::optional<Layout> copy = parseLayout(serializeLayout(from));
    if (!copy) return;
    const auto theirs = sideSplits(copy->root), ours = sideSplits(to.root);
    for (std::size_t i = 0; i < ours.size(); ++i)
        if (ours[i] && theirs[i]) ours[i]->size = theirs[i]->size;
}

// --- Store ----------------------------------------------------------------------------------

void LayoutStore::open(std::string directory) {
    m_dir = std::move(directory);
    std::error_code ec;
    fs::create_directories(m_dir, ec);
}

bool LayoutStore::isBuiltin(const std::string& name) {
    const auto& b = builtinLayoutNames();
    return std::find(b.begin(), b.end(), name) != b.end();
}

std::vector<std::string> LayoutStore::userLayouts() const {
    std::vector<std::string> out;
    std::error_code ec;
    if (m_dir.empty()) return out;
    for (const auto& entry : fs::directory_iterator(m_dir, ec))
        if (entry.path().extension() == ".layout") out.push_back(entry.path().stem().string());
    std::sort(out.begin(), out.end());
    return out;
}

std::optional<Layout> LayoutStore::load(const std::string& name) const {
    if (isBuiltin(name)) return builtinLayout(name);
    std::ifstream f(fs::path(m_dir) / (name + ".layout"));
    if (!f) return std::nullopt;
    std::ostringstream text;
    text << f.rdbuf();
    auto layout = parseLayout(text.str());
    if (layout) layout->name = name;
    return layout;
}

bool LayoutStore::save(const Layout& layout) const {
    if (m_dir.empty() || layout.name.empty() || isBuiltin(layout.name)) return false;
    std::ofstream f(fs::path(m_dir) / (layout.name + ".layout"));
    f << serializeLayout(layout);
    return static_cast<bool>(f);
}

bool LayoutStore::remove(const std::string& name) const {
    std::error_code ec;
    return !isBuiltin(name) && fs::remove(fs::path(m_dir) / (name + ".layout"), ec);
}

bool LayoutStore::rename(const std::string& from, const std::string& to) const {
    if (isBuiltin(from) || isBuiltin(to) || to.empty()) return false;
    std::error_code ec;
    const fs::path dst = fs::path(m_dir) / (to + ".layout");
    if (fs::exists(dst, ec)) return false;
    fs::rename(fs::path(m_dir) / (from + ".layout"), dst, ec);
    return !ec;
}

} // namespace ayana::editor
