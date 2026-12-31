#pragma once

// The UI Designer (polish 3.5, D-105; mockup docs/design/mockups/dark/09-ui-designer.png): one canvas at a chosen
// resolution, over the game's camera view when the scene has one. Elements are selected, moved and resized with
// the mouse (snapping to 8 canvas units), nudged with the arrow keys, and added from the toolbar. Every change is
// an ordinary scene edit, so undo, the Hierarchy and the Inspector follow.

#include "Panel.h"

#include <ayana/core/Guid.h>
#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Ui.h>

#include <memory>

#include <string>
#include <vector>

namespace ayana::editor {

class UiDesignerPanel final : public Panel {
public:
    UiDesignerPanel();
    ~UiDesignerPanel() override;
    SizeLimits sizeLimits() const override { return {{420.0f, 300.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    void releaseTarget(EditorContext& ctx);

    // For scripted checks (--debug-ui-designer): where a canvas point is on screen, last frame.
    ImVec2 toScreen(math::vec2 canvasPoint) const;
    bool snap = true;
    bool safeArea = true;
    // Preview (polish 3.13): the UI reacts to the mouse and keys here, without Play or scripts. Stopping puts back
    // every value it changed (toggles, sliders, text, scrolling, focus).
    bool previewing = false;
    // The State preview (polish 3.16): -1 live, else every button drawn as Normal, Hover, Pressed, Focused or
    // Disabled.
    int stateShown = -1;
    // Navigation arrows (polish 3.16): drawn while a selectable element is selected.
    bool navigationArrows = true;
    void setPreview(EditorContext& ctx, bool on);
    // Debug: the last event the preview saw ("On Click: Resume").
    const std::string& previewMessage() const { return m_previewMessage; }

protected:
    ImGuiWindowFlags windowFlags() const override {
        return ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    }
    ImVec2 windowPadding() const override { return {0.0f, 0.0f}; }

private:
    enum class Drag : u8 { None, Move, Resize, Turn };
    struct Grab {
        Guid element;
        math::vec2 position, size;
        math::vec4 rect;
        float rotation = 0.0f;
    };
    void toolbar(EditorContext& ctx, scene::EntityId canvas);
    void zoomTo(float shown);
    std::vector<scene::EntityId> movable(const EditorContext& ctx) const;
    void align(EditorContext& ctx, int axis, int side);
    void alignStrip(EditorContext& ctx, ImVec2 topRight);
    void canvasView(EditorContext& ctx, scene::EntityId canvas, ImVec2 min, ImVec2 size);
    void statusLine(EditorContext& ctx, ImVec2 min, float width);
    void drag(EditorContext& ctx);
    void nudge(EditorContext& ctx, math::vec2 by);
    ImVec2 shownPoint(math::vec2 pixel) const; // of the canvas's picture, on the screen
    math::vec2 pixelAt(ImVec2 screen) const;
    void previewInput(EditorContext& ctx, scene::EntityId canvas, bool hovered);
    void dropTarget(EditorContext& ctx, scene::EntityId canvas, scene::EntityId under);
    void drawNavigation(EditorContext& ctx, scene::EntityId canvas);
    bool m_showingArrows = false;
    std::vector<scene::EntityId> elements(const EditorContext& ctx, scene::EntityId canvas) const;

    int m_preset = 0; // 0: the canvas's own resolution
    float m_zoom = 0.0f; // 0: fit
    math::vec2 m_pan{};  // from the middle of the view, in points
    bool m_panning = false;
    math::vec2 m_preview{1920.0f, 1080.0f};
    // Where the canvas texture is on screen, and its scale (points per texture pixel; canvas units per pixel).
    ImVec2 m_origin{};
    float m_shown = 1.0f;
    float m_canvasScale = 1.0f;
    Drag m_drag = Drag::None;
    int m_handle = -1; // 0..7: corners and edges, clockwise from the top-left
    ImVec2 m_dragStart{};
    std::vector<Grab> m_grabs;
    std::unique_ptr<scene::Scene> m_previewBackup;
    std::string m_previewMessage;
    double m_previewMessageTime = -100.0;
    bool m_previewMouseWasDown = false;
};

} // namespace ayana::editor
