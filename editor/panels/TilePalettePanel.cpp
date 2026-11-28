#include "TilePalettePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <format>
#include <string>

namespace ayana::editor {

scene::Entity* activeTilemapEntity(EditorContext& ctx) {
    scene::Entity* e = ctx.scene->get(ctx.selected);
    return e && e->tilemap ? e : nullptr;
}

TilePalettePanel::TilePalettePanel() : Panel("TilePalette", "Tile Palette", icons::kGrid2x2) {}

std::vector<HeaderAction> TilePalettePanel::headerActions() const {
    return {{icons::kMinus, "Smaller tiles"}, {icons::kPlus, "Larger tiles"}, {icons::kX, "Close panel"}};
}

void TilePalettePanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) m_tileSize = ImMax(20.0f, m_tileSize - 8.0f);
    if (index == 1) m_tileSize = ImMin(84.0f, m_tileSize + 8.0f);
    if (index == 2) open = false;
}

void TilePalettePanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Entity* e = activeTilemapEntity(ctx);
    if (!e) {
        // Offer the first tilemap in the scene.
        ImGui::Dummy({0, 6.0f});
        ui::text("Select a tilemap to paint with its tiles.", fonts().regular, m.fontUi, c.textMuted.u32());
        for (const scene::Entity& t : ctx.scene->entities()) {
            if (!t.tilemap) continue;
            ImGui::Dummy({0, 6.0f});
            const std::string label = "Select " + t.name;
            if (ui::secondaryButton("##selecttm", icons::kGrid2x2, label, {0.0f, m.fieldHeight})) ctx.selected = t.id;
            break;
        }
        return;
    }
    scene::Tilemap& tm = *e->tilemap;
    const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(tm.tileset) : nullptr;

    // Header row: tileset, grid size, active layer (mockup 05: "Forest_Tiles · 16x16").
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float rowH = m.fieldHeight;
        const std::string name = tm.tileset.substr(tm.tileset.find_last_of('/') + 1);
        const u32 cellPx = tex && tm.columns > 0 ? tex->width / static_cast<u32>(tm.columns) : 0;
        const std::string info = std::format("{}  ·  {}×{}", name, cellPx, cellPx);
        dl->AddRectFilled(p, {p.x + ImGui::GetContentRegionAvail().x, p.y + rowH}, c.bgInput.u32(), m.radiusInput);
        dl->AddRect(p, {p.x + ImGui::GetContentRegionAvail().x, p.y + rowH}, c.borderControl.u32(), m.radiusInput);
        ui::drawIcon(dl, icons::kGrid2x2, {p.x + 15.0f, p.y + rowH * 0.5f}, m.iconSize - 1.0f, c.iconTerrain.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, info);
        ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {p.x + 30.0f, IM_ROUND(p.y + (rowH - ts.y) * 0.5f)},
                     c.textPrimary.u32(), info);
        const scene::TileLayer* layer = tm.active();
        const std::string right = layer ? "Painting into " + layer->name : "No layer";
        const ImVec2 rs = ui::textSize(fonts().regular, m.fontCaption, right);
        ui::drawText(dl, fonts().regular, m.fontCaption,
                     {p.x + ImGui::GetContentRegionAvail().x - rs.x - 10.0f, IM_ROUND(p.y + (rowH - rs.y) * 0.5f)},
                     c.textFaint.u32(), right);
        ImGui::Dummy({0, rowH + 6.0f});
    }

    if (!tex || tex->failed) {
        ui::text("Tileset texture not found: " + tm.tileset, fonts().regular, m.fontUi, c.statusError.u32());
        return;
    }
    void* native = ctx.device->nativeTexture(tex->preview);
    ImGui::BeginChild("##tiles", {0, 0}, ImGuiChildFlags_None);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float size = m_tileSize;
    const float gap = 4.0f;
    const int perRow = ImMax(1, static_cast<int>((ImGui::GetContentRegionAvail().x + gap) / (size + gap)));
    const float cw = 1.0f / static_cast<float>(tm.columns);
    const float ch = 1.0f / static_cast<float>(tm.rows);
    for (i32 i = 0; i < tm.tileCount(); ++i) {
        if (i % perRow != 0) ImGui::SameLine(0.0f, gap);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tile", {size, size})) {
            ctx.brushTile = i;
            if (ctx.tileTool == kTileSelect || ctx.tileTool == kTileErase || ctx.tileTool == kTilePick)
                ctx.tileTool = kTileBrush;
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetTooltip("Tile %d", i);
        ImGui::PopID();
        const ImVec2 q{p.x + size, p.y + size};
        dl->AddRectFilled(p, q, c.bgRaised.u32(), m.radiusSmall);
        const float u0 = static_cast<float>(i % tm.columns) * cw;
        const float v0 = static_cast<float>(i / tm.columns) * ch;
        if (native)
            dl->AddImage(reinterpret_cast<ImTextureID>(native), {p.x + 2, p.y + 2}, {q.x - 2, q.y - 2}, {u0, v0},
                         {u0 + cw, v0 + ch});
        if (ctx.brushTile == i) dl->AddRect({p.x - 1, p.y - 1}, {q.x + 1, q.y + 1}, c.accent.u32(), m.radiusSmall, 2.0f);
        else if (hovered) dl->AddRect(p, q, c.borderDashed.u32(), m.radiusSmall);
    }
    ImGui::EndChild();
}

} // namespace ayana::editor
