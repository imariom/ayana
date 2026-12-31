#pragma once

#include "../app/NodeCanvas.h"
#include "../code/CodeSyntax.h"
#include "Panel.h"

#include "flow/FlowEdit.h"
#include "flow/FlowScript.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ayana::editor {

// Flow (TODO 8.6, D-428): a .flow file as boxes and wires, the selected node's values and the graph's variables, and the script it writes, in
// Lua, C# or C++. A line of the script and the node it's from are selected together. Each edit writes the graph and its script as one undo step.
class FlowPanel final : public Panel {
public:
    FlowPanel();
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return {{360.0f, 240.0f}, {FLT_MAX, FLT_MAX}}; }
    enum class View : u8 { Graph, Settings, Code }; // a wide panel has the graph, and one of the others beside it
    void select(int node) { m_wanted = node; } // once the graph is shown, and brings it into view
    // For scripted checks.
    const flow::Graph& graph() const { return m_graph; }
    const flow::Script& script() const { return m_script; }
    const std::string& path() const { return m_path; }
    const NodeCanvas& canvas() const { return m_canvas; }
    NodeCanvas& canvasForChecks() { return m_canvas; }

private:
    std::string m_path, m_lastAsset;
    u64 m_revision = ~0ull;
    flow::Graph m_graph;
    std::vector<flow::Problem> m_errors; // lines of the file that can't be read
    flow::Script m_script;
    std::vector<std::string> m_lines; // of the script
    CodeColors m_colors;
    std::string m_trouble; // why the script on disk isn't this one
    bool m_byHand = false;
    std::string m_change; // a field being edited: what its undo step will be called
    std::string m_notice;
    double m_noticeUntil = 0.0;

    NodeCanvas m_canvas;
    View m_view = View::Graph, m_side = View::Settings;
    char m_search[64] = {};
    bool m_focusSearch = false;
    ImVec2 m_addAt{};
    std::optional<NodeCanvas::Loose> m_loose; // what a node that's added is connected to
    int m_wanted = 0;
    u64 m_nodes = 0;     // the project's own, as they were when the script here was written
    std::set<int> m_making; // nodes that are to be one
    std::string m_nodeName, m_whyNot;
    void drawMakeNode(EditorContext& ctx);
    std::string m_asking; // what Assist is to change
    void drawAsk(EditorContext& ctx);
    bool m_copy = false; // the script here is the copy that's watched
    int m_shownNode = 0; // the one whose lines the code came to

    // Which of a box's pins is what. A step's first input is where it's come to; ways out are before what it gives.
    static bool comesTo(const flow::NodeKind& kind) { return kind.role == flow::NodeKind::Role::Step; }
    static std::vector<const flow::NodeKind::Input*> pinsIn(const flow::NodeKind& kind);

    void follow(EditorContext& ctx);
    bool reload(EditorContext& ctx);
    void rewrite(EditorContext& ctx); // the script, from the graph as it is here
    void save(EditorContext& ctx, const std::string& what, bool overHand = false);
    void flush(EditorContext& ctx);
    void tell(std::string notice);
    bool locked(const EditorContext& ctx) const;
    void askAdd(ImVec2 at, bool atMouse);
    void add(EditorContext& ctx, const flow::NodeKind& kind, const std::string& variable = {});
    void wireUp(EditorContext& ctx, const NodeCanvas::Happened& did);
    void removeSelected(EditorContext& ctx);
    void duplicateSelected(EditorContext& ctx);
    bool watching(const EditorContext& ctx) const; // the graph is
    void toggleStop(EditorContext& ctx);
    void drawLive(EditorContext& ctx, std::vector<NodeCanvas::Box>& boxes, std::vector<NodeCanvas::Wire>& wires);
    void drawTop(EditorContext& ctx, bool wide);
    void drawNotes(EditorContext& ctx);
    void drawGraph(EditorContext& ctx, ImVec2 size);
    void drawAddMenu(EditorContext& ctx);
    void drawSettings(EditorContext& ctx);
    void drawProblems(EditorContext& ctx);
    void drawNode(EditorContext& ctx, flow::Node& node, const flow::NodeKind& kind);
    void drawInput(EditorContext& ctx, flow::Node& node, const flow::NodeKind& kind, const flow::NodeKind::Input& input);
    void drawVariables(EditorContext& ctx);
    void drawCode(EditorContext& ctx);
};

} // namespace ayana::editor
