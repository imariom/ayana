#pragma once

#include "Panel.h"

namespace ayana::editor {

// Assets browser. M0 has no asset database yet: it lists the engine's
// built-in assets (cube mesh, default material, scene, shaders) in the
// layout of the mockup. The real browser comes with the importers (M1+).
class AssetsPanel final : public Panel {
public:
    AssetsPanel();
    SizeLimits sizeLimits() const override { return {{340.0f, 150.0f}, {FLT_MAX, 640.0f}}; }
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;

private:
    int m_folder = 0;
    int m_selected = -1;
    bool m_listView = false;
    char m_search[128] = {};
};

} // namespace ayana::editor
