#pragma once

#include "Panel.h"

namespace ayana::editor {

// The Game view: the scene through its game camera (the first enabled 2D
// camera, else the first perspective camera), rendered by EditorApp into a
// texture sized to the panel. No editor overlays.
class GamePanel final : public Panel {
public:
    GamePanel();
    ~GamePanel() override;
    SizeLimits sizeLimits() const override { return {{360.0f, 260.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    void releaseTarget(EditorContext& ctx);

protected:
    ImGuiWindowFlags windowFlags() const override {
        return ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    }
    ImVec2 windowPadding() const override { return {0.0f, 0.0f}; }
};

} // namespace ayana::editor
