#include "TilePalettePanel.h"

#include <ayana/scene/PaintAreas.h>

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <sstream>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>
#include <utility>

namespace ayana::editor {

scene::Tilemap* activeTilemap(EditorContext& ctx) { return ctx.scene->get<scene::Tilemap>(ctx.selected); }

namespace {

// The parts of a tile in the Tile Palette, three rows of three from the top left: the neighbor each is, 0 for the middle.
constexpr std::array<u8, 9> kParts = {assets::kUpLeft, assets::kUp, assets::kUpRight, assets::kLeft, 0,
                                      assets::kRight, assets::kDownLeft, assets::kDown, assets::kDownRight};

// A name no other terrain has: scripts find terrains by name.
std::string freeName(const std::vector<assets::TileTerrain>& terrains, const std::string& name, i32 except = -1) {
    const auto taken = [&](const std::string& n) {
        for (usize i = 0; i < terrains.size(); ++i)
            if (static_cast<i32>(i) != except && terrains[i].name == n) return true;
        return false;
    };
    std::string free = name;
    for (int n = 2; taken(free); ++n) free = std::format("{} {}", name, n);
    return free;
}

void tileUv(const scene::Tileset& tiles, i32 tile, ImVec2& a, ImVec2& b) {
    const float w = 1.0f / static_cast<float>(tiles.columns), h = 1.0f / static_cast<float>(tiles.rows);
    a = {static_cast<float>(tile % tiles.columns) * w, static_cast<float>(tile / tiles.columns) * h};
    b = {a.x + w, a.y + h};
}

} // namespace

TilePalettePanel::TilePalettePanel() : Panel("TilePalette", "Tile Palette", icons::kGrid2x2) {}

std::vector<HeaderAction> TilePalettePanel::headerActions() const {
    return {{icons::kMountain, "Edit Terrains: tiles that pick their own edges and corners", m_editing},
            {icons::kMinus, "Smaller tiles"},
            {icons::kPlus, "Larger tiles"},
            {icons::kTreePine, "Edit Areas: kinds of ground, such as a forest, that paint by their rules", m_editingAreas}};
}

void TilePalettePanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) m_editing = !m_editing;
    if (index == 1) m_tileSize = ImMax(20.0f, m_tileSize - 8.0f);
    if (index == 2) m_tileSize = ImMin(84.0f, m_tileSize + 8.0f);
    if (index == 3) m_editingAreas = !m_editingAreas;
}

void TilePalettePanel::saveTerrains(EditorContext& ctx, const std::string& tileset, std::vector<assets::TileTerrain> terrains,
                                    const char* name) {
    const assets::AssetInfo* asset = ctx.assets ? ctx.assets->find(tileset) : nullptr;
    if (!asset || !ctx.assetOps.writeText) return;
    assets::ImportSettings raw = asset->settings;
    assets::TextureImport settings = assets::TextureImport::from(raw);
    settings.terrains = std::move(terrains);
    settings.store(raw);
    const std::string error = ctx.assetOps.writeText(tileset + std::string(assets::kMetaExtension), assets::metaText(asset->guid, raw), name);
    if (!error.empty()) log::error("{}", error);
}

// The terrains in a row that wraps, and while they're edited, what adds, renames and deletes them.
void TilePalettePanel::drawTerrains(EditorContext& ctx, const scene::Tileset& tiles, ImTextureID picture) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const std::string& set = tiles.texture;
    const std::vector<assets::TileTerrain> terrains = ctx.terrainsOf(set); // a copy: saving changes the list
    const bool editing = m_editing && !ctx.playing; // undo is off during Play
    if (terrains.empty() && !editing) return;
    if (editing && ctx.terrainBrush(set) < 0 && !terrains.empty()) ctx.setTerrainBrush(set, 0);
    const i32 chosen = ctx.terrainBrush(set);
    const float h = m.fieldHeight, gap = 4.0f;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;
    const auto place = [&](float width) { // on this line if it fits
        if (!first && ImGui::GetItemRectMax().x + gap + width <= right) ImGui::SameLine(0.0f, gap);
        first = false;
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
    for (usize i = 0; i < terrains.size(); ++i) {
        const assets::TileTerrain& t = terrains[i];
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, t.name);
        const float icon = m.iconSize, w = 10.0f + icon + 6.0f + ts.x + 10.0f;
        place(w);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(static_cast<int>(i));
        const bool pressed = ImGui::InvisibleButton("##terrain", {w, h});
        ui::debugRect("terrain." + t.name);
        const bool hovered = ImGui::IsItemHovered(), on = static_cast<i32>(i) == chosen;
        ImGui::PopID();
        dl->AddRectFilled(p, {p.x + w, p.y + h}, on ? c.bgSelected.u32() : hovered ? c.bgHover.u32() : c.bgRaised.u32(), metrics().radiusChip);
        dl->AddRect(p, {p.x + w, p.y + h}, on ? c.accent.u32() : c.borderControl.u32(), metrics().radiusChip);
        const ImVec2 at{p.x + 10.0f, IM_ROUND(p.y + (h - icon) * 0.5f)};
        if (picture && !t.tiles.empty() && t.tiles.front().tile < tiles.count()) {
            ImVec2 a, b;
            tileUv(tiles, t.tiles.front().tile, a, b);
            dl->AddImage(picture, at, {at.x + icon, at.y + icon}, a, b);
        } else {
            ui::drawIcon(dl, icons::kMountain, {at.x + icon * 0.5f, at.y + icon * 0.5f}, icon, c.kindTilemap.u32());
        }
        ui::drawText(dl, fonts().regular, m.fontUi, {at.x + icon + 6.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                     on ? c.textOnSelected.u32() : c.textPrimary.u32(), t.name);
        if (hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("Paint %s: each tile is the one that fits", t.name.c_str());
        if (pressed) {
            ctx.setTerrainBrush(set, static_cast<i32>(i));
            if (ctx.tileTool == kTileSelect || ctx.tileTool == kTileErase || ctx.tileTool == kTilePick || ctx.tileTool == kEditCollider)
                ctx.tileTool = kTileBrush;
        }
    }
    if (editing) {
        place(terrains.empty() ? 130.0f : h); // named until there's one
        if (terrains.empty() ? ui::secondaryButton("##addterrain", icons::kPlus, "Add Terrain", {0.0f, h})
                             : ui::iconButton("##addterrain", icons::kPlus, h, "Add Terrain")) {
            std::vector<assets::TileTerrain> more = terrains;
            more.push_back({freeName(terrains, "Terrain"), {}});
            saveTerrains(ctx, set, std::move(more), "Add Terrain");
            ctx.setTerrainBrush(set, static_cast<i32>(terrains.size()));
        }
        ui::debugRect("terrain-add");
        if (chosen >= 0) {
            const assets::TileTerrain& t = terrains[static_cast<usize>(chosen)];
            place(120.0f + gap + h);
            ImGui::PushID(chosen);
            if (ImGui::GetActiveID() != ImGui::GetID("##name")) std::snprintf(m_name, sizeof m_name, "%s", t.name.c_str());
            ImGui::SetNextItemWidth(120.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, ImMax(0.0f, (h - ImGui::GetFontSize()) * 0.5f)});
            ImGui::InputText("##name", m_name, sizeof m_name);
            ImGui::PopStyleVar();
            ui::debugRect("terrain-name");
            const bool renamed = ImGui::IsItemDeactivatedAfterEdit();
            ImGui::PopID();
            if (renamed && m_name[0] && t.name != m_name) {
                std::vector<assets::TileTerrain> named = terrains;
                named[static_cast<usize>(chosen)].name = freeName(terrains, m_name, chosen);
                saveTerrains(ctx, set, std::move(named), "Rename Terrain");
            }
            ImGui::SameLine(0.0f, gap);
            if (ui::iconButton("##deleteterrain", icons::kTrash, h, "Delete this terrain. Its tiles stay.")) {
                std::vector<assets::TileTerrain> fewer = terrains;
                fewer.erase(fewer.begin() + chosen);
                saveTerrains(ctx, set, std::move(fewer), "Delete Terrain");
                ctx.setTerrainBrush(set, -1);
            }
            ui::debugRect("terrain-delete");
        }
        const std::string hint = chosen < 0 ? std::string("A terrain picks its own edges and corners as you paint.")
                                            : "Drag over the parts of each tile that are " + terrains[static_cast<usize>(chosen)].name + ".";
        place(ui::textSize(fonts().regular, m.fontCaption, hint).x);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontCaption, hint);
        ImGui::Dummy({ts.x, h});
        ui::drawText(dl, fonts().regular, m.fontCaption, {p.x, IM_ROUND(p.y + (h - ts.y) * 0.5f)}, c.textMuted.u32(), hint);
    }
    ImGui::PopStyleVar();
    ImGui::Dummy({0.0f, 2.0f});
}

void TilePalettePanel::saveAreas(EditorContext& ctx, const std::string& tileset, std::vector<assets::TileArea> areas, const char* name) {
    const assets::AssetInfo* asset = ctx.assets ? ctx.assets->find(tileset) : nullptr;
    if (!asset || !ctx.assetOps.writeText) return;
    assets::ImportSettings raw = asset->settings;
    assets::TextureImport settings = assets::TextureImport::from(raw);
    settings.areas = std::move(areas);
    settings.store(raw);
    const std::string error = ctx.assetOps.writeText(tileset + std::string(assets::kMetaExtension), assets::metaText(asset->guid, raw), name);
    if (!error.empty()) log::error("{}", error);
}

// The map's areas in a row that wraps, like the terrains; while they're edited, the chosen one's name and rules.
void TilePalettePanel::drawAreas(EditorContext& ctx, const std::string& set) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const std::vector<assets::TileArea> areas = ctx.areasOf(set); // a copy: saving changes the list
    const bool editing = m_editingAreas && !ctx.playing; // undo is off during Play
    if (areas.empty() && !editing) return;
    const i32 chosen = ctx.areaBrush(set);
    const float h = m.fieldHeight, gap = 4.0f;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;
    const auto place = [&](float width) {
        if (!first && ImGui::GetItemRectMax().x + gap + width <= right) ImGui::SameLine(0.0f, gap);
        first = false;
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
    for (usize i = 0; i < areas.size(); ++i) {
        const assets::TileArea& a = areas[i];
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, a.name);
        const float icon = m.iconSize, w = 10.0f + icon + 6.0f + ts.x + 10.0f;
        place(w);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(static_cast<int>(i) + 1000);
        const bool pressed = ImGui::InvisibleButton("##area", {w, h});
        ui::debugRect("area." + a.name);
        const bool hovered = ImGui::IsItemHovered(), on = static_cast<i32>(i) == chosen;
        ImGui::PopID();
        dl->AddRectFilled(p, {p.x + w, p.y + h}, on ? c.bgSelected.u32() : hovered ? c.bgHover.u32() : c.bgRaised.u32(), metrics().radiusChip);
        dl->AddRect(p, {p.x + w, p.y + h}, on ? c.accent.u32() : c.borderControl.u32(), metrics().radiusChip);
        ui::drawIcon(dl, icons::kTreePine, {p.x + 10.0f + icon * 0.5f, p.y + h * 0.5f}, icon, c.kindTilemap.u32());
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 10.0f + icon + 6.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                     on ? c.textOnSelected.u32() : c.textPrimary.u32(), a.name);
        if (hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("Paint %s: its rules make the ground, the decorations and what's solid", a.name.c_str());
        if (pressed) {
            ctx.setAreaBrush(set, static_cast<i32>(i));
            if (ctx.tileTool == kTileSelect || ctx.tileTool == kTilePick || ctx.tileTool == kEditCollider) ctx.tileTool = kTileBrush;
        }
    }
    if (editing) {
        place(areas.empty() ? 110.0f : h);
        if (areas.empty() ? ui::secondaryButton("##addarea", icons::kPlus, "Add Area", {0.0f, h}) : ui::iconButton("##addarea", icons::kPlus, h, "Add Area")) {
            std::vector<assets::TileArea> more = areas;
            std::string name = "Area";
            for (int n = 2; std::ranges::any_of(areas, [&](const assets::TileArea& a) { return a.name == name; }); ++n) name = "Area " + std::to_string(n);
            more.push_back({name, {}});
            saveAreas(ctx, set, std::move(more), "Add Area");
            ctx.setAreaBrush(set, static_cast<i32>(areas.size()));
        }
        ui::debugRect("area-add");
        if (chosen >= 0) {
            const assets::TileArea& a = areas[static_cast<usize>(chosen)];
            place(120.0f + gap + h);
            ImGui::PushID(chosen + 1000);
            if (ImGui::GetActiveID() != ImGui::GetID("##areaname")) std::snprintf(m_areaName, sizeof m_areaName, "%s", a.name.c_str());
            ImGui::SetNextItemWidth(120.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, ImMax(0.0f, (h - ImGui::GetFontSize()) * 0.5f)});
            ImGui::InputText("##areaname", m_areaName, sizeof m_areaName);
            ImGui::PopStyleVar();
            ui::debugRect("area-name");
            const bool renamed = ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SameLine(0.0f, gap);
            const bool deleted = ui::iconButton("##deletearea", icons::kTrash, h, "Delete this area. What it painted stays.");
            ui::debugRect("area-delete");
            // Its rules, a line each (scene/PaintAreas.h): saved when the box is left.
            if (ImGui::GetActiveID() != ImGui::GetID("##rules")) {
                std::string text;
                for (const std::string& r : a.rules) text += r + "\n";
                std::snprintf(m_rules, sizeof m_rules, "%s", text.c_str());
            }
            ImGui::InputTextMultiline("##rules", m_rules, sizeof m_rules, {ImGui::GetContentRegionAvail().x, h * 4.5f});
            ui::debugRect("area-rules");
            const bool edited = ImGui::IsItemDeactivatedAfterEdit();
            ImGui::PopID();
            if (renamed && m_areaName[0] && a.name != m_areaName) {
                std::vector<assets::TileArea> named = areas;
                named[static_cast<usize>(chosen)].name = m_areaName;
                saveAreas(ctx, set, std::move(named), "Rename Area");
            } else if (deleted) {
                std::vector<assets::TileArea> fewer = areas;
                fewer.erase(fewer.begin() + chosen);
                saveAreas(ctx, set, std::move(fewer), "Delete Area");
                ctx.setAreaBrush(set, -1);
            } else if (edited) {
                std::vector<assets::TileArea> changed = areas;
                std::vector<std::string>& rules = changed[static_cast<usize>(chosen)].rules;
                rules.clear();
                std::istringstream lines{std::string(m_rules)};
                for (std::string line; std::getline(lines, line);)
                    if (line.find_first_not_of(" \t\r") != std::string::npos) rules.push_back(line);
                saveAreas(ctx, set, std::move(changed), "Edit Area Rules");
            }
            // What's wrong with them, under the box.
            for (const std::string& r : a.rules) {
                std::string error;
                if (!scene::parseAreaRule(r, error)) ui::text(error, fonts().regular, m.fontCaption, c.statusError.u32());
            }
        }
        const std::string hint = chosen < 0 ? std::string("An area paints by rules: terrain, scatter, edge and solid lines.")
                                            : "terrain Layer Terrain · scatter Layer tiles chance 0.3 spacing 1 inside 1 · edge Layer tiles chance 0.5 · solid Layer";
        ui::text(hint, fonts().regular, m.fontCaption, c.textMuted.u32());
    }
    ImGui::PopStyleVar();
    ImGui::Dummy({0.0f, 2.0f});
}

// Marks or clears the parts of tiles the mouse is dragged over; one undo step when it's let go.
void TilePalettePanel::markTerrain(EditorContext& ctx, const scene::Tileset& tiles, ImVec2 origin, float pitch, float size, bool pressed) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto tileOf = [](assets::TileTerrain& t, i32 tile) { return std::ranges::find(t.tiles, tile, &assets::TerrainTile::tile); };
    const auto partAt = [&](ImVec2 at, i32& tile, u8& part) { // false between tiles
        const float x = at.x - origin.x, y = at.y - origin.y;
        if (x < 0.0f || y < 0.0f) return false;
        const i32 col = static_cast<i32>(x / pitch), row = static_cast<i32>(y / pitch);
        const float inX = x - static_cast<float>(col) * pitch, inY = y - static_cast<float>(row) * pitch;
        if (col >= tiles.columns || row >= tiles.rows || inX >= size || inY >= size) return false;
        tile = row * tiles.columns + col;
        part = kParts[static_cast<usize>(ImMin(2, static_cast<int>(inY * 3.0f / size)) * 3 + ImMin(2, static_cast<int>(inX * 3.0f / size)))];
        return true;
    };
    const auto mark = [&](i32 tile, u8 part) {
        assets::TileTerrain& t = m_marked[static_cast<usize>(m_markedTerrain)];
        auto it = tileOf(t, tile);
        if (!m_markOn) {
            if (it == t.tiles.end()) return;
            if (part) it->neighbors = static_cast<u8>(it->neighbors & ~part);
            else t.tiles.erase(it);
            return;
        }
        if (it == t.tiles.end()) { // a tile is in one terrain
            for (assets::TileTerrain& other : m_marked) std::erase_if(other.tiles, [tile](const assets::TerrainTile& o) { return o.tile == tile; });
            t.tiles.push_back({tile, 0});
            it = t.tiles.end() - 1;
        }
        it->neighbors = static_cast<u8>(it->neighbors | part);
    };
    i32 tile = 0;
    u8 part = 0;
    if (pressed && partAt(mouse, tile, part)) {
        m_marked = ctx.terrainsOf(tiles.texture);
        m_markedSet = tiles.texture;
        m_markedTerrain = ctx.terrainBrush(tiles.texture);
        m_marking = true;
        m_markFrom = mouse;
        assets::TileTerrain& t = m_marked[static_cast<usize>(m_markedTerrain)];
        const auto it = tileOf(t, tile);
        m_markOn = it == t.tiles.end() || (part && !(it->neighbors & part));
    }
    if (!m_marking) return;
    if (m_markedSet != tiles.texture) { // another tilemap was selected meanwhile
        m_marking = false;
        return;
    }
    if (ImGui::IsMousePosValid(&mouse)) { // every part on the way, however fast the mouse went
        const ImVec2 d{mouse.x - m_markFrom.x, mouse.y - m_markFrom.y};
        const int steps = ImMax(1, static_cast<int>(ImSqrt(ImLengthSqr(d)) / (size / 6.0f)));
        for (int i = 0; i <= steps; ++i)
            if (partAt(ImLerp(m_markFrom, mouse, static_cast<float>(i) / static_cast<float>(steps)), tile, part)) mark(tile, part);
        m_markFrom = mouse;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_marking = false;
        saveTerrains(ctx, m_markedSet, std::move(m_marked), "Mark Terrain Tiles");
    }
}

void TilePalettePanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Tilemap* active = activeTilemap(ctx);
    if (!active) {
        // Offer the first tilemap in the scene.
        scene::EntityId first = scene::kNoEntity;
        for (const scene::EntityId t : ctx.scene->all())
            if (first == scene::kNoEntity && ctx.scene->has<scene::Tilemap>(t)) first = t;
        if (first == scene::kNoEntity)
            ui::emptyState(icons::kGrid2x2, "No tilemap in this scene", "Create one from the Hierarchy's + menu to paint tiles.");
        else if (ui::emptyState(icons::kGrid2x2, "No tilemap selected", "Select one to paint with its tiles.",
                                {{"##selecttm", icons::kPointer, "Select " + ctx.scene->name(first)}}) == 0)
            ctx.selected = first;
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
        ui::drawIcon(dl, icons::kGrid2x2, {p.x + 15.0f, p.y + rowH * 0.5f}, m.iconSize, c.kindTilemap.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, info);
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 30.0f, IM_ROUND(p.y + (rowH - ts.y) * 0.5f)},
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
    drawTerrains(ctx, tiles, native);
    drawAreas(ctx, tm.tileset);
    const i32 terrain = ctx.terrainBrush(tiles.texture);
    const bool editing = m_editing && !ctx.playing && terrain >= 0;
    if (!editing) m_marking = false;
    bool pressed = false;
    ImGui::BeginChild("##tiles", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float size = editing ? ImMax(m_tileSize, 44.0f) : m_tileSize; // its parts are big enough to hit
    const float gap = 4.0f;
    const int perRow = ImMax(1, tiles.columns); // laid out as in the picture, so that a block here is a block there
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const std::vector<assets::TileTerrain>& terrains = m_marking ? m_marked : ctx.terrainsOf(tiles.texture);
    for (i32 i = 0; i < tiles.count(); ++i) {
        if (i % perRow != 0) ImGui::SameLine(0.0f, gap);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        ImGui::InvisibleButton("##tile", {size, size});
        ui::debugRect(std::format("tile.{}", i));
        if (ImGui::IsItemActivated()) {
            if (editing) pressed = true;
            else m_dragFrom = i;
        }
        const bool hovered = ImGui::IsItemHovered();
        const i32 belongs = editing ? scene::terrainOf(terrains, i) : -1;
        if (hovered && !editing) ImGui::SetTooltip("Tile %d. Drag over several to paint them as a block.", i);
        else if (belongs >= 0 && belongs != terrain && !m_marking && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Tile %d is in %s. Marking it here moves it.", i, terrains[static_cast<usize>(belongs)].name.c_str());
        ImGui::PopID();
        const ImVec2 q{p.x + size, p.y + size};
        dl->AddRectFilled(p, q, c.bgRaised.u32(), m.radiusSmall);
        ImVec2 uv0, uv1;
        tileUv(tiles, i, uv0, uv1);
        if (native) dl->AddImage(native, {p.x + 2, p.y + 2}, {q.x - 2, q.y - 2}, uv0, uv1);
        if (editing) {
            if (belongs == terrain) {
                const std::vector<assets::TerrainTile>& in = terrains[static_cast<usize>(terrain)].tiles;
                const u8 neighbors = std::ranges::find(in, i, &assets::TerrainTile::tile)->neighbors;
                const float third = (size - 4.0f) / 3.0f;
                for (usize k = 0; k < kParts.size(); ++k) {
                    if (kParts[k] && !(neighbors & kParts[k])) continue;
                    const ImVec2 a{p.x + 2.0f + static_cast<float>(k % 3) * third, p.y + 2.0f + static_cast<float>(k / 3) * third};
                    dl->AddRectFilled(a, {a.x + third, a.y + third}, c.terrainMark.withAlpha(0.55f).u32());
                }
                dl->AddRect(p, q, c.terrainMark.u32(), m.radiusSmall);
            } else if (hovered) {
                dl->AddRect(p, q, c.borderDashed.u32(), m.radiusSmall);
            }
            continue;
        }
        const bool chosen = terrain >= 0 ? false : ctx.stamping() ? std::ranges::find(ctx.brushStamp.tiles, i) != ctx.brushStamp.tiles.end() : ctx.brushTile == i;
        if (chosen) dl->AddRect({p.x - 1, p.y - 1}, {q.x + 1, q.y + 1}, c.accent.u32(), m.radiusSmall, 2.0f);
        else if (hovered) dl->AddRect(p, q, c.borderDashed.u32(), m.radiusSmall);
    }
    if (editing) markTerrain(ctx, tiles, origin, size + gap, size, pressed);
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
