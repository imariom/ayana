// The panel checks (D-153): the command palette, dock tabs and splitters, the Inspector's number fields, context
// menus, the FileSystem panel and the Assets panel's file operations. Each runs on a copy of the Sandbox and quits on
// its own; with --screenshot it runs to its frame count instead, for the picture its comment names.
#include "../ObjectKinds.h"
#include "../References.h"
#include "../../panels/AnimatorPanel.h"
#include "../../panels/FileSystemPanel.h"
#include "../../panels/ProfilerPanel.h"
#include "../../panels/SlicerPanel.h"
#include "../CommandPalette.h"
#include "../EditorApp.h"
#include "../TabLayout.h"
#include "../Widgets.h"

#include <ayana/reflect/Registry.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scene/Sprites.h>
#include <ayana/assets/Import.h>
#include <ayana/core/Log.h>
#include <ayana/scene/Animation2D.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace ayana::editor {

// --debug-animator (D-190; with --screenshot, the Animator panel on the Player during Play): a new clip and animator,
// written as the panel writes them, on the Player's Animator 2D; an edit undone and redone; Play runs the animator and
// a parameter set from Lua moves it to its next state.
void EditorApp::debugAnimator(u64 frame) {
    static std::string clipPath, animPath;
    static scene::EntityId player = scene::kNoEntity;
    const auto read = [this](const std::string& path) {
        std::ifstream f(m_assets.absolutePath(path), std::ios::binary);
        std::vector<std::string> errors;
        return scene::parseAnimator(std::string(std::istreambuf_iterator<char>(f), {}), errors);
    };
    const auto state = [this] {
        const scene::Animator2D* a = m_scene.exists(player) ? m_scene.get<scene::Animator2D>(player) : nullptr;
        return a ? a->state : std::string("(none)");
    };
    if (frame == 5) {
        clipPath = m_ctx.assetOps.newClip("");
        animPath = m_ctx.assetOps.newAnimator("");
        check(!clipPath.empty() && !animPath.empty(), std::format("animator: New Clip and New Animator ({}, {})", clipPath, animPath));
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        const scene::SpriteRenderer* sr = m_scene.exists(player) ? m_scene.get<scene::SpriteRenderer>(player) : nullptr;
        scene::AnimationClip2D clip;
        clip.columns = sr ? sr->columns : 1;
        clip.rows = sr ? sr->rows : 1;
        clip.frames = {0, std::min(1, clip.columns * clip.rows - 1)};
        clip.fps = 6.0f;
        clip.events = {{1, "step"}};
        m_ctx.assetOps.writeText(clipPath, scene::writeClip(clip), "Edit Clip");
        scene::AnimatorController2D a;
        a.params = {{scene::AnimatorController2D::Param::Type::Float, "speed", 0.0f}};
        a.states = {{"Idle", clipPath, 1.0f}, {"Run", clipPath, 2.0f}};
        a.start = "Idle";
        a.transitions = {{"Idle", "Run", {{scene::AnimatorController2D::Condition::Op::Greater, "speed", 0.1f}}}};
        m_ctx.assetOps.writeText(animPath, scene::writeAnimator(a), "Edit Animator");
        m_scene.set<scene::Animator2D>(player, {.animator = animPath});
        m_commands.markEdit("Add Animator 2D");
        m_ctx.selectOnly(player);
        for (const auto& p : m_panels)
            if (std::string_view(p->id()) == "Animator") p->open = true;
        m_focusPanels = {"Animator"};
        m_focusFrames = 2;
    } else if (frame == 10) {
        // An edit as the panel makes it: one undo step, the file back on undo.
        scene::AnimatorController2D a = read(animPath);
        a.params.push_back({scene::AnimatorController2D::Param::Type::Bool, "grounded", 1.0f});
        m_ctx.assetOps.writeText(animPath, scene::writeAnimator(a), "Add Parameter");
        m_commands.undo();
        check(m_commands.redoName(0) == "Add Parameter" && read(animPath).params.size() == 1,
              std::format("animator: undo '{}' takes the parameter back out ({} left)", m_commands.redoName(0), read(animPath).params.size()));
        m_commands.redo();
        check(read(animPath).params.size() == 2, "animator: redo puts it back");
    } else if (frame == 15) {
        play();
    } else if (frame == 30) {
        check(state() == "Idle", std::format("animator: Play starts it in its start state ({})", state()));
        m_scripts.execute("scene.find('Player'):set_anim_float('speed', 1)");
    } else if (frame == 33) {
        check(state() == "Run", std::format("animator: speed > 0.1 takes it to Run ({})", state()));
        if (m_options.screenshotPath.empty()) {
            stop();
            endCheck();
        }
    }
}

// --debug-animator3d (TODO 3.7, D-262): an animator with a blend and a layer shows in the panel, and layers and events are added there.
void EditorApp::debugAnimator3D(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static std::string path;
    static usize before = 0;
    ImGuiIO& io = ImGui::GetIO();
    const auto read = [this] {
        std::ifstream f(m_assets.absolutePath(path), std::ios::binary);
        std::vector<std::string> errors;
        return scene::parseAnimator(std::string(std::istreambuf_iterator<char>(f), {}), errors);
    };
    const auto click = [&](u64 at, std::string_view name) {
        if (frame == at || frame == at + 1) {
            const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
            if (check(r != rects.end(), std::format("animator3d: '{}' is on screen", name))) io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
        }
        if (frame == at + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == at + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    if (frame == 5) {
        ui::collectDebugRects(&rects);
        path = m_ctx.assetOps.newAnimator("");
        std::vector<std::string> errors;
        const scene::AnimatorController2D a = scene::parseAnimator("param = speed float 0\nstate = Move 1\nblend = Move speed : 0 Idle, 3 Run\nstart = Move\n", errors);
        check(errors.empty(), "animator3d: a blend is read");
        m_ctx.assetOps.writeText(path, scene::writeAnimator(a), "Edit Animator");
        const scene::EntityId e = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{});
        m_scene.set<scene::Animator3D>(e, {.animator = path});
        m_commands.markEdit("Add Animator 3D");
        m_ctx.selectOnly(e);
        for (const auto& p : m_panels)
            if (std::string_view(p->id()) == "Animator") p->open = true;
        m_focusPanels = {"Animator"};
        m_focusFrames = 2;
    }
    if (frame == 12) {
        ImGui::SetWindowFocus("###Animator");
        before = m_commands.undoCount();
    }
    if (frame == 12 || frame == 36)
        for (const auto& p : m_panels)
            if (std::string_view(p->id()) == "Animator") static_cast<AnimatorPanel*>(p.get())->show(frame == 12 ? AnimatorPanel::View::Parameters : AnimatorPanel::View::Graph);
    click(20, "animator.add-event");
    if (frame == 30) {
        check(read().events.size() == 1 && m_commands.undoCount() == before + 1, "animator3d: Add Event writes one, as one undo step");
    }
    if (frame == 32) m_commands.undo();
    if (frame == 34) check(read().events.empty() && read().states[0].points.size() == 2, "animator3d: undo takes it back, and leaves the blend");
    click(38, "animator.add-layer");
    if (frame == 48) {
        const scene::AnimatorController2D a = read();
        check(a.layers.size() == 1 && a.layers[0].start == a.layers[0].states[0].name && scene::checkAnimator(a).empty(), "animator3d: Add Layer makes one with a state to start in");
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-navigation (TODO 3.9, D-264): Build in the Inspector makes a file beside the scene, shows it, and is one undo step.
void EditorApp::debugNavigation(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId map;
    static usize before = 0;
    ImGuiIO& io = ImGui::GetIO();
    const auto click = [&](u64 at, std::string_view name) {
        if (frame == at || frame == at + 1) {
            const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
            if (check(r != rects.end(), std::format("navigation: '{}' is on screen", name))) io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
        }
        if (frame == at + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == at + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto file = [this] { return m_scene.get<scene::NavigationMesh>(map)->file; };
    if (frame == 5) {
        ui::collectDebugRects(&rects);
        for (const scene::EntityId e : std::vector<scene::EntityId>(m_scene.roots())) m_scene.destroy(e);
        const auto box = [&](const char* name, math::vec3 at, math::vec3 size) {
            const scene::EntityId e = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, at);
            m_scene.info(e).name = name;
            m_scene.transform(e).scale = size;
            m_scene.set(e, scene::Collider3D{});
        };
        box("Floor", {0, -0.5f, 0}, {20, 1, 20});
        box("Wall", {0, 1, -2}, {1, 2, 16});
        box("Table", {5, 0.5f, 4}, {3, 1, 2});
        map = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{});
        m_scene.info(map).name = "Navigation";
        m_scene.set<scene::NavigationMesh>(map);
        m_commands.markEdit("Add Navigation Mesh");
        m_ctx.selectOnly(map);
        m_ctx.dimension = 0;
    }
    if (frame == 12) before = m_commands.undoCount();
    click(20, "navigation.build");
    if (frame == 30) {
        const assets::AssetInfo* a = m_assets.find(file());
        check(a && a->type == assets::AssetType::NavMesh, "navigation: Build makes a file, and the object has it");
        check(m_commands.undoCount() == before + 1, "navigation: Build is one undo step");
        usize walls = 0;
        for (const scene::NavMap::Edge& e : m_navigationView.edges()) walls += e.wall;
        check(walls >= 12, std::format("navigation: the Scene view shows it ({} edges of walls)", walls));
    }
    if (frame == 34) m_commands.undo();
    if (frame == 38) check(file().empty() && m_navigationView.edges().empty(), "navigation: undo takes it back");
    if (frame == 40) m_commands.redo();
    if (frame == 44) check(!file().empty() && !m_navigationView.edges().empty(), "navigation: and redo brings it");
    if (frame == 46) {
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-preferences (D-318): the window floats over the editor, its pages and settings work, it's moved by its top, the
// search finds a setting on another page, and Escape clears the search, then closes it.
void EditorApp::debugPreferences(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static ImVec2 at{}, was{};
    static bool grid = false;
    ImGuiIO& io = ImGui::GetIO();
    const ImGuiWindow* w = ImGui::FindWindowByName("###Preferences");
    const auto click = [&](u64 start, std::string_view name) {
        if (frame == start) {
            const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
            if (check(r != rects.end(), std::format("preferences: '{}' is on screen", name))) at = {(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
        }
        if (frame >= start && frame <= start + 5) io.AddMousePosEvent(at.x, at.y);
        if (frame == start + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == start + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto escape = [&](u64 start) {
        if (frame == start) io.AddKeyEvent(ImGuiKey_Escape, true);
        if (frame == start + 1) io.AddKeyEvent(ImGuiKey_Escape, false);
    };
    if (frame == 5) {
        ui::collectDebugRects(&rects);
        openPreferences(1);
    }
    if (frame == 12) {
        const ImVec2 room = ImGui::GetMainViewport()->Size;
        if (!check(w && w->WasActive && w->Size.x < room.x * 0.8f && w->Size.y < room.y * 0.8f, "preferences: the window leaves the editor in view")) {
            endCheck();
            return;
        }
    }
    click(14, "prefs.Scene View");
    if (frame == 22) {
        check(m_prefsUi.page == 2, "preferences: a click on the left shows its page");
        grid = m_ctx.showGrid;
    }
    click(24, "pref.Show grid");
    if (frame == 32) check(m_ctx.showGrid != grid, "preferences: a checkbox changes its setting at once");
    if (frame == 34) {
        was = w->Pos;
        at = {w->Pos.x + 200.0f, w->Pos.y + 20.0f}; // between the title and the search
    }
    if (frame >= 34 && frame <= 38) io.AddMousePosEvent(at.x, at.y);
    if (frame == 36) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (frame >= 39 && frame <= 43) io.AddMousePosEvent(at.x + 60.0f, at.y + 30.0f);
    if (frame == 43) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (frame == 46) {
        check(std::abs(w->Pos.x - was.x - 60.0f) < 2.0f && std::abs(w->Pos.y - was.y - 30.0f) < 2.0f, "preferences: dragging its top moves it");
        std::snprintf(m_prefsUi.search, sizeof(m_prefsUi.search), "autosave");
    }
    if (frame == 50) check(std::ranges::find(rects, std::string_view("pref.Autosave"), &ui::DebugRect::name) != rects.end(), "preferences: the search finds a setting of another page");
    escape(52);
    if (frame == 56) check(m_prefsUi.open && !m_prefsUi.search[0], "preferences: Escape clears the search");
    escape(58);
    if (frame == 62) {
        check(!m_prefsUi.open, "preferences: and then closes the window");
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-context (the Sandbox): what follows the selection: an icon's color by the object's kind (D-322), a component's
// first settings and More (D-323), and the Scene view's tools (D-324).
void EditorApp::debugContext(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId sprite, map, light;
    ImGuiIO& io = ImGui::GetIO();
    const auto listed = [&](std::string_view name) { return std::ranges::find(rects, name, &ui::DebugRect::name) != rects.end(); };
    const auto click = [&](u64 at, std::string_view name) {
        if (frame < at || frame > at + 5) return;
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (r == rects.end()) {
            if (frame == at) check(false, std::format("context: '{}' is on screen", name));
            return;
        }
        io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
        if (frame == at + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == at + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    if (frame == 5) {
        m_ctx.dimension = 1;
        const auto make = [&](EditorCommands::Create what) { return m_commands.create(what, scene::kNoEntity, math::vec3{}); };
        sprite = make(EditorCommands::Create::Sprite);
        m_scene.set<scene::Collider2D>(sprite, {});
        map = m_scene.create("Map");
        m_scene.set<scene::Tilemap>(map, {});
        light = m_scene.create("Lamp");
        m_scene.set<scene::Light2D>(light, {});
        m_commands.markEdit("Set Up");
        // A kind has one color: an object, its component and the assets it uses.
        const auto of = [](const reflect::TypeInfo* t) { return t ? componentKind(*t) : ObjectKind::Other; };
        const auto& r = reflect::registry();
        check(objectKind(m_scene, sprite) == ObjectKind::Sprite && of(r.get<scene::SpriteRenderer>()) == ObjectKind::Sprite && assetKind(assets::AssetType::Texture) == ObjectKind::Sprite &&
                  objectKind(m_scene, map) == ObjectKind::Tilemap && of(r.get<scene::Tilemap>()) == ObjectKind::Tilemap && objectKind(m_scene, light) == ObjectKind::Light &&
                  of(r.get<scene::Light2D>()) == ObjectKind::Light,
              "context: an object, its component and its assets are of one kind");
        m_ctx.selectOnly(sprite);
        ui::collectDebugRects(&rects);
        return;
    }
    // The Inspector: what's used most, and the rest under More.
    if (frame == 14)
        check(listed("field.SpriteRenderer.texture") && listed("field.SpriteRenderer.order") && !listed("field.SpriteRenderer.pixelsPerUnit") && !listed("field.SpriteRenderer.columns"),
              "context: a component starts with the settings used most");
    click(16, "part.More");
    if (frame == 26) {
        check(listed("field.SpriteRenderer.columns") && listed("part.Animation"), "context: More shows the others, in their parts");
        m_ctx.selectOnly(light);
    }
    // The Scene view's strip: a tool shows for what it's for, and is put away with it.
    if (frame == 32) {
        check(!listed("scene.task.brush") && !listed("scene.task.shape") && listed("scene.tool.1"), "context: a light has only the transform tools");
        m_ctx.selectOnly(sprite);
    }
    if (frame == 38) check(listed("scene.task.shape") && !listed("scene.task.brush"), "context: a collider adds Edit Shape");
    click(40, "scene.task.shape");
    if (frame == 50) {
        check(m_ctx.tileTool == kEditCollider, "context: a click on it takes it");
        m_ctx.selectOnly(map);
    }
    if (frame == 56) check(m_ctx.tileTool == kTileSelect && listed("scene.task.brush") && listed("scene.task.pick") && !listed("scene.task.shape"), "context: a tilemap has the tile tools instead");
    click(58, "scene.task.brush");
    if (frame == 68) check(m_ctx.tileTool == kTileBrush, "context: the brush paints");
    click(70, "scene.tool.1");
    if (frame == 80) {
        check(m_ctx.tileTool == kTileSelect && m_ctx.activeTool == 1, "context: a transform tool puts it away");
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-sliders (D-317; a Sandbox copy): a script's range() is a slider in the Inspector; dragging it is one undo step, and
// while playing it reaches the running script, whose own changes show.
void EditorApp::debugSliders(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId object;
    static usize before = 0;
    ImGuiIO& io = ImGui::GetIO();
    static const char* kPath = "Scripts/sliders.lua";
    // Drags the slider of a property's row: its left end is where the labels end, and the box takes 66 at the right.
    const auto drag = [&](u64 at, std::string_view name, float from, float to) {
        if (frame < at || frame > at + 6) return;
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (!check(r != rects.end(), std::format("sliders: '{}' is on screen", name))) return;
        const float x0 = r->min.x + 96.0f + 8.0f, x1 = r->max.x - 66.0f - 8.0f, t = frame < at + 3 ? from : to;
        io.AddMousePosEvent(x0 + (x1 - x0) * t, (r->min.y + r->max.y) * 0.5f);
        if (frame == at + 1) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == at + 5) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto stored = [&](std::string_view name) {
        const scene::Scripts* s = m_scene.get<scene::Scripts>(object);
        const scene::ScriptProperty* p = s ? s->entries[0].findProperty(name) : nullptr;
        return p ? p->number : -1.0;
    };
    const auto live = [&](std::string_view name) {
        for (const scene::ScriptProperty& p : m_scripts.scriptProperties(object, m_scene.get<scene::Scripts>(object)->entries[0].id))
            if (p.name == name) return p.number;
        return -1.0;
    };
    if (frame == 5) {
        std::ofstream(m_assets.absolutePath(kPath)) << "properties = { speed = range(5, 0, 20), lives = range(3, 1, 9, 1), clock = 0 }\n"
                                                       "function on_update(self, dt) properties.clock += dt end\n";
        m_ctx.assetOps.refresh();
        ui::collectDebugRects(&rects);
    }
    if (frame == 10) {
        object = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{});
        scene::addScript(m_scene, object, scene::ScriptLanguage::Lua, kPath);
        m_commands.markEdit("Add Script");
        m_ctx.selectOnly(object);
    }
    if (frame == 18) before = m_commands.undoCount();
    drag(20, "prop.speed", 0.25f, 1.0f);
    if (frame == 32)
        check(stored("speed") == 20.0 && m_commands.undoCount() == before + 1, std::format("sliders: dragging to the end sets the most, as one undo step ({})", stored("speed")));
    drag(34, "prop.lives", 0.25f, 0.6f);
    if (frame == 46) {
        const double lives = stored("lives");
        check(lives > 3.0 && lives < 9.0 && lives == std::floor(lives), std::format("sliders: a step of 1 gives whole numbers ({})", lives));
        m_commands.undo();
        m_commands.undo();
    }
    if (frame == 48) check(stored("speed") == -1.0 && stored("lives") == -1.0, "sliders: undo brings the script's own values back");
    if (frame == 50) play();
    if (frame == 70) check(live("speed") == 5.0 && live("clock") > 0.0, std::format("sliders: the running script's values are read ({})", live("clock")));
    drag(72, "prop.speed", 0.25f, 0.0f);
    if (frame == 84) {
        check(live("speed") < 0.5 && live("speed") == stored("speed"), std::format("sliders: dragging while playing reaches the running script ({})", live("speed")));
        check(live("clock") > 0.0, "sliders: and leaves its other values");
        stop();
    }
    if (frame == 92) {
        check(stored("speed") == -1.0, "sliders: Stop brings the scene's values back");
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-timeline (D-224; a Sandbox copy; with --screenshot, the Animator panel on a clip): a clip's frames are held
// longer, moved, deleted and added, and its events moved and added, on the timeline with the mouse.
void EditorApp::debugTimeline(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static std::string path;
    static usize before = 0;
    ImGuiIO& io = ImGui::GetIO();
    const AnimatorPanel* panel = nullptr;
    for (const auto& p : m_panels)
        if (std::string_view(p->id()) == "Animator") panel = static_cast<const AnimatorPanel*>(p.get());
    if (!panel) return;
    const auto over = [&](std::string_view name, float x = 0.5f, float y = 0.5f) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (r == rects.end()) check(false, std::format("timeline: '{}' is on screen", name));
        else io.AddMousePosEvent(r->min.x + (r->max.x - r->min.x) * x, r->min.y + (r->max.y - r->min.y) * y);
    };
    const auto button = [&](bool down) { io.AddMouseButtonEvent(ImGuiMouseButton_Left, down); };
    const auto click = [&](u64 at, std::string_view name, float x = 0.5f, float y = 0.5f) {
        if (frame == at || frame == at + 1) over(name, x, y);
        if (frame == at + 1) button(true);
        if (frame == at + 2) button(false);
    };
    const auto drag = [&](u64 at, std::string_view from, float x, std::string_view to, float toX) {
        if (frame == at || frame == at + 1) over(from, x);
        if (frame == at + 1) button(true);
        if (frame == at + 3) over(to, toX);
        if (frame == at + 6) button(false);
    };
    const auto text = [&] {
        std::string s = scene::framesText(panel->clip().frames);
        for (const auto& e : panel->clip().events) s += std::format(", {} {}", e.frame, e.name);
        return s;
    };
    const auto saved = [&] { // what the file says
        std::ifstream f(m_assets.absolutePath(path), std::ios::binary);
        std::vector<std::string> errors;
        return scene::parseClip(std::string(std::istreambuf_iterator<char>(f), {}), errors);
    };
    const auto expect = [&](const std::string& want, const std::string& what) {
        check(text() == want && saved() == panel->clip() && m_commands.undoCount() == before + 1,
              std::format("timeline: {}, as one undo step ({}; {} steps)", what, text(), m_commands.undoCount() - before));
        before = m_commands.undoCount();
    };
    if (frame == 5) {
        path = m_ctx.assetOps.newClip("");
        scene::AnimationClip2D clip;
        clip.texture = "Textures/tileset.png";
        clip.columns = 8;
        clip.rows = 4;
        clip.frames = {0, 1, 1, 2};
        clip.events = {{3, "land"}};
        m_ctx.assetOps.writeText(path, scene::writeClip(clip), "Edit Clip");
        m_ctx.selectedAsset = path;
        showPanel("Animator");
    }
    if (frame == 18) {
        check(panel->playing(), "timeline: a clip plays when it's opened");
        before = m_commands.undoCount();
    }
    drag(20, "timeline.block.0", 1.0f, "timeline.block.1", 1.0f);
    if (frame == 30) expect("0 0 0 1 1 2, 5 land", "dragging a frame's end holds it longer, and the event stays on its picture");
    drag(32, "timeline.block.0", 0.5f, "timeline.block.2", 1.0f);
    if (frame == 42) expect("1 1 2 0 0 0, 2 land", "dragging a frame moves it, with its event");
    drag(44, "timeline.marker.0", 0.5f, "timeline.block.0", 0.25f);
    if (frame == 54) expect("1 1 2 0 0 0, 0 land", "dragging an event moves it");
    click(56, "timeline.ruler", 0.75f);
    if (frame == 60) check(panel->frame() == 4 && !panel->playing(), std::format("timeline: a click on the ruler goes to that frame and stops ({})", panel->frame()));
    click(62, "timeline-next");
    if (frame == 66) check(panel->frame() == 5 && m_commands.undoCount() == before, "timeline: the next button goes one on, and neither is an undo step");
    click(68, "timeline.block.1");
    if (frame == 72) deleteCommand(); // the Del key: the frame, not the scene's object
    if (frame == 76) expect("1 1 0 0 0, 0 land", "Delete removes the picked frame");
    click(78, "timeline.block.0");
    click(82, "timeline-add-frame");
    click(88, "cell.5");
    if (frame == 94) {
        expect("1 1 5 0 0 0, 0 land", "a cell of the sheet goes in after the picked frame");
        io.AddKeyEvent(ImGuiKey_Escape, true);
    }
    if (frame == 95) io.AddKeyEvent(ImGuiKey_Escape, false);
    click(98, "timeline.markers", 0.6f);
    click(101, "timeline.markers", 0.6f);
    if (frame == 106) expect("1 1 5 0 0 0, 0 land, 3 event", "a double-click under the frames adds an event");
    if (frame == 107) io.AddInputCharactersUTF8("hit");
    if (frame == 109) io.AddKeyEvent(ImGuiKey_Enter, true);
    if (frame == 110) io.AddKeyEvent(ImGuiKey_Enter, false);
    if (frame == 114) {
        expect("1 1 5 0 0 0, 0 land, 3 hit", "and its name can be typed right away");
        for (int i = 0; i < 7; ++i) m_commands.undo();
    }
    if (frame == 117) {
        check(text() == "0 1 1 2, 3 land", "timeline: undo goes all the way back (" + text() + ")");
        before = m_commands.undoCount();
    }
    drag(119, "timeline.block.0", 1.0f, "timeline.block.1", 1.0f);
    if (frame == 124) {
        check(text() == "0 0 0 1 1 2, 5 land", "timeline: a drag shows its result as it goes (" + text() + ")");
        io.AddKeyEvent(ImGuiKey_Escape, true);
    }
    if (frame == 126) io.AddKeyEvent(ImGuiKey_Escape, false);
    if (frame == 130) {
        check(text() == "0 1 1 2, 3 land" && m_commands.undoCount() == before, "timeline: and Escape puts it back (" + text() + ")");
        // Frames of three sizes that stand on their feet, and the onion skin (D-225).
        const assets::AssetInfo* sheet = m_assets.find("Textures/tileset.png");
        assets::ImportSettings raw = sheet->settings;
        assets::TextureImport settings = assets::TextureImport::from(raw);
        settings.frames = {{.x = 0, .y = 48, .width = 32, .height = 16, .pivot = {0.5f, 0.0f}},
                           {.x = 32, .y = 32, .width = 16, .height = 32, .pivot = {0.5f, 0.0f}},
                           {.x = 64, .y = 48, .width = 16, .height = 16, .pivot = {0.5f, 0.0f}}};
        settings.store(raw);
        m_ctx.assetOps.writeText("Textures/tileset.png.meta", assets::metaText(sheet->guid, raw), "Sprite frames");
        scene::AnimationClip2D clip;
        clip.texture = "Textures/tileset.png";
        clip.frames = {0, 1, 2};
        m_ctx.assetOps.writeText(path, scene::writeClip(clip), "Edit Clip");
        m_ctx.onionSkin = false;
    }
    const auto shown = [&](std::string_view name) { return std::ranges::find(rects, name, &ui::DebugRect::name); };
    click(134, "timeline-play");
    click(138, "timeline-onion");
    click(142, "timeline.ruler", 0.5f);
    if (frame == 147) {
        const auto a = shown("onion.before"), now = shown("onion.now"), b = shown("onion.after");
        const bool all = a != rects.end() && b != rects.end() && now != rects.end();
        check(m_ctx.onionSkin && !panel->playing() && all, "timeline: the onion skin shows the frames before and after");
        if (all) {
            const auto near = [](float x, float y) { return std::abs(x - y) < 0.1f; };
            const auto middle = [](const ui::DebugRect& r) { return (r.min.x + r.max.x) * 0.5f; };
            check(near(a->max.y, now->max.y) && near(b->max.y, now->max.y) && near(middle(*a), middle(*now)) && near(middle(*b), middle(*now)),
                  "timeline: all standing on the same pivot");
            check(near(a->max.x - a->min.x, 2.0f * (now->max.x - now->min.x)) && near(now->max.y - now->min.y, 2.0f * (b->max.y - b->min.y)),
                  "timeline: at the same scale");
        }
    }
    click(148, "timeline-play");
    if (frame == 153) {
        check(panel->playing() && shown("onion.before") == rects.end() && shown("onion.now") != rects.end(), "timeline: and hides them while the clip plays");
        // A clip too long for the panel: the timeline goes along with the playhead.
        scene::AnimationClip2D clip;
        clip.texture = "Textures/tileset.png";
        clip.columns = 8;
        clip.rows = 4;
        clip.fps = 60.0f;
        clip.loop = false;
        clip.frames.clear();
        for (int i = 0; i < 600; ++i) clip.frames.push_back(i % 32);
        m_ctx.assetOps.writeText(path, scene::writeClip(clip), "Edit Clip");
    }
    const auto inView = [&] {
        const auto view = shown("timeline.view"), head = shown("timeline.playhead");
        return view != rects.end() && head != rects.end() && head->min.x >= view->min.x && head->max.x <= view->max.x;
    };
    click(158, "timeline-play"); // stops it
    if (frame == 162) check(!panel->playing() && panel->clip().frames.size() == 600, std::format("timeline: a clip of 600 frames opens and stops ({} frames, playing {})", panel->clip().frames.size(), panel->playing()));
    click(164, "timeline-back"); // until it's at the start, then once more: round to the last frame
    if (frame >= 168 && frame < 168 + 4 * 90 && panel->frame() != 599) click(168 + (frame - 168) / 4 * 4, "timeline-back");
    if (frame == 534) {
        check(panel->frame() == 599 && inView(), std::format("timeline: back from the start shows the last frame ({}, in view {})", panel->frame(), inView()));
    }
    click(536, "timeline-next");
    if (frame == 542) check(panel->frame() == 0 && inView(), std::format("timeline: next shows the first one again ({}, in view {})", panel->frame(), inView()));
    click(544, "timeline-play");
    // Looked at on every frame: a covered window or a screen that's asleep draws so few that the clip is over by the last one.
    // It may catch up a frame late after a slow one, but not stay behind.
    static int followed = 0, behind = 0, longest = 0;
    if (frame > 548 && panel->playing() && panel->frame() > 60) {
        if (inView()) ++followed;
        longest = std::max(longest, behind = inView() ? 0 : behind + 1);
    }
    if (frame == 700) {
        check(followed > 0 && longest < 2, std::format("timeline: and it follows while the clip plays ({} frames in view, at most {} behind)", followed, longest));
        endCheck();
    }
    rects.clear();
    ui::collectDebugRects(&rects);
}

// --debug-slicer (D-213; a Sandbox copy; with --screenshot, the panel in Shapes): the tileset is sliced by grid, a frame
// is resized, its pivot dragged, another drawn and deleted, a shape fitted and changed, each as one undo step, all with
// the mouse; then a collider added to a sprite takes the shape, and takes it again with the button.
void EditorApp::debugSlicer(u64 frame) {
    static const std::string kTexture = "Textures/tileset.png";
    static std::vector<ui::DebugRect> rects;
    static usize before = 0, sliced = 0;
    static math::vec2 from{}, to{};
    static u64 dragStart = 0;
    static scene::EntityId e = scene::kNoEntity;
    ImGuiIO& io = ImGui::GetIO();
    const auto panel = [this] {
        for (const auto& p : m_panels)
            if (std::string_view(p->id()) == "SpriteSlicer") return static_cast<SlicerPanel*>(p.get());
        return static_cast<SlicerPanel*>(nullptr);
    };
    const auto saved = [&] { return assets::TextureImport::from(m_assets.find(kTexture)->settings).frames; };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : std::string(); };
    const auto drag = [&](math::vec2 a, math::vec2 b) { // in the image's pixels, over the next 14 frames
        from = a;
        to = b;
        dragStart = frame;
    };
    const auto press = [&](const char* name, bool down) {
        for (const ui::DebugRect& r : rects)
            if (r.name == name) {
                io.AddMousePosEvent((r.min.x + r.max.x) * 0.5f, (r.min.y + r.max.y) * 0.5f);
                if (down) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
                return;
            }
        check(false, std::format("slicer: {} is on screen", name));
    };
    const auto click = [&](const char* name, u64 at) {
        if (frame == at) press(name, false);
        if (frame == at + 2) press(name, true);
        if (frame == at + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    if (dragStart && frame > dragStart) {
        const u64 k = frame - dragStart;
        const float t = std::clamp((static_cast<float>(k) - 4.0f) / 6.0f, 0.0f, 1.0f);
        const ImVec2 at = panel()->toScreen(from + (to - from) * t);
        io.AddMousePosEvent(at.x, at.y);
        if (k == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (k == 13) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (k == 14) dragStart = 0;
    }
    click("slicer/slice", 20);
    click("slicer/fit", 108);
    click("slicer/name", 205);
    // The Inspector scrolled down first, as a user would: what's clicked is under the components.
    const auto scrollDown = [&](u64 at) {
        if (frame != at && frame != at + 1) return;
        for (const ui::DebugRect& r : rects)
            if (r.name == "add") {
                io.AddMousePosEvent((r.min.x + r.max.x) * 0.5f, r.min.y - 200.0f);
                if (frame == at + 1) io.AddMouseWheelEvent(0.0f, -30.0f);
            }
    };
    scrollDown(134);
    click("add", 138);
    if (frame == 146) io.AddInputCharactersUTF8("Collider 2D"); // the menu opens in its search; the list is longer than the window
    click("add.Collider 2D", 148);
    scrollDown(166);
    click("sprite-shape", 172);
    rects.clear(); // only this frame's: a menu moves once it knows its size
    ui::collectDebugRects(&rects);
    if (frame == 5) {
        check(!panel()->open, "slicer: closed until it's opened");
        m_ctx.selectedAsset = kTexture;
        m_ctx.openSlicer();
    } else if (frame == 18) {
        before = m_commands.undoCount();
    } else if (frame == 28) {
        sliced = saved().size();
        check(sliced > 8 && sliced <= 32 && saved()[1].x == 16 && lastStep() == "Slice Sprites" && m_commands.undoCount() == before + 1,
              std::format("slicer: a 16 x 16 grid gives the tileset's {} tiles (\"{}\")", sliced, lastStep()));
        drag({8.0f, 4.0f}, {8.0f, 4.0f}); // picks the first (beside its pivot)
    } else if (frame == 44) {
        drag({16.0f, 8.0f}, {12.0f, 8.0f}); // its right edge
    } else if (frame == 60) {
        check(saved()[0].width == 12 && saved()[0].x == 0 && lastStep() == "Resize Sprite Frame",
              std::format("slicer: dragging the right edge makes it {} wide (\"{}\")", saved()[0].width, lastStep()));
        drag({6.0f, 8.0f}, {6.0f, 16.0f}); // the pivot, to the feet
    } else if (frame == 76) {
        check(std::abs(saved()[0].pivot.y) < 1e-3f && std::abs(saved()[0].pivot.x - 0.5f) < 1e-3f && lastStep() == "Move Sprite Pivot",
              std::format("slicer: the pivot goes to the feet ({:.2f}, {:.2f})", saved()[0].pivot.x, saved()[0].pivot.y));
        deleteCommand(); // the Del key: the frame, not the scene's object
    } else if (frame == 79) {
        check(saved().size() == sliced - 1 && lastStep() == "Delete Sprite Frame", std::format("slicer: Delete removes the frame ({})", saved().size()));
        drag({2.5f, 2.5f}, {13.5f, 12.5f}); // an empty place now: a new one (from the middles of pixels)
    } else if (frame == 95) {
        const assets::SpriteFrame f = saved().back();
        check(saved().size() == sliced && f.x == 2 && f.y == 2 && f.width == 12 && f.height == 11 && lastStep() == "Add Sprite Frame",
              std::format("slicer: dragging over the image makes a frame ({}, {}, {} x {})", f.x, f.y, f.width, f.height));
        panel()->mode = SlicerPanel::kShape;
    } else if (frame == 116) {
        check(saved().back().shape.size() == 4 && lastStep() == "Fit Sprite Shape",
              std::format("slicer: the shape fits the picture ({} corners)", saved().back().shape.size()));
        drag({2.0f, 2.0f}, {8.0f, 8.0f}); // the top left corner, in to the middle
    } else if (frame == 132) {
        const std::vector<math::vec2> shape = saved().back().shape;
        check(std::ranges::any_of(shape, [](math::vec2 p) { return p == math::vec2{6.0f, 6.0f}; }) && lastStep() == "Move Shape Corner",
              std::format("slicer: a corner follows the mouse (\"{}\")", lastStep()));
        // A sprite showing it, for its collider to take the shape.
        e = m_commands.createSprite(kTexture, scene::kNoEntity, math::vec3{});
        m_scene.get<scene::SpriteRenderer>(e)->firstFrame = static_cast<i32>(sliced) - 1;
        m_ctx.selectOnly(e);
    } else if (frame == 158) {
        const scene::Collider2D* c = m_scene.get<scene::Collider2D>(e);
        check(c && c->shape == scene::ColliderShape2D::Polygon && c->points.size() == 4,
              std::format("slicer: a collider added to the sprite starts as its shape ({} corners)", c ? c->points.size() : 0));
        if (scene::Collider2D* box = m_scene.get<scene::Collider2D>(e)) {
            box->shape = scene::ColliderShape2D::Box;
            box->points.clear();
            m_commands.markEdit("Change Shape");
        }
        for (const ui::DebugRect& r : rects) // the button is below the fold: scroll the Inspector down
            if (r.name == "sprite-shape") io.AddMousePosEvent((r.min.x + r.max.x) * 0.5f, io.DisplaySize.y * 0.5f);
    } else if (frame == 160) {
        io.AddMouseWheelEvent(0.0f, -50.0f);
    } else if (frame == 180) {
        const scene::Collider2D* c = m_scene.get<scene::Collider2D>(e);
        check(c && c->shape == scene::ColliderShape2D::Polygon && c->points.size() == 4 && lastStep() == "Use Sprite's Shape",
              std::format("slicer: Use Sprite's Shape gives it back (\"{}\")", lastStep()));
        while (m_commands.undoCount() > before) m_commands.undo();
    } else if (frame == 184) {
        check(saved().empty() && panel()->frames().empty(), std::format("slicer: undoing it all leaves nothing ({} frames)", saved().size()));
        for (int i = 0; i < 7; ++i) m_commands.redo(); // up to the moved corner, for the screenshot
    } else if (frame == 188) {
        check(saved().size() == sliced && saved().back().shape.size() == 4, "slicer: and redo brings it back");
        panel()->mode = SlicerPanel::kFrames;
        drag({40.0f, 8.0f}, {40.0f, 8.0f}); // picks one, to name it
    } else if (frame == 212) {
        io.AddInputCharactersUTF8("stone");
    } else if (frame == 214) {
        io.AddKeyEvent(ImGuiKey_Enter, true);
    } else if (frame == 215) {
        io.AddKeyEvent(ImGuiKey_Enter, false);
    } else if (frame == 219) {
        check(std::ranges::any_of(saved(), [](const assets::SpriteFrame& f) { return f.name == "stone"; }) && lastStep() == "Rename Sprite Frame",
              std::format("slicer: a frame takes a name (\"{}\")", lastStep()));
        endCheck();
    }
}

// --debug-profiler (D-208; with --screenshot, the panel during Play): the Sandbox plays with the panel open; its frames
// have the scopes and render passes they should, a click on a bar keeps that frame, and Record goes on.
void EditorApp::debugProfiler(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static u64 kept = 0;
    ProfilerData& data = m_profilerData;
    ImGuiIO& io = ImGui::GetIO();
    const auto panel = [this] {
        for (const auto& p : m_panels)
            if (std::string_view(p->id()) == "Profiler") return static_cast<ProfilerPanel*>(p.get());
        return static_cast<ProfilerPanel*>(nullptr);
    };
    const auto aim = [&](const char* name, float tx) {
        for (const ui::DebugRect& r : rects)
            if (r.name == name) {
                io.AddMousePosEvent(r.min.x + (r.max.x - r.min.x) * tx, (r.min.y + r.max.y) * 0.5f);
                return;
            }
        check(false, std::format("profiler: {} is on screen", name));
    };
    ui::collectDebugRects(&rects);
    if (frame == 5) {
        play(); // it brings the Game view forward: the Profiler after that
    } else if (frame == 12) {
        check(!panel()->open && data.frames.empty(), "profiler: closed and idle until it's opened");
        panel()->open = true;
        m_focusPanels = {"Profiler"};
        m_focusFrames = 2;
    } else if (frame == 95) {
        check(data.frames.size() == ProfilerData::kFrames, std::format("profiler: keeps the last 60 frames ({})", data.frames.size()));
        const ProfileFrame& f = data.frames.back().cpu;
        const auto has = [&](const char* name) {
            return std::ranges::any_of(f.entries, [&](const ProfileEntry& e) { return e.name == name; });
        };
        for (const char* name : {"Scripts (Lua)", "Physics 2D", "Animation", "Audio", "Gather the scene", "Record drawing", "Editor UI"})
            check(has(name), std::format("profiler: '{}' is in the frame", name));
        double sum = 0.0;
        for (const double ms : f.groupMs) sum += ms;
        check(f.ms > 0.0 && std::abs(sum - f.ms) < 0.01, std::format("profiler: the groups add up to the frame ({:.2f} of {:.2f} ms)", sum, f.ms));
        usize measured = 0;
        bool named = false;
        for (const ProfilerData::Frame& x : data.frames)
            if (x.gpu) {
                ++measured;
                named = std::ranges::any_of(x.gpu->passes, [](const rhi::GpuPassTime& t) { return t.name == "EditorUI"; });
            }
        if (m_device->timingsSupported())
            check(measured >= 50 && named, std::format("profiler: the GPU's passes are timed ({} of 60 frames)", measured));
        check(data.gpuMemory.textures > 0 && data.gpuMemory.textureBytes > 0 && data.gpuMemory.bufferBytes > 0 && data.processMemory > 0,
              std::format("profiler: {} textures and {} buffers are counted", data.gpuMemory.textures, data.gpuMemory.buffers));
    } else if (frame == 100 && m_options.screenshotPath.empty()) {
        aim("profiler/chart", 0.6f);
    } else if (frame == 102 || frame == 112) {
        if (m_options.screenshotPath.empty()) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    } else if (frame == 104 || frame == 114) {
        if (m_options.screenshotPath.empty()) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (frame == 108 && m_options.screenshotPath.empty()) {
        kept = data.frames.back().cpu.number;
        check(!data.record && kept < 106, std::format("profiler: a click on a bar stops recording (last frame {})", kept));
        aim("profiler/record", 0.5f);
    } else if (frame == 118 && m_options.screenshotPath.empty()) {
        check(data.record && data.frames.back().cpu.number > kept, "profiler: Record goes on");
        panel()->view = ProfilerPanel::kGpu;
    } else if (frame == 120 && m_options.screenshotPath.empty()) {
        panel()->view = ProfilerPanel::kMemory;
    } else if (frame == 122 && m_options.screenshotPath.empty()) {
        panel()->view = ProfilerPanel::kCpu;
    } else if (frame == 123 && m_options.screenshotPath.empty()) {
        aim("profiler/back", 0.5f);
    } else if (frame == 124 && m_options.screenshotPath.empty()) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    } else if (frame == 126 && m_options.screenshotPath.empty()) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (frame == 129 && m_options.screenshotPath.empty()) {
        check(!data.record, "profiler: a step back keeps the frames");
        data.record = true;
        panel()->open = false;
    } else if (frame == 132 && m_options.screenshotPath.empty()) {
        kept = data.frames.back().cpu.number;
    } else if (frame == 137 && m_options.screenshotPath.empty()) {
        check(data.frames.back().cpu.number == kept, "profiler: a closed panel records nothing");
        stop();
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear(); // this frame's, for the next one
}

// --debug-palette (D-039; with --screenshot, the palette open on "play"): what each kind of query finds, and running a
// command from it.
void EditorApp::debugPalette(u64 frame) {
    struct Found {
        std::string line;            // "C:Play | S:Player | ..." for the report
        std::vector<std::string> labels;
        std::string groups;          // one letter per result: C, S(cene object), A, D
    };
    auto query = [&](const char* q) {
        std::string_view text = q;
        int filter = 0;
        if (!text.empty() && std::strchr(">@#?", text.front())) {
            filter = static_cast<int>(std::strchr(">@#?", text.front()) - ">@#?") + 1;
            text.remove_prefix(1);
        }
        Found f;
        for (const PaletteEntry& e : paletteEntries(text, filter)) {
            const char g = "CSAD"[e.group];
            f.line += std::format("{}{}:{}", f.line.empty() ? "" : " | ", g, e.label);
            f.labels.push_back(e.label);
            f.groups += g;
        }
        if (f.line.empty()) f.line = "(nothing)";
        return f;
    };
    const auto only = [](const Found& f, char group) {
        return !f.groups.empty() && f.groups.find_first_not_of(group) == std::string::npos;
    };
    const auto has = [](const Found& f, std::string_view label) {
        return std::find(f.labels.begin(), f.labels.end(), label) != f.labels.end();
    };
    if (frame == 5) {
        openPalette();
        check(m_palette.open && !m_palette.docs.empty(),
              std::format("palette: opens, with the manual's pages ({} docs)", m_palette.docs.size()));
        const Found play = query("play");
        check(!play.labels.empty() && play.labels[0] == "Play" && has(play, "Player") && has(play, "player.lua"),
              "palette: 'play' finds the Play command first, then the Player and its files (" + play.line + ")");
        const Found coin = query("@coin");
        check(only(coin, 'S') && has(coin, "Coin (1)") && has(coin, "Coin (16)"),
              std::format("palette: '@' finds scene objects only ({} for '@coin')", coin.labels.size()));
        const Found player = query("#player");
        check(only(player, 'A') && has(player, "player.lua") && has(player, "player.png"),
              "palette: '#' finds assets only (" + player.line + ")");
        const Found lay = query(">lay");
        check(only(lay, 'C') && !lay.labels.empty() && lay.labels[0] == "Save Layout",
              "palette: '>' finds commands only, the best match first (" + lay.line + ")");
        const Found script = query("?script");
        check(only(script, 'D'), "palette: '?' finds the manual's pages only (" + script.line + ")");
        const Found none = query("zzzq");
        check(none.labels.empty(), "palette: nonsense finds nothing (" + none.line + ")");
    } else if (frame == 7) {
        for (const PaletteEntry& e : paletteEntries("play", 1))
            if (e.label == "Play") {
                e.run();
                break;
            }
        const std::string recent = m_palette.recent.empty() ? std::string() : m_palette.recent.front();
        check(m_ctx.playing && recent == "Play",
              std::format("palette: running Play plays and remembers it (playing {}, recent '{}')", m_ctx.playing, recent));
    } else if (frame == 9) {
        stop();
        openPalette();
        std::snprintf(m_palette.query, sizeof(m_palette.query), "play");
    } else if (frame == 11) {
        endCheck();
    }
}

// --debug-tabs (D-072, D-073): clicks the × drawn on the inactive FileSystem tab (where DockChrome draws it) and the
// panel closes, so ImGui's close button is really there. The first tab sits at its panel's left edge, and the splitter
// beside the Hierarchy is the one ImGui hovers. With --screenshot, the splitter is held.
// --debug-topbar (D-313): clicks the top bar's buttons and its two menus.
void EditorApp::debugTopBar(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static ImVec2 at;
    ImGuiIO& io = ImGui::GetIO();
    const auto panel = [this](std::string_view id) -> Panel* {
        for (auto& p : m_panels)
            if (id == p->id()) return p.get();
        return nullptr;
    };
    const auto floating = [&](const char* id) {
        const ImGuiWindow* w = ImGui::FindWindowByName((std::string("###") + id).c_str());
        return panel(id)->open && w && w->Active && (!w->DockNode || ImGui::DockNodeGetRootNode(w->DockNode)->ID != m_dockspace);
    };
    // Layouts in a folder of its own: the check deletes them all, and the settings folder may be the user's.
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "ayana_debug_topbar";
    const std::filesystem::path file = folder / "exported.layout";
    // Each step points at a control (move, press, release on frames of their own), then looks at what came of it.
    struct Step {
        const char* rect; // null: no click
        std::function<void()> after;
    };
    const std::vector<Step> steps = {
        {"bar.play", [&] { check(m_ctx.playing && !m_ctx.paused, "topbar: Play starts the game"); }},
        {"bar.pause", [&] { check(m_ctx.playing && m_ctx.paused, "topbar: Pause pauses it"); }},
        {"bar.play", [&] { check(!m_ctx.playing, "topbar: the same button stops it"); }},
        {"bar.pause", [&] { check(!m_ctx.playing && !m_ctx.paused, "topbar: Pause does nothing while stopped"); }},
        {"bar.search", [&] { check(m_palette.open, "topbar: the search button opens the command palette"); m_palette.open = false; }},
        {"bar.ai", [&] { check(panel("Assist")->open && panel("Assist")->tabSelected(), "topbar: the AI button shows Assist"); }},
        {"bar.history", [&] {
             const ImGuiWindow *history = ImGui::FindWindowByName("###History");
             check(floating("History") && history && std::abs(history->Size.y - 420.0f) < 2.0f,
                   "topbar: the docked History comes out in a window of its own, at its own size");
             dockPanel("History");
         }},
        {nullptr, [&] { check(!floating("History"), "topbar: it can be docked again"); panel("History")->open = false; }},
        {"bar.history", [&] { check(floating("History"), "topbar: closed, it opens in a window of its own"); }},
        {"bar.history", [&] { check(floating("History"), "topbar: and stays there when asked for again"); }},
        {"bar.layout", [&] { check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "topbar: the Layout button opens its menu"); }},
        {"menu.Tall", [&] { check(m_currentLayout == "Tall" && !floating("History"), "topbar: Tall is applied, everything docked"); requestLayout("Wide"); }},
        {nullptr, [&] { check(m_currentLayout == "Wide", "topbar: and Wide"); requestLayout("2 by 3"); }},
        {nullptr, [&] {
             const ImGuiWindow *scene = ImGui::FindWindowByName("###Scene"), *game = ImGui::FindWindowByName("###Game");
             check(m_currentLayout == "2 by 3" && panel("Scene")->tabSelected() && panel("Game")->tabSelected() &&
                       game->Pos.y > scene->Pos.y + scene->Size.y - 1.0f,
                   "topbar: 2 by 3 shows the Scene view over the Game view");
             showPanel("UiDesigner");
         }},
        {nullptr, [&] { check(m_uiWorkspace, "topbar: the UI Designer still has its workspace from there"); showPanel("Game"); }},
        {nullptr, [&] { check(!m_uiWorkspace && panel("Scene")->tabSelected(), "topbar: and the Game view leads back from it"); requestLayout("Tall"); }},
        {nullptr, [&] { check(writeLayoutFile(file) && std::filesystem::exists(file), "topbar: a layout is saved to a file");
                        check(readLayoutFile(file), "topbar: and loaded from it"); }},
        {nullptr, [&] { check(m_currentLayout == "exported" && readLayoutFile(file), "topbar: under the file's name"); }},
        {nullptr, [&] { check(m_currentLayout == "exported 2" && m_layoutStore.userLayouts().size() == 2, "topbar: loaded again, it doesn't replace the first"); }},
        {"bar.layout", [] {}},
        {"menu.Reset All Layouts...", [&] { check(m_resetAllLayouts && m_layoutStore.userLayouts().size() == 2, "topbar: Reset All Layouts asks first");
                                            io.AddKeyEvent(ImGuiKey_Escape, true); }},
        {nullptr, [&] { io.AddKeyEvent(ImGuiKey_Escape, false); check(!m_resetAllLayouts && m_layoutStore.userLayouts().size() == 2, "topbar: Escape keeps them"); m_deleteLayout = "exported"; }},
        {nullptr, [&] { check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "topbar: deleting one asks too");
                        ImGui::ClosePopupToLevel(0, true); deleteLayout("exported"); }},
        {nullptr, [&] { check(m_deleteLayout.empty() && m_layoutStore.userLayouts().size() == 1, "topbar: and it's gone"); resetAllLayouts(); }},
        {nullptr, [&] { check(m_currentLayout == "Default" && m_layoutStore.userLayouts().empty(), "topbar: a reset leaves the Default layout and no saved ones"); }},
        // The panels' dropdowns and menus (D-314).
        {nullptr, [&] {
             for (const scene::EntityId e : m_ctx.scene->all())
                 if (const auto* body = m_ctx.scene->get<scene::RigidBody2D>(e); body && body->type == physics::BodyType::Dynamic) m_ctx.selectOnly(e);
             showPanel("Inspector");
         }},
        {"combo.Dynamic", [&] { check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "menus: a dropdown opens its list"); }},
        {"menu.Kinematic", [&] {
             const auto* body = m_ctx.scene->get<scene::RigidBody2D>(m_ctx.selected);
             check(body && body->type == physics::BodyType::Kinematic && m_ctx.commands->canUndo(), "menus: picking a row sets the field, as an undo step");
             check(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "menus: and closes the list");
             m_ctx.commands->create(EditorCommands::Create::Empty);
         }},
        {"add", [&] {
             const ImGuiWindow* menu = GImGui->OpenPopupStack.Size == 1 ? GImGui->OpenPopupStack[0].Window : nullptr;
             const ImVec2 screen = ImGui::GetMainViewport()->Size;
             check(menu && menu->Pos.y >= 0.0f && menu->Pos.y + menu->Size.y <= screen.y && menu->Pos.x + menu->Size.x <= screen.x,
                   "menus: the long Add Component menu stays inside the window");
             ImGui::ClosePopupToLevel(0, true);
         }},
        {"bar.project", [&] { check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "topbar: the project button opens its menu"); }},
        {"menu.Project Settings...", [&] { const ImGuiWindow* w = ImGui::FindWindowByName("###ProjectSettings");
                                             check(w && w->Active, "topbar: Project Settings opens from it"); }},
    };
    constexpr u64 kStart = 20, kStep = 14;
    if (frame < kStart) return;
    if (frame == kStart) {
        ui::collectDebugRects(&rects);
        std::error_code ec;
        std::filesystem::remove_all(folder, ec);
        m_layoutStore.open((folder / "layouts").string());
    }
    const u64 n = (frame - kStart) / kStep, in = (frame - kStart) % kStep;
    if (n >= steps.size()) {
        ui::collectDebugRects(nullptr);
        std::error_code ec;
        std::filesystem::remove_all(folder, ec);
        endCheck();
        return;
    }
    const Step& step = steps[n];
    if (step.rect && in == 1) {
        const auto r = std::find_if(rects.rbegin(), rects.rend(), [&](const ui::DebugRect& d) { return d.name == step.rect; });
        if (!check(r != rects.rend(), std::string("topbar: ") + step.rect + " is there")) return endCheck();
        at = {(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
    }
    if (step.rect && in >= 1 && in <= 5) io.AddMousePosEvent(at.x, at.y);
    if (step.rect && in == 3) io.AddMouseButtonEvent(0, true);
    if (step.rect && in == 4) io.AddMouseButtonEvent(0, false);
    if (in == kStep - 1) step.after();
    rects.clear(); // this frame's
}

void EditorApp::debugTabs(u64 frame) {
    ImGuiIO& io = ImGui::GetIO();
    static ImVec2 at;
    const auto fileSystemOpen = [this] {
        for (auto& p : m_panels)
            if (std::string_view(p->id()) == "FileSystem") return p->open;
        return false;
    };
    if (frame == 30) {
        ImGuiWindow* w = ImGui::FindWindowByName("###FileSystem");
        const bool docked = w && w->DockNode && w->DockNode->TabBar;
        check(docked, "tabs: FileSystem is a docked tab");
        if (!docked) {
            endCheck();
            return;
        }
        ImGuiTabBar* bar = w->DockNode->TabBar;
        for (const ImGuiTabItem& t : bar->Tabs)
            if (t.Window == w) {
                const float x1 = bar->BarRect.Min.x + t.Offset + t.Width;
                at = {x1 - tabs::closeCenterFromRight(), (bar->BarRect.Min.y + bar->BarRect.Max.y) * 0.5f};
            }
        const float firstTab = bar->BarRect.Min.x + bar->Tabs[0].Offset - w->DockNode->Pos.x;
        check(fileSystemOpen(), "tabs: FileSystem starts open");
        check(firstTab >= 0.0f && firstTab <= 4.0f,
              std::format("tabs: the first tab starts at the panel's left edge ({:.1f} pt in)", firstTab));
    } else if (frame >= 31 && frame <= 36) {
        io.AddMousePosEvent(at.x, at.y);
        if (frame == 33) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 34) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (frame == 40) {
        check(!fileSystemOpen(), "tabs: clicking the × on an inactive tab closes it");
        // Then the splitter between the Hierarchy and its neighbour (D-073): hover it, then hold it.
        ImGuiWindow* h = ImGui::FindWindowByName("###Hierarchy");
        ImGuiDockNode* split = h && h->DockNode ? h->DockNode->ParentNode : nullptr;
        check(split != nullptr, "tabs: the Hierarchy is docked beside another panel");
        if (!split) {
            endCheck();
            return;
        }
        const ImGuiDockNode* a = split->ChildNodes[0];
        at = {a->Pos.x + a->Size.x + 3.0f, a->Pos.y + a->Size.y * 0.5f};
    } else if (frame > 40 && frame <= 70) {
        io.AddMousePosEvent(at.x, at.y);
        ImGuiWindow* h = ImGui::FindWindowByName("###Hierarchy");
        ImGuiDockNode* split = h && h->DockNode ? h->DockNode->ParentNode : nullptr;
        if (frame == 55 && split && split->HostWindow) {
            const int nodeId = static_cast<int>(split->ID);
            const ImGuiID id = ImHashStr("##Splitter", 0, ImHashData(&nodeId, sizeof(nodeId), split->HostWindow->ID));
            check(GImGui->HoveredId != 0 && GImGui->HoveredId == id,
                  std::format("tabs: the pointer over the gap hovers the dock splitter (hovered {}, ours {})",
                              GImGui->HoveredId != 0, GImGui->HoveredId == id));
        }
        if (frame == 60) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 61) endCheck();
    }
}

// --debug-inspector (D-084): the Player's Position fields behave like an editor's. A click types into X (digits
// don't trigger shortcuts), Tab moves to the next field, Enter commits, each edit is one undo step, and dragging Y
// scrubs it. Then Add Component gives a sprite a Character Controller 2D and what it needs.
void EditorApp::debugInspector(u64 frame) {
    static std::vector<std::pair<ImVec2, ImVec2>> rects;
    static std::vector<std::pair<ImVec2, ImVec2>> fields;
    static float startY = 0.0f;
    static scene::EntityId player = scene::kNoEntity;
    ImGuiIO& io = ImGui::GetIO();
    const auto position = [this] { return m_scene.transform(player).position; };
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.005f; };
    const auto center = [](const std::pair<ImVec2, ImVec2>& r) {
        return ImVec2{(r.first.x + r.second.x) * 0.5f, (r.first.y + r.second.y) * 0.5f};
    };
    const auto click = [&](int field, int phase) {
        const ImVec2 c = center(fields[static_cast<usize>(field)]);
        io.AddMousePosEvent(c.x, c.y);
        if (phase == 1) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (phase == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto key = [&](ImGuiKey k, int phase) { io.AddKeyEvent(k, phase == 1); };
    if (frame == 8) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        check(player != scene::kNoEntity, "inspector: the Sandbox has a Player");
        if (player == scene::kNoEntity) {
            endCheck();
            return;
        }
        m_ctx.selectOnly(player);
        ui::collectDragFieldRects(&rects);
    }
    if (player == scene::kNoEntity) return;
    if (frame == 20) rects.clear(); // the next frame's fields only
    if (frame == 22) {
        fields = rects;
        ui::collectDragFieldRects(nullptr);
        startY = position().y;
        check(fields.size() >= 3, std::format("inspector: the Player's card has number fields ({})", fields.size()));
        if (fields.size() < 3) endCheck();
    }
    if (fields.size() < 3) return;
    // One click on X: it types, no double click needed.
    if (frame == 24) click(0, 0);
    if (frame == 25) click(0, 1);
    if (frame == 27) click(0, 2);
    if (frame == 30) check(io.WantTextInput, "inspector: one click on a number starts typing");
    if (frame == 31)
        for (const char ch : std::string("12.5")) io.AddInputCharacter(static_cast<unsigned>(ch));
    if (frame == 34) key(ImGuiKey_Tab, 1);
    if (frame == 35) key(ImGuiKey_Tab, 0);
    if (frame == 39) {
        check(near(position().x, 12.5f), std::format("inspector: X takes the typed 12.5 ({:.2f})", position().x));
        check(io.WantTextInput, "inspector: Tab moves on to Y, still typing");
        check(m_ctx.is2D(), "inspector: typed digits don't switch the view (still 2D)");
    }
    if (frame == 40)
        for (const char ch : std::string("3.25")) io.AddInputCharacter(static_cast<unsigned>(ch));
    if (frame == 43) key(ImGuiKey_Enter, 1);
    if (frame == 44) key(ImGuiKey_Enter, 0);
    if (frame == 50)
        check(near(position().y, 3.25f) && !io.WantTextInput,
              std::format("inspector: Enter commits Y 3.25 and stops typing ({:.2f})", position().y));
    // Undo restores one edit at a time.
    if (frame == 52) m_commands.undo();
    if (frame == 54) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        check(near(position().x, 12.5f) && near(position().y, startY) && m_ctx.selected == player,
              std::format("inspector: one undo takes back Y only and keeps the selection (X {:.2f}, Y {:.2f})",
                          position().x, position().y));
    }
    // Dragging Y changes it without entering text.
    if (frame == 56) click(1, 0);
    if (frame == 57) click(1, 1);
    if (frame >= 58 && frame <= 66) {
        const ImVec2 c = center(fields[1]);
        io.AddMousePosEvent(c.x + static_cast<float>(frame - 57) * 8.0f, c.y);
    }
    if (frame == 68) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (frame == 72)
        check(position().y > startY + 1.0f && !io.WantTextInput,
              std::format("inspector: dragging Y scrubs it without typing ({:.2f}, was {:.2f})", position().y, startY));
    // A character controller brings the body and collider it needs (D-215), as one step.
    static std::vector<ui::DebugRect> buttons;
    static scene::EntityId walker = scene::kNoEntity;
    static usize before = 0;
    const auto clickOn = [&](const char* name, u64 at) {
        if (frame == at || frame == at + 2) {
            const auto r = std::ranges::find(buttons, name, &ui::DebugRect::name);
            check(r != buttons.end(), std::format("inspector: {} is there to click", name));
            if (r != buttons.end()) io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
            if (frame == at + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        }
        if (frame == at + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    // The Inspector scrolled down first, as a user would: Add Component is under the last component.
    if (frame == 76 || frame == 77)
        if (const auto add = std::ranges::find(buttons, "add", &ui::DebugRect::name); add != buttons.end()) {
            io.AddMousePosEvent((add->min.x + add->max.x) * 0.5f, add->min.y - 200.0f);
            if (frame == 77) io.AddMouseWheelEvent(0.0f, -30.0f);
        }
    clickOn("add", 80);
    // Typed into the menu's search, as a long list runs past a short window's edge.
    if (frame == 88) io.AddInputCharactersUTF8("Character Controller");
    clickOn("add.Character Controller 2D", 92);
    if (frame == 74) {
        walker = m_commands.createSprite("Textures/tileset.png", scene::kNoEntity, math::vec3{});
        m_ctx.selectOnly(walker);
    }
    if (frame == 79 || frame == 118) before = m_commands.undoCount();
    if (frame == 102) {
        const auto* body = m_scene.get<scene::RigidBody2D>(walker);
        const auto* collider = m_scene.get<scene::Collider2D>(walker);
        const auto* sprite = m_scene.get<scene::SpriteRenderer>(walker);
        const render::CachedTexture* texture = sprite && m_ctx.textures ? m_ctx.textures->get(sprite->texture) : nullptr;
        check(m_scene.has<scene::CharacterController2D>(walker) && body && body->type == physics::BodyType::Kinematic,
              "inspector: adding a Character Controller 2D adds a Kinematic Rigidbody 2D");
        check(collider && texture && collider->shape == scene::ColliderShape2D::Capsule &&
                  collider->size == scene::spriteRect(*sprite, *texture).size,
              "inspector: and a capsule the size of the sprite");
        check(m_commands.undoCount() == before + 1, std::format("inspector: as one undo step ({})", m_commands.undoCount() - before));
        if (const auto add = std::ranges::find(buttons, "add", &ui::DebugRect::name); add != buttons.end())
            io.AddMousePosEvent((add->min.x + add->max.x) * 0.5f, io.DisplaySize.y * 0.5f);
    }
    if (frame == 104) io.AddMouseWheelEvent(0.0f, -50.0f); // the new card, for the screenshot
    // A camera follow brings a 2D camera and picks the player (D-218).
    if (frame == 112) {
        walker = m_commands.createSprite("Textures/coin.png", scene::kNoEntity, math::vec3{});
        m_ctx.selectOnly(walker);
    }
    clickOn("add", 120);
    if (frame == 128) io.AddInputCharactersUTF8("Camera Follow");
    clickOn("add.Camera Follow 2D", 132);
    if (frame <= 142) buttons.clear(); // only this frame's
    if (frame >= 74 && frame <= 142) ui::collectDebugRects(&buttons);
    if (frame == 142) {
        const auto* follow = m_scene.get<scene::CameraFollow2D>(walker);
        const auto* camera = m_scene.get<scene::CameraComponent>(walker);
        check(follow && camera && camera->mode == scene::CameraComponent::Mode::Orthographic2D &&
                  m_scene.exists(follow->target) && m_scene.name(follow->target) == "Player",
              "inspector: adding a Camera Follow 2D adds a 2D camera and follows the Player");
        check(m_commands.undoCount() == before + 1, std::format("inspector: as one undo step too ({})", m_commands.undoCount() - before));
        ui::collectDebugRects(nullptr);
    }
    // A 2D object's Transform is X, Y, one rotation and scale, unless more is set (D-226).
    const auto rows = [&] { // how many fields each of the first three rows has
        std::string s;
        for (usize i = 0, row = 0; i < rects.size() && row < 3; ++row) {
            const float y = rects[i].first.y;
            int n = 0;
            for (; i < rects.size() && std::abs(rects[i].first.y - y) < 1.0f; ++i) ++n;
            s += std::to_string(n);
        }
        return s;
    };
    const auto count = [&](u64 at, const char* want, const char* what) {
        if (frame == at) rects.clear(); // the next frame's fields only
        if (frame == at + 1) check(rows() == want, std::format("inspector: {} ({} fields in its rows)", what, rows()));
    };
    if (frame == 144) {
        m_ctx.selectOnly(player);
        ui::collectDragFieldRects(&rects);
    }
    count(150, "212", "a 2D object's Transform has X and Y, one rotation, and scale X and Y");
    if (frame == 152) {
        fields = rects;
        before = m_commands.undoCount();
    }
    if (frame >= 153 && frame <= 155) click(2, static_cast<int>(frame - 153));
    if (frame == 158)
        for (const char ch : std::string("30")) io.AddInputCharacter(static_cast<unsigned>(ch));
    if (frame == 160) key(ImGuiKey_Enter, 1);
    if (frame == 161) key(ImGuiKey_Enter, 0);
    if (frame == 165) {
        const math::vec3 e = math::toEuler(m_scene.transform(player).rotation);
        check(near(math::degrees(e.z), 30.0f) && near(e.x, 0.0f) && near(e.y, 0.0f) && m_commands.undoCount() == before + 1,
              std::format("inspector: typing a rotation turns it, as one undo step ({:.2f})", math::degrees(e.z)));
        m_scene.transform(player).position.z = 1.0f;
    }
    count(168, "333", "with a Z set, all the axes show");
    if (frame == 170) {
        m_scene.transform(player).position.z = 0.0f;
    }
    count(172, "333", "and stay when Z is 0 again, as a drag may pass through it");
    if (frame == 174) {
        m_scene.set<scene::MeshRenderer>(walker, {});
        m_scene.remove<scene::CameraFollow2D>(walker);
        m_scene.remove<scene::CameraComponent>(walker);
        m_ctx.selectOnly(walker);
    }
    count(178, "333", "and for a 3D object they always do");
    if (frame == 180) m_ctx.selectOnly(player);
    count(184, "212", "the 2D layout is back once the object is selected again");
    // Show All Axes, in the Transform's menu.
    if (frame == 186) ui::collectDebugRects(&buttons);
    clickOn("header.more", 188);
    clickOn("menu.Show All Axes", 196);
    count(204, "333", "Show All Axes shows them all");
    clickOn("header.more", 208);
    clickOn("menu.Show All Axes", 216);
    count(224, "212", "and again brings the 2D layout back");
    // Two objects at once: what's typed goes to both, and the rest of each stays its own.
    static scene::EntityId second = scene::kNoEntity;
    if (frame == 228) {
        second = m_commands.createSprite("Textures/coin.png", scene::kNoEntity, math::vec3{-4.0f, 6.0f, 0.0f});
        m_scene.transform(second).scale = {2.0f, 3.0f, 1.0f};
        m_ctx.selectOnly(player);
        m_ctx.selection = {player, second};
        startY = position().y;
    }
    count(234, "212", "two 2D objects show the 2D layout");
    const auto type = [&](u64 at, int field, const char* text) {
        if (frame == at) {
            fields = rects;
            before = m_commands.undoCount();
        }
        if (frame > at && frame <= at + 3) click(field, static_cast<int>(frame - at - 1));
        if (frame == at + 6)
            for (const char* c = text; *c; ++c) io.AddInputCharacter(static_cast<unsigned>(*c));
        if (frame == at + 8) key(ImGuiKey_Enter, 1);
        if (frame == at + 9) key(ImGuiKey_Enter, 0);
    };
    const auto told = [&] {
        const scene::Transform &a = m_scene.transform(player), &b = m_scene.transform(second);
        return std::format("({:.2f} {:.2f}) and ({:.2f} {:.2f}), scale ({:.2f} {:.2f})", a.position.x, a.position.y, b.position.x,
                           b.position.y, b.scale.x, b.scale.y);
    };
    if (frame >= 186) buttons.clear();
    type(236, 0, "7");
    if (frame == 250)
        check(near(position().x, 7.0f) && near(position().y, startY) && near(m_scene.transform(second).position.x, 7.0f) &&
                  near(m_scene.transform(second).position.y, 6.0f) && m_commands.undoCount() == before + 1,
              "inspector: X typed for two objects leaves each its own Y, as one undo step: " + told());
    type(252, 4, "5"); // scale Y
    if (frame == 266)
        check(near(m_scene.transform(player).scale.y, 5.0f) && near(m_scene.transform(second).scale.y, 5.0f) &&
                  near(m_scene.transform(second).scale.x, 2.0f),
              "inspector: so does a scale: " + told());
    if (frame == 268) {
        ui::collectDragFieldRects(nullptr);
        ui::collectDebugRects(nullptr);
        endCheck();
    }
}

// --debug-menus (STYLE.md 6, D-315; with --screenshot, --frames 60): right-clicks the Hierarchy's first object and hovers
// its Prefab row, so a context menu and its open submenu show; then uses the Hierarchy's, a property's, a component's
// and the Scene view's menus, and the commands that place objects, each one undo step.
void EditorApp::debugMenus(u64 frame) {
    ImGuiIO& io = ImGui::GetIO();
    static std::vector<ui::DebugRect> rects;
    static scene::EntityId first, parent;
    static usize before = 0;
    static ImVec2 at{};
    static bool known = false;
    const auto near = [](math::vec3 a, math::vec3 b) { return math::length(a - b) < 0.001f; };
    const auto button = [&](int which, u64 start) { // at `at`, kept there against the real cursor
        if (frame >= start && frame <= start + 5 && known) io.AddMousePosEvent(at.x, at.y);
        if (frame == start + 2) io.AddMouseButtonEvent(which, true);
        if (frame == start + 4) io.AddMouseButtonEvent(which, false);
    };
    const auto choose = [&](u64 start, std::string_view name) {
        if (frame == start) {
            const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
            known = check(r != rects.end(), std::format("menus: '{}' is on screen", name));
            if (known) at = {(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
        }
        button(ImGuiMouseButton_Left, start);
    };
    const auto rightClick = [&](u64 start, ImVec2 where) {
        if (frame == start) {
            at = where;
            known = true;
        }
        button(ImGuiMouseButton_Right, start);
    };
    const auto position = [&](scene::EntityId e) { return m_scene.worldMatrix(e).cols[3].xyz(); };
    const auto oneStep = [&](bool ok, const char* what) {
        check(ok && m_commands.undoCount() == before + 1, std::format("menus: {}, as one undo step ({})", what, m_commands.undoCount() - before));
        before = m_commands.undoCount();
    };

    ImVec2 row{};
    if (frame == 20) ui::collectDebugRects(&rects);
    if (frame == 30) {
        const ImGuiWindow* w = ImGui::FindWindowByName("###Hierarchy");
        if (!check(w != nullptr, "menus: the Hierarchy is open")) {
            endCheck();
            return;
        }
        const ImRect r = w->ContentRegionRect;
        // The second row: the first object (the first row is the scene itself, which has no context menu).
        row = {r.Min.x + 90.0f, r.Min.y + metrics().fieldHeight + 16.0f + metrics().rowHeight};
    }
    rightClick(30, row);
    if (frame == 38) {
        first = m_ctx.selected;
        const auto r = std::ranges::find(rects, std::string_view("menu.Prefab"), &ui::DebugRect::name);
        known = check(r != rects.end() && m_scene.exists(first), "menus: a right click selects the object and opens its menu");
        if (known) at = {(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
    }
    if (frame >= 38 && frame <= 60 && known) io.AddMousePosEvent(at.x, at.y);
    if (frame == 48)
        check(GImGui->OpenPopupStack.Size == 2, std::format("menus: hovering Prefab opens its submenu ({} open)", GImGui->OpenPopupStack.Size));
    if (frame == 61) before = m_commands.undoCount();
    choose(62, "menu.Empty Parent");
    if (frame == 72) {
        parent = m_scene.parent(first);
        oneStep(m_scene.exists(parent) && m_ctx.selected == parent && near(position(parent), position(first)), "Empty Parent puts the object in a new one where it stands");
        m_commands.undo();
    }
    if (frame == 74) {
        check(!m_scene.exists(m_scene.parent(first)), "menus: undo takes the parent away");
        m_ctx.selectOnly(first);
        before = m_commands.undoCount();
        m_commands.moveToView();
    }
    if (frame == 76) {
        const math::vec3 want = m_commands.spawnPoint(), p = position(first);
        oneStep(std::abs(p.x - want.x) < 0.01f && std::abs(p.y - want.y) < 0.01f, "Move to View brings the object into view");
        m_scene.transform(first).position = {1.3f, 0.7f, 0.0f};
        m_commands.markEdit("Place");
    }
    if (frame == 78) {
        before = m_commands.undoCount();
        m_commands.moveToGrid();
    }
    if (frame == 80) {
        const math::vec3 p = position(first);
        const auto on = [&](float v) { return std::abs(v / m_ctx.snapMove - std::round(v / m_ctx.snapMove)) < 0.001f; };
        oneStep(on(p.x) && on(p.y) && math::length(p - math::vec3{1.3f, 0.7f, p.z}) <= m_ctx.snapMove, "Move to Closest Grid Point lands on the grid");
        m_commands.resetTransform(EditorCommands::ResetPart::Position);
    }
    if (frame == 82) {
        oneStep(near(m_scene.transform(first).position, {}), "Reset Position");
        m_scene.transform(first).scale = {3.0f, 2.0f, 1.0f};
        m_commands.markEdit("Scale");
    }
    // A property's menu: its label is left of its fields.
    const auto label = [&](std::string_view name) {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        return check(r != rects.end(), std::format("menus: '{}' is on screen", name)) ? ImVec2{r->min.x + 6.0f, (r->min.y + r->max.y) * 0.5f} : ImVec2{};
    };
    if (frame == 86) before = m_commands.undoCount();
    rightClick(88, frame == 88 ? label("field.Transform.scale") : ImVec2{});
    choose(96, "menu.Reset");
    if (frame == 104) {
        oneStep(near(m_scene.transform(first).scale, {1.0f, 1.0f, 1.0f}), "a property's Reset gives it its default");
        m_scene.transform(first).scale = {4.0f, 5.0f, 1.0f};
        m_commands.markEdit("Scale");
    }
    // A component's menu, from a right click on its header.
    rightClick(108, frame == 108 ? label("header.Transform") : ImVec2{});
    choose(116, "menu.Copy Component");
    if (frame == 124) {
        check(m_ctx.componentClip.type && m_ctx.componentClip.type->name == "Transform", "menus: Copy Component copies it");
        m_scene.transform(first).scale = {1.0f, 1.0f, 1.0f};
        m_commands.markEdit("Scale");
    }
    if (frame == 126) before = m_commands.undoCount();
    rightClick(128, frame == 128 ? label("header.Transform") : ImVec2{});
    choose(136, "menu.Paste Component Values");
    if (frame == 144) oneStep(near(m_scene.transform(first).scale, {4.0f, 5.0f, 1.0f}), "Paste Component Values brings them back");
    // The Scene view: a right click opens the menu, a drag with the right button turns or pans the view.
    const ImGuiWindow* view = ImGui::FindWindowByName("###Scene");
    const ImVec2 middle = view ? ImVec2{view->Pos.x + view->Size.x * 0.5f, view->Pos.y + view->Size.y * 0.5f} : ImVec2{};
    const auto listed = [&](std::string_view name) { return std::ranges::find(rects, name, &ui::DebugRect::name) != rects.end(); };
    rightClick(148, middle);
    if (frame == 158) check(listed("menu.Move to Closest Grid Point"), "menus: a right click in the Scene view opens its menu");
    if (frame == 159) ImGui::ClosePopupsOverWindow(nullptr, false);
    if (frame == 166) {
        check(!listed("menu.Move to Closest Grid Point"), "menus: which closes");
        m_commands.selectAll();
        const usize all = m_ctx.selectedEntities().size();
        m_ctx.selectOnly(first);
        m_commands.invertSelection();
        check(all == m_scene.all().size() && m_ctx.selectedEntities().size() == all - 1 && !m_ctx.isSelected(first), "menus: Select All and Invert Selection");
        m_commands.deselectAll();
        check(!m_commands.hasSelection(), "menus: Deselect All");
        // References are found through any component's fields.
        const scene::EntityId follower = m_scene.create("Follower");
        scene::CameraFollow2D follow;
        follow.target = first;
        m_scene.set(follower, follow);
        check(std::ranges::count(objectsPointingTo(m_scene, first), follower) == 1,
              "menus: Find References In Scene finds who points to an object");
        check(objectsUsing(m_ctx, "Textures/none.png").empty(), "menus: and nothing for an asset that isn't used");
        m_imgui->setWindows(true); // panels can be windows of their own: a menu still isn't one (D-320)
    }
    if (frame == 170) {
        const ImGuiWindow* w = ImGui::FindWindowByName("###Hierarchy");
        const ImRect r = w->ContentRegionRect;
        row = {r.Min.x + 90.0f, r.Min.y + metrics().fieldHeight + 16.0f + metrics().rowHeight * 6.0f}; // too low for all of it
    }
    rightClick(170, row);
    if (frame == 182) {
        const ImGuiWindow* menu = GImGui->OpenPopupStack.Size > 0 ? GImGui->OpenPopupStack[0].Window : nullptr;
        const ImGuiViewport* main = ImGui::GetMainViewport();
        check(menu && menu->Viewport == main && menu->Pos.y >= main->Pos.y && menu->Pos.y + menu->Size.y <= main->Pos.y + main->Size.y,
              "menus: a long menu low in the window stays inside it");
        ImGui::ClosePopupsOverWindow(nullptr, false);
    }
    if (frame == 184) {
        m_imgui->setWindows(m_ctx.panelWindows);
        ui::collectDebugRects(nullptr);
        endCheck();
    }
    rects.clear();
}

// --debug-filesystem (the Sandbox; it adds Source/): the panel lists project.ayana and Assets/ and hides .meta
// sidecars. New C++ Behaviour brings the panel forward with Source/<Name>.cpp selected and visible (with --screenshot,
// the revealed file).
void EditorApp::debugFileSystem(u64 frame) {
    FileSystemPanel* panel = nullptr;
    for (auto& p : m_panels)
        if (auto* f = dynamic_cast<FileSystemPanel*>(p.get())) panel = f;
    if (frame == 5) check(panel != nullptr, "filesystem: the panel exists");
    if (!panel) {
        if (frame == 5) endCheck();
        return;
    }
    const auto has = [panel](std::string_view rel) {
        const auto& rows = panel->visibleRows();
        return std::find(rows.begin(), rows.end(), rel) != rows.end();
    };
    const auto anyMeta = [panel] {
        for (const std::string& r : panel->visibleRows())
            if (r.size() > 5 && r.ends_with(".meta")) return true;
        return false;
    };
    if (frame == 5) {
        check(panel->open && has("project.ayana") && has("Assets"),
              std::format("filesystem: lists project.ayana and Assets ({} rows)", panel->visibleRows().size()));
        check(!anyMeta(), "filesystem: hides .meta files");
        const std::string name = createCppBehaviour("Lantern");
        check(name == "Lantern", "filesystem: New C++ Behaviour makes Source/" + name + ".cpp");
    } else if (frame == 12) {
        check(panel->selected() == "Source/Lantern.cpp" && has(panel->selected()) && has("Source/CMakeLists.txt") &&
                  panel->tabSelected(),
              std::format("filesystem: the new file is selected and shown, its folder open, the panel in front ('{}', "
                          "shown {}, Source open {}, in front {})",
                          panel->selected(), has(panel->selected()), has("Source/CMakeLists.txt"), panel->tabSelected()));
    } else if (frame == 13) {
        endCheck();
    }
}

// --debug-assets (the Sandbox): the Assets panel's operations: New Folder, Rename, New Scene inside it, opening the
// scene, and Reimport.
void EditorApp::debugAssets(u64 frame) {
    namespace fs = std::filesystem;
    EditorContext::AssetOps& ops = m_ctx.assetOps;
    auto exists = [this](const char* p) { return m_assets.find(p) != nullptr; };
    switch (frame) {
    case 10: {
        const std::string error = ops.newFolder("");
        check(error.empty() && exists("New Folder"), "assets: New Folder makes 'New Folder' ('" + error + "')");
        break;
    }
    case 11: {
        const std::string error = ops.rename("New Folder", "Tmp Folder");
        check(error.empty() && exists("Tmp Folder") && !exists("New Folder"),
              "assets: Rename makes it 'Tmp Folder' ('" + error + "')");
        break;
    }
    case 12: {
        const std::string error = ops.newScene("Tmp Folder");
        check(error.empty() && exists("Tmp Folder/New Scene.scene"),
              "assets: New Scene makes 'Tmp Folder/New Scene.scene' ('" + error + "')");
        check(!m_commands.dirty(), "assets: file operations leave the open scene saved");
        break;
    }
    case 13: m_ctx.openSceneAsset("Tmp Folder/New Scene.scene"); break;
    case 14:
        check(m_ctx.sceneFile == "New Scene.scene" && m_scene.size() == 2,
              std::format("assets: it opens as a new scene's 2 objects ('{}', {})", m_ctx.sceneFile, m_scene.size()));
        break;
    case 15: ops.reimport({}); break;
    case 16: {
        std::error_code ec;
        fs::remove_all(m_assets.absolutePath("Tmp Folder"), ec);
        ops.refresh();
        check(!exists("Tmp Folder"), "assets: a refresh sees the folder gone");
        break;
    }
    case 17: endCheck(); break;
    default: break;
    }
}

} // namespace ayana::editor
