#pragma once

#include "Panel.h"

#include <ayana/assets/Import.h>
#include <ayana/scene/Tilemap.h>

#include <string>
#include <vector>

namespace ayana::editor {

// The tiles and terrains of the selected tilemap's tileset (mockup 05). Clicking one makes it the brush for the 2D tile
// tools. Edit Terrains sets terrains up (D-223): each change is one undo step on the picture's import settings.
class TilePalettePanel final : public Panel {
public:
    TilePalettePanel();
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;
    SizeLimits sizeLimits() const override { return {{300.0f, 150.0f}, {FLT_MAX, 640.0f}}; }

private:
    void drawTerrains(EditorContext& ctx, const scene::Tileset& tiles, ImTextureID picture);
    void markTerrain(EditorContext& ctx, const scene::Tileset& tiles, ImVec2 origin, float pitch, float size, bool pressed);
    void saveTerrains(EditorContext& ctx, const std::string& tileset, std::vector<assets::TileTerrain> terrains, const char* name);
    // Areas (D-283): the map's tileset's, which paint by their rules; and while editing, what adds, renames and deletes
    // them and edits their rules.
    void drawAreas(EditorContext& ctx, const std::string& tileset);
    void saveAreas(EditorContext& ctx, const std::string& tileset, std::vector<assets::TileArea> areas, const char* name);

    bool m_editing = false;
    bool m_editingAreas = false; // D-283
    // A drag over the parts of tiles: the terrains as it leaves them, and whether it marks parts or clears them.
    std::vector<assets::TileTerrain> m_marked;
    std::string m_markedSet;
    i32 m_markedTerrain = -1;
    bool m_marking = false, m_markOn = false;
    ImVec2 m_markFrom{};
    char m_name[64] = {};
    char m_areaName[64] = {};
    char m_rules[4096] = {};
    float m_tileSize = 36.0f;
    i32 m_dragFrom = -1; // the tile a drag over several started on
};

// The tilemap the tile tools work on: the selected entity's, or null.
scene::Tilemap* activeTilemap(EditorContext& ctx);

} // namespace ayana::editor
