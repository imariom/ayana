#pragma once

#include "../app/NodeCanvas.h"
#include "../app/ShaderGraph.h"
#include "Panel.h"

#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

// Material graphs (TODO 6.1, D-374): the graph in a .shader file, a preview of what it draws, and the code it writes. It shows the shader
// selected in Assets, or that of the selected material. Each edit writes the file as one undo step.
class MaterialGraphPanel final : public Panel {
public:
    MaterialGraphPanel();
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return {{360.0f, 240.0f}, {FLT_MAX, FLT_MAX}}; }
    enum class View : u8 { Graph, Settings, Code }; // a wide panel has the first two at once
    // For scripted checks.
    void show(View view) { m_view = view; }
    const ShaderGraph& graph() const { return m_graph; }
    const std::string& path() const { return m_path; }
    const NodeCanvas& canvas() const { return m_canvas; }

private:
    std::string m_path, m_lastAsset;
    u64 m_revision = ~0ull;
    ShaderGraph m_graph;
    std::string m_text;                        // the file
    std::vector<ShaderGraphProblem> m_problems; // of the graph
    std::vector<std::string> m_errors;         // lines of it that can't be read
    bool m_edited = false;                     // its code was changed by hand
    std::string m_change;                      // a field being edited: what its undo step will be called
    std::string m_notice;                      // why something wasn't done
    double m_noticeUntil = 0.0;

    NodeCanvas m_canvas;
    View m_view = View::Graph;
    int m_shape = 0;                           // of the preview: a ball, a cube, a sprite
    char m_search[64] = {};
    bool m_focusSearch = false;
    ImVec2 m_addAt{};
    std::optional<NodeCanvas::Loose> m_loose;  // what a node that's added is connected to

    void follow(EditorContext& ctx);
    bool reload(EditorContext& ctx);
    void save(EditorContext& ctx, const std::string& what);
    void flush(EditorContext& ctx); // saves a field's change
    void tell(std::string notice);
    bool locked(const EditorContext& ctx) const;
    void removeSelected(EditorContext& ctx);
    void duplicateSelected(EditorContext& ctx);
    void drawTop(EditorContext& ctx, bool wide);
    void drawNotes(EditorContext& ctx);
    void drawGraph(EditorContext& ctx, ImVec2 size);
    void drawAddMenu(EditorContext& ctx);
    void drawSettings(EditorContext& ctx);
    void drawPreview(EditorContext& ctx);
    void drawNode(ShaderGraph::Node& node);
    void drawWhole();
    void drawCode(EditorContext& ctx);
};

} // namespace ayana::editor
