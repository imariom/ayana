#pragma once

#include "Panel.h"

#include <ayana/assets/Import.h>
#include <ayana/math/Math.h>

#include <string>
#include <vector>

namespace ayana::editor {

// The Sprite Slicer (TODO 1.3, D-213): the sprites in the texture picked in Assets. Finds them by grid or by gaps, and
// changes their rectangles, pivots and collision shapes with the mouse. Every change is one undo step on the texture's
// import settings.
class SlicerPanel final : public Panel {
public:
    SlicerPanel();
    SizeLimits sizeLimits() const override { return {{420.0f, 240.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

    enum Mode : int { kFrames, kShape };
    int mode = kFrames;
    // For scripted checks.
    const std::vector<assets::SpriteFrame>& frames() const { return m_frames; }
    ImVec2 toScreen(math::vec2 pixel) const { return {m_origin.x + pixel.x * m_scale, m_origin.y + pixel.y * m_scale}; }

protected:
    ImGuiWindowFlags windowFlags() const override {
        return ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    }

private:
    void drawToolbar();
    void drawSettings(EditorContext& ctx);
    void drawFrameFields(EditorContext& ctx, assets::SpriteFrame& frame);
    void drawCuts(ImDrawList* dl) const;
    void drawCanvas(EditorContext& ctx, ImVec2 size);
    void editFrames(bool hovered, math::vec2 mouse);
    void editShape(bool hovered, math::vec2 mouse);
    void drawFrames(ImDrawList* dl) const;
    void slice(EditorContext& ctx);
    void fitShapes(EditorContext& ctx, bool all);
    bool deleteSelected(EditorContext& ctx);
    void apply(EditorContext& ctx, const std::string& name); // keeps m_frames
    int frameAt(math::vec2 pixel) const;                      // the smallest one there, or -1
    assets::SpriteFrame* selected();

    std::string m_path;
    assets::ImportSettings m_settings; // what m_frames was read from
    std::vector<assets::SpriteFrame> m_frames;
    i32 m_width = 0, m_height = 0;
    int m_frame = -1, m_point = -1; // the selected frame, and its selected shape corner

    int m_by = 0; // grid, gaps
    math::vec2 m_cell{16.0f, 16.0f};
    float m_margin = 0.0f, m_spacing = 0.0f, m_smallest = 2.0f;
    int m_pivot = 0;

    bool m_cuts = false;    // the grid is shown over the image: it changed since the last Slice
    bool m_editing = false; // a value of the selected frame is being dragged or typed

    ImVec2 m_origin{};
    float m_scale = 1.0f, m_zoom = 0.0f; // screen points per pixel; a zoom of 0 fits the view
    math::vec2 m_pan{};

    int m_part = -1; // what's being dragged
    int m_hover = -1;
    const char* m_change = nullptr; // what the drag has changed, if anything
    assets::SpriteFrame m_start;
    math::vec2 m_grab{};
    int m_focusedAt = -10; // the last ImGui frame this panel had the keyboard
};

} // namespace ayana::editor
