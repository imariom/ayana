#include "TilePalettePanel.h"

#include "InspectorFields.h"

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
#include <cmath>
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

void tileUv(const scene::Tileset& tiles, const render::CachedTexture* sheet, i32 tile, ImVec2& a, ImVec2& b) {
    const math::vec4 uv = tiles.uv(tile, sheet ? sheet->width : 0, sheet ? sheet->height : 0);
    a = {uv.x, uv.y};
    b = {uv.z, uv.w};
}

} // namespace

TilePalettePanel::TilePalettePanel() : Panel("TilePalette", "Tile Palette", icons::kGrid2x2) {}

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
    const bool editing = m_view == kTerrains && !ctx.playing; // undo is off during Play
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
            tileUv(tiles, ctx.textures ? ctx.textures->get(tiles.texture) : nullptr, t.tiles.front().tile, a, b);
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
    const bool editing = m_view == kAreas && !ctx.playing; // undo is off during Play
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
            } else {
                ImGui::PopStyleVar();
                drawRules(ctx, set, areas, chosen);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
            }
        } else {
            ui::text("An area is a kind of ground, such as a forest: its rules make the tiles as you paint.", fonts().regular, m.fontCaption, c.textMuted.u32());
        }
    }
    ImGui::PopStyleVar();
    ImGui::Dummy({0.0f, 2.0f});
}

// The chosen area's rules, a row each: what it does, on which layer, with which terrain or tiles. A click on a tile below
// puts it in the selected rule or takes it out. Or all of them as text (scene/PaintAreas.h).
void TilePalettePanel::drawRules(EditorContext& ctx, const std::string& set, const std::vector<assets::TileArea>& areas, i32 area) {
    using Kind = scene::AreaRule::Kind;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Tilemap& map = *activeTilemap(ctx);
    const std::string key = set + '/' + std::to_string(area);
    if (key != m_rulesOf) {
        m_rulesOf = key;
        m_ruleEditing = false;
        m_rule = 0;
    }
    if (!m_ruleEditing) m_ruleLines = areas[static_cast<usize>(area)].rules;
    const auto save = [&](std::vector<std::string> rules) {
        std::vector<assets::TileArea> changed = areas;
        changed[static_cast<usize>(area)].rules = std::move(rules);
        saveAreas(ctx, set, std::move(changed), "Edit Area Rules");
        m_ruleEditing = false;
    };
    const float h = m.inputHeight, wide = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(key.c_str());
    ImGui::Dummy({0.0f, 2.0f});
    { // Rules, as text or not, and +
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ui::textSize(fonts().semibold, m.fontUi, "Rules");
        ui::drawText(ImGui::GetWindowDrawList(), fonts().semibold, m.fontUi, {p.x, IM_ROUND(p.y + (h - ts.y) * 0.5f)}, c.textPrimary.u32(), "Rules");
        ImGui::SetCursorScreenPos({p.x + wide - 2.0f * h - 4.0f, p.y});
        if (ui::iconButton("##text", icons::kPencil, h, m_asText ? "Edit them as rows" : "Edit them as text", m_asText)) m_asText = !m_asText;
        ui::debugRect("area-text");
        ImGui::SetCursorScreenPos({p.x + wide - h, p.y});
        if (ui::iconButton("##addrule", icons::kPlus, h, "Add a rule")) ui::openMenu("##ruleKinds");
        ui::debugRect("area-rule-add");
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy({wide, h});
    }
    // What the kinds are called, and do.
    static constexpr std::array<std::pair<const char*, const char*>, 5> kKinds{{{"Terrain", "Fills the area with a terrain"},
                                                                                {"Scatter", "Puts tiles here and there in it"},
                                                                                {"Edge", "Puts tiles along its edge"},
                                                                                {"Top", "Puts tiles just above it, such as flowers on the ground"},
                                                                                {"Solid", "The layer's tiles collide"}}};
    std::vector<std::string> layers;
    for (const scene::TileLayer& l : map.layers)
        if (l.name != scene::kAreasLayer) layers.push_back(l.name);
    const std::string layer = map.active() && map.active()->name != scene::kAreasLayer ? map.active()->name : layers.empty() ? std::string("Ground") : layers.front();
    const std::vector<assets::TileTerrain>& terrains = ctx.terrainsOf(map.tileset);
    if (ui::beginPopup("##ruleKinds", 150.0f)) {
        for (usize k = 0; k < kKinds.size(); ++k) {
            if (k == 0 && terrains.empty()) continue; // none to fill it with
            const bool picked = ui::menuItem(kKinds[k].first);
            ui::debugRect(std::string("area-kind.") + kKinds[k].first);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kKinds[k].second);
            if (!picked) continue;
            scene::AreaRule r{.kind = static_cast<Kind>(k), .layer = layer, .terrain = {}, .tiles = {}};
            if (r.kind == Kind::Terrain) r.terrain = terrains.front().name;
            else if (r.kind != Kind::Solid) r.tiles = {std::max(0, ctx.brushTile)};
            if (r.kind != Kind::Terrain && r.kind != Kind::Solid) r.chance = r.kind == Kind::Edge ? 1.0f : 0.25f;
            std::vector<std::string> more = m_ruleLines;
            more.push_back(scene::areaRuleText(r));
            m_rule = static_cast<int>(more.size()) - 1;
            save(std::move(more));
            ui::endPopup();
            ImGui::PopID();
            return;
        }
        ui::endPopup();
    }
    if (m_asText) {
        if (ImGui::GetActiveID() != ImGui::GetID("##rules")) {
            std::string text;
            for (const std::string& r : m_ruleLines) text += r + "\n";
            std::snprintf(m_rules, sizeof m_rules, "%s", text.c_str());
        }
        ImGui::InputTextMultiline("##rules", m_rules, sizeof m_rules, {wide, h * 4.0f});
        ui::debugRect("area-rules");
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            std::vector<std::string> rules;
            std::istringstream lines{std::string(m_rules)};
            for (std::string line; std::getline(lines, line);)
                if (line.find_first_not_of(" \t\r") != std::string::npos) rules.push_back(line);
            save(std::move(rules));
        } else {
            for (const std::string& r : m_ruleLines) { // what's wrong with them, under the box
                std::string error;
                if (!scene::parseAreaRule(r, error)) ui::text(error, fonts().regular, m.fontCaption, c.statusError.u32());
            }
        }
        ImGui::PopID();
        return;
    }
    if (m_ruleLines.empty()) ui::text("None yet: + adds what painting this area does.", fonts().regular, m.fontCaption, c.textMuted.u32());
    int removed = -1;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4.0f, 2.0f});
    for (int i = 0; i < static_cast<int>(m_ruleLines.size()); ++i) {
        std::string error;
        std::optional<scene::AreaRule> read = scene::parseAreaRule(m_ruleLines[static_cast<usize>(i)], error);
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool tiled = read && read->kind != Kind::Terrain && read->kind != Kind::Solid;
        const float pad = 4.0f, rowH = pad * 2.0f + h + (tiled ? h + 4.0f : 0.0f);
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("##rule", {wide, rowH})) m_rule = i;
        ui::debugRect(std::format("area-rule.{}", i));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ui::rowBackground(dl, p, {p.x + wide, p.y + rowH}, tiled && m_rule == i, ImGui::IsItemHovered());
        const float x0 = p.x + 6.0f, x1 = p.x + wide - h - 2.0f, y = p.y + pad;
        ImGui::SetCursorScreenPos({p.x + wide - h, y});
        if (ui::iconButton("##remove", icons::kX, h, "Remove this rule")) removed = i;
        if (!read) {
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontCaption, error);
            dl->PushClipRect({x0, y}, {x1, y + h}, true);
            ui::drawText(dl, fonts().regular, m.fontCaption, {x0, IM_ROUND(y + (h - ts.y) * 0.5f)}, c.statusError.u32(), error);
            dl->PopClipRect();
        } else {
            scene::AreaRule& r = *read;
            bool changed = false;
            const auto combo = [&](const char* id, const std::string& now, float x, float w, const auto& items) {
                ImGui::SetCursorScreenPos({x, y});
                ImGui::SetNextItemWidth(w);
                if (ui::beginCombo(id, now.c_str())) {
                    items();
                    ui::endCombo();
                }
            };
            const float kindW = 84.0f, layerW = std::clamp((x1 - x0 - kindW) * 0.45f, 70.0f, 130.0f);
            combo("##kind", kKinds[static_cast<usize>(r.kind)].first, x0, kindW, [&] {
                for (usize k = 0; k < kKinds.size(); ++k) {
                    if (k == 0 && terrains.empty()) continue;
                    if (!ui::comboItem(kKinds[k].first, static_cast<usize>(r.kind) == k)) continue;
                    r.kind = static_cast<Kind>(k);
                    if (r.kind == Kind::Terrain && r.terrain.empty()) r.terrain = terrains.front().name;
                    if (r.kind != Kind::Terrain && r.kind != Kind::Solid && r.tiles.empty()) r.tiles = {std::max(0, ctx.brushTile)};
                    changed = true;
                }
            });
            if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", kKinds[static_cast<usize>(r.kind)].second);
            combo("##layer", r.layer, x0 + kindW + 4.0f, layerW, [&] {
                for (const std::string& name : layers)
                    if (ui::comboItem(name.c_str(), name == r.layer)) {
                        r.layer = name;
                        changed = true;
                    }
            });
            if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("On this layer");
            const float x2 = x0 + kindW + layerW + 8.0f;
            if (r.kind == Kind::Terrain)
                combo("##terrain", r.terrain, x2, std::max(60.0f, x1 - x2), [&] {
                    for (const assets::TileTerrain& t : terrains)
                        if (ui::comboItem(t.name.c_str(), t.name == r.terrain)) {
                            r.terrain = t.name;
                            changed = true;
                        }
                });
            if (tiled) {
                // Its tiles, as many as fit, then how often and how far apart.
                const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(map.tileset) : nullptr;
                const scene::Tileset tiles{map.tileset, map.columns, map.rows};
                float x = x2;
                const float side = h - 4.0f;
                for (const i32 t : r.tiles) {
                    if (x + side > x1) break;
                    ImVec2 a, b;
                    tileUv(tiles, tex, t, a, b);
                    dl->AddRectFilled({x, y + 2.0f}, {x + side, y + 2.0f + side}, c.bgInput.u32(), m.radiusSmall);
                    if (tex && tex->preview && t < tiles.count()) dl->AddImage(ui::texture(tex->preview), {x + 1.0f, y + 3.0f}, {x + side - 1.0f, y + 1.0f + side}, a, b);
                    x += side + 3.0f;
                }
                const auto number = [&](const char* name, const char* tip, float at, float& v, float speed, float hi, const char* fmt) {
                    const float tw = ui::textSize(fonts().regular, m.fontCaption, name).x, ty = ui::textSize(fonts().regular, m.fontCaption, name).y;
                    const float yy = y + h + 4.0f;
                    ui::drawText(dl, fonts().regular, m.fontCaption, {at, IM_ROUND(yy + (h - ty) * 0.5f)}, c.textSecondary.u32(), name);
                    ImGui::SetCursorScreenPos({at + tw + 6.0f, yy});
                    ImGui::SetNextItemWidth(46.0f);
                    inspector::FieldStyle fs;
                    const bool moved = ui::dragFloat((std::string("##") + name).c_str(), &v, speed, 0.0f, hi, fmt);
                    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip);
                    changed |= moved;
                    return at + tw + 6.0f + 46.0f + 12.0f;
                };
                float percent = r.chance * 100.0f, spacing = static_cast<float>(r.spacing), inside = static_cast<float>(r.inside);
                float at = number("Chance", "On how many of the cells", x0 + 2.0f, percent, 1.0f, 100.0f, "%.0f%%");
                at = number("Apart", "Never two within this many cells", at, spacing, 0.1f, 16.0f, "%.0f");
                if (r.kind == Kind::Scatter && at + 90.0f < x1) number("Inside", "At least this many cells from the area's edge", at, inside, 0.1f, 16.0f, "%.0f");
                r.chance = std::round(percent) / 100.0f;
                r.spacing = static_cast<i32>(std::lround(spacing));
                r.inside = static_cast<i32>(std::lround(inside));
            }
            if (changed) {
                m_ruleLines[static_cast<usize>(i)] = scene::areaRuleText(r);
                m_ruleEditing = true;
                m_rule = i;
            }
        }
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy({wide, rowH});
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    if (removed >= 0) {
        std::vector<std::string> fewer = m_ruleLines;
        fewer.erase(fewer.begin() + removed);
        save(std::move(fewer));
    } else if (m_ruleEditing && !ImGui::IsAnyItemActive()) { // a drag or typing is one step
        save(m_ruleLines);
    }
    std::string error;
    const std::optional<scene::AreaRule> rule = m_rule < static_cast<int>(m_ruleLines.size()) ? scene::parseAreaRule(m_ruleLines[static_cast<usize>(m_rule)], error) : std::nullopt;
    if (rule && !rule->tiles.empty()) ui::text("Click tiles to put them in the selected rule, or take them out.", fonts().regular, m.fontCaption, c.textMuted.u32());
}

// The rule a click on a tile changes, while areas are set up.
std::optional<scene::AreaRule> TilePalettePanel::tileRule() const {
    std::string error;
    if (m_view != kAreas || m_asText || m_rule < 0 || m_rule >= static_cast<int>(m_ruleLines.size())) return std::nullopt;
    std::optional<scene::AreaRule> r = scene::parseAreaRule(m_ruleLines[static_cast<usize>(m_rule)], error);
    return r && !r->tiles.empty() ? r : std::nullopt;
}

void TilePalettePanel::toggleRuleTile(EditorContext& ctx, const std::string& set, scene::AreaRule rule, i32 tile) {
    if (const auto it = std::ranges::find(rule.tiles, tile); it == rule.tiles.end()) rule.tiles.push_back(tile);
    else if (rule.tiles.size() > 1) rule.tiles.erase(it); // it needs one
    else return;
    std::vector<assets::TileArea> areas = ctx.areasOf(set);
    m_ruleLines[static_cast<usize>(m_rule)] = scene::areaRuleText(rule);
    areas[static_cast<usize>(ctx.areaBrush(set))].rules = m_ruleLines;
    saveAreas(ctx, set, std::move(areas), "Edit Area Rules");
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

    // What's shown, the layer that's painted, and the tiles' size.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = m.inputHeight;
        static constexpr const char* kViews[] = {"Tiles", "Terrains", "Areas"};
        ui::segmented("##view", kViews, m_view, h, 58.0f, m.fontCaption);
        const float left = ImGui::GetItemRectMax().x + 8.0f, right = p.x + w - 2.0f * h - 10.0f;
        for (int i = 0; i < 3; ++i)
            ui::debugRect(std::string("palette.") + kViews[i], {p.x + 3.0f + 58.0f * static_cast<float>(i), p.y}, {p.x + 3.0f + 58.0f * static_cast<float>(i + 1), p.y + h});
        const scene::TileLayer* layer = tm.active();
        ImGui::SetCursorScreenPos({left, p.y});
        ImGui::SetNextItemWidth(std::clamp(right - left, 40.0f, 180.0f));
        if (ui::beginCombo("##layer", layer ? layer->name.c_str() : "No layer")) {
            for (i32 i = static_cast<i32>(tm.layers.size()) - 1; i >= 0; --i) // the top one first, as in the Inspector
                if (const std::string& name = tm.layers[static_cast<usize>(i)].name; name != scene::kAreasLayer) {
                    ImGui::PushID(i);
                    if (ui::comboItem(name.c_str(), i == tm.activeLayer)) tm.activeLayer = i;
                    ImGui::PopID();
                }
            ui::endCombo();
        }
        ui::debugRect("palette.layer");
        const std::string name = tiles.texture.substr(tiles.texture.find_last_of('/') + 1);
        if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("The layer to paint into. Its tiles are %s.", name.c_str());
        const u32 cell = tex && tiles.columns > 0 ? tex->width / static_cast<u32>(tiles.columns) : 0;
        const std::string info = std::format("{}  \xc2\xb7  {}\xc3\x97{}", name, cell, cell);
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontCaption, info);
        if (const float x = ImGui::GetItemRectMax().x + 10.0f; x + ts.x < right)
            ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontCaption, {x, IM_ROUND(p.y + (h - ts.y) * 0.5f)}, c.textMuted.u32(), info);
        ImGui::SetCursorScreenPos({p.x + w - 2.0f * h - 4.0f, p.y});
        if (ui::iconButton("##smaller", icons::kMinus, h, "Smaller tiles")) m_tileSize = ImMax(20.0f, m_tileSize - 8.0f);
        ImGui::SetCursorScreenPos({p.x + w - h, p.y});
        if (ui::iconButton("##larger", icons::kPlus, h, "Larger tiles")) m_tileSize = ImMin(84.0f, m_tileSize + 8.0f);
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy({w, h});
    }

    if (!tex || tex->failed) {
        ui::text("Tileset texture not found: " + tiles.texture, fonts().regular, m.fontUi, c.statusError.u32());
        return;
    }
    const ImTextureID native = ui::texture(tex->preview);
    ImGui::BeginChild("##tiles", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    if (m_view != kAreas) drawTerrains(ctx, tiles, native);
    if (m_view != kTerrains) drawAreas(ctx, tm.tileset);
    const i32 terrain = ctx.terrainBrush(tiles.texture);
    const bool editing = m_view == kTerrains && !ctx.playing && terrain >= 0;
    if (!editing) m_marking = false;
    bool pressed = false;
    const std::optional<scene::AreaRule> rule = ctx.playing || ctx.areaBrush(tm.tileset) < 0 ? std::nullopt : tileRule();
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
            else if (rule) toggleRuleTile(ctx, tm.tileset, *rule, i);
            else m_dragFrom = i;
        }
        const bool hovered = ImGui::IsItemHovered();
        const i32 belongs = editing ? scene::terrainOf(terrains, i) : -1;
        if (hovered && rule) ImGui::SetTooltip("Tile %d", i);
        else if (hovered && !editing) ImGui::SetTooltip("Tile %d. Drag over several to paint them as a block.", i);
        else if (belongs >= 0 && belongs != terrain && !m_marking && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Tile %d is in %s. Marking it here moves it.", i, terrains[static_cast<usize>(belongs)].name.c_str());
        ImGui::PopID();
        const ImVec2 q{p.x + size, p.y + size};
        dl->AddRectFilled(p, q, c.bgRaised.u32(), m.radiusSmall);
        ImVec2 uv0, uv1;
        tileUv(tiles, tex, i, uv0, uv1);
        // In its own shape, in the middle: marks for terrains need the whole square.
        const float wide = tex ? (uv1.x - uv0.x) * static_cast<float>(tex->width) : 1.0f, high = tex ? (uv1.y - uv0.y) * static_cast<float>(tex->height) : 1.0f;
        const float most = ImMax(ImMax(wide, high), 1e-6f), inX = editing ? 0.0f : (1.0f - wide / most) * (size - 4.0f) * 0.5f, inY = editing ? 0.0f : (1.0f - high / most) * (size - 4.0f) * 0.5f;
        if (native) dl->AddImage(native, {p.x + 2 + inX, p.y + 2 + inY}, {q.x - 2 - inX, q.y - 2 - inY}, uv0, uv1);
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
        const bool chosen = rule ? std::ranges::find(rule->tiles, i) != rule->tiles.end() : terrain >= 0 ? false : ctx.stamping() ? std::ranges::find(ctx.brushStamp.tiles, i) != ctx.brushStamp.tiles.end() : ctx.brushTile == i;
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
