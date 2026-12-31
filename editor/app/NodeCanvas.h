#pragma once

#include "Theme.h"

#include <ayana/core/Types.h>

#include <imgui.h>

#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ayana::editor {

// Boxes with pins and the wires between them (D-374), for whatever is made of those: material graphs, and Flow. It draws them and says what
// was done with the mouse; the graph itself belongs to the caller, who changes it, or doesn't.
class NodeCanvas {
public:
    struct Pin {
        std::string label;
        Color color;
        bool wired = false;
        std::string value; // of an input with no wire: shown beside its name
        bool step = false; // what happens next, and not a value: drawn as an arrow, and wired only to another such. Many wires can go into one
        std::string shows; // of an output: what it is now, over the wire
    };
    struct Box {
        int id = 0; // over 0
        std::string title, line; // line: a second one, or empty
        ImVec2 at{};
        std::vector<Pin> inputs, outputs;
        Color accent; // a band at the top
        bool wrong = false;
        std::string tip;
        bool low = false;  // its one input and its one output are on the title row, without names (D-412)
        bool live = false; // it's what the game does now
        bool stop = false; // the game stops here
    };
    struct Wire {
        int from = 0, output = 0, to = 0, input = 0;
        bool live = false;
        bool operator==(const Wire&) const = default;
    };
    struct Loose { // a wire let go over nothing
        int node = 0, pin = 0;
        bool output = false; // it hangs from an output; else from an input
        ImVec2 at{};
    };
    // What happened in this frame.
    struct Happened {
        std::vector<int> moved; // let go of, `by` this much further
        ImVec2 by{};
        std::optional<Wire> unplugged; // this wire was taken off. Before `wired`, when it only moved.
        std::optional<Wire> wired;
        std::optional<Loose> loose;
        std::optional<ImVec2> menu; // asked for here; what's under the mouse is selected
        int opened = 0;             // double-clicked
    };
    Happened draw(const char* id, ImVec2 size, std::span<const Box> boxes, std::span<const Wire> wires, const char* debugName);

    std::set<int> selected;
    void showAll(float leastZoom = 0.3f) { m_fit = true, m_least = leastZoom; } // from its beginning, when it's too large for that zoom
    void show(int box) { m_show = box; } // it comes into view, when it isn't
    std::optional<ImVec2> dragging() const { return m_moving ? std::optional(m_by) : std::nullopt; } // how far the selected ones are now
    std::optional<std::pair<ImVec2, ImVec2>> mark; // a line drawn over them: where they'd go
    ImVec2 middle() const { return m_pan; }
    static ImVec2 sizeOf(const Box& box);

private:
    ImVec2 m_pan{}, m_by{}, m_room{};
    float m_zoom = 1.0f, m_least = 0.3f;
    bool m_fit = true, m_moving = false;
    int m_show = 0;
    std::optional<ImVec2> m_area; // where the selection rectangle began
    struct Pull {
        int node = 0, pin = 0;
        bool output = false;
        std::optional<Wire> was; // the one it is, taken off at its end
        bool step = false;
    };
    std::optional<Pull> m_pull;
};

} // namespace ayana::editor
