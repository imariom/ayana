#pragma once

#include "../app/NodeCanvas.h"
#include "Panel.h"

#include <ayana/scene/Behavior.h>

#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

// Behavior trees (TODO 7.3 c, D-412): a .behavior file as a tree that lays itself out, its values and the selected step's settings, and the
// text. It shows the file selected in Assets, or the selected object's. While the game plays, what the object does is lit up. Each edit
// writes the file as one undo step.
class BehaviorPanel final : public Panel {
public:
    BehaviorPanel();
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return {{360.0f, 240.0f}, {FLT_MAX, FLT_MAX}}; }
    enum class View : u8 { Tree, Settings, Text }; // a wide panel has the first two at once
    // For scripted checks.
    const NodeCanvas& canvas() const { return m_canvas; }
    const std::string& path() const { return m_path; }

    // A step's id is its place in the file, from 1. 0 is the start: what holds the file's own steps.
    struct Slot { // under `parent`, before its step `index`
        int parent = 0, index = 0;
        bool operator==(const Slot&) const = default;
    };

private:
    std::string m_path, m_lastAsset, m_text;
    scene::EntityId m_lastObject = scene::kNoEntity;
    u64 m_revision = ~0ull;
    scene::Behavior m_file;
    std::vector<std::string> m_errors;
    bool m_unreadable = false; // some of it would be lost by writing it
    std::string m_change;      // a field being edited: what its undo step will be called
    std::string m_notice;
    double m_noticeUntil = 0.0;

    NodeCanvas m_canvas;
    View m_view = View::Tree;
    Slot m_addAt;
    char m_search[64] = {};
    bool m_focusSearch = false;

    struct Placed {
        const scene::Behavior::Node* node = nullptr;
        int id = 0, parent = 0, index = 0;
        int last = 0; // the id of the last step under it, or its own
        math::vec2 at{};
        float bottom = 0.0f; // of all that's under it
    };
    std::vector<Placed> m_placed; // by id - 1
    void place();

    void follow(EditorContext& ctx);
    bool reload(EditorContext& ctx);
    void save(EditorContext& ctx, const std::string& what);
    void flush(EditorContext& ctx);
    void tell(std::string notice);
    bool locked(const EditorContext& ctx) const;
    scene::EntityId object(const EditorContext& ctx) const; // the one whose tree this is: the selected one first
    std::vector<int> chosen() const;                       // the selected steps that aren't under another
    std::optional<Slot> slotAt(ImVec2 corner, ImVec2& a, ImVec2& b) const;
    void move(EditorContext& ctx, Slot to, bool copy);
    void remove(EditorContext& ctx, bool keepUnder);
    void add(EditorContext& ctx, const scene::BehaviorKind& kind);
    void askAdd(Slot at);
    void askAddThere();
    void drawTop(EditorContext& ctx, bool wide);
    void drawTree(EditorContext& ctx, ImVec2 size);
    void drawAddMenu(EditorContext& ctx);
    void drawSettings(EditorContext& ctx);
    void drawNode(EditorContext& ctx, scene::Behavior::Node& node);
    void drawWhole(EditorContext& ctx);
    void drawText(EditorContext& ctx);
};

} // namespace ayana::editor
