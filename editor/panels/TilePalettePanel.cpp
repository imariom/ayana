#include "TilePalettePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cstdlib>
#include <format>
#include <string>

namespace ayana::editor {

scene::Tilemap* activeTilemap(EditorContext& ctx) { return ctx.scene->get<scene::Tilemap>(ctx.selected); }

TilePalettePanel::TilePalettePanel() : Panel("TilePalette", "Tile Palette", icons::kGrid2x2) {}

std::vector<HeaderAction> TilePalettePanel::headerActions() const {
    return {{icons::kMinus, "Smaller tiles"}, {icons::kPlus, "Larger tiles"}};
}

void TilePalettePanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) m_tileSize = ImMax(20.0f, m_tileSize - 8.0f);
    if (index == 1) m_tileSize = ImMin(84.0f, m_tileSize + 8.0f);
}

void TilePalettePanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Tilemap* active = activeTilemap(ctx);
    if (!active) {
        // Offer the first tilemap in the scene.
        ImGui::Dummy({0, 6.0f});
        ui::text("Select a tilemap to paint with its tiles.", fonts().regular, m.fontUi, c.textMuted.u32());
        for (const scene::EntityId t : ctx.scene->all()) {
            if (!ctx.scene->has<scene::Tilemap>(t)) continue;
            ImGui::Dummy({0, 6.0f});
            const std::string label = "Select " + ctx.scene->name(t);
            if (ui::secondaryButton("##selecttm", icons::kGrid2x2, label, {0.0f, m.fieldHeight})) ctx.selected = t;
            break;
        }
        return;
    }
    scene::Tilemap& tm = *active;
    const scene::Tileset tiles = tm.active() ? tm.tilesetOf(*tm.active()) : scene::Tileset{tm.tileset, tm.columns, tm.rows};
    const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(tiles.texture) : nullptr;

    // Header row: tileset, grid size, active layer (mockup 05: "Forest_Tiles · 16x16").
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float rowH = m.fieldHeight;
        const std::string name = tiles.texture.substr(tiles.texture.find_last_of('/') + 1);
        const u32 cellPx = tex && tiles.columns > 0 ? tex->width / static_cast<u32>(tiles.columns) : 0;
        const std::string info = std::format("{}  ·  {}×{}", name, cellPx, cellPx);
        // The bar, then the panel's actions (tile size −/+) on the same line (D-080).
        const float barW = ImGui::GetContentRegionAvail().x - actionsWidth() - 6.0f;
        dl->AddRectFilled(p, {p.x + barW, p.y + rowH}, c.bgInput.u32(), m.radiusInput);
        dl->AddRect(p, {p.x + barW, p.y + rowH}, c.borderControl.u32(), m.radiusInput);
        ui::drawIcon(dl, icons::kGrid2x2, {p.x + 15.0f, p.y + rowH * 0.5f}, m.iconSize - 1.0f, c.iconTerrain.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, info);
        ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {p.x + 30.0f, IM_ROUND(p.y + (rowH - ts.y) * 0.5f)},
                     c.textPrimary.u32(), info);
        const scene::TileLayer* layer = tm.active();
        const std::string right = layer ? "Painting into " + layer->name : "No layer";
        const ImVec2 rs = ui::textSize(fonts().regular, m.fontCaption, right);
        ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + barW - rs.x - 10.0f, IM_ROUND(p.y + (rowH - rs.y) * 0.5f)},
                     c.textFaint.u32(), right);
        ImGui::SetCursorScreenPos({p.x + barW + 6.0f, p.y});
        drawActions(ctx);
        ImGui::SetCursorScreenPos({p.x, p.y + rowH + 6.0f});
        ImGui::Dummy({0, 0});
    }

    if (!tex || tex->failed) {
        ui::text("Tileset texture not found: " + tiles.texture, fonts().regular, m.fontUi, c.statusError.u32());
        return;
    }
    const ImTextureID native = ui::texture(tex->preview);
    ImGui::BeginChild("##tiles", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float size = m_tileSize;
    const float gap = 4.0f;
    const int perRow = ImMax(1, tiles.columns); // laid out as in the picture, so that a block here is a block there
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float cw = 1.0f / static_cast<float>(tiles.columns);
    const float ch = 1.0f / static_cast<float>(tiles.rows);
    for (i32 i = 0; i < tiles.count(); ++i) {
        if (i % perRow != 0) ImGui::SameLine(0.0f, gap);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        ImGui::InvisibleButton("##tile", {size, size});
        ui::debugRect(std::format("tile.{}", i));
        if (ImGui::IsItemActivated()) m_dragFrom = i;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetTooltip("Tile %d. Drag over several to paint them as a block.", i);
        ImGui::PopID();
        const ImVec2 q{p.x + size, p.y + size};
        dl->AddRectFilled(p, q, c.bgRaised.u32(), m.radiusSmall);
        const float u0 = static_cast<float>(i % tiles.columns) * cw;
        const float v0 = static_cast<float>(i / tiles.columns) * ch;
        if (native)
            dl->AddImage(native, {p.x + 2, p.y + 2}, {q.x - 2, q.y - 2}, {u0, v0},
                         {u0 + cw, v0 + ch});
        const bool chosen = ctx.stamping() ? std::ranges::find(ctx.brushStamp.tiles, i) != ctx.brushStamp.tiles.end() : ctx.brushTile == i;
        if (chosen) dl->AddRect({p.x - 1, p.y - 1}, {q.x + 1, q.y + 1}, c.accent.u32(), m.radiusSmall, 2.0f);
        else if (hovered) dl->AddRect(p, q, c.borderDashed.u32(), m.radiusSmall);
    }
    // A press picks a tile, and dragging from it a block (D-221).
    if (m_dragFrom >= tiles.count() || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_dragFrom = -1;
    if (m_dragFrom >= 0 && ImGui::IsMousePosValid()) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const auto under = [&](float at, i32 count) {
            return std::clamp(static_cast<i32>(std::clamp(at / (size + gap), 0.0f, 1.0e6f)), 0, count - 1);
        };
        const i32 col = under(mouse.x - origin.x, tiles.columns), row = under(mouse.y - origin.y, tiles.rows);
        const i32 col0 = m_dragFrom % tiles.columns, row0 = m_dragFrom / tiles.columns;
        scene::TileStamp block{std::abs(col - col0) + 1, std::abs(row - row0) + 1, {}};
        for (i32 y = std::max(row, row0); y >= std::min(row, row0); --y) // from the bottom
            for (i32 x = std::min(col, col0); x <= std::max(col, col0); ++x) block.tiles.push_back(y * tiles.columns + x);
        ctx.setBrush(std::move(block));
        if (ctx.tileTool == kTileSelect || ctx.tileTool == kTileErase || ctx.tileTool == kTilePick || ctx.tileTool == kEditCollider)
            ctx.tileTool = kTileBrush;
    }
    ImGui::EndChild();
}

} // namespace ayana::editor
