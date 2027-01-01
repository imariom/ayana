// The scene editing checks (D-153): picking, gizmos, clipboard, multi-selection and history (edit), prefabs, saving
// and reopening a scene (scene-io), and file changes that undo (file-undo). Each runs on a copy of the Sandbox (edit
// on the built-in demo scene) and quits on its own.
#include "../EditorApp.h"
#include "../EditorContext.h"
#include "../Widgets.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/scene/Sprites.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

namespace {
bool near(float a, float b, float tolerance = 0.01f) { return std::abs(a - b) < tolerance; }
} // namespace

// --debug-edit (the built-in demo scene; --frames 80, with --screenshot to see the History panel): scripted mouse
// and keyboard input picks and drags in 2D and 3D, rotates with the gizmo, duplicates, deletes, pastes, walks the
// history, edits a multi-selection, and resizes a sprite with the Rect tool.
void EditorApp::debugEdit(u64 frame) {
    ImGuiIO& io = ImGui::GetIO();
    auto find = [&](const char* name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    auto worldPos = [&](scene::EntityId id) { return m_scene.worldMatrix(id).cols[3].xyz(); };
    auto at2D = [&](math::vec2 w) {
        const math::vec2 s = m_camera2D.worldToScreen(w, m_ctx.viewportSize, m_ctx.framebufferScale);
        io.AddMousePosEvent(m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y);
    };
    auto at3D = [&](math::vec3 w) {
        const float aspect = m_ctx.viewportSize.x / m_ctx.viewportSize.y;
        const math::vec4 c = m_camera.projection(aspect) * m_camera.view() * math::vec4(w, 1.0f);
        io.AddMousePosEvent(m_ctx.viewportPos.x + (c.x / c.w * 0.5f + 0.5f) * m_ctx.viewportSize.x,
                            m_ctx.viewportPos.y + (0.5f - c.y / c.w * 0.5f) * m_ctx.viewportSize.y);
    };
    auto down = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); };
    auto up = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); };
    auto key = [&](ImGuiKey k, bool d) { io.AddKeyEvent(k, d); };
    auto name = [&] { return m_scene.exists(m_ctx.selected) ? m_scene.name(m_ctx.selected) : std::string("(none)"); };
    auto history = [this](usize from) {
        std::string steps;
        for (usize i = from; i < m_commands.undoCount(); ++i) steps += (i > from ? " | " : "") + m_commands.undoName(i);
        return steps;
    };
    auto selection = [this] {
        std::string out;
        for (const scene::EntityId e : m_ctx.selectedEntities()) out += (out.empty() ? "" : ", ") + m_scene.name(e);
        return out;
    };
    static math::vec3 start;
    static math::vec2 gizmo;
    static usize entities = 0; // the demo scene's object count
    const scene::EntityId player = find("Player");
    switch (frame) {
    case 18:
        entities = m_scene.size();
        m_ctx.dimension = 1;
        m_camera2D.zoom = 32.0f;
        m_camera2D.position = {0.0f, 1.0f};
        break;
    case 20: start = worldPos(player); at2D({start.x, start.y}); break;
    case 21: down(); break;
    case 22: up(); break;
    case 23: check(name() == "Player", "edit: a 2D click selects the Player ('" + name() + "')"); break;
    case 25: down(); break;
    case 26: case 27: case 28: case 29: at2D({start.x + 0.5f * static_cast<float>(frame - 25), start.y}); break;
    case 30: up(); break;
    case 31:
        check(near(worldPos(player).x, start.x + 2.0f) && m_commands.undoCount() == 1,
              std::format("edit: dragging moves the Player 2 units as one undo step (x {:.2f} -> {:.2f}, {} steps)", start.x,
                          worldPos(player).x, m_commands.undoCount()));
        break;
    case 32: m_commands.undo(); break;
    case 33:
        check(near(worldPos(player).x, start.x), std::format("edit: undo moves it back (x {:.2f})", worldPos(player).x));
        m_commands.redo();
        break;
    case 34:
        check(near(worldPos(player).x, start.x + 2.0f), std::format("edit: redo moves it again (x {:.2f})", worldPos(player).x));
        key(ImGuiKey_E, true);
        break;
    case 35: key(ImGuiKey_E, false); break;
    case 36: { // grab the rotate ring at its right side (64 points from the center)
        const math::vec3 p = worldPos(player);
        const math::vec2 s = m_camera2D.worldToScreen({p.x, p.y}, m_ctx.viewportSize, m_ctx.framebufferScale);
        // The 2D camera moves the picture half a pixel when the view has an odd number of them (Camera2D::projection).
        const auto shift = [&](float points) {
            return std::lround(points * m_ctx.framebufferScale) % 2 ? 0.5f / m_ctx.framebufferScale : 0.0f;
        };
        gizmo = {m_ctx.viewportPos.x + s.x - shift(m_ctx.viewportSize.x), m_ctx.viewportPos.y + s.y + shift(m_ctx.viewportSize.y)};
        io.AddMousePosEvent(gizmo.x + 64.0f, gizmo.y);
        break;
    }
    case 37: down(); break;
    case 38: io.AddMousePosEvent(gizmo.x + 45.0f, gizmo.y - 45.0f); break;
    case 39: io.AddMousePosEvent(gizmo.x, gizmo.y - 64.0f); break;
    case 40: up(); break;
    case 41: {
        const float z = math::degrees(math::toEuler(m_scene.transform(player).rotation).z);
        // Dear ImGui takes the mouse at whole points and the ring's center can lie between two, so the turn the mouse
        // really made is a little off 90 degrees.
        const auto around = [&](float x, float y) { return std::atan2(gizmo.y - std::floor(y), std::floor(x) - gizmo.x); };
        const float turned = math::degrees(around(gizmo.x, gizmo.y - 64.0f) - around(gizmo.x + 64.0f, gizmo.y));
        check(m_ctx.activeTool == 2 && near(turned, 90.0f, 2.0f) && near(z, turned, 0.1f),
              std::format("edit: E picks the rotate tool and a quarter turn of its ring rotates 90 degrees (tool {}, {:.1f} of {:.1f})",
                          m_ctx.activeTool, z, turned));
        m_ctx.activeTool = 1;
        break;
    }
    case 43: {
        m_commands.duplicateSelected();
        check(name() == "Player (1)" && m_scene.size() == entities + 1,
              std::format("edit: Duplicate makes 'Player (1)' and selects it ('{}', {} objects)", name(), m_scene.size()));
        m_commands.deleteSelected();
        check(m_scene.size() == entities && name() == "(none)",
              std::format("edit: Delete removes it and clears the selection ({} objects, '{}')", m_scene.size(), name()));
        m_ctx.selected = player;
        m_commands.copySelected();
        m_commands.paste(scene::kNoEntity);
        check(name() == "Player (1)" && m_scene.size() == entities + 1,
              std::format("edit: copy and paste make 'Player (1)' at the root ('{}', {} objects)", name(), m_scene.size()));
        break;
    }
    case 45: m_ctx.dimension = 0; m_scene.applyMainCamera(m_camera); break;
    case 47: at3D(worldPos(find("Cube"))); break;
    case 48: down(); break;
    case 49: up(); break;
    case 50: check(name() == "Cube", "edit: a 3D click selects the Cube ('" + name() + "')"); break;
    case 52: { // drag the X arrow halfway along
        const math::vec3 o = worldPos(find("Cube"));
        start = o;
        const float len = math::length(o - m_camera.position) * 0.24f;
        at3D(o + math::vec3{len * 0.6f, 0.0f, 0.0f});
        break;
    }
    case 53: down(); break;
    case 54: case 55: case 56: {
        const float len = math::length(start - m_camera.position) * 0.24f;
        at3D(start + math::vec3{len * (0.6f + 0.3f * static_cast<float>(frame - 53)), 0.0f, 0.0f});
        break;
    }
    case 57: up(); break;
    case 58: {
        const math::vec3 p = worldPos(find("Cube"));
        check(p.x > start.x + 0.5f && near(p.y, start.y) && near(p.z, start.z),
              std::format("edit: the X arrow moves the Cube along X only ({:.2f}, {:.2f}, {:.2f}) -> ({:.2f}, {:.2f}, {:.2f})",
                          start.x, start.y, start.z, p.x, p.y, p.z));
        break;
    }
    case 60: io.AddMousePosEvent(m_ctx.viewportPos.x + 20.0f, m_ctx.viewportPos.y + m_ctx.viewportSize.y * 0.9f); break; // below the tool strip
    case 61: down(); break;
    case 62: up(); break;
    case 63: check(name() == "(none)", "edit: a click on empty space clears the selection ('" + name() + "')"); break;
    case 65: {
        const std::string steps = history(0);
        check(steps == "Change Transform on Player | Change Transform on Player | Duplicate Player | Delete Player (1) | "
                       "Paste Player | Change Transform on Cube",
              "edit: the history names each step (" + steps + ")");
        const usize total = m_commands.undoCount();
        const usize now = m_scene.size();
        const float cubeX = worldPos(find("Cube")).x;
        m_commands.jumpTo(0);
        check(m_scene.size() == entities && near(worldPos(find("Cube")).x, 0.0f),
              std::format("edit: jumping to the start gives the scene back ({} objects, cube x {:.2f})", m_scene.size(),
                          worldPos(find("Cube")).x));
        m_commands.jumpTo(total);
        check(m_scene.size() == now && near(worldPos(find("Cube")).x, cubeX),
              std::format("edit: jumping back to the end redoes it all ({} objects, cube x {:.2f})", m_scene.size(),
                          worldPos(find("Cube")).x));
        m_commands.jumpTo(total - 2); // leave two steps undone for the History panel screenshot
        ImGui::SetWindowFocus("###History");
        break;
    }
    // Multi-selection (D-036): Tree + Rock.
    case 67: {
        m_ctx.selectOnly(find("Tree"));
        m_ctx.toggleSelected(find("Rock"));
        const usize n = m_scene.size();
        m_commands.duplicateSelected();
        check(m_scene.size() == n + 2 && selection() == "Tree (2), Rock (1)",
              std::format("multi: Duplicate copies both and selects the copies ([{}], {} -> {} objects)", selection(), n,
                          m_scene.size()));
        m_commands.deleteSelected();
        check(m_scene.size() == n, std::format("multi: Delete removes both copies ({} objects)", m_scene.size()));
        m_ctx.selectOnly(find("Tree"));
        m_ctx.toggleSelected(find("Rock"));
        m_commands.deleteSelected();
        check(m_scene.size() == n - 2 && find("Tree") == scene::kNoEntity,
              std::format("multi: Delete removes Tree and Rock ({} objects)", m_scene.size()));
        m_commands.undo();
        check(m_scene.size() == n && selection() == "Tree, Rock" && name() == "Rock",
              std::format("multi: undo brings both back, selected, Rock primary ([{}], primary {})", selection(), name()));
        m_commands.copySelected();
        m_commands.paste(scene::kNoEntity);
        check(m_scene.size() == n + 2 && selection() == "Tree (2), Rock (1)",
              std::format("multi: copy and paste make both and select them ([{}], {} objects)", selection(), m_scene.size()));
        const std::string steps = history(m_commands.undoCount() - 4);
        check(steps == "Duplicate Player | Delete Player (1) | Duplicate 2 objects | Delete 2 objects",
              "multi: each is one step named for its count (" + steps + ")");
        break;
    }
    // Rect tool (T) on the Player sprite in 2D: drag the right edge 1 unit; the left edge stays.
    case 70:
        m_ctx.dimension = 1;
        m_camera2D.zoom = 32.0f;
        m_camera2D.position = {0.0f, 1.0f};
        m_ctx.selectOnly(player);
        m_scene.transform(player).rotation = {};
        key(ImGuiKey_T, true);
        break;
    case 71: key(ImGuiKey_T, false); break;
    case 72: {
        const scene::SpriteRenderer* sr = m_scene.get<scene::SpriteRenderer>(player);
        const render::CachedTexture* tex = sr ? m_textures.get(sr->texture) : nullptr;
        const float unitHalf = tex ? static_cast<float>(tex->width) / static_cast<float>(std::max(1, sr->columns)) / sr->pixelsPerUnit * 0.5f : 0.5f;
        start = {worldPos(player).x, m_scene.transform(player).scale.x, unitHalf};
        const math::vec3 p = worldPos(player);
        at2D({p.x + unitHalf * start.y, p.y});
        break;
    }
    case 73: down(); break;
    case 74: case 75: case 76: {
        at2D({start.x + start.z * start.y + 0.25f * static_cast<float>(frame - 72), worldPos(player).y});
        break;
    }
    case 77: up(); break;
    case 78: {
        const float x = worldPos(player).x, sx = m_scene.transform(player).scale.x;
        const float leftBefore = start.x - start.z * start.y, leftAfter = x - start.z * sx;
        check(m_ctx.activeTool == 4 && near(sx, start.y + 1.0f) && near(leftAfter, leftBefore),
              std::format("rect: T picks the Rect tool and its right edge grows the sprite 1 unit, the left edge staying "
                          "(tool {}, scale x {:.2f} -> {:.2f}, left {:.2f} -> {:.2f})",
                          m_ctx.activeTool, start.y, sx, leftBefore, leftAfter));
        break;
    }
    case 79: endCheck(); break;
    default: break;
    }
}

// --debug-prefab (the Sandbox): applying a changed coin to Coin.prefab keeps another coin's override, revert takes
// it, a new prefab from the Player, an instance of it, and undo.
void EditorApp::debugPrefab(u64 frame) {
    auto find = [this](const char* name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    auto fps = [&](const char* name) {
        const scene::SpriteRenderer* sr = m_scene.get<scene::SpriteRenderer>(find(name));
        return sr ? sr->fps : -1.0f;
    };
    static usize entities = 0;
    switch (frame) {
    case 5:
        check(find("Coin (2)") != scene::kNoEntity && find("Coin (4)") != scene::kNoEntity, "prefab: the Sandbox has its coins");
        if (find("Coin (2)") == scene::kNoEntity || find("Coin (4)") == scene::kNoEntity) {
            endCheck();
            break;
        }
        m_scene.get<scene::SpriteRenderer>(find("Coin (2)"))->fps = 20.0f;
        m_scene.get<scene::SpriteRenderer>(find("Coin (4)"))->fps = 2.0f; // an override that must survive
        m_commands.markEdit();
        break;
    case 7: {
        const std::string error = m_commands.applyPrefab(find("Coin (2)"));
        check(error.empty() && fps("Coin (3)") == 20.0f && fps("Coin (4)") == 2.0f,
              std::format("prefab: Apply gives the other coins fps 20 and keeps Coin (4)'s override ('{}', {:.0f}, {:.0f})",
                          error, fps("Coin (3)"), fps("Coin (4)")));
        break;
    }
    case 9:
        m_commands.revertPrefab(find("Coin (4)"));
        check(fps("Coin (4)") == 20.0f, std::format("prefab: Revert takes the prefab's fps ({:.0f})", fps("Coin (4)")));
        break;
    case 11: {
        const std::string error = m_commands.createPrefab(find("Player"));
        const scene::PrefabLink* link = m_scene.get<scene::PrefabLink>(find("Player"));
        check(error.empty() && link && link->prefab == "Prefabs/Player.prefab",
              std::format("prefab: Create Prefab links the Player to Prefabs/Player.prefab ('{}', {})", error,
                          link ? link->prefab : std::string("not linked")));
        break;
    }
    case 13: {
        entities = m_scene.size();
        const scene::EntityId copy = m_commands.instantiatePrefab("Prefabs/Player.prefab", scene::kNoEntity, math::vec3{1, 2, 0});
        const std::string root = m_scene.exists(copy) ? m_scene.name(copy) : std::string("none");
        check(m_scene.size() == entities + 1 && root == "Player (1)",
              std::format("prefab: an instance of it is 'Player (1)' ({} -> {} objects, '{}')", entities, m_scene.size(), root));
        break;
    }
    case 15: {
        std::string steps;
        for (usize i = 0; i < m_commands.undoCount(); ++i) steps += (i ? " | " : "") + m_commands.undoName(i);
        check(steps == "Edit 2 objects | Apply Prefab Coin.prefab | Revert Coin (4) | Create Prefab Player.prefab | "
                       "Instantiate Player.prefab",
              "prefab: each is one named step (" + steps + ")");
        m_commands.undo();
        check(m_scene.size() == entities, std::format("prefab: undo removes the instance ({} objects)", m_scene.size()));
        break;
    }
    case 16: endCheck(); break;
    default: break;
    }
}

// --debug-scene-io (the Sandbox): an edit marks the scene unsaved, Save clears it, and the saved file opens again with
// the edit in it.
void EditorApp::debugSceneIo(u64 frame) {
    namespace fs = std::filesystem;
    const std::string saved = m_project ? (m_project->root / "Assets" / "DebugIo.scene").string()
                                        : (fs::temp_directory_path() / "ayana_debug_io.scene").string();
    static usize entities = 0;
    if (frame == 10) {
        entities = m_scene.size();
        check(m_ctx.sceneFile == "Main.scene" && !m_commands.dirty(),
              std::format("scene-io: opens Main.scene, saved ('{}', unsaved {})", m_ctx.sceneFile, m_commands.dirty()));
        m_commands.markEdit();
        m_commands.create(EditorCommands::Create::Sphere);
        m_scene.info(m_ctx.selected).name = "Saved Sphere";
    } else if (frame == 12) {
        check(m_commands.dirty() && m_ctx.sceneDirty, "scene-io: an edit marks the scene unsaved");
        m_scenePath = saved;
        saveScene();
        check(!m_commands.dirty(), "scene-io: Save marks it saved");
    } else if (frame == 14) {
        newScene();
        check(m_scene.size() < entities, std::format("scene-io: New Scene starts small ({} objects)", m_scene.size()));
        openScene(saved);
    } else if (frame == 16) {
        bool found = false;
        for (const scene::EntityId e : m_scene.all()) found |= m_scene.name(e) == "Saved Sphere";
        check(m_ctx.sceneFile == "DebugIo.scene" && m_scene.size() == entities + 1 && found,
              std::format("scene-io: the saved file opens with the edit ('{}', {} objects, Saved Sphere {})", m_ctx.sceneFile,
                          m_scene.size(), found));
        endCheck();
    }
}

// --debug-file-undo (the Sandbox; it renames, deletes and applies): each change is undone and redone through the
// history like Ctrl+Z / Ctrl+Shift+Z, and the files on disk follow (D-052).
void EditorApp::debugFileUndo(u64 frame) {
    namespace fs = std::filesystem;
    EditorContext::AssetOps& ops = m_ctx.assetOps;
    const auto on = [this](const char* asset) { return fs::exists(m_assets.absolutePath(asset)); };
    const auto guid = [this](const char* asset) {
        const assets::AssetInfo* a = m_assets.find(asset);
        return a ? a->guid.toString() : std::string("-");
    };
    const auto read = [](const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    const auto find = [this](const char* name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    const auto fps = [&](const char* name) {
        const scene::SpriteRenderer* sr = m_scene.get<scene::SpriteRenderer>(find(name));
        return sr ? sr->fps : -1.0f;
    };
    static std::string guidBefore, prefabBefore;
    switch (frame) {
    case 10: {
        guidBefore = guid("Scripts/coin.lua");
        const std::string error = ops.rename("Scripts/coin.lua", "coin2");
        check(error.empty() && on("Scripts/coin2.lua") && !on("Scripts/coin.lua"),
              "file-undo: Rename moves coin.lua to coin2.lua ('" + error + "')");
        break;
    }
    case 12:
        m_commands.undo();
        check(m_commands.redoName(0) == "Rename coin.lua to coin2.lua" && on("Scripts/coin.lua") && !on("Scripts/coin2.lua") &&
                  guid("Scripts/coin.lua") == guidBefore,
              "file-undo: undo '" + m_commands.redoName(0) + "' gives coin.lua back with its id");
        break;
    case 14: {
        const std::string error = ops.remove("Scripts/goal.lua");
        check(error.empty() && !on("Scripts/goal.lua"), "file-undo: Delete removes goal.lua ('" + error + "')");
        break;
    }
    case 16:
        m_commands.undo();
        check(m_commands.redoName(0) == "Delete goal.lua" && on("Scripts/goal.lua") && on("Scripts/goal.lua.meta"),
              "file-undo: undo '" + m_commands.redoName(0) + "' gives goal.lua and its .meta back");
        break;
    case 18:
        m_commands.redo();
        check(!on("Scripts/goal.lua"), "file-undo: redo deletes it again");
        m_commands.undo();
        break;
    case 20:
        m_project->layerNames[7] = "Hazards";
        saveProjectSettings();
        break;
    case 22:
        m_commands.undo();
        check(m_commands.redoName(0) == "Change Project Settings" && m_project->layerNames[7].empty(),
              "file-undo: undo '" + m_commands.redoName(0) + "' clears layer 7 ('" + m_project->layerNames[7] + "')");
        m_commands.redo();
        check(m_project->layerNames[7] == "Hazards", "file-undo: redo names it again ('" + m_project->layerNames[7] + "')");
        break;
    case 24:
        prefabBefore = read(m_assets.absolutePath("Prefabs/Coin.prefab"));
        check(fps("Coin (1)") == 8.0f && fps("Coin (3)") == 8.0f,
              std::format("file-undo: the coins start at fps 8 ({}, {})", fps("Coin (1)"), fps("Coin (3)")));
        m_scene.get<scene::SpriteRenderer>(find("Coin (2)"))->fps = 20.0f;
        {
            const std::string error = m_commands.applyPrefab(find("Coin (2)"));
            check(error.empty() && fps("Coin (3)") == 20.0f && find("Coin (1)") != scene::kNoEntity,
                  std::format("file-undo: Apply Prefab reaches the other coins and keeps their names ('{}', {})", error,
                              fps("Coin (3)")));
        }
        break;
    case 27: {
        const usize steps = m_commands.undoCount();
        m_commands.undo();
        check(m_commands.redoName(0) == "Apply Prefab Coin.prefab" &&
                  read(m_assets.absolutePath("Prefabs/Coin.prefab")) == prefabBefore && fps("Coin (3)") == 8.0f &&
                  fps("Coin (2)") == 8.0f,
              std::format("file-undo: undo '{}' restores the prefab file and the coins ({}, {})", m_commands.redoName(0),
                          fps("Coin (3)"), fps("Coin (2)")));
        check(m_commands.undoCount() == steps - 1 && m_commands.canRedo(),
              std::format("file-undo: the undo makes no step of its own ({} -> {})", steps, m_commands.undoCount()));
        break;
    }
    case 30:
        check(m_commands.canRedo() && m_commands.undoCount() == 1,
              std::format("file-undo: the asset scan after it keeps the redo ({} steps)", m_commands.undoCount()));
        m_commands.redo();
        check(fps("Coin (3)") == 20.0f && read(m_assets.absolutePath("Prefabs/Coin.prefab")) != prefabBefore,
              std::format("file-undo: redo applies it again ({})", fps("Coin (3)")));
        break;
    case 31: endCheck(); break;
    default: break;
    }
}

// --debug-rulers (D-220; a Sandbox copy; with --screenshot to see them): the 2D view's rulers and pixel grid.
void EditorApp::debugRulers(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId sprite = scene::kNoEntity;
    ImGuiIO& io = ImGui::GetIO();
    const auto labels = [&] { return std::ranges::count_if(rects, [](const ui::DebugRect& r) { return r.name.starts_with("ruler."); }); };
    // Each label is where the view has that world unit, and there are enough to read and not too many.
    const auto verify = [&](const char* when, std::string_view one) {
        float worst = 0.0f;
        for (const ui::DebugRect& r : rects) {
            if (!r.name.starts_with("ruler.")) continue;
            const bool x = r.name[6] == 'x';
            const float v = std::strtof(r.name.c_str() + 8, nullptr);
            const math::vec2 s = m_camera2D.worldToScreen({v, v}, m_ctx.viewportSize, m_ctx.framebufferScale);
            worst = std::max(worst, std::abs(x ? r.min.x - m_ctx.viewportPos.x - s.x : r.min.y - m_ctx.viewportPos.y - s.y));
        }
        check(worst <= 0.51f && labels() >= 6 && labels() <= 60,
              std::format("rulers: {}, {} labels, each at its place (off by {:.2f} points)", when, labels(), worst));
        check(std::ranges::find(rects, one, &ui::DebugRect::name) != rects.end(), std::format("rulers: {} has the label {}", when, one));
    };
    const auto mouse = [&](float x, float y) { io.AddMousePosEvent(m_ctx.viewportPos.x + x, m_ctx.viewportPos.y + y); };
    if (frame == 10) ui::collectDebugRects(&rects);
    if (frame == 16) {
        m_ctx.showRulers = m_ctx.showPixelGrid = true;
        m_camera2D.zoom = 48.0f;
        m_camera2D.position = {10.3f, 4.2f};
    } else if (frame == 20) {
        verify("at 48 points a unit", "ruler.x.10");
        check(m_world.pixelGrid2D == 0.0f, "rulers: no pixel grid while the art's pixels are small");
        m_camera2D.position = {-120.0f, 33.0f};
    } else if (frame == 24) {
        verify("after a pan", "ruler.x.-120");
        m_camera2D.zoom = 4.0f;
    } else if (frame == 28) {
        verify("zoomed out", "ruler.y.40");
        m_camera2D.zoom = 320.0f;
        m_camera2D.position = {30.0f, 5.0f};
    } else if (frame == 32) {
        verify("zoomed in", "ruler.x.30.25");
        check(m_world.pixelGrid2D == 1.0f, "rulers: the pixel grid shows up close");
        m_ctx.showPixelGrid = false;
        // A sprite under the left ruler: a click there isn't a click on the scene.
        const math::vec2 at = m_camera2D.screenToWorld({18.0f, m_ctx.viewportSize.y * 0.9f}, m_ctx.viewportSize, m_ctx.framebufferScale);
        sprite = m_commands.createSprite("Textures/coin.png", scene::kNoEntity, math::vec3{at.x, at.y, 0.0f});
        m_ctx.selectOnly(scene::kNoEntity);
    }
    for (const u64 at : {u64{36}, u64{46}}) {
        if (frame == at || frame == at + 2) mouse(18.0f, m_ctx.viewportSize.y * 0.9f);
        if (frame == at + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == at + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 42) {
        check(m_world.pixelGrid2D == 0.0f, "rulers: the pixel grid can be off");
        check(m_ctx.selected == scene::kNoEntity, "rulers: a click on a ruler picks nothing");
        m_ctx.showRulers = false;
    } else if (frame == 45) {
        check(labels() == 0, "rulers: they can be off");
    } else if (frame == 52) {
        check(m_ctx.selected == sprite, "rulers: without them the view reaches its edges");
        m_ctx.showRulers = m_ctx.showPixelGrid = true; // for the screenshot
        scene::EntityId player = scene::kNoEntity;
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.info(e).tag == "Player") player = e;
        const math::mat4 w = m_scene.worldMatrix(player);
        m_camera2D.position = {w.cols[3].x, w.cols[3].y};
        m_ctx.selectOnly(player);
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear(); // only this frame's
}

void EditorApp::debugSorting(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId front = scene::kNoEntity, behind = scene::kNoEntity;
    static usize before = 0;
    constexpr math::vec2 kAt{30.0f, 5.0f};
    ImGuiIO& io = ImGui::GetIO();
    const auto click = [&](u64 at) { // where both sprites are
        if (frame == at) {
            const math::vec2 s = m_camera2D.worldToScreen({kAt.x, kAt.y + 0.3f}, m_ctx.viewportSize, m_ctx.framebufferScale);
            io.AddMousePosEvent(m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y);
        }
        if (frame == at + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == at + 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto picked = [this] { return m_scene.exists(m_ctx.selected) ? m_scene.name(m_ctx.selected) : std::string("(none)"); };
    const auto addButton = [&]() -> const ui::DebugRect* {
        for (const ui::DebugRect& r : rects)
            if (r.name == "sorting/add") return &r;
        return nullptr;
    };
    click(24);
    click(32);
    click(40);
    if (frame == 16) {
        m_project->sortingLayers = {{"Default"}, {"Actors", true}, {"Front"}};
        saveProjectSettings();
        m_ctx.dimension = 1;
        m_camera2D.zoom = 32.0f;
        m_camera2D.position = kAt;
        const auto add = [&](const char* name, float y) {
            const scene::EntityId e = m_commands.createSprite("Textures/coin.png", scene::kNoEntity, math::vec3{kAt.x, y, 0.0f});
            m_scene.info(e).name = name;
            m_scene.get<scene::SpriteRenderer>(e)->sortingLayer = "Actors";
            return e;
        };
        front = add("In front", kAt.y);
        behind = add("Behind", kAt.y + 0.5f); // listed later, so it's on top without layers
        m_ctx.selectOnly(scene::kNoEntity);
    } else if (frame == 30) {
        check(picked() == "In front", "sorting: a click picks the sprite that's lower, so in front ('" + picked() + "')");
        m_project->sortingLayers[1].byY = false;
        m_ctx.selectOnly(scene::kNoEntity);
    } else if (frame == 38) {
        check(picked() == "Behind", "sorting: without Sort by Y, the one listed later ('" + picked() + "')");
        m_scene.get<scene::SpriteRenderer>(front)->sortingLayer = "Front";
        m_scene.get<scene::SpriteRenderer>(front)->order = -50;
        m_ctx.selectOnly(scene::kNoEntity);
    } else if (frame == 46) {
        check(picked() == "In front", "sorting: a layer further to the front wins over the order ('" + picked() + "')");
        before = m_commands.undoCount();
        openProjectSettings(ProjectPage::SortingLayers);
    } else if (frame == 54) {
        const ui::DebugRect* r = addButton();
        check(r != nullptr, "sorting: Project Settings shows Add Layer");
        if (r) io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
    } else if (frame == 56) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    } else if (frame == 58) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (frame == 62) {
        const std::optional<assets::Project> saved = assets::openProject(m_project->root);
        check(m_project->sortingLayers.size() == 4 && saved && saved->sortingLayers == m_project->sortingLayers,
              std::format("sorting: Add Layer adds one and saves it ({} layers)", m_project->sortingLayers.size()));
    } else if (frame == 72) { // after a screenshot of it
        check(m_commands.undoCount() == before + 1, "sorting: as one undo step");
        m_commands.undo();
        check(m_project->sortingLayers.size() == 3, std::format("sorting: undo takes it back ({} layers)", m_project->sortingLayers.size()));
    } else if (frame == 76) {
        endCheck();
    }
    rects.clear();
    ui::collectDebugRects(&rects);
}

// --debug-material (D-239; a Sandbox copy; with --screenshot to see the Inspector): a material file made from an object's
// settings, changed by dragging in the Inspector, shown while that goes on, written once, and undone.
void EditorApp::debugMaterial(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static std::vector<std::pair<ImVec2, ImVec2>> fields;
    static scene::EntityId cube = scene::kNoEntity;
    static std::string path, written;
    static usize steps = 0;
    static ImVec2 field;
    static float before = 0.0f;
    ImGuiIO& io = ImGui::GetIO();
    const auto click = [&](const char* name) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (!check(r != rects.end(), std::format("material: {} is there to click", name))) return;
        io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
    };
    const auto down = [&](bool on) { io.AddMouseButtonEvent(ImGuiMouseButton_Left, on); };
    const auto file = [&] { return readTextFile(m_assets.absolutePath(path)).value_or(std::string()); };
    const auto shown = [&] { // what the renderer is given for the cube
        for (const render::DrawItem& d : m_world.draws)
            if (d.gpuMaterial) return d.gpuMaterial->asset;
        return render::MaterialAsset{.roughness = -1.0f};
    };
    // Shaders are compiled in the background, which takes longer on a busy computer: these frames are waited at until it's done.
    static u64 held = 0;
    frame -= held;
    const auto draws = [&](std::string_view shader) {
        return std::ranges::any_of(m_world.draws, [&](const render::DrawItem& d) { return d.gpuMaterial && d.gpuMaterial->asset.shader == shader && d.gpuMaterial->shaderFor(render::ShaderUse::Mesh); });
    };
    if (held < 1800 && ((frame == 129 && !draws(path) && m_materials.shaders.errors(path).empty()) || (frame == 189 && m_materials.shaders.errors(path).empty()) || (frame == 309 && !draws("engine:Toon")))) {
        ++held;
        return;
    }
    switch (frame) {
    case 8: {
        ui::collectDebugRects(&rects);
        scene::MeshRenderer mesh;
        mesh.material = {{0.2f, 0.6f, 0.9f}, 0.3f, 0.7f};
        m_commands.beginStep("Add Cube");
        cube = m_scene.create("Painted");
        m_scene.set(cube, mesh);
        m_commands.markEdit("Add Cube");
        m_commands.endStep();
        m_ctx.selectOnly(cube);
        break;
    }
    case 14: click("new-material"); break;
    case 15: steps = m_commands.undoCount(); down(true); break;
    case 16: down(false); break;
    case 20: {
        path = m_scene.get<scene::MeshRenderer>(cube)->materialAsset;
        if (!check(path.ends_with(".material") && m_assets.find(path), "material: New Material File makes one and the object names it ('" + path + "')")) return endCheck();
        check(m_commands.undoCount() == steps + 1, std::format("material: in one undo step ({})", m_commands.undoCount() - steps));
        check(shown().roughness == 0.7f && shown().metallic == 0.3f && shown().baseColor.z == 0.9f,
              std::format("material: it starts with the object's settings, and the renderer has it (roughness {})", shown().roughness));
        click("edit-material");
        break;
    }
    case 21: down(true); break;
    case 22: down(false); break;
    case 26:
        check(m_ctx.selectedAsset == path, "material: Edit Material shows the file in the Inspector");
        ui::collectDragFieldRects(&fields);
        break;
    case 28: {
        // The number fields in order: the color has none, so metallic is the first and roughness the second.
        if (!check(fields.size() >= 2, std::format("material: its numbers are there ({})", fields.size()))) return endCheck();
        const auto& [a, b] = fields[1];
        field = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
        ui::collectDragFieldRects(nullptr);
        before = shown().roughness;
        written = file();
        steps = m_commands.undoCount();
        io.AddMousePosEvent(field.x, field.y);
        break;
    }
    case 29: down(true); break;
    case 30: case 31: case 32: case 33: case 34: case 35: io.AddMousePosEvent(field.x - static_cast<float>(frame - 29) * 8.0f, field.y); break;
    case 38:
        check(shown().roughness < before - 0.05f, std::format("material: the scene follows a drag ({:.2f} -> {:.2f})", before, shown().roughness));
        check(file() == written && m_commands.undoCount() == steps, "material: and nothing is written until it ends");
        down(false);
        break;
    case 42:
        check(file() != written, "material: letting go writes the file");
        check(m_commands.undoCount() == steps + 1 && m_commands.undoName(m_commands.undoCount() - 1) == "Roughness of New Material",
              std::format("material: as one undo step, '{}' ({})", m_commands.undoName(m_commands.undoCount() - 1), m_commands.undoCount() - steps));
        check(shown().roughness < before - 0.05f, "material: the scene keeps it");
        m_commands.undo();
        break;
    case 46:
        pollAssets(1.0f);
        check(file() == written && shown().roughness == before, std::format("material: undo brings the file and the scene back ({:.2f})", shown().roughness));
        m_commands.redo();
        break;
    case 50: {
        pollAssets(1.0f);
        check(shown().roughness < before - 0.05f, "material: and redo does it again");
        // Changed by another program, with a texture.
        render::MaterialAsset other{.baseColorTexture = "Textures/tileset.png", .tiling = {2, 1}, .doubleSided = true};
        std::ofstream(m_assets.absolutePath(path), std::ios::binary) << render::writeMaterial(other, &m_assets);
        break;
    }
    case 54:
        pollAssets(1.0f);
        break;
    case 58:
        check(shown().tiling.x == 2.0f && shown().baseColorTexture == "Textures/tileset.png", "material: a change from outside shows at once");
        check(std::ranges::any_of(m_world.draws, [](const render::DrawItem& d) { return d.gpuMaterial && d.gpuMaterial->baseColor; }),
              "material: with its texture");
        break;
    case 60: { // a model's parts (D-243)
        steps = m_commands.undoCount();
        path = m_ctx.assetOps.newModelPrefab("Models/tree.gltf");
        check(path == "Models/Tree.prefab", "material: a model's parts become a prefab beside it ('" + path + "')");
        const scene::EntityId tree = m_commands.instantiatePrefab(path, scene::kNoEntity, math::vec3{0.0f, 0.0f, 0.0f});
        if (!check(tree != scene::kNoEntity, "material: which can be placed")) return endCheck();
        cube = scene::kNoEntity;
        for (const scene::EntityId e : m_scene.all())
            if (const auto* m = m_scene.get<scene::MeshRenderer>(e); m && !m->part.empty() && m_scene.isDescendantOf(e, tree)) cube = e;
        if (!check(cube != scene::kNoEntity, "material: its objects each show their part")) return endCheck();
        m_ctx.selectOnly(cube);
        m_ctx.dimension = 0; // for the screenshot: the 3D view, close to it
        m_camera.position = {1.6f, 1.2f, 2.2f};
        m_camera.lookAt({0.0f, 0.6f, 0.0f});
        break;
    }
    case 66:
        check(m_commands.undoCount() == steps + 2, std::format("material: making it and placing it are a step each ({})", m_commands.undoCount() - steps));
        check(std::ranges::any_of(m_world.draws, [&](const render::DrawItem& d) {
                  const render::CachedModel* m = m_models.get("Models/tree.gltf", m_scene.get<scene::MeshRenderer>(cube)->part);
                  return m && !m->parts.empty() && d.gpuMesh == &m->parts.front().mesh;
              }), "material: and the renderer draws it");
        break;
    case 70: { // a project's shader (D-354): from Assets > New to the picture
        path = m_ctx.assetOps.newShader("Materials");
        if (!check(path.ends_with(".shader"), "material: New Shader makes one ('" + path + "')")) return endCheck();
        const std::string made = m_ctx.assetOps.newMaterial("Materials", {.shader = path});
        m_scene.get<scene::MeshRenderer>(cube)->materialAsset = made;
        m_ctx.selectedAsset = made; // the Inspector shows the shader's settings, for the screenshot
        break;
    }
    case 130: { // compiled in the background by now
        const auto custom = [&] {
            return std::ranges::any_of(m_world.draws, [](const render::DrawItem& d) { return d.gpuMaterial && d.gpuMaterial->shaderFor(render::ShaderUse::Mesh); });
        };
        check(m_materials.shaders.errors(path).empty(), "material: the new shader compiles as it is: " + m_materials.shaders.errors(path));
        check(custom(), "material: and draws the object");
        m_checks.expectErrors(1); // the mistake, in the Console
        std::ofstream(m_assets.absolutePath(path), std::ios::binary) << "void surface(inout Surface s) {\n    s.colour = 1.0;\n}\n";
        pollAssets(1.0f);
        break;
    }
    case 190:
        check(m_materials.shaders.errors(path).starts_with(path + ":2:"), "material: a mistake is told with its line: " + m_materials.shaders.errors(path));
        check(std::ranges::any_of(m_world.draws, [](const render::DrawItem& d) { return d.gpuMaterial && d.gpuMaterial->shader; }), "material: and the one before still draws");
        // One of the engine's styles (D-355), with settings of the object's own.
        steps = m_commands.undoCount();
        check(!m_commands.setMaterial(cube, "engine:Glow"), "material: a sprite's style doesn't go on a mesh");
        check(m_commands.setMaterial(cube, "engine:Toon"), "material: the engine's Toon does");
        m_scene.set(cube, scene::MaterialValues{}).values = {{"line_width", {4.0f, 0, 0, 0}}};
        m_ctx.selectedAsset.clear();
        m_ctx.selected = cube;
        break;
    case 310:
        check(std::ranges::any_of(m_world.draws, [](const render::DrawItem& d) { return d.gpuMaterial && d.gpuMaterial->asset.shader == "engine:Toon" && d.gpuMaterial->shaderFor(render::ShaderUse::Mesh) && d.values; }),
              "material: it draws the model over its own material, with the object's settings");
        check(m_materials.shaders.errors("engine:Toon").empty(), "material: and compiles: " + m_materials.shaders.errors("engine:Toon"));
        check(std::ranges::find(rects, "setting.line_width", &ui::DebugRect::name) != rects.end(), "material: which the Inspector shows by name");
        // The shape of a model with a morph target (D-454): a triangle that can be twice as tall.
        std::ofstream(m_assets.absolutePath("Models/tooth.gltf"), std::ios::binary)
            << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Tooth","mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"targets":[{"POSITION":1}]}],"extras":{"targetNames":["Tall"]}}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-1,0,0],"max":[1,1,0]},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[0,1,0]}],"bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36}],"buffers":[{"byteLength":72,"uri":"data:application/octet-stream;base64,AACAvwAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAgD8AAAAA"}]})";
        pollAssets(1.0f);
        cube = m_scene.create("Tooth");
        m_scene.set(cube, scene::MeshRenderer{}).model = "Models/tooth.gltf";
        m_commands.markEdit("Add Tooth");
        m_ctx.selectOnly(cube);
        break;
    case 314: click("own-shape"); break;
    case 315: steps = m_commands.undoCount(); down(true); break;
    case 316: down(false); break;
    case 320:
        if (!check(m_scene.has<scene::MorphTargets>(cube) && m_commands.undoCount() == steps + 1, "material: Change Its Shape Here gives the object Morph Targets, in one undo step")) return endCheck();
        if (const auto r = std::ranges::find(rects, "morph.Tall", &ui::DebugRect::name); check(r != rects.end(), "material: with a slider for the model's own"))
            io.AddMousePosEvent(r->min.x + (r->max.x - r->min.x) * 0.6f, (r->min.y + r->max.y) * 0.5f);
        break;
    case 321: down(true); break;
    case 324: down(false); break;
    case 328: {
        const auto& values = m_scene.get<scene::MorphTargets>(cube)->values;
        check(values.size() == 1 && values[0].name == "Tall" && values[0].value > 0.3f && values[0].value < 0.9f, std::format("material: the slider sets it ({})", values.empty() ? -1.0f : values[0].value));
        check(m_commands.undoCount() == steps + 2, std::format("material: in one undo step ({})", m_commands.undoCount() - steps));
        check(std::ranges::any_of(m_world.draws, [](const render::DrawItem& d) { return d.morph != nullptr; }), "material: and the model changes shape");
        m_commands.undo();
        break;
    }
    case 332:
        check(m_scene.get<scene::MorphTargets>(cube)->values.empty() && std::ranges::none_of(m_world.draws, [](const render::DrawItem& d) { return d.morph != nullptr; }), "material: undo brings its shape back");
        m_commands.redo();
        break;
    case 336:
        check(m_scene.get<scene::MorphTargets>(cube)->values.size() == 1, "material: and redo does it again");
        ui::collectDebugRects(nullptr);
        endCheck();
        break;
    default: break;
    }
    rects.clear(); // only this frame's
    if (frame != 27) fields.clear();
}

// --debug-import (D-205; a Sandbox copy; with --screenshot to see the Inspector): a texture picked in Assets shows its
// import settings; changing one reimports it and undo takes it back; what was imported is kept in Library/Cache.
void EditorApp::debugImport(u64 frame) {
    namespace fs = std::filesystem;
    static const std::string kTexture = "Textures/tileset.png";
    const auto set = [this](const std::string& path, const auto& settings, const char* name) {
        const assets::AssetInfo* a = m_assets.find(path);
        assets::ImportSettings raw = a->settings;
        settings.store(raw);
        return m_ctx.assetOps.writeText(path + ".meta", assets::metaText(a->guid, raw), name);
    };
    static u32 width = 0;
    static std::string guid, model;
    static float height = 0.0f;
    static scene::EntityId sprite = scene::kNoEntity;
    switch (frame) {
    case 5: {
        m_ctx.assetsFolderRequest = "Textures";
        const render::CachedTexture* t = m_textures.get(kTexture);
        if (!check(t && !t->failed, "import: the tileset loads")) return endCheck();
        width = t->width;
        guid = m_assets.guidOf(kTexture).toString();
        check(m_device->textureDesc(t->texture)->width == width && t->filter == render::SpriteFilter::Nearest,
              "import: at its own size and pixelated, the defaults");
        usize kept = 0;
        for (const auto& e : fs::recursive_directory_iterator(m_project->cacheDir())) kept += e.is_regular_file();
        check(kept > 0, std::format("import: the result is kept in Library/Cache ({} files)", kept));
        const std::string error = set(kTexture, assets::TextureImport{.smooth = true, .maxSize = 64}, "Max size of tileset");
        check(error.empty(), "import: the settings are written ('" + error + "')");
        break;
    }
    case 8: {
        const render::CachedTexture* t = m_textures.get(kTexture);
        check(m_device->textureDesc(t->texture)->width <= 64 && t->width == width && t->filter == render::SpriteFilter::Linear,
              std::format("import: the texture shrinks in memory and is smooth, its size in the world stays ({} / {})",
                          m_device->textureDesc(t->texture)->width, t->width));
        check(m_assets.guidOf(kTexture).toString() == guid, "import: the asset keeps its id");
        m_commands.undo();
        break;
    }
    case 11: {
        pollAssets(1.0f);
        const render::CachedTexture* t = m_textures.get(kTexture);
        check(m_commands.redoName(0) == "Max size of tileset" && m_device->textureDesc(t->texture)->width == width &&
                  t->filter == render::SpriteFilter::Nearest,
              std::format("import: undo '{}' imports it as before ({})", m_commands.redoName(0),
                          m_device->textureDesc(t->texture)->width));
        for (const assets::AssetInfo* a : m_assets.all())
            if (a->type == assets::AssetType::Model && model.empty()) model = a->path;
        const render::CachedModel* m = m_models.get(model);
        if (!check(m && !m->failed, "import: a model loads (" + model + ")")) return endCheck();
        height = m->boundsMax.y - m->boundsMin.y;
        set(model, assets::ModelImport{.scale = 2.0f}, "Scale of model");
        break;
    }
    case 14: {
        const render::CachedModel* m = m_models.get(model);
        const float now = m->boundsMax.y - m->boundsMin.y;
        check(std::abs(now - height * 2.0f) < 1e-3f * height, std::format("import: scale 2 makes it twice as tall ({} -> {})", height, now));
        m_ctx.selectedAsset = kTexture; // as the command palette does: the Assets panel and the Inspector follow
        break;
    }
    case 20:
        check(m_ctx.selectedAsset == kTexture, "import: an asset picked elsewhere stays picked in Assets ('" + m_ctx.selectedAsset + "')");
        // Its sprites (D-210): a frame with its own rectangle and pivot.
        set(kTexture, assets::TextureImport{.frames = {{.width = 16, .height = 16}, {.x = 16, .y = 16, .width = 32, .height = 16, .pivot = {0.5f, 0.0f}, .name = "wide"}}},
            "Sprite frames of tileset");
        sprite = m_commands.createSprite(kTexture, scene::kNoEntity, math::vec3{500.0f, 500.0f, 0.0f});
        m_scene.get<scene::SpriteRenderer>(sprite)->firstFrame = 1;
        break;
    case 23: {
        const render::CachedTexture* t = m_textures.get(kTexture);
        const scene::SpriteRenderer& sr = *m_scene.get<scene::SpriteRenderer>(sprite);
        const scene::SpritePlacement p = scene::placeSprite(sr, *t, m_scene.worldMatrix(sprite));
        check(t->frames.size() == 2 && sr.columns == 1 && p.size.x == 2.0f && p.size.y == 1.0f && p.center.y == 500.5f,
              std::format("import: a sprite shows the texture's frame, standing on its pivot ({} x {} at {})", p.size.x, p.size.y, p.center.y));
        m_ctx.selectedAsset.clear();
        break;
    }
    case 25: m_ctx.selectedAsset = kTexture; break;
    case 40: endCheck(); break;
    default: break;
    }
}

// --debug-lights (TODO 2.4): a point and a spot light over a floor, made as the Create menu does; their handles in the Scene view
// dragged, as one undo step each.
void EditorApp::debugLights(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId point = scene::kNoEntity, spot = scene::kNoEntity;
    static usize steps = 0;
    static ImVec2 at;
    ImGuiIO& io = ImGui::GetIO();
    const auto grab = [&](const char* name) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (!check(r != rects.end(), std::format("lights: {} is there to grab", name))) return false;
        at = {(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
        io.AddMousePosEvent(at.x, at.y);
        return true;
    };
    const auto down = [&](bool on) { io.AddMouseButtonEvent(ImGuiMouseButton_Left, on); };
    const auto light = [&](scene::EntityId e) -> scene::Light& { return *m_scene.get<scene::Light>(e); };
    switch (frame) {
    case 8: {
        ui::collectDebugRects(&rects);
        m_ctx.dimension = 0;
        m_camera.position = {0.0f, 5.0f, 12.0f};
        m_camera.lookAt({0.0f, 1.0f, 0.0f});
        for (const scene::EntityId e : m_scene.all())
            if (!m_scene.parent(e)) m_scene.info(e).active = false; // only what's made here
        const scene::EntityId floor = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0.0f, -0.1f, 0.0f});
        m_scene.transform(floor).scale = {20.0f, 0.2f, 20.0f};
        spot = m_commands.create(EditorCommands::Create::SpotLight, scene::kNoEntity, math::vec3{3.5f, 4.0f, 0.0f});
        point = m_commands.create(EditorCommands::Create::PointLight, scene::kNoEntity, math::vec3{-2.5f, 1.5f, 0.0f});
        light(point).range = 2.0f; // small enough to see all of
        light(point).color = {1.0f, 0.55f, 0.2f};
        break;
    }
    case 14:
        check(light(point).kind == scene::Light::Kind::Point && light(spot).kind == scene::Light::Kind::Spot, "lights: the menu makes a point and a spot light");
        check(m_renderer.stats().lights == 2, std::format("lights: both shine in the Scene view ({})", m_renderer.stats().lights));
        if (!grab("light-handle.0")) return endCheck();
        steps = m_commands.undoCount();
        break;
    case 15: case 35: down(true); break;
    case 16: case 17: case 18: case 19: case 20: io.AddMousePosEvent(at.x + static_cast<float>(frame - 15) * 8.0f * (at.x > ImGui::GetMainViewport()->Size.x * 0.4f ? 1.0f : -1.0f), at.y); break;
    case 22: case 42: down(false); break;
    case 26:
        check(light(point).range > 2.2f, std::format("lights: dragging a handle outward makes the range longer ({:.2f})", light(point).range));
        check(m_commands.undoCount() == steps + 1 && m_commands.undoName(steps) == "Light Range", "lights: as one undo step, 'Light Range'");
        m_commands.undo();
        check(light(point).range == 2.0f, "lights: and undo brings it back");
        m_ctx.selectOnly(spot);
        break;
    case 34:
        if (!grab("light-handle.1")) return endCheck();
        steps = m_commands.undoCount();
        break;
    case 36: case 37: case 38: case 39: case 40: {
        const float middle = [&] { // outward is away from the cone's middle
            const auto r = std::ranges::find(rects, "light-handle.0", &ui::DebugRect::name);
            return r != rects.end() ? r->min.x : at.x;
        }();
        static float way = 0.0f;
        if (frame == 36) way = at.x > middle ? 1.0f : -1.0f;
        io.AddMousePosEvent(at.x + way * static_cast<float>(frame - 35) * 8.0f, at.y);
        break;
    }
    case 46:
        check(light(spot).spotAngle > 52.0f, std::format("lights: dragging the cone's edge outward widens it ({:.1f})", light(spot).spotAngle));
        check(m_commands.undoCount() == steps + 1 && m_commands.undoName(steps) == "Spot Angle", "lights: as one undo step, 'Spot Angle'");
        break;
    case 60: // a reflection probe (D-358)
        steps = m_commands.undoCount();
        point = m_commands.create(EditorCommands::Create::ReflectionProbe, scene::kNoEntity, math::vec3{0.0f, 2.0f, 0.0f});
        break;
    case 64:
        check(m_commands.undoCount() == steps + 1 && m_ctx.isSelected(point), "lights: Create > Light > Reflection Probe is one undo step, and selected");
        check(m_world.reflectionProbes.size() == 1 && m_world.reflectionsLive, std::format("lights: the Scene view keeps its reflections up to date ({})", m_world.reflectionProbes.size()));
        m_commands.undo();
        break;
    case 66:
        check(m_world.reflectionProbes.empty(), "lights: undo removes it");
        m_commands.redo();
        break;
    case 68: check(m_world.reflectionProbes.size() == 1, "lights: redo brings it back"); break;
    case 70: // a decal (D-360)
        steps = m_commands.undoCount();
        point = m_commands.create(EditorCommands::Create::Decal, scene::kNoEntity, math::vec3{0.0f, 0.0f, 0.0f});
        break;
    case 74:
        check(m_commands.undoCount() == steps + 1 && m_ctx.isSelected(point), "lights: Create > 3D Object > Decal is one undo step, and selected");
        check(m_world.decals.size() == 1 && m_world.decals[0].box.cols[2].y > 0.4f, "lights: it falls onto the ground");
        m_commands.undo();
        break;
    case 76:
        check(m_world.decals.empty(), "lights: undo removes the decal");
        m_commands.redo();
        { // an Audio Zone (D-366), made and taken back
            const usize before = m_commands.undoCount();
            const scene::EntityId zone = m_commands.create(EditorCommands::Create::AudioZone);
            const scene::AudioZone* z = m_ctx.scene->get<scene::AudioZone>(zone);
            check(z && z->shape == scene::AudioZoneShape::Box, "sound: Create > Audio Zone makes a box in a 3D scene");
            m_commands.endFrame();
            check(m_commands.undoCount() == before + 1, "sound: as one undo step");
            m_commands.undo();
            check(!m_ctx.scene->exists(zone), "sound: undo removes it");
        }
        break;
    case 88:
        check(m_world.decals.size() == 1, "lights: redo brings the decal back");
        { // one under an animated model is on its skin (D-460)
            scene::Scene& s = *m_ctx.scene;
            const scene::EntityId body = s.create("Body"), model = s.create("Model", body);
            s.set<scene::Animator3D>(model);
            const scene::EntityId on = m_commands.create(EditorCommands::Create::Decal, model), off = m_commands.create(EditorCommands::Create::Decal, body);
            check(s.get<scene::Decal>(on)->onCharacter && !s.get<scene::Decal>(off)->onCharacter, "lights: a decal made under an animated model is On Character");
        }
        ui::collectDebugRects(nullptr);
        endCheck();
        break;
    default: break;
    }
    rects.clear();
}

// --debug-placing (TODO 3.14, D-265): the Move gizmo's planes, surfaces and corners to snap to, and flat views, with the mouse.
void EditorApp::debugPlacing(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId box, block, ramp;
    static math::vec3 start, grab;
    static usize before = 0;
    static ImVec2 to;
    ImGuiIO& io = ImGui::GetIO();
    const auto screen = [&](math::vec3 p) { // where a place is in the window
        const float aspect = m_ctx.viewportSize.x / m_ctx.viewportSize.y;
        const math::vec4 c = m_camera.projection(aspect) * m_camera.view() * math::vec4(p, 1.0f);
        return ImVec2{m_ctx.viewportPos.x + (c.x / c.w * 0.5f + 0.5f) * m_ctx.viewportSize.x, m_ctx.viewportPos.y + (0.5f - c.y / c.w * 0.5f) * m_ctx.viewportSize.y};
    };
    const auto point = [&](ImVec2 p) { io.AddMousePosEvent(p.x, p.y); };
    const auto at = [&](std::string_view name) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        check(r != rects.end(), std::format("placing: '{}' is on screen", name));
        return r == rects.end() ? ImVec2{} : ImVec2{(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
    };
    const auto place = [&] { return m_scene.worldMatrix(box).cols[3].xyz(); };
    const auto says = [](math::vec3 p) { return std::format("({:.2f} {:.2f} {:.2f})", p.x, p.y, p.z); };
    const auto apart = [](ImVec2 a, ImVec2 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    // Each drag: to its start, press, to its end, release, look.
    const auto drag = [&](u64 from, ImVec2 a) {
        if (frame == from) point(a);
        if (frame == from + 2) {
            before = m_commands.undoCount();
            start = place();
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        }
        if (frame == from + 4 || frame == from + 5) point(to);
        if (frame == from + 8) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto oneStep = [&](const char* what) { check(m_commands.undoCount() == before + 1, std::format("placing: {} is one undo step", what)); };
    if (frame == 8) {
        ui::collectDebugRects(&rects);
        m_ctx.dimension = 0;
        m_ctx.activeTool = 1;
        m_ctx.snapEnabled = m_ctx.snapSurface = m_ctx.snapSurfaceTurn = m_ctx.localAxes = false;
        for (const scene::EntityId e : m_scene.all())
            if (!m_scene.parent(e)) m_scene.info(e).active = false; // only what's made here
        const scene::EntityId floor = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0, -0.5f, 0});
        m_scene.transform(floor).scale = {14, 1, 14};
        block = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{3, 1, 0});
        m_scene.transform(block).scale = {2, 2, 2};
        ramp = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{-3.5f, 0.6f, -1});
        m_scene.transform(ramp).scale = {3, 1, 3};
        m_scene.transform(ramp).rotation = math::quat::fromEuler({math::radians(30.0f), 0, 0});
        box = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0, 0.5f, 1});
        m_camera.position = {0, 5, 9};
        m_camera.lookAt({0, 0.5f, 0});
        m_ctx.selectOnly(box);
    }
    // The handle between X and Z.
    const float len = math::length(m_camera.position - math::vec3{0, 0.5f, 1}) * 0.24f;
    if (frame == 12) {
        grab = math::vec3{0, 0.5f, 1} + math::vec3{1, 0, 1} * (len * 0.41f);
        to = screen(grab + math::vec3{-1.5f, 0, 1});
    }
    if (frame >= 12 && frame <= 20) drag(12, screen(grab));
    if (frame == 24) {
        check(math::length(place() - math::vec3{-1.5f, 0.5f, 2}) < 0.05f, "placing: the handle between X and Z moves along both, and stays level " + says(place()));
        oneStep("a plane drag");
        m_ctx.snapSurface = true;
        to = screen({3, 2, 0.2f}); // the top of the block
    }
    if (frame >= 26 && frame <= 34) drag(26, screen(place()));
    if (frame == 38) {
        check(std::abs(place().y - 2.5f) < 1e-3f && math::length(place() - math::vec3{3, 2.5f, 0.2f}) < 0.1f, "placing: with surface snapping, it stands on the block " + says(place()));
        oneStep("a drag onto a surface");
        m_ctx.snapSurfaceTurn = true;
        to = screen({-3.5f, 1.4f, -0.6f}); // somewhere on the ramp
    }
    if (frame >= 40 && frame <= 48) drag(40, screen(place()));
    if (frame == 52) {
        const math::vec3 up = math::rotate(m_scene.worldRotation(ramp), {0, 1, 0});
        const float above = math::dot(place() - m_scene.worldMatrix(ramp).cols[3].xyz(), up);
        check(math::dot(math::rotate(m_scene.worldRotation(box), {0, 1, 0}), up) > 0.999f, "placing: it turns to stand on the ramp");
        check(std::abs(above - 1.0f) < 0.02f, std::format("placing: and touches it ({:.2f} from its middle)", above));
        m_ctx.snapSurface = m_ctx.snapSurfaceTurn = false;
        m_scene.transform(box).rotation = {};
        m_scene.transform(box).position = {0, 0.5f, 2};
        m_commands.markEdit("Put back");
    }
    // Corner to corner: the box's right, top, front one to the block's left, top, front one.
    if (frame == 54) {
        io.AddKeyEvent(ImGuiKey_V, true);
        const ImVec2 corner = screen({2, 2, 1});
        to = {corner.x + 5.0f, corner.y - 4.0f};
    }
    if (frame >= 56 && frame <= 64) drag(56, screen({0.5f, 1, 2.5f}));
    if (frame == 60) io.AddKeyEvent(ImGuiKey_V, false); // it can be let go of on the way
    if (frame == 68) {
        check(math::length(place() - math::vec3{1.5f, 1.5f, 0.5f}) < 1e-3f, "placing: V brings a corner to another object's " + says(place()));
        oneStep("a corner drag");
        point(at("scene.axis.Y"));
    }
    if (frame == 70) {
        grab = {0, 0, 0}; // how wide a unit is at what's selected, to compare
        start.x = apart(screen(place()), screen(place() + m_camera.right()));
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    }
    if (frame == 72) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (frame == 76) {
        check(m_ctx.viewSide == SceneViewSide::Top && m_camera.orthoHeight > 0.0f, "placing: a click on the Y axis looks from the top");
        const ImVec2 o = screen({0, 0, 0}), x = screen({1, 0, 0}), z = screen({0, 0, 1}), y = screen({0, 3, 0});
        check(x.x > o.x + 5 && std::abs(x.y - o.y) < 0.1f && z.y > o.y + 5 && apart(o, y) < 0.1f, "placing: there, X is right, Z is down, and height doesn't show");
        const float unit = x.x - o.x;
        check(std::abs(unit / start.x - 1.0f) < 0.1f, std::format("placing: and it's as large as it was ({:.0f} and {:.0f} points a unit)", unit, start.x));
        m_camera.position.x = place().x;
        m_camera.position.z = place().z;
    }
    if (frame == 78) to = [&] { const ImVec2 p = screen(place()); return ImVec2{p.x + 60.0f, p.y + 30.0f}; }();
    if (frame >= 80 && frame <= 88) drag(80, screen(place()));
    if (frame == 92) {
        check(std::abs(place().y - start.y) < 1e-3f && place().x > start.x + 0.2f && place().z > start.z + 0.1f, "placing: dragging in the top view keeps the height " + says(place()));
        frameSelected();
        const ImVec2 p = screen(place());
        check(std::abs(p.x - (m_ctx.viewportPos.x + m_ctx.viewportSize.x * 0.5f)) < 1.0f && m_camera.orthoHeight < 4.0f, "placing: Frame Selected works there");
        io.AddKeyEvent(ImGuiKey_Keypad1, true);
    }
    if (frame == 94) io.AddKeyEvent(ImGuiKey_Keypad1, false);
    if (frame == 96) {
        const ImVec2 o = screen({0, 0, 0}), x = screen({1, 0, 0}), y = screen({0, 1, 0});
        check(m_ctx.viewSide == SceneViewSide::Front && x.x > o.x + 5 && y.y < o.y - 5, "placing: 1 on the number pad looks from the front");
        for (const SceneViewSide side : {SceneViewSide::Right, SceneViewSide::Left, SceneViewSide::Back, SceneViewSide::Bottom}) setViewSide(side);
        check(math::dot(m_camera.forward(), {0, 1, 0}) > 0.999f, "placing: the bottom view looks up");
        setViewSide(SceneViewSide::Perspective);
        const ImVec2 p = screen(place());
        check(m_camera.orthoHeight == 0.0f && std::abs(p.x - (m_ctx.viewportPos.x + m_ctx.viewportSize.x * 0.5f)) < 2.0f, "placing: perspective again, with the same thing in the middle");
        setViewSide(m_options.screenshotPath.empty() ? SceneViewSide::Perspective : SceneViewSide::Front);
        m_camera.orthoHeight = m_options.screenshotPath.empty() ? 0.0f : 9.0f;
    }
    if (frame == 98) {
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-view3d (TODO 2.10, D-254): the 3D Scene view frames what's selected by its size, turns around it, picks by triangle, moves
// along the object's axes or the world's, and shows colliders and what a camera sees.
void EditorApp::debugView3D(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId box = scene::kNoEntity, ball = scene::kNoEntity, behind = scene::kNoEntity;
    static ImVec2 at;
    static math::vec3 start;
    ImGuiIO& io = ImGui::GetIO();
    const auto screen = [&](math::vec3 p) { // where a place is in the window
        const float aspect = m_ctx.viewportSize.x / m_ctx.viewportSize.y;
        const math::vec4 c = m_camera.projection(aspect) * m_camera.view() * math::vec4(p, 1.0f);
        return ImVec2{m_ctx.viewportPos.x + (c.x / c.w * 0.5f + 0.5f) * m_ctx.viewportSize.x, m_ctx.viewportPos.y + (0.5f - c.y / c.w * 0.5f) * m_ctx.viewportSize.y};
    };
    const auto point = [&](ImVec2 p) { io.AddMousePosEvent(p.x, p.y); }; // a frame or two before the press, as with a real mouse
    const auto press = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); };
    const auto release = [&] { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); };
    switch (frame) {
    case 8: {
        ui::collectDebugRects(&rects);
        m_ctx.dimension = 0;
        m_ctx.activeTool = 1;
        m_ctx.snapEnabled = false;
        for (const scene::EntityId e : m_scene.all())
            if (!m_scene.parent(e)) m_scene.info(e).active = false; // only what's made here
        // A ball in front of a wide box: beside the ball, but inside the cube around it, the box is what's clicked.
        behind = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0.0f, 0.0f, -4.0f});
        m_scene.transform(behind).scale = {12.0f, 12.0f, 0.5f};
        ball = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0.0f, 0.0f, 0.0f});
        m_scene.get<scene::MeshRenderer>(ball)->mesh = render::MeshId::Sphere;
        m_scene.transform(ball).scale = {2.0f, 2.0f, 2.0f};
        m_camera.position = {0.0f, 0.0f, 6.0f};
        m_camera.lookAt({0.0f, 0.0f, 0.0f});
        m_ctx.selectOnly(scene::kNoEntity);
        break;
    }
    case 10: point(screen({0.85f, 0.85f, 0.0f})); break;
    case 12: case 19: press(); break;
    case 13: case 20: release(); break;
    case 16: check(m_ctx.selected == behind, "view3d: a click past the round edge of a ball picks what's behind it"); break;
    case 17: point(screen({-0.5f, 0.5f, 0.0f})); break; // beside the gizmo of what's selected
    case 22: {
        check(m_ctx.selected == ball, "view3d: a click on the ball picks it");
        m_ctx.selectOnly(behind);
        frameSelected();
        const float far = math::length(m_camera.position - math::vec3{0.0f, 0.0f, -4.0f});
        const ImVec2 a = screen({-6.0f, 6.0f, -3.75f}), b = screen({6.0f, -6.0f, -3.75f});
        const ImVec2 lo = {m_ctx.viewportPos.x, m_ctx.viewportPos.y}, hi = {lo.x + m_ctx.viewportSize.x, lo.y + m_ctx.viewportSize.y};
        check(a.x > lo.x && a.y > lo.y && b.x < hi.x && b.y < hi.y, "view3d: framing a big object shows all of it");
        m_ctx.selectOnly(ball);
        frameSelected();
        const float near = math::length(m_camera.position);
        check(near < far * 0.5f && near > 2.0f, std::format("view3d: and a small one is framed from closer ({:.1f}, {:.1f})", near, far));
        // Around it.
        const ImVec2 before = screen(orbitPivot());
        render::orbit(m_camera, orbitPivot(), 0.6f, -0.4f);
        const ImVec2 after = screen(orbitPivot());
        check(std::abs(after.x - before.x) < 0.5f && std::abs(after.y - before.y) < 0.5f && std::abs(math::length(m_camera.position) - near) < 1e-2f,
              "view3d: turning around the selection keeps it in the same place in the picture");
        m_scene.info(ball).active = m_scene.info(behind).active = false;
        // A turned box with each kind of collider around it, and a camera.
        box = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0.0f, 0.5f, 0.0f});
        m_scene.transform(box).rotation = math::quat::fromEuler({0.0f, math::radians(90.0f), 0.0f});
        m_scene.set<scene::Collider3D>(box);
        float x = -4.0f;
        for (const scene::ColliderShape3D shape : {scene::ColliderShape3D::Sphere, scene::ColliderShape3D::Capsule, scene::ColliderShape3D::Convex, scene::ColliderShape3D::Mesh}) {
            const scene::EntityId e = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{x, 0.5f, -2.0f});
            if (shape == scene::ColliderShape3D::Sphere) m_scene.get<scene::MeshRenderer>(e)->mesh = render::MeshId::Sphere;
            scene::Collider3D collider;
            collider.shape = shape;
            m_scene.set<scene::Collider3D>(e, collider);
            x += 2.5f;
        }
        m_scene.set<scene::CameraComponent>(m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{-3.0f, 1.0f, 2.0f}));
        m_camera.position = {0.0f, 4.0f, 8.0f};
        m_camera.lookAt({0.0f, 0.5f, 0.0f});
        m_ctx.selectOnly(box);
        m_ctx.localAxes = true;
        break;
    }
    // The box is turned a quarter: its own x axis is the world's -z. The gizmo's x handle, then the world's.
    case 26: {
        const math::vec3 p{0.0f, 0.5f, 0.0f};
        start = p;
        at = screen(p + math::vec3{0.0f, 0.0f, -1.0f} * (math::length(m_camera.position - p) * 0.16f));
        io.AddMousePosEvent(at.x, at.y);
        break;
    }
    case 28: case 39: case 48: case 60: press(); break;
    case 30: io.AddMousePosEvent(at.x, at.y - 20.0f); break;
    case 32: case 52: release(); break;
    case 36: {
        const math::vec3 now = m_scene.transform(box).position;
        check(now.z < start.z - 0.2f && std::abs(now.x - start.x) < 1e-3f, std::format("view3d: with local axes, x moves it along its own ({:.2f} {:.2f} {:.2f})", now.x, now.y, now.z));
        const auto r = std::ranges::find(rects, "scene.axes", &ui::DebugRect::name);
        if (!check(r != rects.end(), "view3d: the LOC button is there")) return endCheck();
        io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f); // it lies over the view: hovered first
        break;
    }
    case 41: release(); break;
    case 44: {
        check(!m_ctx.localAxes, "view3d: a click on LOC switches to the world's axes");
        start = m_scene.transform(box).position;
        at = screen(start + math::vec3{1.0f, 0.0f, 0.0f} * (math::length(m_camera.position - start) * 0.16f));
        io.AddMousePosEvent(at.x, at.y);
        break;
    }
    case 50: io.AddMousePosEvent(at.x + 30.0f, at.y); break;
    case 56: {
        const math::vec3 now = m_scene.transform(box).position;
        check(now.x > start.x + 0.2f && std::abs(now.z - start.z) < 1e-3f, std::format("view3d: with the world's axes, x moves it along the world's ({:.2f} {:.2f} {:.2f})", now.x, now.y, now.z));
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.has<scene::CameraComponent>(e) && m_scene.isActiveInHierarchy(e)) m_ctx.toggleSelected(e);
        break;
    }
    case 58: {
        const auto r = std::ranges::find(rects, "scene.tool.2", &ui::DebugRect::name);
        if (!check(r != rects.end(), "view3d: the Rotate tool's button is there")) return endCheck();
        io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
        break;
    }
        case 62: release(); break;
    case 66: check(m_ctx.activeTool == 2, "view3d: a click on a tool in the strip picks it"); break;
    case 80: ui::collectDebugRects(nullptr); endCheck(); break;
    default: break;
    }
    rects.clear();
}

} // namespace ayana::editor
