#pragma once

#include "Panel.h"

namespace ayana::editor {

// The tiles of the selected tilemap's tileset (mockup 05). Clicking a tile
// makes it the brush for the 2D tile tools.
class TilePalettePanel final : public Panel {
public:
    TilePalettePanel();
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;
    SizeLimits sizeLimits() const override { return {{300.0f, 150.0f}, {FLT_MAX, 640.0f}}; }

private:
    float m_tileSize = 36.0f;
    i32 m_dragFrom = -1; // the tile a drag over several started on
};

// The tilemap the tile tools work on: the selected entity's, or null.
scene::Tilemap* activeTilemap(EditorContext& ctx);

} // namespace ayana::editor
