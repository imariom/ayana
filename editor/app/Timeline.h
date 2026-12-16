#pragma once

#include <ayana/core/Types.h>

#include <imgui.h>

#include <functional>
#include <span>
#include <string_view>

namespace ayana::editor {

// A timeline (TODO 1.11, D-224): a ruler of frames, blocks one after another, markers under them and a playhead. It only
// draws and says what the mouse does; whoever uses it changes the animation, so it fits any kind of clip.
class Timeline {
public:
    struct Block {
        i32 start = 0, length = 1; // frames
    };
    struct Marker {
        i32 at = 0;
        std::string_view name;
    };
    struct View {
        i32 length = 0; // frames
        float playhead = 0.0f;
        std::span<const Block> blocks;
        std::span<const Marker> markers;
        std::function<void(ImDrawList*, usize block, ImVec2 min, ImVec2 max)> drawBlock;
    };
    enum class Part { None, Playhead, Block, Edge, Marker }; // Edge: a block's end
    struct Action {
        enum Kind { None, Press, Drag, Done, Cancel, AddMarker } kind = None;
        Part part = Part::None;
        int item = -1;    // for Press; a drag may renumber them
        float at = 0.0f;  // where the mouse is, in frames
    };

    Action draw(const char* id, const View& view);
    static float height(); // of all of it, with a scrollbar

    // The block or marker picked with a click.
    Part selected = Part::None;
    int item = -1;
    void select(Part part, int index) {
        selected = part;
        item = index;
    }

private:
    Part m_drag = Part::None;
    bool m_moved = false;
    int m_shownFrame = -1; // the playhead's, when it last moved
    float m_frameWidth = 20.0f; // kept during a drag, so that nothing slides away from under the mouse
};

} // namespace ayana::editor
