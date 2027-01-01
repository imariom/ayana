// The 2D editing checks (D-153): tile painting, lights, effects, colliders, shadow shapes and water. Each runs on a
// copy of the Sandbox (paint on the built-in demo scene) and quits on its own; with --screenshot it runs to its
// frame count instead, for the picture its comment names.
#include "../EditorApp.h"

#include <ayana/scene/PaintAreas.h>
#include "../EditorContext.h"
#include "../ParticlePresets.h"
#include "../Widgets.h"

#include <ayana/core/Log.h>
#include <ayana/render/RenderWorld.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace ayana::editor {

namespace {
// Values the scripts compare are set or snapped to two decimals.
bool near(float a, float b) { return std::abs(a - b) < 0.01f; }
} // namespace

// --debug-paint (the built-in demo scene; --frames 60): scripted mouse input paints the demo tilemap with the brush,
// the rectangle, the eraser, the bucket fill and the picker.
void EditorApp::debugPaint(u64 frame) {
    static std::vector<ui::DebugRect> palette;
    static usize before = 0;
    scene::EntityId level = scene::kNoEntity;
    for (const scene::EntityId e : m_scene.all())
        if (m_scene.has<scene::Tilemap>(e)) level = e;
    if (frame == 12) check(level != scene::kNoEntity, "paint: the demo scene has a tilemap");
    if (level == scene::kNoEntity) {
        if (frame == 12) endCheck();
        return;
    }
    scene::Tilemap& levelMap = *m_scene.get<scene::Tilemap>(level);
    scene::TileLayer& ground = levelMap.layers[1];
    ImGuiIO& io = ImGui::GetIO();
    const math::mat4 w = m_scene.worldMatrix(level);
    auto at = [&](i32 x, i32 y) { // screen point at the center of a tilemap cell
        const math::vec2 s = m_camera2D.worldToScreen(
            {w.cols[3].x + static_cast<float>(x) + 0.5f, w.cols[3].y + static_cast<float>(y) + 0.5f}, m_ctx.viewportSize,
            m_ctx.framebufferScale);
        io.AddMousePosEvent(m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y);
    };
    auto down = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); };
    auto overTile = [&](i32 tile) { // in the Tile Palette
        const auto r = std::ranges::find(palette, std::format("tile.{}", tile), &ui::DebugRect::name);
        if (r == palette.end()) {
            check(false, std::format("paint: tile {} is in the palette", tile));
            return;
        }
        io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
    };
    auto up = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); };
    switch (frame) {
    case 18: m_camera2D.zoom = 32.0f; m_camera2D.position = {0.0f, 1.0f}; break; // whole level in view
    case 20: m_ctx.selected = level; levelMap.activeLayer = 1; m_ctx.tileTool = kTileBrush; m_ctx.brushTile = 13; break;
    case 22: at(-3, 5); break;
    case 23: at(-3, 5); down(); break; // aims again as it presses: the real mouse may have moved in between
    case 24: case 25: case 26: case 27: case 28: case 29: at(-3 + static_cast<i32>(frame - 23), 5); break;
    case 30: up(); break;
    case 32: m_ctx.tileTool = kTileRect; m_ctx.brushTile = 6; at(5, 3); break;
    case 33: at(5, 3); down(); break;
    case 34: at(6, 4); break;
    case 35: at(7, 5); break;
    case 36: up(); break;
    case 38: m_ctx.tileTool = kTileErase; at(0, 2); break;
    case 39: at(0, 2); down(); break;
    case 40: up(); break;
    case 42: m_ctx.tileTool = kTileFill; m_ctx.brushTile = 7; at(-9, -3); break;
    case 43: at(-9, -3); down(); break;
    case 44: up(); break;
    case 46: m_ctx.tileTool = kTilePick; at(-5, 3); break;
    case 47: at(-5, 3); down(); break;
    case 48: up(); break;
    case 50: {
        std::string row;
        bool painted = true;
        for (i32 x = -3; x <= 3; ++x) {
            row += std::format("{} ", ground.get(x, 5));
            painted = painted && ground.get(x, 5) == 13;
        }
        check(painted, "paint: the brush stroke paints row y=5 with tile 13 (" + row + ")");
        check(ground.get(5, 3) == 6 && ground.get(7, 5) == 6 && ground.get(5, 5) == 6 && ground.get(7, 3) == 6,
              std::format("paint: the rectangle (5..7, 3..5) has tile 6 at its corners ({} {} {} {})", ground.get(5, 3),
                          ground.get(7, 5), ground.get(5, 5), ground.get(7, 3)));
        check(ground.get(0, 2) == -1, std::format("paint: the eraser clears platform (0,2) ({})", ground.get(0, 2)));
        check(ground.get(-9, -3) == 7 && ground.get(10, -2) == 7 && ground.get(0, -1) == 0,
              std::format("paint: the fill turns the dirt to sand and leaves the grass ({}, {}, grass {})",
                          ground.get(-9, -3), ground.get(10, -2), ground.get(0, -1)));
        check(m_ctx.brushTile == 13 && m_ctx.tileTool == kTileBrush,
              std::format("paint: the picker picks tile 13 and goes back to the brush (tile {}, tool {})",
                          m_ctx.brushTile, m_ctx.tileTool));
        m_ctx.tileTool = kTileBrush;
        at(-1, 6);
        break;
    }
    // A block of tiles (D-221): dragged over in the Tile Palette, then stamped with a stroke that places two of them.
    case 52: ui::collectDebugRects(&palette); showPanel("TilePalette"); break;
    case 56: overTile(8); break;
    case 57: overTile(8); down(); break;
    case 59: overTile(17); break;
    case 61: up(); m_camera2D.position = {0.0f, 8.0f}; break; // room above the level
    case 63:
        check(m_ctx.brushStamp == scene::TileStamp{2, 2, {16, 17, 8, 9}} && m_ctx.tileTool == kTileBrush,
              std::format("paint: dragging over the palette picks a block ({} x {})", m_ctx.brushStamp.width, m_ctx.brushStamp.height));
        before = m_commands.undoCount();
        at(-8, 8);
        break;
    case 64: at(-8, 8); down(); break;
    case 66: at(-7, 8); break;
    case 68: at(-6, 8); break;
    case 70: at(-5, 8); break;
    case 72: up(); break;
    case 76: {
        std::string rows;
        bool ok = true;
        for (i32 y = 8; y <= 9; ++y)
            for (i32 x = -9; x <= -3; ++x) {
                const i32 want = x < -8 || x > -5 ? -1 : (y == 8 ? 16 : 8) + (x + 8) % 2;
                rows += std::format("{} ", ground.get(x, y));
                ok = ok && ground.get(x, y) == want;
            }
        check(ok, "paint: a stroke puts whole blocks side by side (" + rows + ")");
        check(m_commands.undoCount() == before + 1, std::format("paint: as one undo step ({})", m_commands.undoCount() - before));
        m_ctx.setBrush({1, 1, {3}});
        m_ctx.tileTool = kTilePick;
        at(-7, 9);
        break;
    }
    case 77: at(-7, 9); down(); break; // and a block picked from the map, from its top right
    case 79: at(-8, 8); break;
    case 81: up(); break;
    case 83:
        check(m_ctx.brushStamp == scene::TileStamp{2, 2, {16, 17, 8, 9}} && m_ctx.tileTool == kTileBrush,
              std::format("paint: the picker takes a block from the map ({} x {})", m_ctx.brushStamp.width, m_ctx.brushStamp.height));
        m_ctx.tileTool = kTileRect;
        at(-8, 5);
        break;
    case 84: at(-8, 5); down(); break;
    case 86: at(-6, 7); break;
    case 88: up(); break;
    case 90:
        check(ground.get(-8, 5) == 16 && ground.get(-7, 6) == 9 && ground.get(-6, 7) == 16,
              std::format("paint: a rectangle repeats the block ({} {} {})", ground.get(-8, 5), ground.get(-7, 6), ground.get(-6, 7)));
        m_commands.undo();
        break;
    case 92:
        check(m_scene.get<scene::Tilemap>(level)->layers[1].get(-6, 7) == -1, "paint: and undo takes it back");
        m_camera2D.position = {0.0f, 1.0f};
        m_ctx.tileTool = kTileFill;
        before = m_commands.undoCount();
        break;
    case 94: at(-9, -3); break; // the sand from before
    case 95: at(-9, -3); down(); break;
    case 96: up(); break;
    case 100:
        check(ground.get(-9, -3) == 16 && ground.get(-8, -3) == 17 && ground.get(-9, -2) == 8 && ground.get(10, -2) == 9 &&
                  ground.get(0, -1) == 0,
              std::format("paint: a fill repeats the block from where it was clicked ({} {} {} {}, grass {})", ground.get(-9, -3),
                          ground.get(-8, -3), ground.get(-9, -2), ground.get(10, -2), ground.get(0, -1)));
        check(m_commands.undoCount() == before + 1, "paint: the fill is one undo step");
        m_commands.undo();
        break;
    // A tileset wider than the palette scrolls sideways to its last tile.
    case 102: {
        scene::Tilemap& map = *m_scene.get<scene::Tilemap>(level);
        check(map.layers[1].get(-9, -3) == 7 && map.layers[1].get(10, -2) == 7, "paint: and undo brings the sand back");
        map.columns = 32;
        map.rows = 1;
        m_ctx.setBrush({1, 1, {3}});
        m_ctx.tileTool = kTileBrush;
        break;
    }
    case 104: overTile(0); break;
    case 106: case 107: case 108: case 109: io.AddMouseWheelEvent(-40.0f, 0.0f); break;
    case 120: overTile(31); break;
    case 121: overTile(31); down(); break;
    case 123: up(); break;
    case 125:
        check(m_ctx.brushTile == 31, std::format("paint: the last of 32 columns can be scrolled to and picked (tile {})", m_ctx.brushTile));
        levelMap.columns = 8;
        levelMap.rows = 4;
        m_ctx.setBrush({1, 1, {3}});
        m_camera2D.position = {0.0f, 8.0f};
        at(-1, 6);
        break;
    case 130: ui::collectDebugRects(nullptr); endCheck(); break;
    default: break;
    }
    palette.clear(); // only this frame's: scrolling moves them
}

// --debug-terrain (D-223; the built-in demo scene in a Sandbox copy; with --screenshot, the Tile Palette editing one):
// the Sandbox's Ground terrain painted with the brush, rectangle and eraser, then a new terrain set up with the mouse.
void EditorApp::debugTerrain(u64 frame) {
    static const std::string kSet = "Textures/tileset.png";
    static std::vector<ui::DebugRect> rects;
    static usize before = 0;
    scene::EntityId level = scene::kNoEntity;
    for (const scene::EntityId e : m_scene.all())
        if (m_scene.has<scene::Tilemap>(e)) level = e;
    if (level == scene::kNoEntity) return;
    ImGuiIO& io = ImGui::GetIO();
    const auto ground = [&]() -> scene::TileLayer& { return m_scene.get<scene::Tilemap>(level)->layers[1]; };
    const auto at = [&](i32 x, i32 y) { // the middle of a tilemap cell
        const math::mat4 w = m_scene.worldMatrix(level);
        const math::vec2 s = m_camera2D.worldToScreen(
            {w.cols[3].x + static_cast<float>(x) + 0.5f, w.cols[3].y + static_cast<float>(y) + 0.5f}, m_ctx.viewportSize, m_ctx.framebufferScale);
        io.AddMousePosEvent(m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y);
    };
    // A place in something drawn: 0, 0 its top left, 1, 1 its bottom right.
    const auto over = [&](std::string_view name, float x = 0.5f, float y = 0.5f) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (r == rects.end()) check(false, std::format("terrain: '{}' is in the palette", name));
        else io.AddMousePosEvent(r->min.x + (r->max.x - r->min.x) * x, r->min.y + (r->max.y - r->min.y) * y);
    };
    const auto down = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); };
    const auto up = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); };
    const auto rows = [&] { // the painted patch, from the top
        std::string s;
        for (i32 y = 10; y >= 8; --y)
            for (i32 x = -8; x <= -5; ++x) s += std::format("{}{}", ground().get(x, y), x == -5 ? (y == 8 ? "" : " / ") : " ");
        return s;
    };
    const auto terrains = [&] { return m_ctx.terrainsOf(kSet); };
    const auto expect = [&](const std::string& want, const char* what) { check(rows() == want, std::format("terrain: {} ({})", what, rows())); };
    const auto steps = [&](const char* what) {
        check(m_commands.undoCount() == before + 1, std::format("terrain: {} is one undo step ({})", what, m_commands.undoCount() - before));
    };
    switch (frame) {
    case 18:
        m_camera2D.zoom = 32.0f;
        m_camera2D.position = {0.0f, 8.0f};
        m_ctx.selected = level;
        m_scene.get<scene::Tilemap>(level)->activeLayer = 1;
        showPanel("TilePalette");
        break;
    case 24: over("terrain.Ground"); break;
    case 25: over("terrain.Ground"); down(); break;
    case 26: up(); break;
    case 29:
        check(m_ctx.terrainBrush(kSet) == 0 && m_ctx.tileTool == kTileBrush, "terrain: a click on one makes it the brush");
        before = m_commands.undoCount();
        at(-8, 8);
        break;
    case 30: at(-8, 8); down(); break;
    case 32: at(-7, 8); break;
    case 34: at(-6, 8); break;
    case 36: at(-5, 8); break;
    case 38: up(); break;
    case 42:
        expect("-1 -1 -1 -1 / -1 -1 -1 -1 / 3 0 0 4", "the brush paints grass, with its corners at the ends");
        steps("a stroke");
        m_ctx.tileTool = kTileRect;
        at(-8, 9);
        break;
    case 43: at(-8, 9); down(); break;
    case 45: at(-5, 10); break;
    case 47: up(); break;
    case 50:
        expect("3 0 0 4 / 1 1 1 1 / 1 1 1 1", "a rectangle on top turns the grass under it to dirt");
        m_ctx.tileTool = kTileErase;
        before = m_commands.undoCount();
        at(-6, 10);
        break;
    case 51: at(-6, 10); down(); break;
    case 53: up(); break;
    case 57:
        expect("3 4 -1 3 / 1 1 0 1 / 1 1 1 1", "the eraser gives the cells around it grass and corners");
        steps("erasing with its neighbors");
        m_commands.undo();
        break;
    case 59: expect("3 0 0 4 / 1 1 1 1 / 1 1 1 1", "undo takes it all back"); break;
    // A new one, set up in the palette.
    case 60: over("palette.Terrains"); break;
    case 61: over("palette.Terrains"); down(); break;
    case 62: up(); break;
    case 66: before = m_commands.undoCount(); over("terrain-add"); break;
    case 67: over("terrain-add"); down(); break;
    case 68: up(); break;
    case 72:
        check(terrains().size() == 2 && terrains()[1].name == "Terrain" && m_ctx.terrainBrush(kSet) == 1, "terrain: Add Terrain adds one and picks it");
        steps("adding it");
        before = m_commands.undoCount();
        over("tile.1");
        break;
    case 73: over("tile.1"); down(); break;
    case 75: over("tile.2"); break; // in one go: the parts between count too
    case 77: up(); break;
    case 81: {
        const std::vector<assets::TileTerrain> t = terrains();
        check(t[1].tiles == std::vector<assets::TerrainTile>{{1, assets::kRight}, {2, assets::kLeft}},
              std::format("terrain: a drag from one tile's middle to the next marks both, and the sides between ({} tiles)", t[1].tiles.size()));
        check(t[0].tiles == std::vector<assets::TerrainTile>{{0, 241}, {3, 193}, {4, 112}}, "terrain: and takes a tile out of the terrain it was in");
        steps("the drag");
        before = m_commands.undoCount();
        over("tile.2", 0.15f);
        break;
    }
    case 82: over("tile.2", 0.15f); down(); break;
    case 83: up(); break;
    case 87:
        check(terrains()[1].tiles == std::vector<assets::TerrainTile>{{1, assets::kRight}, {2, 0}}, "terrain: a click on a marked side clears it");
        m_commands.undo();
        break;
    case 89:
        check(terrains()[1].tiles.size() == 2 && terrains()[1].tiles[1].neighbors == assets::kLeft, "terrain: undo marks it again");
        m_commands.undo();
        break;
    case 91:
        check(terrains()[1].tiles.empty() && terrains()[0].tiles.size() == 4, "terrain: and undoing the drag gives the tile back");
        over("tile.2");
        break;
    case 92: over("tile.2"); down(); break;
    case 93: up(); break;
    case 96: over("terrain-name"); break;
    case 97: over("terrain-name"); down(); break;
    case 98: up(); break;
    case 100: io.AddInputCharactersUTF8("s"); break;
    case 102: io.AddKeyEvent(ImGuiKey_Enter, true); break;
    case 103: io.AddKeyEvent(ImGuiKey_Enter, false); break;
    case 107:
        check(terrains()[1].name.size() == 8 && m_ctx.terrainBrush(kSet) == 1, "terrain: typing renames it ('" + terrains()[1].name + "')");
        m_ctx.tileTool = kTileFill;
        at(-7, 9);
        break;
    case 108: at(-7, 9); down(); break;
    case 109: up(); break;
    case 113:
        expect("2 2 2 2 / 2 2 2 2 / 2 2 2 2", "the fill replaces a whole terrain, grass and dirt");
        before = m_commands.undoCount();
        break;
    case 114: over("terrain-delete"); break; // after a screenshot of it
    case 115: over("terrain-delete"); down(); break;
    case 116: up(); break;
    case 120:
        check(terrains().size() == 1 && ground().get(-7, 9) == 2, "terrain: deleting it leaves its tiles");
        steps("that");
        m_commands.undo();
        break;
    case 122: check(terrains().size() == 2, "terrain: and undo brings it back"); break;
    // An area (D-283): its own edit mode, added in the palette, its rules typed, then painted.
    case 125: over("palette.Areas"); down(); break;
    case 126: up(); break;
    case 128: before = m_commands.undoCount(); over("area-add"); break;
    case 129: over("area-add"); down(); break;
    case 130: up(); break;
    case 134:
        check(m_ctx.areasOf(kSet).size() == 1 && m_ctx.areaBrush(kSet) == 0, "area: Add Area adds one and picks it");
        over("area-text"); // first as text
        break;
    case 135: over("area-text"); down(); break;
    case 136: up(); break;
    case 137: over("area-rules"); down(); break;
    case 138: up(); break;
    case 139: io.AddInputCharactersUTF8("terrain Ground Ground\ntop Decor 16 chance 1 spacing 1"); break;
    case 141: before = m_commands.undoCount(); over("area-name"); break; // leaving the box saves it
    case 142: over("area-name"); down(); break;
    case 143: up(); break;
    case 146: {
        const auto& areas = m_ctx.areasOf(kSet);
        check(areas.size() == 1 && areas[0].rules.size() == 2, std::format("area: its rules are saved, a line each ({})", areas.empty() ? 0 : areas[0].rules.size()));
        steps("editing the rules");
        over("area.Area"); // the brush again, as a user picks it before painting
        break;
    }
    case 147: over("area.Area"); down(); break;
    case 148: up(); break;
    case 150:
        m_ctx.tileTool = kTileRect;
        before = m_commands.undoCount();
        at(2, 12);
        break;
    case 151: at(2, 12); down(); break;
    case 153: at(5, 13); break;
    case 155: up(); break;
    case 159: {
        const scene::Tilemap& map = *m_scene.get<scene::Tilemap>(level);
        const scene::TileLayer* decor = nullptr;
        for (const scene::TileLayer& l : map.layers)
            if (l.name == "Decor") decor = &l;
        i32 flowers = 0;
        for (i32 x = 2; x <= 5; ++x) flowers += decor && decor->get(x, 14) == 16;
        check(ground().get(3, 13) >= 0 && scene::areaAt(map, 3, 13) == 0, "area: a rectangle of it paints its terrain");
        check(flowers >= 1 && flowers <= 2, std::format("area: and puts flowers on top, apart ({})", flowers));
        steps("painting it");
        m_commands.undo();
        break;
    }
    case 161:
        check(ground().get(3, 13) < 0 && scene::areaAt(*m_scene.get<scene::Tilemap>(level), 3, 13) < 0, "area: undo takes it back");
        over("area-text"); // then as rows
        break;
    case 162: over("area-text"); down(); break;
    case 163: up(); break;
    case 165: before = m_commands.undoCount(); over("area-rule-add"); break;
    case 166: over("area-rule-add"); down(); break;
    case 167: up(); break;
    case 172: over("area-kind.Scatter"); break;
    case 173: over("area-kind.Scatter"); down(); break;
    case 174: up(); break;
    case 178: {
        std::string error;
        const auto& rules = m_ctx.areasOf(kSet)[0].rules;
        const auto r = scene::parseAreaRule(rules.back(), error);
        check(rules.size() == 3 && r && r->kind == scene::AreaRule::Kind::Scatter && r->tiles.size() == 1, "area: + adds a rule that works (" + rules.back() + ")");
        steps("adding it");
        before = m_commands.undoCount();
        over("area-rule-add"); // to scroll to the tiles, which are under the rules
        break;
    }
    case 180: io.AddMouseWheelEvent(0.0f, -4.0f); break;
    case 184: over("tile.18"); break;
    case 185: over("tile.18"); down(); break;
    case 186: up(); break;
    case 190: {
        std::string error;
        const auto r = scene::parseAreaRule(m_ctx.areasOf(kSet)[0].rules.back(), error);
        check(r && r->tiles.size() == 2 && r->tiles[1] == 18, "area: a click on a tile puts it in the rule (" + m_ctx.areasOf(kSet)[0].rules.back() + ")");
        steps("that");
        endCheck();
        break;
    }
    default: break;
    }
    rects.clear();
    ui::collectDebugRects(&rects);
}

// --debug-lighting (D-088; the Sandbox; --frames 110, with --screenshot to see the view): a lamp with a Light 2D and
// a particle emitter, at night. The emitter previews outside Play without making undo steps, the Lit toggle switches
// the view's lighting, and undo removes what was added.
void EditorApp::debugLighting(u64 frame) {
    static scene::EntityId lamp = scene::kNoEntity;
    static usize before = 0;
    const auto find = [this](std::string_view name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    const auto particles = [this, &find] {
        const scene::ParticleEmitter2D* e = m_scene.get<scene::ParticleEmitter2D>(find("Lamp"));
        return e ? e->state.particles.size() : usize{0};
    };
    const auto added = [this] { return m_commands.undoCount() - before; };
    if (frame == 10) {
        before = m_commands.undoCount();
        m_commands.beginStep("Add Lamp");
        lamp = m_commands.create(EditorCommands::Create::Empty);
        m_commands.rename(lamp, "Lamp");
        const scene::EntityId player = find("Player");
        const math::vec3 at = player != scene::kNoEntity ? m_scene.transform(player).position : math::vec3{};
        m_scene.transform(lamp).position = {at.x + 2.0f, at.y + 1.0f, 0.0f};
        scene::Light2D light;
        light.radius = 5.0f;
        light.intensity = 1.6f;
        light.shadows = true; // D-141: the crates cast shadows
        m_scene.set(lamp, light);
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e).starts_with("Crate")) m_scene.set<scene::ShadowCaster2D>(e, {});
        scene::ParticleEmitter2D flame;
        flame.rate = 40.0f;
        flame.spawnArea = {0.3f, 0.1f};
        flame.speed = {0.6f, 1.4f};
        flame.startColor = {1.0f, 0.8f, 0.3f, 1.0f};
        flame.endColor = {1.0f, 0.2f, 0.05f, 0.0f};
        flame.startSize = 0.25f;
        flame.blend = render::SpriteBlend::Additive;
        flame.brightness = 2.0f;
        flame.order = 5000;
        m_scene.set(lamp, flame);
        for (const scene::EntityId e : m_scene.all())
            if (auto* cam = m_scene.get<scene::CameraComponent>(e)) {
                cam->ambientColor = {0.42f, 0.42f, 0.62f};
                cam->bloomStrength = 0.8f;
            }
        m_commands.markEdit("Add Lamp");
        m_commands.endStep();
        m_ctx.selectOnly(lamp);
        m_camera2D.position = {at.x + 2.0f, at.y + 1.0f};
    }
    if (frame == 20) check(added() == 1, std::format("lighting: adding the lamp is one undo step ({})", added()));
    if (frame == 60) {
        check(added() == 1, std::format("lighting: 40 frames of preview add no undo step ({} in all)", added()));
        check(particles() > 0, std::format("lighting: the flame previews outside Play ({} particles)", particles()));
        check(m_world.lights2D.size() == 1 && m_world.lit2D(),
              std::format("lighting: the view is lit by one light ({})", m_world.lights2D.size()));
    }
    if (frame == 62) m_ctx.sceneLighting2D = false;
    if (frame == 64) check(!m_world.lit2D(), "lighting: Unlit turns the view's lighting off");
    if (frame == 65) m_ctx.sceneLighting2D = true;
    if (frame == 67) check(m_world.lit2D(), "lighting: Lit turns it back on");
    if (frame == 70) m_commands.undo();
    if (frame == 73)
        check(find("Lamp") == scene::kNoEntity && m_world.lights2D.empty() && !m_world.lit2D(),
              std::format("lighting: undo removes the lamp and its light ({} lights)", m_world.lights2D.size()));
    if (frame == 75) m_commands.redo();
    if (frame == 80) m_ctx.selectOnly(find("Lamp")); // selected for the screenshot
    if (frame == 85) {
        const usize rows = m_world.shadowMap2D.size() / render::kShadowDirections;
        check(m_world.lights2D.size() == 1, std::format("lighting: redo brings the light back ({})", m_world.lights2D.size()));
        check(rows > 0, std::format("lighting: the crates cast shadows ({} shadow rows)", rows));
        log::info("lighting: {} particles after redo", particles());
    }
    // A cone with a beam, and haze (D-356).
    static scene::EntityId haze = scene::kNoEntity;
    if (frame == 86) {
        before = m_commands.undoCount();
        scene::Light2D* light = m_scene.get<scene::Light2D>(find("Lamp"));
        light->angle = 70.0f;
        light->beam = 0.3f;
        m_commands.markEdit("Edit Lamp");
        haze = m_commands.create(EditorCommands::Create::Haze2D);
        m_ctx.selectOnly(find("Lamp"));
    }
    if (frame == 90) {
        check(added() == 2, std::format("lighting: the cone and the haze are an undo step each ({})", added()));
        check(m_world.lights2D.size() == 1 && m_world.lights2D[0].halfAngle < 1.0f && m_world.lights2D[0].beam > 0.0f, "lighting: the lamp is a cone with a beam");
        check(m_world.haze2D.size() == 1, std::format("lighting: Create > Haze 2D makes haze ({})", m_world.haze2D.size()));
    }
    if (frame == 92) m_commands.undo();
    if (frame == 94) check(m_world.haze2D.empty(), "lighting: undo removes the haze");
    if (frame == 96) m_commands.redo();
    if (frame == 98) check(m_world.haze2D.size() == 1, "lighting: redo brings it back");
    if (frame == 99) { // the weather, in 2D (D-447)
        before = m_commands.undoCount();
        m_commands.create(EditorCommands::Create::Weather);
    }
    if (frame == 100) {
        m_scene.get<scene::Weather>(m_ctx.selected)->kind = scene::WeatherKind::Rain;
        m_commands.markEdit("Edit Weather");
    }
    if (frame == 102) {
        check(added() == 2, std::format("lighting: Weather and Time and its rain are an undo step each ({})", added()));
        check(m_world.weather2D.rain > 0.5f && !m_world.weather2D.heights.empty(), "lighting: it rains in the 2D scene, and what's solid keeps dry what's below it");
        m_commands.undo();
        m_commands.undo();
    }
    if (frame == 104) check(!m_world.weather2D.falls(), "lighting: undo clears it up");
    if (frame == 105) m_ctx.selectOnly(find("Lamp"));
    if (frame == 108) endCheck();
}

// --debug-effects (D-139; the Sandbox; --frames 140, with --screenshot to see the card and the chip): Create >
// Effects makes a Fire, one undo step; Start From turns it into an Explosion, one more; Pause holds the preview and
// makes no undo step; Restart replays the burst; undo and redo restore it.
void EditorApp::debugEffects(u64 frame) {
    static scene::EntityId fx = scene::kNoEntity;
    static usize before = 0;
    static usize held = 0;
    const auto emitter = [this] { return m_scene.exists(fx) ? m_scene.get<scene::ParticleEmitter2D>(fx) : nullptr; };
    const auto count = [&] { return emitter() ? emitter()->state.particles.size() : usize{0}; };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : ""; };
    if (frame == 10) {
        before = m_commands.undoCount();
        fx = m_commands.createEffect(ParticlePreset::Fire);
        const scene::EntityId player = [this] {
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Player") return e;
            return scene::kNoEntity;
        }();
        const math::vec3 at = player != scene::kNoEntity ? m_scene.transform(player).position : math::vec3{};
        m_scene.transform(fx).position = {at.x + 2.0f, at.y + 0.5f, 0.0f};
        m_camera2D.position = {at.x + 2.0f, at.y + 1.0f};
        showPanel("Inspector");
    }
    if (frame == 40) {
        check(m_scene.name(fx) == "Fire" && m_commands.undoCount() - before == 1 && lastStep() == "Create Fire",
              std::format("effects: Create > Fire is one undo step '{}' ({} steps)", lastStep(),
                          m_commands.undoCount() - before));
        check(count() > 0, std::format("effects: the fire previews ({} particles)", count()));
    }
    if (frame == 42) m_commands.applyEffectPreset(fx, ParticlePreset::Explosion);
    if (frame == 44)
        check(lastStep() == "Start From Explosion" && emitter() && !emitter()->loop && emitter()->burst == 60,
              std::format("effects: Start From makes an Explosion: one burst of 60, no loop ('{}')", lastStep()));
    if (frame == 46) {
        m_ctx.particlesPaused = true;
        held = count();
    }
    if (frame == 70) {
        check(count() == held, std::format("effects: Pause holds the preview ({} particles, held {})", count(), held));
        check(m_commands.undoCount() - before == 2,
              std::format("effects: pausing makes no undo step ({} in all)", m_commands.undoCount() - before));
    }
    if (frame == 72) m_ctx.particlesPaused = false;
    if (frame == 110) log::info("effects: playing again -> {} particles (fading)", count());
    if (frame == 112) m_scene.restartParticles(fx);
    if (frame == 113) check(count() > 0, std::format("effects: Restart replays the burst ({} particles)", count()));
    if (frame == 114) m_commands.undo();
    if (frame == 116) check(emitter() && emitter()->loop, "effects: undo gives the looping Fire back");
    if (frame == 118) m_commands.undo();
    if (frame == 120) check(!m_scene.exists(fx) || !emitter(), "effects: undo again removes it");
    if (frame == 122) m_commands.redo();
    if (frame == 124) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Fire") fx = e;
        m_ctx.selectOnly(fx); // for the screenshot: the card, the chip and the gizmo
        check(emitter() != nullptr, "effects: redo brings the Fire back");
    }
    if (frame == 125) endCheck();
}

// --debug-colliders [game] (D-135; the Sandbox; --frames 120, with --screenshot to see the handles, or with `game`
// the Game view's outlines): a 2 x 1 box collider, then the Edit Collider tool drags its right edge out by one unit
// with the mouse. The left edge stays put, the drag is one undo step named "Edit Collider", undo puts the box back,
// and redo applies the drag again.
void EditorApp::debugColliders(u64 frame) {
    static scene::EntityId crate = scene::kNoEntity;
    static usize before = 0;
    static math::vec2 from{}, to{};
    static math::vec2 dragged{}; // size.x and offset.x after the drag
    const auto box = [this]() -> const scene::Collider2D* { return m_scene.get<scene::Collider2D>(crate); };
    const auto screen = [this](math::vec2 w) {
        const math::vec2 s = m_camera2D.worldToScreen(w, m_ctx.viewportSize, m_ctx.framebufferScale);
        return math::vec2{m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y};
    };
    const auto shape = [&box] {
        const scene::Collider2D* b = box();
        return b ? std::format("size {:.2f} x {:.2f}, offset {:.2f} {:.2f}", b->size.x, b->size.y, b->offset.x, b->offset.y)
                 : std::string("no collider");
    };
    ImGuiIO& io = ImGui::GetIO();
    if (frame == 10) {
        m_commands.beginStep("Add Crate");
        crate = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{40.0f, 40.0f, 0.0f});
        m_commands.rename(crate, "Crate");
        scene::Collider2D c;
        c.size = {2.0f, 1.0f};
        m_scene.set(crate, c);
        m_commands.markEdit("Add Crate");
        m_commands.endStep();
        m_ctx.selectOnly(crate);
        m_ctx.tileTool = kEditCollider;
        m_ctx.showGameColliders = true; // for `--debug-colliders game` (scripted runs don't save preferences)
        m_camera2D.position = {40.0f, 40.0f};
    }
    if (frame == 20) {
        before = m_commands.undoCount();
        from = screen({41.0f, 40.0f}); // the right edge's handle
        to = screen({42.0f, 40.3f});
    }
    if (frame >= 21 && frame <= 40) {
        const float t = std::clamp((static_cast<float>(frame) - 24.0f) / 12.0f, 0.0f, 1.0f);
        io.AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
        if (frame == 23) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 39) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 45) {
        const scene::Collider2D* b = box();
        const std::string last = m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : "";
        // The right edge moves out and the left edge stays at -1: offset = (size - 2) / 2.
        const bool grew = b && b->size.x > 2.5f && near(b->size.y, 1.0f) && near(b->offset.x, (b->size.x - 2.0f) * 0.5f) &&
                          near(b->offset.y, 0.0f);
        check(grew, "colliders: the drag moves the right edge and keeps the left (" + shape() + ")");
        check(m_commands.undoCount() - before == 1 && last == "Edit Collider",
              std::format("colliders: the drag is one undo step \"Edit Collider\" (\"{}\")", last));
        if (b) dragged = {b->size.x, b->offset.x};
    }
    if (frame == 50) m_commands.undo();
    if (frame == 53) {
        const scene::Collider2D* b = box();
        check(b && near(b->size.x, 2.0f) && near(b->size.y, 1.0f) && near(b->offset.x, 0.0f),
              "colliders: undo puts the 2 x 1 box back (" + shape() + ")");
    }
    if (frame == 55) m_commands.redo();
    if (frame == 58) {
        const scene::Collider2D* b = box();
        check(b && near(b->size.x, dragged.x) && near(b->offset.x, dragged.y),
              "colliders: redo applies the same drag (" + shape() + ")");
    }
    if (frame == 60) io.AddMousePosEvent(screen({42.0f, 40.0f}).x, screen({42.0f, 40.0f}).y); // hover it for the screenshot
    if (frame == 62 && m_options.debugCollidersGame) { // the Game view's outlines instead
        m_focusPanels = {"Game"};
        m_focusFrames = 2;
    }
    if (m_options.debugCollidersGame) {
        if (frame == 63) endCheck();
        return;
    }
    // A polygon (D-212): a point dragged, one added with a double-click, one deleted; three steps, undone.
    const auto pointCount = [&box] { return box() ? box()->points.size() : usize{0}; };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : std::string(); };
    if (frame == 64) {
        scene::Collider2D c;
        c.shape = scene::ColliderShape2D::Polygon;
        c.points = {{-2.0f, -1.0f}, {2.0f, -1.0f}, {2.0f, 1.0f}, {-2.0f, 1.0f}};
        m_scene.set(crate, c);
        m_commands.markEdit("Make Polygon");
        m_ctx.snapEnabled = false;
    }
    if (frame == 68) {
        before = m_commands.undoCount();
        from = screen({42.0f, 41.0f}); // the top right corner, in past the middle: an L becomes a dart
        to = screen({39.5f, 39.5f});
    }
    if (frame >= 69 && frame <= 86) {
        const float t = std::clamp((static_cast<float>(frame) - 72.0f) / 11.0f, 0.0f, 1.0f);
        io.AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
        if (frame == 71) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 85) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 90) {
        const bool moved = pointCount() == 4 && near(box()->points[2].x, -0.5f) && near(box()->points[2].y, -0.5f);
        check(moved && lastStep() == "Edit Collider", std::format("colliders: a polygon's corner follows the mouse (\"{}\")", lastStep()));
    }
    if (frame >= 92 && frame <= 97) { // a double-click on the bottom edge
        const math::vec2 at = screen({41.0f, 39.0f});
        io.AddMousePosEvent(at.x, at.y);
        if (frame == 94 || frame == 96) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 95 || frame == 97) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 102)
        check(pointCount() == 5 && lastStep() == "Add Collider Point",
              std::format("colliders: a double-click on an edge adds a corner ({}, \"{}\")", pointCount(), lastStep()));
    if (frame == 104) deleteCommand();
    if (frame == 110)
        check(pointCount() == 4 && m_scene.exists(crate) && lastStep() == "Delete Collider Point",
              std::format("colliders: Delete removes the corner and keeps the object ({}, \"{}\")", pointCount(), lastStep()));
    if (frame == 112 || frame == 114 || frame == 116) m_commands.undo();
    if (frame == 119)
        check(pointCount() == 4 && near(box()->points[2].x, 2.0f) && m_commands.undoCount() == before,
              "colliders: three undos give the rectangle back");
    if (frame == 121) m_commands.redo(); // for the screenshot
    if (frame == 125) endCheck();
}

// --debug-shadows (D-142; the Sandbox; --frames 110, with --screenshot to see the outline and the shadow): a lamp
// with Shadows and a triangle Shadow Caster 2D beside it. The Edit Shape tool drags the top point up with the mouse
// (one step "Edit Shadow Shape"), a double-click on the bottom edge adds a point ("Add Shadow Point"), the Delete key
// removes it again ("Delete Shadow Point") and leaves the object, and three undos give back the triangle.
void EditorApp::debugShadows(u64 frame) {
    static scene::EntityId wall = scene::kNoEntity;
    static usize before = 0;
    static math::vec2 o{}; // the wall's place: beside the player, over the ground
    static math::vec2 from{}, to{};
    const auto caster = [this]() -> const scene::ShadowCaster2D* { return m_scene.get<scene::ShadowCaster2D>(wall); };
    const auto screen = [this](math::vec2 w) {
        const math::vec2 s = m_camera2D.worldToScreen(w, m_ctx.viewportSize, m_ctx.framebufferScale);
        return math::vec2{m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y};
    };
    const auto points = [&] {
        std::string out;
        if (const scene::ShadowCaster2D* c = caster())
            for (const math::vec2 p : c->points) out += std::format("({:.2f}, {:.2f}) ", p.x, p.y);
        return out;
    };
    const auto pointCount = [&] { return caster() ? caster()->points.size() : usize{0}; };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : ""; };
    ImGuiIO& io = ImGui::GetIO();
    if (frame == 10) {
        m_commands.beginStep("Add Shadow Test");
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") o = {m_scene.transform(e).position.x + 3.0f, m_scene.transform(e).position.y + 0.5f};
        const scene::EntityId lamp =
            m_commands.create(EditorCommands::Create::Light2D, scene::kNoEntity, math::vec3{o.x - 3.0f, o.y + 1.0f, 0.0f});
        m_scene.get<scene::Light2D>(lamp)->shadows = true;
        m_scene.get<scene::Light2D>(lamp)->radius = 7.0f;
        wall = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{o.x, o.y, 0.0f});
        m_commands.rename(wall, "Wall");
        scene::ShadowCaster2D c;
        c.useCollider = false;
        c.shape = scene::ShadowShape2D::Polygon;
        c.points = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {0.0f, 1.0f}};
        m_scene.set(wall, c);
        for (const scene::EntityId e : m_scene.all())
            if (auto* cam = m_scene.get<scene::CameraComponent>(e)) cam->ambientColor = {0.25f, 0.25f, 0.4f};
        m_commands.markEdit("Add Shadow Test");
        m_commands.endStep();
        m_ctx.selectOnly(wall);
        m_ctx.tileTool = kEditCollider;
        m_ctx.snapEnabled = false;
        m_camera2D.position = {o.x - 1.0f, o.y};
    }
    if (frame == 20) {
        before = m_commands.undoCount();
        from = screen({o.x, o.y + 1.0f}); // the top point
        to = screen({o.x + 0.5f, o.y + 2.0f});
    }
    if (frame >= 21 && frame <= 40) {
        const float t = std::clamp((static_cast<float>(frame) - 24.0f) / 12.0f, 0.0f, 1.0f);
        io.AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
        if (frame == 23) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 39) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 45) {
        const bool moved = pointCount() == 3 && caster()->points[2].y > 1.5f;
        check(moved, "shadows: the drag moves the top point up (" + points() + ")");
        check(m_commands.undoCount() - before == 1 && lastStep() == "Edit Shadow Shape",
              std::format("shadows: the drag is one undo step \"Edit Shadow Shape\" (\"{}\")", lastStep()));
    }
    if (frame >= 48 && frame <= 53) { // a double-click on the bottom edge's middle
        const math::vec2 at = screen({o.x, o.y - 1.0f});
        io.AddMousePosEvent(at.x, at.y);
        if (frame == 50 || frame == 52) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 51 || frame == 53) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 58)
        check(pointCount() == 4 && lastStep() == "Add Shadow Point",
              std::format("shadows: a double-click on an edge adds a point ({} points, \"{}\")", pointCount(), lastStep()));
    if (frame == 60) deleteCommand(); // Edit > Delete (the Del key), as the menu runs it
    if (frame == 66)
        check(pointCount() == 3 && m_scene.exists(wall) && lastStep() == "Delete Shadow Point",
              std::format("shadows: Delete removes the point and keeps the object ({} points, \"{}\")", pointCount(),
                          lastStep()));
    if (frame == 70) m_commands.undo();
    if (frame == 72) m_commands.undo();
    if (frame == 74) m_commands.undo();
    if (frame == 77)
        check(points() == "(-1.00, -1.00) (1.00, -1.00) (0.00, 1.00) ",
              "shadows: three undos give the triangle back (" + points() + ")");
    if (frame == 80) {
        m_commands.redo(); // the dragged triangle again, for the screenshot
        m_ctx.showShadowCasters = true;
        const usize rows = m_world.shadowMap2D.size() / render::kShadowDirections;
        check(rows > 0, std::format("shadows: the lamp casts shadows ({} shadow rows)", rows));
    }
    if (frame == 82) io.AddMousePosEvent(screen({o.x + 0.5f, o.y + 2.0f}).x, screen({o.x + 0.5f, o.y + 2.0f}).y);
    if (frame == 83) endCheck();
}

// --debug-water (D-143; the Sandbox; --frames 100, with --screenshot to see it): a pond along the ground beside the
// player, as one undo step. The render world carries it, its band is cut short by Fade, the selection shows its
// gizmo, and undo and redo take it away and back.
void EditorApp::debugWater(u64 frame) {
    static scene::EntityId pond = scene::kNoEntity;
    static usize before = 0;
    const auto findPond = [this] { // by name: undo and redo bring it back under a new id
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Pond") return e;
        return scene::kNoEntity;
    };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : ""; };
    if (frame == 10) {
        math::vec3 at{};
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") at = m_scene.transform(e).position;
        before = m_commands.undoCount();
        m_commands.beginStep("Add Pond");
        pond = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{at.x + 1.0f, at.y - 2.0f, 0.0f});
        m_commands.rename(pond, "Pond");
        scene::Water2D water;
        water.size = {9.0f, 3.0f}; // the waterline is the ground's top, half a unit under the player's middle
        water.tint = {0.45f, 0.7f, 1.0f, 1.0f};
        water.strength = 0.75f;
        water.fade = 0.3f;
        water.order = 1000;
        m_scene.set(pond, water);
        m_commands.markEdit("Add Pond");
        m_commands.endStep();
        m_ctx.selectOnly(pond);
        m_camera2D.position = {at.x + 1.0f, at.y - 0.5f};
    }
    if (frame == 30) {
        const auto& w = m_world.water2D;
        check(m_commands.undoCount() - before == 1 && lastStep() == "Add Pond",
              std::format("water: adding the pond is one undo step (\"{}\")", lastStep()));
        check(w.size() == 1, std::format("water: the render world has one surface ({})", w.size()));
        if (!w.empty())
            check(near(w[0].band, 3.0f) && near(w[0].rect.w, 0.0f),
                  std::format("water: band 3.00 at waterline 0.00 ({:.2f} at {:.2f})", w[0].band, w[0].rect.w));
    }
    if (frame == 40) m_commands.undo();
    if (frame == 43)
        check(findPond() == scene::kNoEntity && m_world.water2D.empty(),
              std::format("water: undo takes the pond away ({} surfaces)", m_world.water2D.size()));
    if (frame == 46) m_commands.redo();
    if (frame == 50) {
        pond = findPond();
        m_ctx.selectOnly(pond);
        check(pond != scene::kNoEntity && m_world.water2D.size() == 1,
              std::format("water: redo brings it back ({} surfaces)", m_world.water2D.size()));
    }
    if (frame == 51) endCheck();
}

} // namespace ayana::editor
