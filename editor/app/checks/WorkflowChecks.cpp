// Checks of what people do in the panels (D-326): each is a list of steps, a few frames apart, that click and drag what's on
// screen by the name it gave ui::debugRect. `--debug-<name>` runs one on a copy of the Sandbox.
#include "../../panels/Panel.h"
#include "../../panels/BehaviorPanel.h"
#include "../../panels/CodePanel.h"
#include "../../panels/ConsolePanel.h"
#include "../../panels/AssistPanel.h"
#include "../../panels/FlowPanel.h"
#include "../../panels/MaterialGraphPanel.h"
#include "../../panels/TimelinePanel.h"
#include "../EditorApp.h"
#include "../References.h"
#include "assist/AssistSession.h"
#include "flow/FlowScript.h"
#include "../TabLayout.h"
#include "../UiKinds.h"
#include "../Widgets.h"

#include <ayana/render/TerrainCache.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scene/Shape2D.h>
#include <ayana/scene/Terrain3D.h>
#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>
#include <ayana/scene/Animation2D.h>

#include "../CodeTheme.h"
#include "../Fonts.h"

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <thread>

namespace ayana::editor {

namespace {

struct Workflow {
    std::vector<std::pair<int, std::function<void()>>> steps; // frames to wait before it, what it does
    std::vector<ui::DebugRect> rects;                         // what was on screen last frame
    usize at = 0;
    int waited = 0;
    bool started = false;
    std::function<bool()> ready; // what the next step waits for, up to 20 seconds
    std::chrono::steady_clock::time_point since;

    void until(std::function<bool()> what) {
        then(1, [this, what] {
            ready = what;
            since = std::chrono::steady_clock::now();
        });
    }
    void then(int frames, std::function<void()> run) { steps.emplace_back(frames, std::move(run)); }
    const ui::DebugRect* find(std::string_view name) const {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        return r == rects.end() ? nullptr : &*r;
    }
    bool move(std::string_view name, float x = 0.5f, float y = 0.5f) {
        const ui::DebugRect* r = find(name);
        if (r) ImGui::GetIO().AddMousePosEvent(r->min.x + (r->max.x - r->min.x) * x, r->min.y + (r->max.y - r->min.y) * y);
        return r != nullptr;
    }
    // False once every step has run.
    bool tick() {
        if (ready) {
            if (!ready() && std::chrono::steady_clock::now() - since < std::chrono::seconds(40)) {
                rects.clear();
                return true;
            }
            ready = nullptr;
        }
        if (at < steps.size() && ++waited >= steps[at].first) {
            waited = 0;
            steps[at++].second();
        }
        rects.clear();
        return at < steps.size();
    }
};
Workflow g_flow;

constexpr std::string_view kChecks[] = {"scene-editing", "view-navigation", "selection", "first-steps", "browse", "engine-assets", "about", "asset-info", "move-assets", "edit-files", "create-all", "shortcuts", "console-search", "shading", "git", "packages", "extensions", "workbench", "gameplay", "graph", "assist-type", "project-settings", "scroll-tabs", "cutscene", "ground", "material-graph", "behavior", "flow-files", "flow", "flow-watch", "flow-own", "flow-assist", "scroll-files", "startup", "open-scripts", "opening", "prepare", "code-look", "code", "code-search", "code-assist", "maps", "tile-grids", "spine", "shapes", "cloth", "network"};

} // namespace

bool EditorApp::isWorkflowCheck(std::string_view name) { return std::ranges::find(kChecks, name) != std::end(kChecks); }

void EditorApp::debugWorkflow() {
    static Workflow& w = g_flow; // static: the steps use it without capturing it, which MSVC asks for otherwise
    if (m_timer.frameIndex() < 5) return;
    if (w.started) {
        if (!w.tick()) {
            ui::collectDebugRects(nullptr);
            endCheck();
        }
        return;
    }
    w.started = true;
    ui::collectDebugRects(&w.rects);
    ImGui::GetIO().KeyRepeatDelay = 3600.0f; // a key is held for two frames, which on a slow machine is long enough to repeat
    const std::string name = m_options.workflow;
    const auto expect = [this, name](bool ok, std::string_view what) { check(ok, std::format("{}: {}", name, what)); };
    const auto button = [](ImGuiMouseButton b, bool down) { ImGui::GetIO().AddMouseButtonEvent(b, down); };
    const auto hover = [expect](const std::string& what, float x = 0.5f, float y = 0.5f) {
        w.then(3, [expect, what, x, y] {
            if (!w.move(what, x, y)) expect(false, std::format("'{}' is on screen", what));
        });
    };
    const auto click = [hover, button](const std::string& what, ImGuiMouseButton b = ImGuiMouseButton_Left) {
        hover(what);
        w.then(2, [button, b] {
            ImGui::GetIO().MouseClickedTime[b] = -10.0; // apart from an earlier click here
            button(b, true);
        });
        w.then(2, [button, b] { button(b, false); });
    };
    const auto doubleClick = [click, button](const std::string& what) {
        click(what);
        w.then(1, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(1, [button] { button(ImGuiMouseButton_Left, false); });
    };
    const auto drag = [hover, button](const std::string& from, const std::string& to, float x = 0.5f, float y = 0.5f) {
        hover(from, 0.5f, 0.15f); // near its top: a tile can be cut off by the panel's edge
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        hover(to, x, y);
        hover(to, x, y);
        w.then(3, [button] { button(ImGuiMouseButton_Left, false); });
    };
    // Turns the wheel over `list` until `what` can be seen.
    const auto scrollTo = [hover](const std::string& what, const std::string& list, float wheel) {
        hover(list);
        for (int i = 0; i < 8; ++i)
            w.then(4, [what, wheel] {
                const ui::DebugRect* r = w.find(what);
                if (!r || r->max.y - r->min.y < 40.0f) ImGui::GetIO().AddMouseWheelEvent(0.0f, wheel);
            });
        w.then(6, [] {});
    };
    const auto folder = [this](const std::string& path) {
        w.then(2, [this, path] {
            showPanel("Assets");
            m_ctx.assetsFolderRequest = path;
        });
        w.then(4, [] {}); // its tab comes to the front
    };

    if (name == "browse") {
        static std::vector<std::string> opened; // files handed to other apps, which a check doesn't start
        m_ctx.openFile = [](const std::string& path) { opened.push_back(std::filesystem::path(path).filename().string()); };
        folder("Scripts");
        doubleClick("asset.Scripts/coin.lua");
        w.then(3, [expect] { expect(opened == std::vector<std::string>{"coin.lua"}, "a double click opens a script"); });
        folder("Textures");
        doubleClick("asset.Textures/coin.png");
        w.then(3, [expect] { expect(opened.size() == 2 && opened.back() == "coin.png", "and an image"); });
        folder("Fonts");
        doubleClick("asset.Fonts/Inter-Regular.ttf");
        w.then(3, [expect] { expect(opened.size() == 3 && opened.back() == "Inter-Regular.ttf", "and a font"); });
        w.then(1, [this] { m_ctx.assetOps.newMaterial("Materials", {}); });
        folder("Materials");
        doubleClick("asset.Materials/New Material.material");
        w.then(4, [this, expect] {
            const auto inspector = std::ranges::find_if(m_panels, [](const auto& p) { return p->id() == std::string_view("Inspector"); });
            expect(opened.size() == 3 && m_ctx.selectedAsset == "Materials/New Material.material" && (*inspector)->tabSelected(), "a material opens in the Inspector");
            m_ctx.assetOps.newAnimator("Materials");
        });
        folder("Materials");
        doubleClick("asset.Materials/New Animator.animator");
        w.then(6, [this, expect] {
            const auto panel = std::ranges::find_if(m_panels, [](const auto& p) { return p->id() == std::string_view("Animator"); });
            expect((*panel)->open && m_ctx.selectedAsset == "Materials/New Animator.animator", "an animator in the Animator");
        });
        folder("Scenes");
        doubleClick("asset.Scenes/Effects.scene");
        w.then(8, [this, expect] { expect(m_ctx.sceneFile == "Effects.scene", "and a scene in the editor"); });
    }

    if (name == "engine-assets") {
        static usize before = 0, steps = 0;
        w.then(1, [this] {
            m_ctx.dimension = 0;
            before = m_scene.size();
        });
        w.then(1, [this] { m_ctx.assetsFolderRequest = "#engine"; });
        folder("#engine");
        w.then(1, [this] { steps = m_commands.undoCount(); });
        drag("asset.#builtin/Sphere", "scene.view", 0.5f, 0.7f);
        w.then(4, [this, expect] {
            const scene::MeshRenderer* mesh = m_scene.exists(m_ctx.selected) ? m_scene.get<scene::MeshRenderer>(m_ctx.selected) : nullptr;
            expect(m_scene.size() == before + 1 && mesh && mesh->mesh == render::MeshId::Sphere, "the Sphere dropped in the Scene view is a new object");
            expect(m_commands.undoCount() == steps + 1, "in one undo step");
            const scene::EntityId ball = m_ctx.selected;
            m_scene.transform(ball).position = m_camera.position + m_camera.forward() * 3.0f;
            m_scene.get<scene::MeshRenderer>(ball)->materialAsset = "Materials/gone.material";
            m_commands.markEdit("Set Up");
        });
        scrollTo("asset.#builtin/Default", "assets.contents", -1.0f);
        drag("asset.#builtin/Default", "scene.view");
        w.then(4, [this, expect] {
            const scene::MeshRenderer* mesh = m_scene.get<scene::MeshRenderer>(m_ctx.selected);
            expect(mesh && mesh->materialAsset.empty(), "the Default material dropped on it takes its material file away");
        });
        scrollTo("asset.#builtin/Cube", "assets.contents", 1.0f);
        doubleClick("asset.#builtin/Cube");
        w.then(4, [this, expect] { expect(m_scene.size() == before + 2, "a double click adds a Cube"); });
    }

    if (name == "move-assets") {
        static usize steps = 0;
        const auto key = [](ImGuiKey k, bool down) { w.then(1, [k, down] { ImGui::GetIO().AddKeyEvent(k, down); }); };
        const auto exists = [this](const char* path) { return m_assets.find(path) != nullptr; };
        folder("Audio");
        click("asset.Audio/coin.wav");
        key(ImGuiMod_Shift, true);
        click("asset.Audio/hit.wav");
        key(ImGuiMod_Shift, false);
        w.then(1, [this] { steps = m_commands.undoCount(); });
        drag("asset.Audio/hit.wav", "folder.Fonts");
        w.then(4, [this, expect, exists] {
            expect(exists("Fonts/coin.wav") && exists("Fonts/hit.wav") && !exists("Audio/coin.wav"), "two selected files dropped on a folder move there");
            expect(m_commands.undoCount() == steps + 1, "in one undo step");
            m_commands.undo();
        });
        w.then(4, [this, expect, exists] {
            expect(exists("Audio/coin.wav") && exists("Audio/hit.wav") && !exists("Fonts/coin.wav"), "and undo moves them back");
            expect(!m_ctx.files.move({m_assets.absolutePath("Audio")}, m_assets.absolutePath("Audio")).empty(), "a folder doesn't move into itself");
            expect(!m_ctx.files.remove({m_assets.root()}).empty() && std::filesystem::exists(m_assets.root()), "and Assets can't be deleted");
        });
        folder("Audio");
        click("asset.Audio/coin.wav");
        w.then(3, [this] { deleteCommand(); });
        click("dialog.ok");
        w.then(4, [this, expect, exists] {
            expect(!exists("Audio/coin.wav") && exists("Audio/hit.wav"), "Delete deletes the selected file, not an object");
            m_commands.undo();
        });
        w.then(4, [expect, exists] { expect(exists("Audio/coin.wav"), "and undo brings it back"); });
    }

    if (name == "edit-files") {
        const auto onDisk = [this](const char* rel) { return std::filesystem::exists(m_project->root / rel); };
        w.then(1, [this] { showPanel("FileSystem"); });
        w.then(6, [] {});
        click("file.Assets", ImGuiMouseButton_Right);
        click("menu.Create");
        click("menu.Folder");
        w.then(4, [expect, onDisk] { expect(onDisk("Assets/New Folder"), "Create > Folder makes one"); });
        w.then(2, [] { ImGui::GetIO().AddInputCharactersUTF8("Levels"); });
        click("dialog.ok");
        w.then(4, [expect, onDisk] { expect(onDisk("Assets/Levels") && !onDisk("Assets/New Folder"), "and asks for its name"); });
        w.then(4, [this] { m_ctx.fileSystemReveal = (m_project->root / "Assets/Audio/coin.wav").string(); });
        w.then(4, [] {});
        drag("file.Assets/Audio/coin.wav", "file.Assets");
        w.then(4, [this, expect, onDisk] {
            expect(onDisk("Assets/coin.wav") && onDisk("Assets/coin.wav.meta") && !onDisk("Assets/Audio/coin.wav"), "a file dropped on a folder moves there, with its .meta");
            m_commands.undo();
        });
        w.then(4, [this, expect, onDisk] {
            expect(onDisk("Assets/Audio/coin.wav"), "and undo moves it back");
            expect(m_ctx.files.fixed(m_project->root / "Assets"), "and Assets itself stays where it is");
        });
    }

    if (name == "create-all") { // everything in the Create menu, one at a time, drawn for a few frames
        static usize before = 0, steps = 0;
        static std::vector<platform::MenuItem> all;
        const std::function<void(const std::vector<platform::MenuItem>&)> gather = [&gather](const std::vector<platform::MenuItem>& items) {
            for (const platform::MenuItem& i : items) {
                if (i.label == "Script" || i.separator) continue; // makes files
                if (i.children.empty()) all.push_back(i);
                else gather(i.children);
            }
        };
        gather(createMenuItems(false));
        w.then(1, [this] { m_ctx.dimension = 0; });
        for (usize i = 0; i < all.size(); ++i) {
            w.then(1, [this, i] {
                before = m_scene.size();
                steps = m_commands.undoCount();
                all[i].action();
            });
            w.then(3, [this, expect, i] {
                expect(m_scene.size() > before && m_commands.undoCount() == steps + 1, std::format("Create > {} makes it in one undo step", all[i].label));
                m_commands.undo();
            });
            w.then(1, [this, expect, i] { expect(m_scene.size() == before, std::format("and undo takes the {} away", all[i].label)); });
        }
    }

    if (name == "graph") {
        static std::string path;
        static usize steps = 0;
        const auto read = [this] {
            std::vector<std::string> errors;
            return scene::parseAnimator(readTextFile(m_assets.absolutePath(path)).value_or(std::string()), errors);
        };
        const auto to = [](std::string what, float x, float y) { w.then(2, [what, x, y] { w.move(what, x, y); }); };
        const auto mouse = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        w.then(1, [this] {
            path = m_ctx.assetOps.newAnimator("");
            std::vector<std::string> errors;
            const auto a = scene::parseAnimator("param = speed float 0\nparam = grounded bool true\nstate = Idle 1 Animations/idle.anim\nstate = Run 1 Animations/run.anim\nstate = Jump 1 Animations/jump.anim\nstart = Idle\n"
                                                "transition = Idle -> Run : speed > 0.1, grounded\ntransition = Run -> Idle : speed <= 0.1\ntransition = Any -> Jump : !grounded\n", errors);
            m_ctx.assetOps.writeText(path, scene::writeAnimator(a), "Edit Animator");
            m_ctx.selectedAsset = path;
            openFloatingPanel("Animator", {1320.0f, 250.0f}, {1060.0f, 460.0f});
        });
        w.then(8, [this] { steps = m_commands.undoCount(); });
        to("animator.state.Jump", 0.5f, 0.5f); // its edge shows a dot to draw an arrow from
        to("animator.connect.Jump", 0.5f, 0.5f);
        mouse(true);
        to("animator.state.Idle", 0.4f, 0.4f);
        to("animator.state.Idle", 0.5f, 0.5f);
        mouse(false);
        w.then(4, [this, expect, read] {
            const auto a = read();
            expect(a.transitions.size() == 4 && a.transitions[3].from == "Jump" && a.transitions[3].to == "Idle" && m_commands.undoCount() == steps + 1, "a drag from a state's edge to another makes a transition, as one undo step");
        });
        click("animator.add-condition");
        w.then(4, [] {});
        click("animator.condition.grounded");
        w.then(4, [expect, read] {
            const auto a = read();
            expect(a.transitions.size() == 4 && scene::conditionsText(a.transitions[3].conditions) == "grounded", "the new one is selected, and + Condition adds one");
        });
        to("animator.state.Run", 0.5f, 0.5f);
        mouse(true);
        to("animator.state.Run", 0.6f, 0.9f);
        to("animator.state.Run", 0.6f, 0.9f);
        mouse(false);
        w.then(4, [expect, read] {
            const auto a = read();
            expect(a.states[1].placed && a.states[0].placed && scene::parseAnimator(scene::writeAnimator(a), *std::make_unique<std::vector<std::string>>()) == a, "a dragged state's place is kept in the file");
        });
        w.then(1, [this] { deleteCommand(); });
        w.then(4, [this, expect, read] {
            const auto a = read();
            expect(a.states.size() == 2 && a.transitions.size() == 2, "Delete removes the state and its transitions");
            for (int i = 0; i < 4; ++i) m_commands.undo();
        });
        w.then(4, [expect, read] {
            const auto a = read();
            expect(a.states.size() == 3 && a.transitions.size() == 3 && !a.states[1].placed, "undo brings it all back");
        });
        doubleClick("animator.state.Run");
        w.then(4, [expect] { expect(w.find("timeline-play") != nullptr, "a double click on a state edits its clip"); });
    }

    if (name == "cutscene") { // the Timeline panel (D-365)
        static std::string path;
        static scene::EntityId crate, shot;
        static usize steps = 0;
        const auto read = [this] {
            std::vector<std::string> errors;
            return scene::parseTimeline(readTextFile(m_assets.absolutePath(path)).value_or(std::string()), errors);
        };
        // The scene as the views show it: what `look` finds there, with everything put back after.
        const auto shown = [this](const std::function<void()>& look) {
            m_timelinePreview.begin(m_ctx, m_scene);
            look();
            m_timelinePreview.end(m_scene);
        };
        const auto to = [](std::string what, float x, float y = 0.5f) { w.then(2, [what, x, y] { w.move(what, x, y); }); };
        const auto mouse = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        if (m_assets.find("Timelines/opening.timeline")) { // samples/Threshold: a picture of it for the documentation, with --screenshot
            w.then(1, [this] {
                m_ctx.selectedAsset = "Timelines/opening.timeline";
                openFloatingPanel("Timeline", {1000.0f, 380.0f}, {240.0f, 420.0f});
            });
            to("cutscene.ruler", 0.68f);
            mouse(true);
            mouse(false);
            click("cutscene.item.6.1");
            w.then(2000, [] {});
            return;
        }
        w.then(1, [this] {
            crate = m_commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{});
            shot = m_commands.create(EditorCommands::Create::Camera, scene::kNoEntity, math::vec3{0, 1, 9});
            m_scene.info(crate).name = "Moving Crate";
            m_scene.info(shot).name = "Side Shot";
            m_commands.markEdit("Name Them");
            path = m_ctx.assetOps.newTimeline("");
            m_ctx.selectedAsset = path;
            m_ctx.selectOnly(crate);
            openFloatingPanel("Timeline", {900.0f, 300.0f}, {260.0f, 480.0f});
        });
        w.then(8, [this] { steps = m_commands.undoCount(); });
        click("cutscene.add-track");
        w.then(4, [] {});
        click("track.position");
        w.then(4, [] {});
        click("cutscene.add-item"); // at the playhead, which is at the start
        w.then(4, [this, expect, read] {
            const auto t = read();
            expect(t.tracks.size() == 1 && t.tracks[0].object == "Moving Crate" && t.tracks[0].field == "position" && t.tracks[0].items.size() == 1 && m_commands.undoCount() == steps + 2,
                   "+ Track adds the selected object's position, and + Key a key, each one undo step");
        });
        click("cutscene.ruler"); // 2.5 of 5 seconds
        w.then(3, [this, expect] {
            expect(m_ctx.timeline.seconds == 2.5f && ImGui::GetFrameCount() - m_ctx.timeline.frame <= 1, "a click on the ruler puts the playhead there and shows that moment");
            m_scene.transform(crate).position = {4, 0, 0};
            m_commands.markEdit("Move");
        });
        w.then(4, [this, expect] { expect(ImGui::GetFrameCount() - m_ctx.timeline.frame > 1, "moving the object ends the preview, so that it's seen where it goes"); });
        doubleClick("cutscene.lane.0");
        w.then(4, [expect, read] {
            const auto t = read();
            expect(t.tracks[0].items.size() == 2 && t.tracks[0].items[1].at == 2.5f && t.tracks[0].items[1].value.x == 4.0f, "a double click on the lane adds a key there, of how the object is now");
        });
        to("cutscene.ruler", 0.25f);
        mouse(true);
        mouse(false);
        w.then(3, [this, expect, shown] {
            float x = 0.0f;
            shown([&] { x = m_scene.transform(crate).position.x; });
            expect(std::abs(x - 2.0f) < 0.05f && m_scene.transform(crate).position.x == 4.0f, std::format("between the keys the views show it halfway ({}), and the scene itself stays", x));
        });
        hover("cutscene.item.0.1");
        mouse(true);
        to("cutscene.lane.0", 0.7f);
        to("cutscene.lane.0", 0.8f);
        mouse(false);
        w.then(4, [expect, read] {
            const auto t = read();
            expect(t.tracks[0].items.size() == 2 && t.tracks[0].items[1].at == 4.0f, "a key is dragged to another time, on steps of 0.05 s");
        });
        w.then(1, [this] { deleteCommand(); });
        w.then(4, [this, expect, read] {
            expect(read().tracks[0].items.size() == 1 && m_scene.exists(crate), "Delete removes the key, not the object");
            m_commands.undo();
        });
        w.then(4, [this, expect, read] {
            expect(read().tracks[0].items.size() == 2, "undo brings it back");
            m_ctx.selectOnly(shot);
        });
        click("cutscene.add-track");
        w.then(4, [] {});
        click("track.camera");
        w.then(4, [] {});
        doubleClick("cutscene.lane.1");
        to("cutscene.ruler", 0.9f);
        mouse(true);
        mouse(false);
        w.then(3, [this, expect, shown, read] {
            const auto t = read();
            expect(t.tracks.size() == 2 && t.tracks[1].items.size() == 1 && t.tracks[1].items[0].name == "Side Shot", "a camera track shows the selected camera");
            scene::EntityId main;
            shown([&] { main = m_scene.mainCamera(); });
            expect(main == shot && m_scene.mainCamera() != shot, "the Game view shows it while the preview is on");
        });
    }

    if (name == "material-graph") { // the Material Graph panel (D-374)
        static std::string path;
        static usize steps = 0;
        static int noise = 0;
        const auto read = [this] { return readShaderGraph(readTextFile(m_assets.absolutePath(path)).value_or(std::string())).value_or(ShaderGraphFile{}); };
        const auto to = [](std::string what, float x = 0.5f, float y = 0.5f) { w.then(2, [what, x, y] { w.move(what, x, y); }); };
        const auto mouse = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        const auto type = [](const char* text) { w.then(3, [text] { ImGui::GetIO().AddInputCharactersUTF8(text); }); };
        const auto key = [](ImGuiKey k) {
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, true); });
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, false); });
        };
        const auto kindOf = [](const ShaderGraph& g, std::string_view kind) { // its first node of a kind
            const auto n = std::ranges::find(g.nodes, kind, &ShaderGraph::Node::kind);
            return n == g.nodes.end() ? 0 : n->id;
        };
        w.then(1, [this] {
            path = m_ctx.assetOps.newShaderGraph("Materials");
            m_ctx.selectedAsset = path;
            openFloatingPanel("MaterialGraph", {1420.0f, 120.0f}, {1180.0f, 660.0f});
        });
        const auto compiled = [this] { // in the background
            w.until([this] { return !path.empty() && (m_materials.shaders.get(path) || !m_materials.shaders.errors(path).empty()); });
        };
        w.then(8, [] {});
        compiled();
        w.then(4, [this, expect, read] {
            const ShaderGraphFile f = read();
            expect(f.graph.nodes.size() == ShaderGraph::fresh().nodes.size() && f.errors.empty() && !f.edited, "New Material Graph makes one that can be read (" + path + ")");
            expect(m_materials.shaders.errors(path).empty() && m_materials.shaders.get(path), "and it compiles: " + m_materials.shaders.errors(path));
            expect(w.find("material-graph.preview") && m_ctx.shaderPreview.texture && m_ctx.shaderPreview.path == path, "the panel shows it with a preview");
            steps = m_commands.undoCount();
        });
        // Own Look's Alpha (its second pin) to the Surface's.
        to("graph.out.2.1");
        mouse(true);
        to("graph.in.1.1", 0.4f);
        to("graph.in.1.1");
        mouse(false);
        w.then(4, [this, expect, read] {
            const ShaderGraphFile f = read();
            const auto* l = f.graph.into(1, 1);
            expect(l && l->from == 2 && l->output == 1 && m_commands.undoCount() == steps + 1, "a drag from pin to pin connects them, as one undo step");
        });
        // Off again, let go over nothing.
        to("graph.in.1.1");
        mouse(true);
        to("graph", 0.6f, 0.93f);
        to("graph", 0.6f, 0.95f);
        mouse(false);
        w.then(4, [expect, read] { expect(!read().graph.into(1, 1), "dragging a wire's end off its pin takes it away"); });
        // A wire let go over nothing asks for a node to put there.
        to("graph.in.1.1");
        mouse(true);
        to("graph", 0.6f, 0.85f);
        to("graph", 0.6f, 0.86f);
        mouse(false);
        w.then(6, [expect] { expect(w.find("graph.add-search") != nullptr, "a wire let go over nothing opens the list of nodes"); });
        type("nois");
        w.then(3, [expect] { expect(w.find("graph.add.noise") && !w.find("graph.add.add"), "typing finds nodes by name"); });
        key(ImGuiKey_Enter);
        w.then(5, [this, expect, read, kindOf] {
            const ShaderGraphFile f = read();
            noise = kindOf(f.graph, "noise");
            const auto* l = f.graph.into(1, 1);
            expect(noise && l && l->from == noise && m_commands.undoCount() == steps + 3, "Return adds the first, connected");
        });
        w.then(1, [this, expect] {
            const auto panel = std::ranges::find_if(m_panels, [](const auto& p) { return p->id() == std::string_view("MaterialGraph"); });
            expect(static_cast<const MaterialGraphPanel*>(panel->get())->canvas().selected == std::set{noise}, "and selected");
        });
        // Its Scale, in the settings.
        click("material-graph.input.Scale");
        type("20");
        key(ImGuiKey_Enter);
        w.then(6, [expect, read] {
            const ShaderGraphFile f = read();
            const auto* n = f.graph.find(noise);
            expect(n && n->inputs[1].x == 20.0f, std::format("a value is typed at the right ({})", n ? n->inputs[1].x : -1.0f));
        });
        w.then(1, [this] { deleteCommand(); });
        w.then(4, [this, expect, read] {
            expect(!read().graph.find(noise) && !read().graph.into(1, 1), "Delete removes the node with its wires");
            m_commands.undo();
        });
        w.then(4, [expect, read] { expect(read().graph.find(noise) && read().graph.into(1, 1), "undo brings both back"); });
        // Changed by hand: the panel asks which to keep.
        w.then(1, [this] {
            std::string text = readTextFile(m_assets.absolutePath(path)).value_or(std::string());
            text.insert(text.find("void surface(inout Surface s) {\n") + 32, "    s.color *= 0.5;\n");
            m_ctx.assetOps.writeText(path, text, "Change Code");
        });
        w.then(5, [this, expect] {
            steps = m_commands.undoCount();
            expect(w.find("material-graph.keep-code") && w.find("material-graph.keep-graph"), "code changed by hand is noticed, and neither is written over");
        });
        click("material-graph.keep-graph");
        w.then(4, [this, expect, read] { expect(!read().edited && read().graph.find(noise) && m_commands.undoCount() == steps + 1, "keeping the graph writes its code again, as one undo step"); });
        w.then(4, [] {});
        compiled();
        w.then(2, [this, expect] { expect(m_materials.shaders.errors(path).empty(), "which compiles: " + m_materials.shaders.errors(path)); });
    }

    if (name == "scroll-files") { // what's scrolled stays there, whatever the mouse does next
        static float before = 0.0f;
        const auto rowY = [] {
            const auto r = std::ranges::find_if(w.rects, [](const ui::DebugRect& d) { return d.name.starts_with("file.Assets/") && d.max.y - d.min.y > 20.0f; });
            return r == w.rects.end() ? 0.0f : r->min.y + static_cast<float>(std::hash<std::string>{}(r->name) % 100000); // which row, and where
        };
        w.then(1, [this] {
            for (const char* in : {"Assets/Scripts", "Assets/Scenes"})
                for (int i = 0; i < 20; ++i) std::ofstream(m_project->root / in / std::format("scrolled_{}.txt", i)) << "text";
            showPanel("FileSystem");
        });
        for (const char* in : {"Scripts", "Scenes"})
            w.then(6, [this, in] { m_ctx.fileSystemReveal = (m_project->root / "Assets" / in / "scrolled_19.txt").string(); });
        w.then(10, [expect] { expect(w.find("file.Assets/Scenes/scrolled_19.txt") && !w.find("file."), "a file that's shown comes into view, far down"); });
        hover("file.Assets/Scenes/scrolled_19.txt");
        w.then(3, [] { ImGui::GetIO().AddMouseWheelEvent(0.0f, 400.0f); });
        w.then(10, [expect] { expect(w.find("file.") != nullptr, "the wheel goes back to the top"); });
        for (int i = 0; i < 3; ++i) w.then(3, [] { ImGui::GetIO().AddMouseWheelEvent(0.0f, -3.0f); });
        w.then(10, [expect, rowY] {
            before = rowY();
            expect(!w.find("file.") && before != 0.0f, "and down");
        });
        w.then(40, [expect, rowY] { expect(rowY() == before, "the files stay where they were scrolled to"); });
        w.then(1, [] { ImGui::GetIO().AddMousePosEvent(900.0f, 300.0f); });
        w.then(90, [expect, rowY] { expect(rowY() == before, "and when the mouse has left"); }); // longer than the folders take to be read again
    }
    if (name == "startup") { // what the editor does before its first frame, and the splash for it (D-434)
        w.then(2, [this, expect] {
            const auto took = [this](std::string_view step) { return std::ranges::any_of(m_startup.times, [&](const auto& t) { return t.first.starts_with(step) && t.second >= 0.0; }); };
            expect(m_startup.done && took("Opening the window") && took("Preparing graphics") && took("Opening " + m_project->name) && took("Loading scripts") && took("Opening the scene") && took("First picture"), "every step was timed");
            if (m_options.splash) expect(m_startup.pictures >= 5, std::format("the splash was drawn while they ran: {} times", m_startup.pictures));
            else expect(m_startup.pictures == 0, "no splash that wasn't asked for");
            expect(m_windowMode == WindowMode::Editor && !m_showHub, "and the editor took its place");
            const auto [ready, total] = m_renderer.pipelineStatus();
            expect(ready == total && total >= render::Renderer::kStartPipelines * 8 / 10, std::format("{} pipelines, about what the splash counts on", total));
        });
    }
    if (name == "opening") { // a project opens behind a picture that shows its steps, and comes with its scene's pictures and models (D-436)
        static std::filesystem::path project, picture;
        const auto opened = [this, expect](const std::string& from) {
            const auto took = [this](std::string_view step) { return std::ranges::any_of(m_startup.times, [&](const auto& t) { return t.first.starts_with(step); }); };
            const std::string scene = m_assets.assetPath(m_scenePath);
            expect(m_startup.done && m_startup.opening && took("Opening ") && took("Loading scripts") && took("Opening the scene") && took("Loading pictures and models"), from + ": every step was timed");
            expect(m_startup.pictures >= 4, std::format("{}: and shown: {} pictures", from, m_startup.pictures));
            expect(m_preloader.count(scene) > 0 && m_preloader.progress(scene) >= 1.0f, std::format("{}: the scene's {} files are loaded", from, m_preloader.count(scene)));
            expect(!m_showHub && m_project && m_project->root == project, from + ": the editor shows it");
            std::error_code ec;
            expect(std::filesystem::file_size(picture, ec) > 10000 && !ec, from + ": its picture was saved");
        };
        w.then(2, [this] {
            project = m_project->root;
            m_options.splashPath = (picture = project / "opening-editor.png").string();
            openProjectFromHub(project);
        });
        w.then(6, [this, expect, opened] {
            opened("from the editor");
            expect(m_windowMode == WindowMode::Editor, "in the editor's own window");
            m_showHub = true;
        });
        w.then(10, [this, expect] {
            expect(m_windowMode == WindowMode::Hub, "back in the Hub");
            m_options.splashPath = (picture = project / "opening-hub.png").string();
            openProjectFromHub(project);
        });
        w.then(6, [this, expect, opened] {
            opened("from the Hub");
            expect(m_windowMode == WindowMode::Editor, "whose window grows once it's there");
        });
    }
    if (name == "prepare") { // while the Hub shows, what a project will need is made ready, and nothing of the project itself (D-437)
        for (int i = 0; i < 4; ++i) w.until([this] { return m_thumbnailsRendered && m_gameRendererReady && m_modelThumbRendererReady; });
        w.then(2, [this, expect] {
            expect(m_showHub && !m_project, "the Hub shows");
            expect(m_thumbnailsRendered && m_ctx.thumbnailMaterial && m_gameRendererReady && m_modelThumbRendererReady, "the thumbnails and the other renderers are ready");
            expect(!m_soundStart.valid(), "sound was started");
#if AYANA_HAS_DOTNET
            if (m_dotnetStart.valid()) m_dotnetStart.wait();
            expect(dotnet::Host::running() && !m_dotnet.started() && !m_csharp && !m_csharpBuild.valid(), "so was .NET, without the project's scripts");
#endif
            openProjectFromHub(m_options.projectPath);
        });
        w.then(4, [this, expect] {
            expect(m_project && !m_showHub, "the project opens");
#if AYANA_HAS_DOTNET
            expect(m_dotnet.started() && !m_ctx.csharpClasses.empty(), "and its C# is there");
#endif
        });
    }
    if (name == "open-scripts") { // a project's C# and C++ compile in the background as it opens, and Play waits for them (D-435)
        for (int i = 0; i < 4; ++i) w.until([this] { return !scriptsCompile(); }); // as it opened with the editor, which may have been quicker than the first frame
        w.then(2, [this, expect] {
            // Opened again with everything to compile, so that it takes a while on any machine.
            const std::filesystem::path root = m_project->root;
            closeProject();
            std::error_code ec;
            std::filesystem::remove_all(root / "Library" / "Build" / "Native", ec);
            std::filesystem::remove(scripting::nativeModuleLibrary(root), ec);
            std::ofstream(root / "Assets/Scripts/Spinner.cs", std::ios::app) << "// changed\n";
            openProjectFromHub(root);
            expect(scriptsCompile() && m_cppBuild.valid() && m_ctx.nativeClasses.empty() && m_ctx.nativeStatus.starts_with("Compiling"), "the editor is there while the C++ module compiles");
#if AYANA_HAS_DOTNET
            expect(m_csharpBuild.valid() && m_ctx.csharpClasses.empty() && m_ctx.csharpStatus.starts_with("Compiling"), "and the C# scripts");
            expect(compilingText() == "Compiling C# scripts and C++ module…", "the status bar names both");
#endif
        });
        click("bar.play");
        w.then(2, [this, expect] { expect(!m_ctx.playing && m_waitingPlay == WaitingPlay::Play && compilingText().ends_with("then Play"), "Play waits for them"); });
        click("bar.play");
        w.then(2, [this, expect] { expect(!m_ctx.playing && m_waitingPlay == WaitingPlay::No, "pressed again, it doesn't any more"); });
        click("bar.play");
        w.then(2, [this, expect] { expect(!m_ctx.playing && m_waitingPlay == WaitingPlay::Play && scriptsCompile(), "and once more, it does"); });
        for (int i = 0; i < 4; ++i) w.until([this] { return m_ctx.playing; }); // a C++ build can take minutes on a busy machine
        w.then(10, [this, expect] {
            expect(m_ctx.playing && !scriptsCompile() && !m_ctx.nativeClasses.empty(), "then the game plays, with its C++ classes");
#if AYANA_HAS_DOTNET
            expect(!m_ctx.csharpClasses.empty() && m_ctx.csharpStatus.empty(), "and its C# ones");
#endif
            stop();
        });
        w.then(5, [] {});
        click("bar.play");
        w.then(2, [this, expect] {
            expect(m_ctx.playing, "with nothing to compile, Play starts at once");
            stop();
        });
        // Its files go while it compiles, as when the script that began it is undone: no error, and once they're back it compiles.
        const auto away = [this] { return m_project->root / "SourceAway"; };
        w.then(3, [this, expect, away] {
            startCppBuild();
            std::error_code ec;
            std::filesystem::rename(m_project->root / "Source", away(), ec);
            expect(m_cppBuild.valid() && !ec && !projectHasCpp(), "the module's files go during a build");
        });
        w.until([this] { return !scriptsCompile(); });
        w.then(45, [this, expect, away] {
            expect(!m_cppFailed && !m_cppModule.loaded(), "which isn't an error in them");
            std::error_code ec;
            std::filesystem::rename(away(), m_project->root / "Source", ec);
            expect(!ec && projectHasCpp(), "they're brought back");
        });
        for (int i = 0; i < 4; ++i) w.until([this] { return !scriptsCompile() && !m_ctx.nativeClasses.empty(); });
        w.then(2, [this, expect] { expect(m_cppModule.loaded() && !m_ctx.nativeClasses.empty(), "and compiled again"); });
        // Another project opens while this one's still compiles: nothing of it comes along.
        w.then(3, [this, expect] {
            assets::Project other;
            other.root = m_project->root.parent_path() / "Other";
            other.name = "Other";
            std::filesystem::create_directories(other.root / "Assets");
            assets::saveProject(other);
            startCppBuild();
            expect(m_cppBuild.valid() && openProjectAt(other.root), "another project opens during a build");
        });
        w.until([this] { return !scriptsCompile(); });
        w.then(5, [this, expect] { expect(m_project->name == "Other" && m_ctx.nativeClasses.empty() && !m_cppModule.loaded() && m_ctx.csharpClasses.empty(), "without the classes of the one before"); });
    }
    if (name == "code-look") { // the Code panel's tabs, its counts and what Preferences > Code Editor sets (D-433)
        static float wideCounts = 0.0f, high = 0.0f;
        const auto file = [this](const std::string& f) { return m_project->root / "Assets/Scripts" / f; };
        const auto pick = [click](const char* row, const char* item) {
            w.then(2, [row] { if (const ui::DebugRect* r = w.find(std::string("pref.") + row)) ImGui::GetIO().AddMousePosEvent(r->min.x + 60.0f, (r->min.y + r->max.y) * 0.5f); });
            w.then(3, [] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true); });
            w.then(3, [] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false); });
            w.then(8, [] {});
            click(std::string("combo.") + item);
            w.then(6, [] {});
        };
        w.then(1, [this, file] {
            for (int i = 0; i < 14; ++i) std::ofstream(file(std::format("look_{}.lua", i))) << "local value = " << i << "\nprint(value)\n";
            std::string wrong;
            for (int i = 0; i < 140; ++i) wrong += std::format("nothing_{}.x = 1\n", i);
            std::ofstream(file("wrong.lua")) << wrong;
            requestLayout("Scripting");
        });
        w.then(10, [this, expect, file] {
            const auto selected = [this](std::string_view id) { return std::ranges::any_of(m_panels, [&](const auto& p) { return p->id() == id && p->open && p->tabSelected(); }); };
            expect(selected("Code") && selected("FileSystem") && selected("Console") && selected("Assist"), "Scripting shows the code, the files, the Console and Assist");
            for (int i = 0; i < 14; ++i) m_codePanel->openFile(file(std::format("look_{}.lua", i)));
        });
        const auto joined = [expect](const std::string& tab, const std::string& what) {
            w.then(8, [expect, tab, what] {
                const ui::DebugRect *t = w.find("code.tab." + tab), *text = w.find("code.text"), *strip = w.find("code.tabs");
                expect(t && text && strip && t->max.y == text->min.y && strip->max.y == text->min.y, what + ": nothing between the tab and its text");
                expect(t && strip && t->min.x >= strip->min.x && t->max.x <= strip->max.x, what + ": the shown file's tab is in view");
            });
        };
        joined("look_13.lua", "the last of many");
        w.then(1, [this, file] { m_codePanel->openFile(file("look_0.lua")); });
        joined("look_0.lua", "the first again");
        click("code.tab.look_1.lua");
        joined("look_1.lua", "chosen with the mouse");
        click("code.close.look_1.lua");
        w.then(8, [this, expect] { expect(m_codePanel->files() == 13 && !w.find("code.tab.look_1.lua"), "closing one leaves the others"); });
        // The counts: in one row, where they were, however many there are.
        w.then(2, [expect] {
            const ui::DebugRect *e = w.find("code.foot.errors"), *n = w.find("code.foot.warnings"), *all = w.find("code.foot.problems");
            expect(e && n && all && e->min.y == n->min.y && e->max.y == n->max.y && e->max.x < n->min.x && n->max.x <= all->max.x, "errors and warnings are in one row");
            if (all) wideCounts = all->max.x - all->min.x;
        });
        w.then(1, [this, file] { m_codePanel->openFile(file("wrong.lua")); });
        w.until([this] { return m_codePanel->problems() >= 100; });
        w.then(6, [this, expect] {
            const ui::DebugRect* all = w.find("code.foot.problems");
            expect(m_codePanel->problems() >= 100 && all && all->max.x - all->min.x == wideCounts, "and take the same room with three digits");
        });
        // Preferences: at once, in what's open.
        w.then(1, [this] {
            m_codePanel->openFile(m_project->root / "Assets/Scripts/look_0.lua");
            openPreferences(4);
        });
        w.then(10, [] { if (const ui::DebugRect* l = w.find("code.line-1")) high = l->max.y - l->min.y; });
        pick("Editor theme", "Gruvbox Light");
        w.then(1, [this, expect] { expect(m_ctx.codeLook.theme == "gruvbox-light" && codeColors().background.u32() == Color::hex(0xFBF1C7).u32() && colors().bgInput.u32() != codeColors().background.u32(), "the code has a theme of its own, at once"); });
        pick("Cursor style", "block-outline");
        pick("Cursor animation", "expand");
        w.then(1, [this, expect] { expect(m_ctx.codeLook.cursor == CodeCursorStyle::BlockOutline && m_ctx.codeLook.motion == CodeCursorMotion::Expand, "the cursor's style and animation"); });
        pick("Font size", "15");
        w.then(4, [this, expect] {
            const ui::DebugRect* l = w.find("code.line-1");
            expect(m_ctx.codeLook.size == 15.0f && l && l->max.y - l->min.y > high, "a larger font makes the lines higher");
            m_ctx.codeLook.lineHeight = 2.0f;
            m_ctx.codeLook.font = "No Such Font";
        });
        w.until([] { return codeFontState() == CodeFontState::Missing; });
        w.then(4, [this, expect] {
            const ui::DebugRect* l = w.find("code.line-1");
            expect(l && std::abs(l->max.y - l->min.y - 30.0f) < 0.5f, "the line height is the one that's set");
            expect(codeFontState() == CodeFontState::Missing && fonts().code == fonts().mono, "a font that isn't here: JetBrains Mono");
            for (const FontFile& f : codeFontChoices())
                if (f.family != CodeLook::kUsualFont) m_ctx.codeLook.font = f.family; // the last one, if this computer has any
        });
        w.then(6, [this, expect] {
            if (codeFontChoices().size() > 1) expect(codeFontState() == CodeFontState::Used && fonts().code != fonts().mono, "one that is: " + m_ctx.codeLook.font);
            // Kept, and read back; what can't be is as at first.
            Preferences p, q;
            p.codeLook = m_ctx.codeLook;
            const std::filesystem::path f = m_project->root / "Library/look-settings.txt";
            expect(p.save(f), "the settings are written");
            q.load(f);
            expect(q.codeLook == m_ctx.codeLook, "and are the same when they're read again");
            Preferences bad;
            for (const char* line : {"code_panel_size=900", "code_line_height=0.1", "code_theme=nothing", "code_cursor=round", "code_cursor_motion=", "code_font="}) bad.set(line);
            expect(bad.codeLook.size == CodeLook::kLargest && bad.codeLook.lineHeight == CodeLook::kLowest && bad.codeLook.theme == "ayana" && bad.codeLook.cursor == CodeCursorStyle::Line && bad.codeLook.motion == CodeCursorMotion::Blink && bad.codeLook.font == CodeLook::kUsualFont, "values out of range, or unknown ones, are put right");
        });
        click("prefs.reset-code");
        w.then(4, [this, expect] { expect(m_ctx.codeLook == CodeLook{} && fonts().code == fonts().mono, "Reset to Defaults"); });
    }
    if (name == "code") { // the Code panel (D-418): the same in Lua, C# and C++
        static usize steps = 0;
        const auto root = [this] { return m_project->root; };
        const auto read = [root](const std::string& file) { return readTextFile(root() / file).value_or(std::string()); };
        const auto write = [root](const std::string& file, const std::string& text) {
            std::filesystem::create_directories((root() / file).parent_path());
            std::ofstream(root() / file, std::ios::binary) << text;
        };
        const auto chord = [](ImGuiKey mod, ImGuiKey k) {
            w.then(2, [mod, k] {
                if (mod != ImGuiKey_None) ImGui::GetIO().AddKeyEvent(mod, true);
                ImGui::GetIO().AddKeyEvent(k, true);
            });
            w.then(2, [mod, k] {
                ImGui::GetIO().AddKeyEvent(k, false);
                if (mod != ImGuiKey_None) ImGui::GetIO().AddKeyEvent(mod, false);
            });
        };
        const auto type = [](std::string text) { w.then(3, [text] { ImGui::GetIO().AddInputCharactersUTF8(text.c_str()); }); };
        const auto save = [this] { // File > Save may be the system's own menu, which a check can't press
            w.then(3, [this] { if (m_ctx.panelCommands.save) m_ctx.panelCommands.save(); });
            w.then(3, [] {});
        };
        w.then(1, [this] {
            openFloatingPanel("Code", {1420.0f, 90.0f}, {1000.0f, 700.0f});
        });
        // Each language: written from nothing, its blocks in the shape it has, saved, one step in the history.
        struct Written {
            std::string file;
            std::vector<std::string> lines;
            std::string text;
        };
        const std::vector<Written> all{
            {"Assets/Scripts/written.lua", {"function on_update(self, dt)", "if dt > 0 then", "self.x = 1 -- é", "end", "end"}, "function on_update(self, dt)\n    if dt > 0 then\n        self.x = 1 -- é\n    end\nend"},
            {"Assets/Scripts/Written.cs", {"using Ayana;", "public class Written : Behaviour", "{", "public override void OnStart()", "{", "Engine.Print(\"a\");"}, "using Ayana;\npublic class Written : Behaviour\n{\n    public override void OnStart()\n    {\n        Engine.Print(\"a\");\n    }\n}"},
            {"Source/written.h", {"struct Written {", "float speed = 1.0f;", "void go() {", "speed += 1;"}, "struct Written {\n    float speed = 1.0f;\n    void go() {\n        speed += 1;\n    }\n}"}};
        for (const Written& one : all) {
            w.then(2, [this, one, write] {
                write(one.file, "");
                m_ctx.openFile((m_project->root / one.file).string());
            });
            w.then(8, [this, one, expect] {
                expect(m_codePanel->buffer() && m_codePanel->buffer()->file().empty() && w.find("code.tab." + std::filesystem::path(one.file).filename().string()), one.file + " opens in the panel");
                steps = m_commands.undoCount();
            });
            click("code.text");
            for (usize i = 0; i < one.lines.size(); ++i) {
                type(one.lines[i]);
                if (i + 1 < one.lines.size()) chord(ImGuiKey_None, ImGuiKey_Enter);
            }
            w.then(3, [this, one, read, expect] { expect(m_codePanel->buffer()->dirty() && read(one.file).empty() && m_codePanel->unsaved().size() == 1, "nothing is written before it's saved"); });
            save();
            w.then(3, [this, one, read, expect] {
                expect(read(one.file) == one.text, one.file + " is written as typed, its blocks further in: " + read(one.file));
                expect(!m_codePanel->buffer()->dirty() && m_commands.undoCount() == steps + 1 && !m_commands.dirty(), "saving is one undo step, and the scene isn't called changed");
            });
        }
        w.then(3, [this, expect] { expect(m_codePanel->files() == 3, "three files are open side by side"); });
        // The editor's undo takes the saved text back, and the panel follows.
        w.then(2, [this] { m_commands.undo(); });
        w.then(60, [this, expect] { expect(m_codePanel->buffer()->file().empty() && !m_codePanel->buffer()->dirty(), "undo in the editor empties the file, and the panel shows it"); });
        w.then(2, [this] { m_commands.redo(); });
        w.then(60, [this, expect, all] { expect(m_codePanel->buffer()->file() == all[2].text, "and redo brings it back"); });
        // Finding, and replacing all.
        click("code.tab.Written.cs");
        click("code.search");
        w.then(4, [] {});
        type("written");
        w.then(4, [this, expect] { expect(m_codePanel->buffer()->text(m_codePanel->buffer()->main().range()) == "Written", "finding goes to the first place, whatever its capitals"); });
        w.then(2, [expect] {
            const ui::DebugRect *box = w.find("code.findBox"), *text = w.find("code.text"), *line = w.find("code.line-1");
            expect(box && text && line && box->max.x <= text->max.x && box->min.y >= text->min.y && line->min.y >= box->max.y - 4.0f, "the box floats at the text's top right, and covers no line");
            expect(!w.find("code.with"), "and only finds at first");
        });
        click("code.find.replace");
        click("code.with");
        type("Coin");
        click("code.replace-all");
        w.then(4, [this, expect] { expect(m_codePanel->buffer()->file().starts_with("using Ayana;\npublic class Coin : Behaviour\n"), "all are replaced"); });
        // Changed on disk meanwhile: neither is lost.
        w.then(2, [write] { write("Assets/Scripts/Written.cs", "// theirs\n"); });
        w.then(60, [this, expect] { expect(w.find("code.keep-mine") && m_codePanel->buffer()->file().starts_with("using Ayana;\npublic class Coin"), "a file changed on disk while it has changes here asks"); });
        click("code.use-file");
        w.then(4, [this, expect] { expect(m_codePanel->buffer()->file() == "// theirs\n" && !m_codePanel->buffer()->dirty(), "the file's text can be taken"); });
        // A block folded away with the mouse, at its number.
        click("code.tab.written.lua");
        click("code.search");
        w.then(4, [] {
            const ui::DebugRect* line = w.find("code.line-1");
            if (line) ImGui::GetIO().AddMousePosEvent(line->min.x - 11.0f, (line->min.y + line->max.y) * 0.5f);
        });
        w.then(3, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(3, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(4, [this, expect] { expect(m_codePanel->folded() == 1, "a block is folded at its number"); });
        // The foot (TODO 8.9, D-421): each of its buttons opens a list at the top of the text.
        click("code.foot.place");
        w.then(4, [] {});
        type("2:4");
        chord(ImGuiKey_None, ImGuiKey_Enter);
        w.then(4, [this, expect] { expect(m_codePanel->buffer()->main().head == CodePos{1, 3} && !w.find("code.pick"), "Ln, Col goes to a line and a column"); });
        click("code.foot.indent");
        w.then(4, [] {});
        click("code.pick.Change the File to Tabs");
        w.then(4, [this, expect] {
            expect(m_codePanel->buffer()->file().starts_with("function on_update(self, dt)\n\tif dt > 0 then\n\t\tself.x") && m_codePanel->buffer()->tabs() && m_codePanel->buffer()->dirty(), "Spaces changes the whole file to tabs");
        });
        chord(ImGui::GetIO().ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl, ImGuiKey_Z);
        w.then(4, [this, expect, all] { expect(m_codePanel->buffer()->file() == all[0].text && !m_codePanel->buffer()->dirty(), "in one step, that undo takes back: " + m_codePanel->buffer()->file()); });
        click("code.foot.indent");
        w.then(4, [] {});
        type("detect");
        chord(ImGuiKey_None, ImGuiKey_Enter);
        w.then(4, [this, expect] { expect(!m_codePanel->buffer()->tabs() && m_codePanel->buffer()->tabWidth() == 4, "what's typed makes the list shorter, and Return takes the first"); });
        click("code.foot.ends");
        w.then(4, [] {});
        click("code.pick.CRLF");
        save();
        w.then(4, [this, expect, read, all] { expect(m_codePanel->buffer()->crlf() && read(all[0].file).find("dt)\r\n") != std::string::npos, "lines can end as Windows has it"); });
        click("code.foot.ends");
        w.then(4, [] {});
        click("code.pick.LF");
        save();
        w.then(4, [expect, read, all] { expect(read(all[0].file) == all[0].text, "and back"); });
        click("code.foot.language");
        w.then(4, [] {});
        click("code.pick.Python");
        w.then(4, [this, expect] { expect(m_codePanel->buffer()->language() == CodeLanguage::Python, "the language can be chosen"); });
        click("code.foot.language");
        w.then(4, [] {});
        chord(ImGuiKey_None, ImGuiKey_UpArrow); // from the one in use up to the first is far: over the top, and down again
        type("name");
        chord(ImGuiKey_None, ImGuiKey_Enter);
        w.then(4, [this, expect] { expect(m_codePanel->buffer()->language() == CodeLanguage::Lua, "or detected from the name"); });
        // The size of the letters, by the keys and the wheel, never past the largest or the smallest (D-422).
        static CodeLook usual;
        const ImGuiKey mod = ImGui::GetIO().ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
        w.then(1, [this] { usual = m_ctx.codeLook; });
        click("code.line-1");
        chord(mod, ImGuiKey_Equal);
        chord(mod, ImGuiKey_Equal);
        w.then(3, [this, expect] { expect(m_ctx.codeLook.size == CodeLook::kUsual + 2.0f, "Ctrl or Cmd with + makes the letters larger"); });
        chord(mod, ImGuiKey_Minus);
        w.then(3, [this, expect] { expect(m_ctx.codeLook.size == CodeLook::kUsual + 1.0f, "and with - smaller"); });
        chord(mod, ImGuiKey_0);
        w.then(3, [this, expect] { expect(m_ctx.codeLook.size == CodeLook::kUsual, "and with 0 as they were"); });
        for (const float turn : {60.0f, -60.0f}) {
            w.then(2, [mod, turn] {
                ImGui::GetIO().AddKeyEvent(mod, true);
                ImGui::GetIO().AddMouseWheelEvent(0.0f, turn);
            });
            w.then(3, [this, expect, mod, turn] {
                expect(m_ctx.codeLook.size == (turn > 0.0f ? CodeLook::kLargest : CodeLook::kSmallest), "the wheel changes it too, and stops at the end");
                ImGui::GetIO().AddKeyEvent(mod, false);
            });
        }
        chord(mod, ImGuiKey_0);
        // The map: a click goes there, and a right click on it changes it.
        w.then(2, [this, write] {
            std::string text;
            for (int i = 0; i < 600; ++i) text += "local value_" + std::to_string(i) + " = " + std::to_string(i) + "\n";
            write("Assets/Scripts/long.lua", text);
            m_codePanel->openFile(m_project->root / "Assets/Scripts/long.lua");
        });
        w.then(6, [this, expect] { expect(w.find("code.map") && m_codePanel->scroll() == 0.0f, "a long file has a map"); });
        click("code.map");
        w.then(4, [this, expect] { expect(m_codePanel->scroll() > 500.0f, "a click in its middle goes there"); });
        const auto mapMenu = [button, click](const char* item) {
            w.then(3, [] {
                if (const ui::DebugRect* map = w.find("code.map")) ImGui::GetIO().AddMousePosEvent((map->min.x + map->max.x) * 0.5f, map->min.y + 40.0f);
            });
            w.then(3, [button] { button(ImGuiMouseButton_Right, true); });
            w.then(3, [button] { button(ImGuiMouseButton_Right, false); });
            w.then(6, [] {});
            click(item);
            w.then(4, [] {});
        };
        mapMenu("code.map.left");
        w.then(2, [this, expect] {
            const ui::DebugRect *map = w.find("code.map"), *text = w.find("code.text");
            expect(m_ctx.codeLook.mapLeft && map && text && map->max.x <= text->min.x, "it can be at the left");
        });
        mapMenu("code.map.wide");
        mapMenu("code.map.blocks");
        mapMenu("code.map.always");
        w.then(2, [this, expect] { expect(m_ctx.codeLook.mapWidth == CodeLook::kWide && m_ctx.codeLook.mapBlocks && !m_ctx.codeLook.mapViewAlways, "wider, of blocks, and its mark only under the mouse"); });
        mapMenu("code.map.show");
        w.then(2, [this, expect] {
            expect(!m_ctx.codeLook.map && !w.find("code.map"), "or away");
            m_ctx.codeLook = usual;
        });
        click("code.close.long.lua");
        click("code.tab.written.lua");
        // Closing one with changes asks.
        click("code.line-1");
        type("x");
        click("code.close.written.lua");
        w.then(6, [expect] { expect(w.find("code.dont-save") != nullptr, "closing a file with changes asks first"); });
        click("code.dont-save");
        w.then(4, [this, expect, read, all] { expect(m_codePanel->files() == 2 && read(all[0].file) == all[0].text, "and without saving, the file stays as it was"); });
        // A new script in each language, with a name, from the panel's "+".
        struct Made {
            const char *item, *file, *has;
        };
        for (const Made& one : {Made{"code.new.lua", "Assets/Scripts/Lamp Post.lua", "function on_start(self)"}, Made{"code.new.csharp", "Assets/Scripts/LampPost.cs", "public class LampPost : Behaviour"}, Made{"code.new.cpp", "Source/LampPost.cpp", "struct LampPost : Behaviour"}}) {
            click("code.new");
            w.then(4, [] {});
            type("Lamp Post");
            click(one.item);
            w.then(6, [this, expect, read, one] {
                expect(read(one.file).find(one.has) != std::string::npos && m_codePanel->buffer()->file() == read(one.file), std::string(one.file) + " is made and open");
            });
        }
        // An open file that's renamed stays open under its new name, and undo takes it back.
        w.then(2, [this, root] {
            m_codePanel->openFile(root() / "Assets/Scripts/Lamp Post.lua");
            m_ctx.files.rename(root() / "Assets/Scripts/Lamp Post.lua", "lamp.lua");
        });
        w.then(60, [this, expect] {
            expect(w.find("code.tab.lamp.lua") && !w.find("code.tab.Lamp Post.lua") && !m_codePanel->gone(), "a renamed file is followed");
            m_commands.undo();
        });
        w.then(60, [this, expect] { expect(w.find("code.tab.Lamp Post.lua") && !m_codePanel->gone(), "and back, with undo"); });
        w.then(2, [this, root] { m_ctx.files.remove({root() / "Assets/Scripts/Lamp Post.lua"}); });
        w.then(60, [this, expect] {
            expect(w.find("code.tab.Lamp Post.lua") && m_codePanel->gone(), "a deleted one stays open, and is said to be gone");
            m_commands.undo();
        });
        w.then(60, [this, expect] { expect(!m_codePanel->gone(), "until undo brings it back"); });
        // Help while writing (TODO 8.2, D-420): what's asked is the same in each language, and so is what's typed as far as it can be.
        struct Helped {
            std::string file, start, member; // the file, its text up to where one writes, and what's typed for the list
            std::string offered, line, call;     // a name in it, the line that taking it writes, and what the call then says it takes
            std::string text, object;            // a text for the name of an object, and the line with it chosen
            std::string wrong;                   // a line with a name that's nowhere
            std::string end;                     // the rest of the file
        };
        const std::vector<Helped> helped{
            {"Assets/Scripts/helped.lua", "function on_update(self, dt)\n    ", "self:play_cl", "play_clip", "self:play_clip()", "clip: string", "scene.find(\"", "scene.find(\"Helped Door\")", "nowhere()", "\nend\n"},
            {"Assets/Scripts/Helped.cs", "using Ayana;\npublic class Helped : Behaviour\n{\n    public override void OnUpdate(float dt)\n    {\n        ", "Entity.PlayCl", "PlayClip", "Entity.PlayClip()", "string clip", "Scene.Find(\"", "Scene.Find(\"Helped Door\")", "Nowhere();", "\n    }\n}\n"},
            {"Source/Helped.cpp", "#include <ayana/module/Module.h>\nusing namespace ayana::module;\nstruct Helped : Behaviour {\n    void onUpdate(float dt) override {\n        ", "entity.play_cl", "play_clip", "entity.play_clip()", "clip", "scene::find(\"", "scene::find(\"Helped Door\")", "nowhere();", "\n    }\n};\nAYANA_BEHAVIOUR(Helped);\n"}};
        const bool clangd = findTool({}, "clangd") != "clangd";
        w.then(1, [this] { m_scene.info(m_scene.create("Helped Door")).tag = "Door"; });
        const auto until = [](std::function<bool()> what) { w.until(std::move(what)); };
        const auto offers = [this](const std::string& name) {
            const std::vector<std::string> all = m_codePanel->offered();
            return std::ranges::find(all, name) != all.end();
        };
        const auto lineNow = [this] { return m_codePanel->buffer()->lines()[static_cast<usize>(m_codePanel->buffer()->main().head.line)]; };
        for (const Helped& one : helped) {
#if !defined(AYANA_HAS_DOTNET)
            if (one.file.ends_with(".cs")) continue;
#endif
            const bool cpp = one.file.ends_with(".cpp");
            w.then(2, [this, one, write] {
                write(one.file, one.start + one.end);
                m_codePanel->openFile(m_project->root / one.file, static_cast<u32>(std::ranges::count(one.start, '\n')) + 1, 99);
            });
            w.then(6, [] {});
            type(one.member);
            until([offers, one] { return offers(one.offered); });
            w.then(2, [this, one, expect] { expect(!m_codePanel->offered().empty() && m_codePanel->offered()[0] == one.offered && w.find("code.offers"), one.file + ": the engine's names are offered as they're typed"); });
            chord(ImGuiKey_None, ImGuiKey_Tab);
            until([this, one] { return m_codePanel->tip().find(one.call) != std::string::npos; });
            w.then(2, [this, one, expect, lineNow] {
                expect(lineNow().ends_with(one.line) && m_codePanel->buffer()->main().head.column + 1 == static_cast<int>(lineNow().size()), one.file + ": Tab writes it, with the cursor in the call: " + lineNow());
                expect(m_codePanel->tip().find(one.call) != std::string::npos && w.find("code.call"), one.file + ": the call says what it takes: " + m_codePanel->tip());
            });
            chord(ImGuiKey_None, ImGuiKey_End);
            chord(ImGuiKey_None, ImGuiKey_Enter);
            type(one.text.substr(0, one.text.size() - 1)); // a letter at a time, as from a keyboard: its quote opens the list
            type("\"");
            w.then(4, [offers, one, expect] { expect(offers("Helped Door"), one.file + ": the scene's objects are offered in a text for one"); });
            type("helped");
            w.then(3, [] {});
            chord(ImGuiKey_None, ImGuiKey_Enter);
            w.then(3, [one, expect, lineNow] { expect(lineNow().find(one.object) != std::string::npos, one.file + ": Return writes the object's name: " + lineNow()); });
            chord(ImGuiKey_None, ImGuiKey_End);
            chord(ImGuiKey_None, ImGuiKey_Enter);
            type(one.wrong);
            if (cpp && !clangd) continue; // then a build says it
            until([this] { return m_codePanel->isWrong("owhere"); });
            w.then(2, [this, one, expect] { expect(m_codePanel->isWrong("owhere"), one.file + ": a name that's nowhere is underlined"); });
            click("code.foot.problems");
            w.then(4, [this, one, expect] { expect(w.find("code.pick") && !m_codePanel->pickedNames().empty(), one.file + ": the foot's button lists what's wrong"); });
            type("nowhere"); // the call above, which was given nothing, is wrong too
            chord(ImGuiKey_None, ImGuiKey_Enter);
            w.then(4, [one, expect, lineNow] { expect(!w.find("code.pick") && lineNow().find(one.wrong.substr(0, 7)) != std::string::npos, one.file + ": and each leads to its line: " + lineNow()); });
        }
        // To where a name was made: here in another file, with F12.
        w.then(2, [this, write] {
            write("Assets/Scripts/Wallet.cs", "public class Wallet\n{\n    public int Coins;\n}\n");
            write("Assets/Scripts/Payer.cs", "public class Payer\n{\n    int All(Wallet w) => w.Coins;\n}\n");
#if defined(AYANA_HAS_DOTNET)
            m_codePanel->openFile(m_project->root / "Assets/Scripts/Payer.cs", 3, 29);
#endif
        });
#if defined(AYANA_HAS_DOTNET)
        w.then(6, [] {});
        chord(ImGuiKey_None, ImGuiKey_F12);
        until([this] { return m_codePanel->shownFile().filename() == "Wallet.cs"; });
        w.then(2, [this, expect] { expect(m_codePanel->shownFile().filename() == "Wallet.cs" && m_codePanel->buffer()->main().head == CodePos{2, 15}, "F12 goes to where a name was made"); });
#endif
        w.then(2, [this] {
            m_codePanel->closeAll();
            m_codePanel->openFile(m_project->root / "Assets/Scripts/Written.cs");
        });
        // Running: it can be saved while the game plays.
        w.then(2, [this] { play(); });
        click("code.tab.Written.cs");
        click("code.line-1");
        type("y");
        save();
        w.then(3, [this, expect, read] {
            expect(m_ctx.playing && read("Assets/Scripts/Written.cs").find('y') != std::string::npos, "a file can be saved while the game plays");
            stop();
        });
    }

    if (name == "code-search") { // finding in all scripts, and from what went wrong to its line (D-423): the same in Lua, C# and C++
        const auto root = [this] { return m_project->root; };
        const auto write = [root](const std::string& file, const std::string& text) {
            std::filesystem::create_directories((root() / file).parent_path());
            std::ofstream(root() / file, std::ios::binary) << text;
        };
        const auto type = [](std::string text) { w.then(3, [text] { ImGui::GetIO().AddInputCharactersUTF8(text.c_str()); }); };
        const auto key = [](ImGuiKey k) {
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, true); });
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, false); });
        };
        const auto searched = [this] {
            w.then(3, [] {});
            w.until([this] { return !m_codePanel->searching(); });
            w.then(3, [] {});
        };
        const auto names = [this] {
            std::string all;
            for (const CodeHits& f : m_codePanel->foundInAll().files)
                for (const CodeHit& h : f.all) all += std::format("{}:{} ", f.name, h.range.from.line + 1);
            return all;
        };
        w.then(1, [this, write] {
            openFloatingPanel("Code", {1420.0f, 60.0f}, {1000.0f, 480.0f});
            write("Assets/Scripts/finds.lua", "local lantern = 1\nprint(lantern)\n");
            write("Assets/Scripts/Finds.cs", "public class Finds\n{\n    int Lantern = 2;\n}\n");
            write("Source/finds.h", "// one\n\nstruct Lantern { int lanterns; };\n");
            write("Assets/Data/finds.txt", "lantern\n");
        });
        w.then(6, [] {});
        w.then(1, [this] {
            m_codePanel->closeAll();
            showPanel("Code");
            m_codePanel->openSearch(); // Edit > Find in All Scripts, with no file open
        });
        w.then(6, [] {});
        type("lantern");
        searched();
        w.then(2, [names, expect] {
            expect(names() == "Assets/Scripts/Finds.cs:3 Assets/Scripts/finds.lua:1 Assets/Scripts/finds.lua:2 Source/finds.h:3 Source/finds.h:3 ", "a word is found in the scripts of every language, and only there: " + names());
        });
        click("code.all.case");
        searched();
        w.then(2, [names, expect] { expect(names() == "Assets/Scripts/finds.lua:1 Assets/Scripts/finds.lua:2 Source/finds.h:3 ", "or with its capitals: " + names()); });
        click("code.all.word");
        searched();
        w.then(2, [names, expect] { expect(names() == "Assets/Scripts/finds.lua:1 Assets/Scripts/finds.lua:2 ", "or as a whole word: " + names()); });
        click("code.all.case");
        click("code.all.word");
        searched();
        w.then(2, [] { w.move("code.all.edge", 0.5f, 0.5f); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [] { ImGui::GetIO().AddMousePosEvent(ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y - 150.0f); });
        w.then(3, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(3, [expect] { expect(w.find("code.all.Source/finds.h:3") != nullptr, "its edge can be dragged, to see more of the list"); });
        click("code.all.Source/finds.h:3");
        w.then(6, [this, expect] {
            expect(m_codePanel->shownFile().filename() == "finds.h" && m_codePanel->buffer()->text(m_codePanel->buffer()->main().range()) == "Lantern" && m_codePanel->buffer()->main().head.line == 2, "a click opens the script there");
            const ui::DebugRect *text = w.find("code.text"), *all = w.find("code.all");
            expect(text && all && text->max.y <= all->min.y, "and the list stays, below the text");
        });
        // Text that isn't saved yet is searched as it is.
        w.then(2, [this, root] { m_codePanel->restore(root() / "Source/finds.h", "// lantern\n"); });
        w.then(30, [] {});
        searched();
        w.then(2, [names, expect] { expect(names().ends_with("finds.lua:2 Source/finds.h:1 "), "what isn't saved is searched too: " + names()); });
        click("code.all.find");
        key(ImGuiKey_DownArrow);
        key(ImGuiKey_Enter);
        w.then(6, [this, expect] { expect(m_codePanel->shownFile().filename() == "finds.lua" && m_codePanel->buffer()->main().head == CodePos{0, 13}, "the arrows and Return go there as well"); });
        click("code.all.find");
        key(ImGuiKey_Escape);
        w.then(4, [this, expect] {
            expect(!w.find("code.all"), "Escape closes the list");
            m_codePanel->closeAll();
            std::filesystem::remove(m_project->root / "Source/finds.h");
        });

        // The game runs; saving changes it, a mistake is a click away in the Console, and mending it goes on.
        struct Runs {
            std::string language, file, object, start, end; // a script, up to what it does in each frame and after it
            std::string first, second;                      // which leaves a different name on its object
            std::string stops;                              // a line that stops it as it runs; empty: there it would end the editor
        };
        std::vector<Runs> all{{"Lua", "Assets/Scripts/runs.lua", "Runs Lua", "function on_update(self, dt)\n", "\nend\n", "    self.tag = \"one\"", "    self.tag = \"two\"", "    error(\"boom\")"}};
#if defined(AYANA_HAS_DOTNET)
        all.push_back({"C#", "Assets/Scripts/RunsCs.cs", "Runs C#", "using Ayana;\npublic class RunsCs : Behaviour\n{\n    public override void OnUpdate(float dt)\n    {\n", "\n    }\n}\n", "        Entity.Tag = \"one\";", "        Entity.Tag = \"two\";", "        throw new System.Exception(\"boom\");"});
#endif
        all.push_back({"C++", "Source/RunsCpp.cpp", "Runs C++", "#include <ayana/module/Module.h>\nusing namespace ayana::module;\nstruct RunsCpp : Behaviour {\n    void onUpdate(float dt) override {\n        (void)dt;\n", "\n    }\n};\nAYANA_BEHAVIOUR(RunsCpp);\n", "        entity.set_tag(\"one\");", "        entity.set_tag(\"two\");", ""});
        const auto tagOf = [this](const std::string& object) {
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == object) return m_scene.info(e).tag;
            return std::string();
        };
        const auto save = [this, click](const Runs& one, std::string body) {
            w.then(3, [this, one, body] {
                m_hasReloadStatus = false;
                m_codePanel->restore(m_project->root / one.file, one.start + body + one.end);
                showPanel("Code");
            });
            w.then(4, [] {});
            click("code.save");
        };
        const auto reports = [this](const Runs& one, ScriptReloadEvent::State state) {
            for (int i = 0; i < 4; ++i) w.until([this, one, state] { return m_hasReloadStatus && m_reloadStatus.language == one.language && m_reloadStatus.state == state; }); // a C++ build can take minutes on a busy machine
        };
        const auto clickError = [this, button](const Runs& one) { // the newest row about this file
            w.then(4, [this] { showPanel("Console"); });
            w.then(6, [this, one] {
                const std::string file = std::filesystem::path(one.file).filename().string();
                for (const ConsolePanel::LinkRow& r : m_consolePanel->linkRows())
                    if (r.file.ends_with(file)) ImGui::GetIO().AddMousePosEvent(r.min.x + 60.0f, (r.min.y + r.max.y) * 0.5f);
            });
            w.then(3, [button] { button(ImGuiMouseButton_Left, true); });
            w.then(3, [button] { button(ImGuiMouseButton_Left, false); });
            w.then(6, [] {});
        };
        w.then(2, [this, all, write] {
            allowErrors(true); // those that are made on purpose
            createCppBehaviour("RunsCpp"); // with the files a C++ module is built from
            for (const Runs& one : all) {
                write(one.file, one.start + one.first + one.end);
                const bool lua = one.language == "Lua", cs = one.language == "C#";
                scene::addScript(m_scene, m_scene.create(one.object), scene::makeScript(lua ? scene::ScriptLanguage::Lua : cs ? scene::ScriptLanguage::CSharp : scene::ScriptLanguage::Cpp, lua ? "Scripts/runs.lua" : cs ? "RunsCs" : "RunsCpp"));
            }
        });
        w.then(60, [] {}); // the new files are noticed
        w.then(2, [this] { play(); });
        w.then(10, [this, all, expect, tagOf] {
            expect(m_ctx.playing, "the game runs");
            for (const Runs& one : all) expect(tagOf(one.object) == "one", one.file + ": its script runs: " + tagOf(one.object));
        });
        for (const Runs& one : all) {
            const int line = static_cast<int>(std::ranges::count(one.start, '\n'));
            save(one, one.second);
            reports(one, ScriptReloadEvent::State::Reloaded);
            w.then(6, [this, one, expect, tagOf] {
                expect(m_ctx.playing && m_hasReloadStatus && m_reloadStatus.instances == 1 && tagOf(one.object) == "two", one.file + ": saving it changes the running game: " + tagOf(one.object));
            });
            // One that the compiler finds.
            save(one, one.second + "\n        nonsense = = 1;");
            reports(one, ScriptReloadEvent::State::Failed);
            w.then(4, [this] { m_codePanel->openFile(m_project->root / "Assets/Scripts/finds.lua"); });
            clickError(one);
            w.then(30, [this, one, line, expect] {
                const CodeBuffer* b = m_codePanel->buffer();
                expect(b && m_codePanel->shownFile().filename() == std::filesystem::path(one.file).filename() && b->main().head.line == line + 1, std::format("{}: its error in the Console leads to its line: {}", one.file, b ? b->main().head.line + 1 : 0));
                expect(m_codePanel->shownFile() == (m_project->root / one.file).lexically_normal() && m_codePanel->files() <= 4, one.file + ": in the tab it has already: " + m_codePanel->shownFile().string());
                expect(m_codePanel->problems() > 0, one.file + ": and it's marked there");
            });
            if (!one.stops.empty()) { // and one that shows only as it runs
                save(one, one.stops);
                reports(one, ScriptReloadEvent::State::Reloaded);
                w.then(10, [this] { m_codePanel->openFile(m_project->root / "Assets/Scripts/finds.lua"); });
                clickError(one);
                w.then(30, [this, one, line, expect] {
                    const CodeBuffer* b = m_codePanel->buffer();
                    expect(b && m_codePanel->shownFile().filename() == std::filesystem::path(one.file).filename() && b->main().head.line == line && m_codePanel->isWrong("boom"), std::format("{}: what stopped it as it ran is marked on its line: {}", one.file, b ? b->main().head.line + 1 : 0));
                });
            }
            save(one, one.first);
            reports(one, ScriptReloadEvent::State::Reloaded);
            w.then(30, [this, one, expect, tagOf] { expect(tagOf(one.object) == "one" && !m_codePanel->isWrong("boom") && !m_codePanel->isWrong("nonsense"), one.file + ": mended, it runs again, and nothing is marked any more: " + tagOf(one.object)); });
        }
        w.then(2, [this, expect] {
            expect(m_ctx.playing, "all of it while the game went on");
            stop();
            allowErrors(false);
        });
    }

    if (name == "flow-files") { // a graph's script is written with it, in each language (D-427)
        struct Kind {
            flow::Language language;
            std::string script, renamed;
        };
        static const std::vector<Kind> all{{flow::Language::Lua, "Assets/Scripts/NewFlow.lua", "Assets/Scripts/Swinging lamp.lua"},
                                           {flow::Language::CSharp, "Assets/Scripts/NewFlow.cs", "Assets/Scripts/SwingingLamp.cs"},
                                           {flow::Language::Cpp, "Source/NewFlow.cpp", "Source/SwingingLamp.cpp"}};
        static std::string path, script, first;
        static usize steps = 0;
        static scene::EntityId lamp;
        const auto read = [this](const std::string& file) { return readTextFile(m_project->root / file).value_or(std::string()); };
        const auto exists = [this](const std::string& file) { return std::filesystem::exists(m_project->root / file); };
        for (usize i = 0; i < all.size(); ++i) {
            const std::string what = flow::languageName(all[i].language);
            w.then(2, [this, expect, read, exists, i, what] {
                const Kind& k = all[i];
                steps = m_commands.undoCount();
                path = m_ctx.flow.create("Scripts", k.language);
                expect(path == "Scripts/NewFlow.flow" && exists(k.script) && m_commands.undoCount() == steps + 1, what + ": a new graph has its script, in one undo step (" + path + ")");
                m_commands.undo();
                expect(!exists("Assets/" + path) && !exists(k.script), what + ": one undo takes both away");
                m_commands.redo();
                expect(exists("Assets/" + path) && exists(k.script), what + ": and one redo brings them back");
                first = read(k.script);
            });
            w.then(2, [this, expect, read, i, what] {
                const Kind& k = all[i];
                flow::Graph g = flow::readGraph(read("Assets/" + path)).graph;
                const int say = g.add("print", {200.0f, 0.0f});
                g.find(say)->values["message"] = flow::Value::of(std::string("lamp on"));
                g.find(1)->then["then"] = say;
                const auto done = m_ctx.flow.save(path, g, "Add Print", false);
                expect(done.state == EditorContext::FlowWritten::State::Written && done.problems.empty() && read(k.script).find("lamp on") != std::string::npos, what + ": a changed graph writes its script again");
                m_commands.undo();
                expect(read(k.script) == first && read("Assets/" + path).find("lamp on") == std::string::npos, what + ": one undo changes both back");
                m_commands.redo();
                // Fetched with Git, or written in another editor.
                std::string text = read("Assets/" + path);
                text.replace(text.find("lamp on"), 7, "lamp off");
                std::ofstream(m_project->root / "Assets" / path, std::ios::binary) << text;
                m_ctx.assetOps.refresh();
                expect(read(k.script).find("lamp off") != std::string::npos, what + ": so does one that changed on disk");
                // One with a mistake leaves what worked.
                const std::string good = read(k.script);
                g.find(say)->kind = "no_such_node";
                const auto wrong = m_ctx.flow.save(path, g, "Break", false);
                expect(wrong.problems.size() == 1 && read(k.script) == good, what + ": a graph with a problem keeps the script that worked");
                m_commands.undo();
            });
            w.then(2, [this, expect, what] {
                lamp = m_scene.create("Lamp");
                const auto runs = m_ctx.flow.script(path);
                expect(runs.has_value(), what + ": an object can run it");
                if (!runs) return;
                expect(objectsUsing(m_ctx, path).empty(), what + ": no object uses it yet");
                scene::addScript(m_scene, lamp, runs->first, runs->second);
                expect(objectsUsing(m_ctx, path) == std::vector{lamp}, what + ": one that runs its script uses it");
                m_commands.markEdit("Lamp");
            });
            w.then(3, [this, expect, read, exists, i, what] {
                const Kind& k = all[i];
                const std::string error = m_ctx.assetOps.rename(path, "Swinging lamp");
                const auto source = [this] { return scene::scriptSource(m_scene.get<scene::Scripts>(lamp)->entries[0]); };
                const std::string named = std::filesystem::path(k.renamed).stem().string();
                expect(error.empty() && exists(k.renamed) && !exists(k.script) && read(k.renamed).find("from Swinging lamp.flow") != std::string::npos && !flow::changedByHand(read(k.renamed)), what + ": the script is renamed with its graph " + error);
                expect(source().find(named) != std::string::npos, what + ": and the object still runs it: " + source());
                m_commands.undo();
                expect(exists(k.script) && !exists(k.renamed) && source().find("NewFlow") != std::string::npos && read(k.script).find("from NewFlow.flow") != std::string::npos, what + ": one undo gives all of them their name back: " + source());
            });
            w.then(2, [this, expect, read, exists, i, what] {
                const Kind& k = all[i];
                std::filesystem::create_directories(m_assets.absolutePath("Lamps"));
                m_ctx.assetOps.refresh();
                m_ctx.files.move({m_assets.absolutePath(path)}, m_assets.absolutePath("Lamps"));
                const std::string beside = k.language == flow::Language::Cpp ? k.script : "Assets/Lamps/" + std::filesystem::path(k.script).filename().string();
                expect(exists("Assets/Lamps/NewFlow.flow") && exists(beside), what + ": the script is moved with its graph");
                m_commands.undo();
                expect(exists("Assets/" + path) && exists(k.script), what + ": and back");
                // Changed by hand: it's kept, until one says otherwise.
                std::ofstream(m_project->root / k.script, std::ios::binary | std::ios::app) << "\n";
                flow::Graph g = flow::readGraph(read("Assets/" + path)).graph;
                g.add("fixed_update", {0.0f, 400.0f});
                const std::string mine = read(k.script);
                const auto kept = m_ctx.flow.save(path, g, "Add", false);
                expect(kept.state == EditorContext::FlowWritten::State::ByHand && read(k.script) == mine && !m_ctx.flow.trouble(kept).empty(), what + ": a script changed by hand isn't written over");
                expect(m_ctx.flow.save(path, g, "Write", true).state == EditorContext::FlowWritten::State::Written && !flow::changedByHand(read(k.script)), what + ": unless it's asked for");
                // And another's of that name never.
                std::ofstream(m_project->root / k.script, std::ios::binary) << "-- mine\n";
                expect(m_ctx.flow.save(path, g, "Write", true).state == EditorContext::FlowWritten::State::Taken && read(k.script) == "-- mine\n", what + ": a script that isn't the graph's never is");
                m_scene.destroy(lamp);
                m_commands.markEdit("Clear");
                m_ctx.files.remove({m_assets.absolutePath(path), m_project->root / k.script});
                expect(!exists(k.script), what + ": it's gone for the next");
            });
        }
    }

    if (name == "flow") { // the Flow panel (D-428): what a coin does when it's picked up, made with the mouse
        static std::string path;
        static usize steps = 0;
        static scene::EntityId coin;
        const auto read = [this](const std::string& file) { return readTextFile(m_project->root / file).value_or(std::string()); };
        const auto has = [read](const std::string& file, std::string_view what) { return read(file).find(what) != std::string::npos; };
        const auto type = [](const char* text) { w.then(3, [text] { ImGui::GetIO().AddInputCharactersUTF8(text); }); };
        const auto key = [](ImGuiKey k) {
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, true); });
            w.then(3, [k] { ImGui::GetIO().AddKeyEvent(k, false); });
        };
        const auto pull = [hover, button](const std::string& from, const std::string& to, float x = 0.5f, float y = 0.5f) {
            hover(from);
            w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
            hover(to, x, y);
            hover(to, x, y);
            w.then(3, [button] { button(ImGuiMouseButton_Left, false); });
        };
        const auto pick = [type, key](const char* what) { // in the list that's open
            type(what);
            key(ImGuiKey_Enter);
        };
        const auto fill = [click, type, key](const std::string& field, const char* what) {
            click(field);
            key(ImGuiKey_End);
            type(what);
            key(ImGuiKey_Enter);
        };
        const auto kindOf = [this](int id) {
            const flow::Node* n = m_flowPanel->graph().find(id);
            return n ? n->kind : std::string("none");
        };
        w.then(1, [this] {
            path = m_ctx.flow.create("Scripts", flow::Language::Lua);
            openFlow(path, 0);
            openFloatingPanel("Flow", {40.0f, 60.0f}, {1360.0f, 780.0f});
        });
        w.then(8, [this, expect] {
            expect(w.find("flow.box.1") && w.find("flow.box.2") && w.find("flow.out.1.0"), "a new graph is shown, with its events");
            for (const int id : {1, 2}) m_flowPanel->canvasForChecks().selected.insert(id);
        });
        w.then(2, [this] { if (m_ctx.panelCommands.remove) m_ctx.panelCommands.remove(); });
        w.then(3, [this, expect] { expect(m_flowPanel->graph().nodes.empty(), "Delete removes the selected nodes"); });
        click("flow.add");
        pick("trigger enter");
        w.then(4, [expect, kindOf] { expect(kindOf(1) == "trigger_enter", "a node is found by its name: " + kindOf(1)); });
        drag("flow.box.1", "flow", 0.12f, 0.2f);
        pull("flow.out.1.0", "flow", 0.38f, 0.2f);
        pick("if");
        w.then(4, [this, expect, kindOf] {
            const flow::Node* n = m_flowPanel->graph().find(1);
            expect(kindOf(2) == "if" && n->then.contains("then") && n->then.at("then") == 2, "a wire let go over nothing asks for the next step: " + kindOf(2));
        });
        pull("flow.in.2.1", "flow", 0.36f, 0.62f); // its condition
        pick("equals");
        pull("flow.in.3.0", "flow", 0.18f, 0.8f);
        type("tag");
        click("flow.add.object.tag");
        w.then(4, [this, expect, kindOf] {
            const flow::Graph& g = m_flowPanel->graph();
            expect(kindOf(3) == "equals" && kindOf(4) == "object.tag" && g.find(2)->from.contains("condition") && g.find(3)->from.contains("a"), "and so does one from a value: " + kindOf(3) + ", " + kindOf(4));
        });
        pull("flow.out.1.1", "flow.in.4.0");
        w.then(3, [this, expect] { expect(m_flowPanel->graph().find(4)->from.contains("object"), "a wire goes from pin to pin"); });
        // One that doesn't fit is refused, and says why.
        w.then(1, [this] { steps = m_commands.undoCount(); });
        pull("flow.out.4.0", "flow.in.2.1");
        w.then(3, [this, expect] { expect(m_commands.undoCount() == steps && m_flowPanel->graph().find(2)->from.at("condition").node == 3, "a text isn't yes or no"); });
        click("flow.box.3");
        fill("flow.input.b", "Player");
        w.then(4, [this, expect] {
            const auto& v = m_flowPanel->graph().find(3)->values;
            expect(v.contains("b") && v.at("b").text == "Player", "a value is typed in Settings");
        });
        pull("flow.out.2.0", "flow", 0.66f, 0.2f);
        pick("send message");
        click("flow.box.5");
        click("flow.input.name");
        w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGui::GetIO().ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl, true); });
        key(ImGuiKey_A);
        w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGui::GetIO().ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl, false); });
        type("coin");
        key(ImGuiKey_Enter);
        pull("flow.out.5.0", "flow", 0.66f, 0.55f);
        type("destroy");
        click("flow.add.object.destroy");
        w.then(4, [this, expect, has] {
            expect(m_flowPanel->script().problems.empty() && has("Assets/Scripts/NewFlow.lua", "function on_trigger_enter(self, other)") && has("Assets/Scripts/NewFlow.lua", "if other.tag == \"Player\" then") &&
                       has("Assets/Scripts/NewFlow.lua", "events.emit(\"coin\")") && has("Assets/Scripts/NewFlow.lua", "self:destroy()"),
                   "the graph is a script: " + m_flowPanel->script().text);
        });
        // A variable, which an object has its own value of.
        click("flow");
        click("flow.add-variable");
        fill("flow.variable.0.name", "_bonus");
        click("flow.variable.0.shown");
        w.then(4, [this, expect] {
            const auto& v = m_flowPanel->graph().variables;
            expect(v.size() == 1 && v[0].name == "speed_bonus" && v[0].shown, "a variable is made, named and shown in the Inspector" + (v.empty() ? std::string() : ": " + v[0].name));
            coin = m_scene.create("Coin");
            const auto runs = m_ctx.flow.script(path);
            scene::ScriptEntry& entry = scene::addScript(m_scene, coin, runs->first, runs->second);
            scene::ScriptProperty own;
            own.name = "speed_bonus", own.number = 7.0;
            entry.properties.push_back(own);
            m_commands.markEdit("Coin");
        });
        // The code beside it.
        hover("flow.views", 0.75f);
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(4, [this, expect] {
            const auto& nodes = m_flowPanel->script().nodes;
            const auto line = std::ranges::find(nodes, 5);
            expect(w.find("flow.code") && line != nodes.end(), "the script is shown beside the graph");
        });
        w.then(1, [this] {
            const auto& nodes = m_flowPanel->script().nodes;
            w.move(std::format("flow.code.{}", std::ranges::find(nodes, 5) - nodes.begin() + 1), 0.5f, 0.5f);
        });
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(3, [this, expect] { expect(m_flowPanel->canvas().selected == std::set{5}, "a line of it leads to its node"); });
        // The other languages: the script, the object that runs it and what it had set all follow.
        struct Other {
            const char* id;
            std::string file, before, says, property;
        };
        static const std::vector<Other> others{{"csharp", "Assets/Scripts/NewFlow.cs", "Assets/Scripts/NewFlow.lua", "if (other.Tag == \"Player\")", "SpeedBonus"},
                                               {"cpp", "Source/NewFlow.cpp", "Assets/Scripts/NewFlow.cs", "if (other.tag() == \"Player\")", "speedBonus"},
                                               {"lua", "Assets/Scripts/NewFlow.lua", "Source/NewFlow.cpp", "if other.tag == \"Player\" then", "speed_bonus"}};
        for (usize i = 0; i < others.size(); ++i) {
            w.then(1, [this] { steps = m_commands.undoCount(); });
            click("flow.language");
            click(std::string("flow.language.") + others[i].id);
            w.then(4, [this, expect, has, i] {
                const Other& o = others[i];
                const scene::ScriptEntry& entry = m_scene.get<scene::Scripts>(coin)->entries[0];
                expect(has(o.file, o.says), std::string(o.id) + ": the graph writes this now: " + m_flowPanel->script().text);
                expect(!std::filesystem::exists(m_project->root / o.before), std::string(o.id) + ": and not the one before");
                expect(scene::scriptSource(entry).find("NewFlow") != std::string::npos && entry.properties.size() == 1 && entry.properties[0].name == o.property && entry.properties[0].number == 7.0,
                       std::string(o.id) + ": the object runs it, with its own value: " + scene::scriptSource(entry) + " " + entry.properties[0].name);
                expect(m_commands.undoCount() == steps + 1, std::string(o.id) + ": in one undo step");
            });
        }
        // The Console's line about a graph leads to its node.
        w.then(1, [this, read] {
            const std::string text = read("Assets/" + path);
            Diagnostic d;
            d.file = path;
            d.line = static_cast<u32>(std::ranges::count(std::string_view(text).substr(0, text.find("\nnode 3 ")), '\n')) + 3; // under its first line
            openDiagnostic(d);
        });
        w.then(4, [this, expect] { expect(m_flowPanel->canvas().selected == std::set{3}, "a line of the file leads to its node"); });
    }

    if (name == "flow-watch") { // a graph is watched while the game plays (D-429): the same in Lua, C# and C++
        static scene::EntityId object;
        static const std::string kGraph = R"(flow 1
language LANGUAGE

variable count number 0

variable big bool false

node 1 update 0 0
  then -> 2
node 2 change 240 0
  variable = "count"
  by = 1
  then -> 3
node 3 if 480 0
  condition <- 5 result
  then -> 4
node 4 set 720 0
  variable = "big"
  value = true
node 5 greater 240 160
  a <- 6 result
  b = 3
node 6 get 0 160
  variable = "count"
)";
        struct One {
            const char* language;
            std::string graph, script;
        };
        static const std::vector<One> all{{"lua", "Scripts/WatchLua.flow", "Assets/Scripts/WatchLua.lua"},
#if AYANA_HAS_DOTNET
                                          {"csharp", "Scripts/WatchCs.flow", "Assets/Scripts/WatchCs.cs"},
#endif
                                          {"cpp", "Scripts/WatchCpp.flow", "Source/WatchCpp.cpp"}};
        const auto read = [this](const std::string& file) { return readTextFile(m_project->root / file).value_or(std::string()); };
        const auto seen = [this](usize i) { return m_flowWatch.seen(all[i].graph, object); };
        for (usize i = 0; i < all.size(); ++i) {
            const std::string is = all[i].language;
            w.then(8, [this, expect, read, i, is] { // Stop has brought the Scene view back
                std::string text = kGraph;
                text.replace(text.find("LANGUAGE"), 8, all[i].language);
                std::ofstream(m_assets.absolutePath(all[i].graph), std::ios::binary) << text;
                applyAssetChanges(m_assets.refresh());
                expect(read(all[i].script).find("Written by Flow") != std::string::npos, is + ": the graph has its script");
                object = m_scene.create("Counter " + is);
                const auto runs = m_ctx.flow.script(all[i].graph);
                if (runs) scene::addScript(m_scene, object, runs->first, runs->second);
                m_commands.markEdit("Counter");
                openFlow(all[i].graph, 0);
                openFloatingPanel("Flow", {1410.0f, 60.0f}, {1360.0f, 780.0f});
            });
            w.then(10, [] {});
            click("flow.watch");
            w.then(3, [this, expect, i, is] {
                expect(m_flowWatch.watched.contains(all[i].graph), is + ": the eye watches it");
                m_ctx.selectOnly(object);
                play(); // waits for the build
                expect(m_ctx.playing, is + ": it plays");
            });
            w.then(8, [this, i] { openFlow(all[i].graph, 0); }); // Play brought the Game view to the front
            w.until([seen, i] { const auto* o = seen(i); return o && o->nodes.contains(4); });
            w.then(10, [this, expect, seen, read, i, is] {
                const auto* o = seen(i);
                const auto value = o ? o->values.find(std::pair(6, std::string("result"))) : decltype(o->values.end()){};
                expect(o && o->nodes.contains(1) && o->nodes.contains(4), is + ": it says which nodes it came to");
                expect(o && value != o->values.end() && value->second.value.number > 3.0, is + ": and what a value is");
                expect(w.find("flow.shows.6.0") && w.find("flow.shows.5.0"), is + ": the values are beside their pins");
                expect(m_flowPanel->script().text.find("is watched") != std::string::npos, is + ": what runs is what's shown");
                expect(read(all[i].script).find("low.at(") == std::string::npos && read(all[i].script).find("flow::at(") == std::string::npos, is + ": the script itself is as it was");
            });
            click("flow.box.4", ImGuiMouseButton_Right);
            click("flow.stop-here");
            w.until([this] { return m_ctx.paused; });
            w.then(6, [this, expect, is] {
                expect(m_ctx.paused && m_flowPanel->canvas().selected == std::set{4} && m_ctx.selected == object, is + ": the game stops at a node, and shows it");
                expect(w.find("flow.stop.4") != nullptr, is + ": which has a mark");
            });
            click("flow.watch"); // not watched any more: no stop either, and the game goes on with its own script
            w.then(2, [this, expect, i, is] {
                expect(!m_flowWatch.watched.contains(all[i].graph) && m_flowWatch.stops.empty(), is + ": the eye again stops watching");
                m_ctx.paused = false;
            });
            w.until([this] {
#if AYANA_HAS_DOTNET
                if (m_csharpBuild.valid()) return false;
#endif
                return !m_cppBuild.valid();
            });
            static u64 before = 0;
            w.then(5, [seen, i] { before = seen(i) ? seen(i)->order : 0; });
            w.then(12, [this, expect, seen, i, is] {
                expect(m_ctx.playing && !m_ctx.paused && seen(i) && seen(i)->order == before, is + ": then nothing is said");
                stop();
                // An error in the script leads to its node.
                const std::string text = readTextFile(m_project->root / all[i].script).value_or(std::string());
                Diagnostic d;
                d.file = (m_project->root / all[i].script).string();
                d.line = static_cast<u32>(std::ranges::count(std::string_view(text).substr(0, text.find("+= 1")), '\n')) + 1;
                openDiagnostic(d);
            });
            w.then(4, [this, expect, i, is] {
                expect(m_flowPanel->path() == all[i].graph && m_flowPanel->canvas().selected == std::set{2}, is + ": a line of the script leads to its node");
                m_scene.destroy(object);
            });
        }
    }

    if (name == "flow-own") { // a node of one's own (D-430): the same in Lua, C# and C++
        static usize steps = 0;
        static const std::string kGraph = R"(flow 1
language LANGUAGE

node 1 start 0 0
  then -> 2
node 2 print 240 0
  message = "hello there"
  then -> 3
node 3 object.position.set 480 0
  position <- 4 result
node 4 vector 240 160
  x = 2
)";
        struct One {
            const char* language;
            std::string graph, script, name, id;
        };
        static const std::vector<One> all{{"lua", "Scripts/OwnLua.flow", "Assets/Scripts/OwnLua.lua", "Greet Lua", "own.greet_lua"},
#if AYANA_HAS_DOTNET
                                          {"csharp", "Scripts/OwnCs.flow", "Assets/Scripts/OwnCs.cs", "Greet Cs", "own.greet_cs"},
#endif
                                          {"cpp", "Scripts/OwnCpp.flow", "Source/OwnCpp.cpp", "Greet Cpp", "own.greet_cpp"}};
        const auto read = [this](const std::string& file) { return readTextFile(m_project->root / file).value_or(std::string()); };
        const auto has = [read](const std::string& file, std::string_view what) { return read(file).find(what) != std::string::npos; };
        const auto scripts = [this](const std::string& name) { // that a node must not have
            std::error_code ec;
            return std::filesystem::exists(m_project->root / "Assets/Scripts" / (name + ".lua"), ec) || std::filesystem::exists(m_project->root / "Assets/Scripts" / (name + ".cs"), ec) || std::filesystem::exists(m_project->root / "Source" / (name + ".cpp"), ec);
        };
        for (usize i = 0; i < all.size(); ++i) {
            const std::string is = all[i].language;
            w.then(4, [this, i] {
                std::string text = kGraph;
                text.replace(text.find("LANGUAGE"), 8, all[i].language);
                std::ofstream(m_assets.absolutePath(all[i].graph), std::ios::binary) << text;
                applyAssetChanges(m_assets.refresh());
                openFlow(all[i].graph, 0);
                openFloatingPanel("Flow", {1410.0f, 60.0f}, {1360.0f, 780.0f});
            });
            w.then(10, [this] {
                m_flowPanel->canvasForChecks().selected = {2, 3, 4};
                steps = m_commands.undoCount();
            });
            click("flow.box.2", ImGuiMouseButton_Right);
            click("flow.make-node");
            w.then(4, [expect, is] { expect(w.find("flow.node-name") != nullptr, is + ": the selected nodes can be made into one"); });
            click("flow.node-make");
            w.then(3, [this, expect, is] { expect(w.find("flow.node-name") && m_commands.undoCount() == steps, is + ": which needs a name"); });
            click("flow.node-name");
            w.then(3, [i] { ImGui::GetIO().AddInputCharactersUTF8(all[i].name.c_str()); });
            click("flow.node-make");
            w.then(8, [this, expect, has, scripts, i, is] {
                const std::string node = "Assets/Scripts/" + all[i].name + ".flow";
                const auto& nodes = m_flowPanel->graph().nodes;
                expect(nodes.size() == 2 && nodes.back().kind == all[i].id, is + ": they are one node now");
                expect(has(node, "node_start") && has(node, "hello there") && !scripts(all[i].name), is + ": with a file of its own, and no script");
                expect(has(all[i].script, "hello there") && m_flowPanel->script().problems.empty(), is + ": the graph's script does the same");
                expect(m_commands.undoCount() == steps + 1, is + ": in one undo step");
            });
            w.then(2, [this] { m_flowPanel->canvasForChecks().selected.clear(); });
            w.then(1, [this, i] { // by its number, which the graph gave it
                static std::string box;
                box = std::format("flow.box.{}", m_flowPanel->graph().nodes.back().id);
                w.move(box, 0.5f, 0.15f);
                (void)i;
            });
            for (int n = 0; n < 2; ++n) {
                w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
                w.then(1, [button] { button(ImGuiMouseButton_Left, false); });
            }
            w.then(8, [this, expect, i, is] {
                expect(m_flowPanel->path() == "Scripts/" + all[i].name + ".flow", is + ": a double click opens it");
                expect(m_flowPanel->script().text.find("hello there") != std::string::npos && m_flowPanel->script().problems.empty(), is + ": and its code is shown");
                expect(!w.find("flow.watch"), is + ": it isn't watched by itself");
                flow::Graph g = m_flowPanel->graph();
                for (flow::Node& n : g.nodes)
                    if (n.kind == "print") n.values["message"] = flow::Value::of(std::string("good evening"));
                m_ctx.flow.save(m_flowPanel->path(), g, "Change Message", false);
            });
            w.then(8, [expect, has, i, is] { expect(has(all[i].script, "good evening") && !has(all[i].script, "hello there"), is + ": what uses it follows when it changes"); });
            w.then(2, [this, expect, i, is] {
                steps = m_commands.undoCount();
                const std::string error = m_ctx.files.rename(m_assets.absolutePath("Scripts/" + all[i].name + ".flow"), "Welcome " + is);
                expect(error.empty() && m_commands.undoCount() == steps + 1, is + ": it can have another name, in one undo step " + error);
            });
            w.then(8, [expect, has, i, is] {
                expect(has("Assets/" + all[i].graph, "own.welcome_" + is) && !has("Assets/" + all[i].graph, all[i].id), is + ": which the graphs that use it follow");
                expect(has(all[i].script, "good evening"), is + ": and their scripts are whole");
            });
            w.then(2, [this] { m_commands.undo(); });
            w.then(8, [expect, has, i, is] { expect(has("Assets/" + all[i].graph, all[i].id) && has(all[i].script, "good evening"), is + ": undo gives it its name back"); });
            w.then(2, [this] { m_commands.undo(); }); // the message
            w.then(8, [expect, has, i, is] { expect(has(all[i].script, "hello there"), is + ": and what it said"); });
            w.then(2, [this] { m_commands.undo(); }); // the node
            w.then(8, [this, expect, has, i, is] {
                std::error_code ec;
                expect(!std::filesystem::exists(m_project->root / ("Assets/Scripts/" + all[i].name + ".flow"), ec) && has("Assets/" + all[i].graph, "node 4 vector"), is + ": and the nodes their places");
                expect(has(all[i].script, "hello there"), is + ": with the script they had");
            });
        }
    }

    if (name == "flow-assist") { // Assist makes a graph and changes one, as Proposals (D-431), with the mock provider: the same in Lua, C# and C++
        static usize steps = 0;
        static scene::EntityId coin;
        struct One {
            const char* words;
            std::string script;
        };
        static const std::vector<One> all{{"Make a coin pickup with Flow, in Lua", "Assets/Scripts/CoinPickup.lua"},
#if AYANA_HAS_DOTNET
                                          {"Make a coin pickup with Flow, in C#", "Assets/Scripts/CoinPickup.cs"},
#endif
                                          {"Make a coin pickup with Flow, in C++", "Source/CoinPickup.cpp"}};
        static const std::string kFile = "Assets/Scripts/CoinPickup.flow";
        const auto read = [this](const std::string& file) { return readTextFile(m_project->root / file).value_or(std::string()); };
        const auto runs = [this] {
            const auto* s = m_scene.exists(coin) ? m_scene.get<scene::Scripts>(coin) : nullptr;
            return s ? s->entries.size() : 0;
        };
        const auto shows = [this](std::string_view what) {
            for (const assist::AssistCard& card : m_assist->cards())
                for (const std::string& l : card.summary)
                    if (l.find(what) != std::string::npos) return true;
            return false;
        };
        const auto card = [this] { w.until([this] { return m_assist && m_assist->waitingForCards(); }); };
        const auto idle = [this] { w.until([this] { return m_assist && !m_assist->busy(); }); };
        for (usize i = 0; i < all.size(); ++i) {
            const std::string is = all[i].script.substr(all[i].script.rfind('.') + 1);
            w.then(4, [this] {
                coin = m_scene.create("Coin To Pick");
                m_commands.markEdit("Coin");
                m_ctx.selectOnly(coin);
                showPanel("Assist");
            });
            w.then(6, [this, i] { // while the panel's tab comes to the front
                steps = m_commands.undoCount();
                m_assistPanel->submit(all[i].words);
            });
            card();
            w.then(4, [this, expect, read, runs, shows, i, is] {
                expect(shows("Make " + kFile + ", 6 nodes: it writes " + all[i].script) && shows("Add " + kFile + " to 'Coin To Pick'"), is + ": a graph is proposed, for the selected object");
                expect(shows(i == 0 ? "self:destroy()" : is == "cs" ? "Entity.Destroy();" : "entity.destroy();"), is + ": with the script it writes");
                expect(read(kFile).empty() && read(all[i].script).empty() && runs() == 0 && m_commands.undoCount() == steps, is + ": nothing is made before it's accepted");
            });
            w.then(6, [] {}); // the list comes to its end
            click("assist.accept");
            idle();
            w.then(6, [this, expect, read, runs, i, is] {
                expect(read(kFile).find("trigger_enter") != std::string::npos && read(all[i].script).find("Written by Flow") != std::string::npos, is + ": Accept makes the graph and its script");
                expect(runs() == 1, is + ": the object runs it");
                expect(m_commands.undoCount() == steps + 1, is + ": in one undo step");
                openFlow("Scripts/CoinPickup.flow", 0);
                openFloatingPanel("Flow", {1000.0f, 60.0f}, {960.0f, 700.0f});
                steps = m_commands.undoCount();
            });
            w.then(10, [] {});
            click("flow.ask");
            w.then(6, [] { ImGui::GetIO().AddInputCharactersUTF8("say it's for the player"); });
            click("flow.ask-send");
            card();
            w.then(4, [expect, shows, read, is] {
                expect(shows("Change " + kFile), is + ": the panel's button asks for a change of its graph");
                expect(shows("+ ") && shows("say it's for the player") && read(kFile).find("say it's") == std::string::npos, is + ": which is seen in the script first");
            });
            w.then(6, [] {});
            click("assist.accept");
            idle();
            w.then(6, [this, expect, read, i, is] {
                expect(read(kFile).find("say it's for the player") != std::string::npos && read(all[i].script).find("say it's for the player") != std::string::npos, is + ": Accept changes the graph and its script");
                const auto& nodes = m_flowPanel->graph().nodes;
                expect(std::ranges::any_of(nodes, [](const flow::Node& n) { return n.note == "say it's for the player"; }), is + ": and the panel shows it");
                expect(m_commands.undoCount() == steps + 1, is + ": in one undo step");
                m_commands.undo();
            });
            w.then(8, [this, expect, read, is] {
                expect(read(kFile).find("trigger_enter") != std::string::npos && read(kFile).find("say it's") == std::string::npos, is + ": undo takes the change back");
                m_commands.undo();
            });
            w.then(8, [this, expect, read, runs, i, is] {
                expect(read(kFile).empty() && read(all[i].script).empty() && runs() == 0, is + ": and then the graph, its script, and what the object runs");
                m_scene.destroy(coin);
                m_commands.markEdit("Coin");
                m_assistPanel->submit(all[i].words);
            });
            card();
            w.then(2, [this] { m_assist->reject(m_assist->cards().front().id); });
            idle();
            w.then(2, [expect, read, is] { expect(read(kFile).empty(), is + ": Reject makes nothing"); });
        }
    }

    if (name == "code-assist") { // "Fix with AI" and "Explain" with the mock provider (D-424): the same in Lua, C# and C++
        static usize steps = 0;
        const auto read = [this](const std::string& file) { return readTextFile(m_project->root / file).value_or(std::string()); };
        const auto write = [this](const std::string& file, const std::string& text) {
            std::filesystem::create_directories((m_project->root / file).parent_path());
            std::ofstream(m_project->root / file, std::ios::binary) << text;
        };
        const auto said = [this](const std::string& what) { // by Assist, last
            const auto& entries = m_assist->entries();
            return !entries.empty() && entries.back().text.find(what) != std::string::npos;
        };
        const auto idle = [this] { w.until([this] { return m_assist && !m_assist->busy(); }); };
        w.then(1, [this] { openFloatingPanel("Code", {1100.0f, 60.0f}, {860.0f, 480.0f}); });
        struct Wrong {
            std::string file, text, mended;
            u32 line;
        };
        const std::vector<Wrong> all{{"Assets/Scripts/mend.lua", "local a = 1\nnowhere()\nprint(a)\n", "local a = 1\n-- nowhere()\nprint(a)\n", 2},
                                     {"Assets/Scripts/Mend.cs", "public class Mend\n{\n    int a = nowhere;\n}\n", "public class Mend\n{\n    // int a = nowhere;\n}\n", 3},
                                     {"Source/mend.cpp", "int a = 1;\nint b = nowhere;\n", "int a = 1;\n// int b = nowhere;\n", 2}};
        w.then(1, [this] { allowErrors(true); }); // those that are made on purpose
        for (const Wrong& one : all) {
#if !defined(AYANA_HAS_DOTNET)
            if (one.file.ends_with(".cs")) continue;
#endif
            w.then(2, [this, one, write] {
                write(one.file, one.text);
                m_codePanel->openFile(m_project->root / one.file, one.line);
                if (one.file.ends_with(".cpp")) // clangd may not be there: then a build says it
                    log::diagnostic(one.file + ": nowhere is unknown", Diagnostic{(m_project->root / one.file).string(), one.line, 0, DiagnosticSeverity::Error, {}, "nowhere is unknown"});
            });
            w.until([this] { return m_codePanel->isWrong("nowhere"); });
            w.then(40, [] {}); // a C# build began when the file came: it says the same once more
            w.until([this] { return m_codePanel->isWrong("nowhere"); });
            w.then(4, [this, expect, one] {
                steps = m_commands.undoCount();
                expect(w.find("code.ask.fix") && w.find("code.ask.explain"), one.file + ": the line with a mistake has its two buttons");
            });
            click("code.ask.explain");
            idle();
            w.then(4, [this, expect, one, said, read] { expect(said("What's wrong with it: ") && said("nowhere") && read(one.file) == one.text && m_assist->cards().empty(), one.file + ": Explain says what's wrong, and changes nothing"); });
            // Rejected first, then accepted.
            click("code.ask.fix");
            w.until([] { return w.find("code.suggestion") != nullptr; });
            w.then(4, [this, expect, one, read] {
                const assist::ScriptChange* c = m_codePanel->suggestion().changes.empty() ? nullptr : &m_codePanel->suggestion().changes.front();
                expect(c && c->file == one.file && std::ranges::count(c->lines, '-', &assist::DiffLine::sign) == 1 && std::ranges::count(c->lines, '+', &assist::DiffLine::sign) == 1, one.file + ": a fix is seen as a difference, in the script");
                expect(read(one.file) == one.text && m_codePanel->buffer()->file() == one.text, one.file + ": before it's accepted, nothing changed");
            });
            click("code.suggestion.reject");
            idle();
            w.then(4, [this, expect, one, read] { expect(!w.find("code.suggestion") && read(one.file) == one.text && m_commands.undoCount() == steps, one.file + ": Reject leaves it as it was"); });
            click("code.ask.fix");
            w.until([] { return w.find("code.suggestion") != nullptr; });
            click("code.suggestion.accept");
            idle();
            w.then(4, [this, expect, one, read] {
                expect(read(one.file) == one.mended && m_codePanel->buffer()->file() == one.mended && !m_codePanel->buffer()->dirty(), one.file + ": Accept makes the change, in the file and in the panel: " + read(one.file));
                expect(m_commands.undoCount() == steps + 1 && m_commands.undoName(m_commands.undoCount() - 1).starts_with("Assist: "), one.file + ": as one named undo step");
                m_commands.undo();
            });
            w.then(60, [this, expect, one, read] { expect(read(one.file) == one.text && m_codePanel->buffer()->file() == one.text, one.file + ": and one undo takes it back"); });
        }
        // What isn't saved yet is what it's asked about, and is kept when the fix is accepted.
        w.then(2, [this, all] {
            std::error_code ec;
            std::filesystem::remove(m_project->root / all[1].file, ec); // or its mistake would keep the game from starting
            m_codePanel->restore(m_project->root / all[0].file, "local fresh = 2\n" + all[0].text);
        });
        w.then(60, [this, all] { m_codePanel->openFile(m_project->root / all[0].file, 3); });
        w.until([this] { return m_codePanel->isWrong("nowhere"); });
        click("code.ask.fix");
        w.until([] { return w.find("code.suggestion") != nullptr; });
        w.then(2, [this] { play(); });
        click("code.suggestion.accept");
        w.then(4, [this, expect, all, read] {
            expect(m_ctx.playing && read(all[0].file) == all[0].text && w.find("code.suggestion"), "while the game runs, Accept waits: then it couldn't be undone");
            stop();
        });
        w.then(4, [] {});
        click("code.suggestion.accept");
        idle();
        w.then(4, [expect, all, read] { expect(read(all[0].file) == "local fresh = 2\n" + all[0].mended, "a fix goes into what was written since: " + read(all[0].file)); });
        // The menu of the text.
        w.then(3, [] {
            if (const ui::DebugRect* r = w.find("code.line-1")) ImGui::GetIO().AddMousePosEvent(r->min.x + 20.0f, (r->min.y + r->max.y) * 0.5f);
        });
        w.then(3, [button] { button(ImGuiMouseButton_Right, true); });
        w.then(3, [button] { button(ImGuiMouseButton_Right, false); });
        w.then(6, [] {});
        click("code.menu.explain");
        idle();
        w.then(4, [this, expect, said] {
            expect(said("local fresh = 2"), "a right click explains any line");
            allowErrors(false);
        });
    }

    if (name == "behavior") { // the Behavior panel (D-412)
        static std::string path;
        static usize steps = 0;
        static scene::EntityId guard;
        const auto read = [this] { return readTextFile(m_assets.absolutePath(path)).value_or(std::string()); };
        const auto to = [](std::string what, float x = 0.5f, float y = 0.5f) { w.then(2, [what, x, y] { w.move(what, x, y); }); };
        const auto mouse = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        const auto type = [](const char* text) { w.then(3, [text] { ImGui::GetIO().AddInputCharactersUTF8(text); }); };
        const auto key = [](ImGuiKey k) {
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, true); });
            w.then(2, [k] { ImGui::GetIO().AddKeyEvent(k, false); });
        };
        w.then(1, [this] {
            path = m_ctx.assetOps.newBehavior("");
            m_ctx.assetOps.writeText(path, "choose\n    clue  # Look into it\n        walk_to clue\n        forget\n    wait 1\n", "Write");
            m_ctx.selectedAsset = path;
            openFloatingPanel("Behavior", {1420.0f, 120.0f}, {1180.0f, 660.0f});
        });
        w.then(8, [this, expect] {
            expect(w.find("behavior.box.1") && w.find("behavior.box.5") && !w.find("behavior.box.6"), "each step is a box");
            const auto *a = w.find("behavior.box.2"), *b = w.find("behavior.box.3"), *c = w.find("behavior.box.5");
            expect(a && b && c && b->min.x > a->max.x && c->min.y > a->max.y && c->min.x == a->min.x, "what's under a step is to its right, and the next is below");
            steps = m_commands.undoCount();
        });
        // The last step dragged over the first of the choose.
        to("behavior.box.5");
        mouse(true);
        to("behavior.box.2", 0.55f, 0.1f);
        to("behavior.box.2", 0.5f, -0.3f);
        w.then(3, [] {});
        mouse(false);
        w.then(4, [this, expect, read] {
            expect(read() == "choose\n    wait 1\n    clue  # Look into it\n        walk_to clue\n        forget\n" && m_commands.undoCount() == steps + 1, "a step dragged above another goes before it, as one undo step: " + read());
        });
        // What's under a step goes along: the clue under the start.
        to("behavior.box.3");
        mouse(true);
        to("behavior.box.1", 0.5f, 0.7f);
        to("behavior.box.1", 0.5f, -0.4f);
        w.then(3, [] {});
        mouse(false);
        w.then(4, [expect, read] { expect(read() == "clue  # Look into it\n    walk_to clue\n    forget\nchoose\n    wait 1\n", "and what's under it goes along: " + read()); });
        w.then(1, [this] { m_commands.undo(); });
        // One added by its name, after the selected one.
        click("behavior.box.4");
        click("behavior.add");
        type("look ar");
        w.then(3, [expect] { expect(w.find("behavior.add.look_around") && !w.find("behavior.add.wait"), "typing finds steps by name"); });
        key(ImGuiKey_Enter);
        w.then(5, [this, expect, read] {
            expect(read() == "choose\n    wait 1\n    clue  # Look into it\n        walk_to clue\n        look_around 60\n        forget\n", "Return adds the first after the selected step: " + read());
            const auto panel = std::ranges::find_if(m_panels, [](const auto& p) { return p->id() == std::string_view("Behavior"); });
            expect(static_cast<const BehaviorPanel*>(panel->get())->canvas().selected == std::set{5}, "and selects it");
        });
        click("behavior.param.degrees");
        key(ImGuiKey_End);
        w.then(1, [] { ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true); });
        key(ImGuiKey_Home);
        w.then(1, [] { ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false); });
        type("45");
        key(ImGuiKey_Enter);
        w.then(6, [expect, read] { expect(read().find("look_around 45\n") != std::string::npos, "a setting is typed at the right: " + read()); });
        w.then(1, [this] { deleteCommand(); });
        w.then(4, [this, expect, read] {
            expect(read().find("look_around") == std::string::npos, "Delete removes the step");
            m_commands.undo();
        });
        w.then(4, [expect, read] { expect(read().find("look_around 45") != std::string::npos, "and undo brings it back"); });
        // The values, with nothing selected.
        to("behavior", 0.5f, 0.95f);
        mouse(true);
        mouse(false);
        click("behavior.add-value");
        w.then(5, [expect, read] { expect(read().starts_with("value value = false\n"), "a value is added: " + read()); });
        // While the game plays, the step that runs is lit.
        w.then(1, [this] {
            guard = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{});
            m_scene.set(guard, scene::BehaviorTree{.enabled = true, .behavior = path, .again = true});
            m_ctx.assetOps.writeText(path, "choose\n    clue\n        forget\n    wait 60  # Stands\n", "Write");
            m_ctx.selected = guard;
        });
        w.then(4, [this] { play(); });
        w.then(30, [this, expect] {
            const auto* trees = m_scripts.behaviors();
            const auto shown = trees ? trees->shown(guard) : std::vector<scene::BehaviorSystem::Shown>{};
            expect(shown.size() == 4 && shown[0].result == scene::BehaviorSystem::Result::Running && shown[1].result == scene::BehaviorSystem::Result::Failed && shown[3].result == scene::BehaviorSystem::Result::Running, "in Play the panel has what each step did");
            expect(trees && trees->step(guard) == "Stands", "and the tree is on the one with that note");
        });
        w.then(2, [this] { stop(); });
        w.then(4, [] {});
    }

    if (name == "maps") { // a map made in Tiled, saved again while its scene is open (D-376)
        static scene::EntityId root;
        static std::string original;
        const auto write = [this](const std::string& file, const std::string& text) { std::ofstream(m_assets.absolutePath(file), std::ios::binary) << text; };
        const auto map = [](const char* cells) {
            return std::format("<map orientation=\"orthogonal\" width=\"3\" height=\"1\" tilewidth=\"16\" tileheight=\"16\"><tileset firstgid=\"1\" source=\"tiles.tsx\"/>"
                               "<layer id=\"1\" name=\"Walls\" width=\"3\" height=\"1\"><data encoding=\"csv\">{}</data></layer></map>",
                               cells);
        };
        const auto tiles = [](int columns) {
            return std::format("<tileset name=\"t\" tilewidth=\"16\" tileheight=\"16\" tilecount=\"32\" columns=\"{}\"><image source=\"Textures/tileset.png\" width=\"128\" height=\"64\"/></tileset>", columns);
        };
        static const auto walls = [this]() -> const scene::TileLayer* {
            for (const scene::EntityId e : m_scene.all())
                if (const scene::Tilemap* t = m_scene.get<scene::Tilemap>(e); t && m_scene.name(e) == "Tiles" && !t->layers.empty()) return &t->layers.front();
            return nullptr;
        };
        w.then(1, [this, write, map, tiles] {
            write("tiles.tsx", tiles(8));
            write("level.tmx", map("1,2,2147483650"));
            m_ctx.assetOps.refresh();
            root = m_commands.instantiatePrefab("level.tmx", scene::kNoEntity, math::vec3{});
        });
        w.then(4, [this, expect] {
            const scene::TileLayer* l = walls();
            expect(l && l->collision && l->size() == 3 && l->get(2, -1) == (1 | scene::TileLayer::kFlipX), "a Tiled map is placed as a prefab, with its solid layer");
            expect(l && l->tileset == "Textures/tileset.png", "and its tileset");
            m_ctx.selected = root;
            showPanel("Inspector");
        });
        w.then(2, [this, expect, map] {
            original = map("1,2,2147483650");
            const std::string error = m_commands.applyPrefab(root);
            expect(!error.empty() && readTextFile(m_assets.absolutePath("level.tmx")).value_or(std::string()) == original, "Apply leaves the map file as it is: " + error);
        });
        w.then(2, [write, map] { write("level.tmx", map("0,5,0")); }); // as Tiled does when it saves
        w.until([] { return walls() && walls()->size() == 1; });
        w.then(1, [expect] { expect(walls() && walls()->size() == 1 && walls()->get(1, -1) == 4, "saving the map in Tiled updates the scene"); });
        w.then(2, [write, tiles] { write("tiles.tsx", tiles(4)); });
        w.until([] { return walls() && walls()->columns == 4; });
        w.then(1, [this, expect] {
            expect(walls() && walls()->columns == 4, "and so does saving its tileset");
            m_ctx.selectedAsset = "level.tmx";
        });
        w.then(12, [expect] { expect(w.find("asset.solid") != nullptr, "the Inspector has the map's settings"); });
    }

    if (name == "tile-grids") { // isometric and hexagonal cells, painted with the mouse (D-377)
        static scene::EntityId map;
        static const auto tiles = [this] { // never null: an undo too many removes the map
            static scene::Tilemap none{.layers = {scene::TileLayer{}}};
            scene::Tilemap* t = m_scene.exists(map) ? m_scene.get<scene::Tilemap>(map) : nullptr;
            return t && !t->layers.empty() ? t : &none;
        };
        const auto aim = [this](scene::Cell cell, math::vec2 from) { // at a point of a cell: `from` its middle, in cells
            w.then(2, [this, cell, from] {
                const scene::TileGrid grid = tiles()->cells();
                const math::vec2 p = grid.center(cell.x, cell.y) + math::vec2{from.x, from.y * grid.height};
                const math::vec2 at = m_ctx.camera2D->worldToScreen(p, {m_ctx.viewportSize.x, m_ctx.viewportSize.y}, m_ctx.framebufferScale);
                ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + at.x, m_ctx.viewportPos.y + at.y);
            });
        };
        const auto press = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        w.then(1, [this] {
            m_ctx.dimension = 1;
            map = m_commands.create(EditorCommands::Create::Tilemap, scene::kNoEntity, math::vec3{});
            for (const scene::EntityId e : m_scene.all()) // nothing else to click on
                if (e != map && m_scene.parent(e) == scene::kNoEntity) m_scene.info(e).active = false;
            m_ctx.camera2D->position = {3.0f, 0.0f};
            showPanel("Inspector");
        });
        click("scene.task.brush");
        // The mouse near the lower right edge of a cell, where a square one would already be another.
        const auto paints = [this, aim, press, click, expect](const char* kind, const char* before, const char* label, scene::TileGridShape shape, scene::Cell at, math::vec2 from) {
            click(std::string("combo.") + before);
            click(std::string("menu.") + label);
            w.then(4, [expect, kind, shape] {
                const scene::Tilemap& t = *tiles();
                expect(t.grid == shape, std::format("the Inspector makes the grid {}", kind));
                expect(!t.layers.empty() && t.layers[0].tileSize.y == 1.0f, "and its tiles keep their picture's shape");
            });
            aim(at, from);
            press(true);
            press(false);
            w.then(2, [expect, kind, at] {
                const scene::TileLayer& layer = tiles()->layers[0];
                expect(layer.size() == 1 && layer.get(at.x, at.y) >= 0, std::format("a click paints the {} cell under the mouse", kind));
            });
            w.then(2, [this] { m_commands.undo(); });
            w.then(2, [expect] { expect(tiles()->layers[0].size() == 0, "and undo takes it back"); });
        };
        paints("isometric", "Square", "Isometric", scene::TileGridShape::Isometric, {2, 1}, {0.2f, -0.2f});
        paints("hexagonal", "Isometric", "Hexagonal", scene::TileGridShape::Hexagonal, {3, 1}, {0.22f, -0.3f});
        w.then(2, [expect] { // something to look at
            scene::TileLayer& layer = tiles()->layers[0];
            for (i32 i = 0; i < 6; ++i) {
                const scene::Cell c = tiles()->cells().neighbor({2, 0}, i);
                layer.set(c.x, c.y, 1);
            }
            expect(layer.size() == 6, "a ring of six around a cell");
        });
        w.then(4, [] {});
    }

    if (name == "scene-editing") { // the eye and the lock of objects, values that differ, and the reset (D-390 to D-393)
        static scene::EntityId a, b;
        static usize undos = 0;
        static const auto mesh = [this](scene::EntityId e) { // never null: an undo too many removes it
            const scene::MeshRenderer* m = m_scene.exists(e) ? m_scene.get<scene::MeshRenderer>(e) : nullptr;
            return m ? *m : scene::MeshRenderer{};
        };
        const auto pressScene = [this](scene::EntityId* e) { // a click on the middle of an object in the Scene view
            w.then(3, [this, e] {
                const math::vec4 c = m_camera.projection(m_ctx.viewportSize.x / m_ctx.viewportSize.y) * m_camera.view() * math::vec4(m_scene.worldMatrix(*e).cols[3].xyz(), 1.0f);
                ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + (c.x / c.w * 0.5f + 0.5f) * m_ctx.viewportSize.x, m_ctx.viewportPos.y + (0.5f - c.y / c.w * 0.5f) * m_ctx.viewportSize.y);
            });
            w.then(2, [] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true); });
            w.then(2, [] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false); });
        };
        w.then(1, [this, expect] {
            expect(!m_scene.exists(m_ctx.selected), "a scene opens with nothing selected");
            expect(!m_ctx.showColliders, "only the selection's colliders show, until asked for all");
            m_ctx.dimension = 0;
            showPanel("Inspector");
            for (const scene::EntityId e : m_scene.all()) // nothing else to click on, and the two at the top of the Hierarchy
                if (m_scene.parent(e) == scene::kNoEntity) m_scene.destroy(e);
            const auto make = [this](const char* title, float x, render::MeshId shape) {
                const scene::EntityId e = m_scene.create(title);
                m_scene.transform(e).position = {x, 0.0f, 0.0f};
                m_scene.set(e, scene::MeshRenderer{.mesh = shape});
                return e;
            };
            a = make("Alpha", -1.5f, render::MeshId::Cube);
            b = make("Beta", 1.5f, render::MeshId::Sphere);
            m_scene.transform(b).scale = {1.0f, 2.0f, 1.0f};
            m_camera.position = {0.0f, 1.0f, 8.0f};
            m_camera.lookAt({0.0f, 0.0f, 0.0f});
            m_commands.markEdit("Two objects");
            m_ctx.selectOnly(scene::kNoEntity);
        });
        pressScene(&a);
        w.then(3, [this, expect] { expect(m_ctx.selected == a, "a click in the Scene view selects it"); m_ctx.selectOnly(scene::kNoEntity); undos = m_commands.undoCount(); });
        // The eye.
        click("eye.Alpha");
        w.then(4, [this, expect] {
            expect(hiddenInScene(m_scene, a) && m_scene.info(a).active, "the eye hides it from the Scene view, and the game keeps it");
            expect(m_commands.undoCount() == undos + 1 && m_commands.undoName(undos) == "Hide in Scene", "as one undo step");
        });
        pressScene(&a);
        w.then(3, [this, expect] { expect(m_ctx.selected == scene::kNoEntity, "and a click goes through it"); });
        w.then(2, [this] { m_commands.undo(); });
        pressScene(&a);
        w.then(3, [this, expect] { expect(!hiddenInScene(m_scene, a) && m_ctx.selected == a, "undo brings it back"); m_ctx.selectOnly(scene::kNoEntity); });
        // The lock.
        click("lock.Beta");
        w.then(3, [this, expect] { expect(isLocked(m_scene, b), "the lock locks it"); });
        pressScene(&b);
        w.then(3, [this, expect] {
            expect(m_ctx.selected == scene::kNoEntity, "a locked object isn't picked");
            m_commands.selectAll();
            expect(m_ctx.isSelected(a) && !m_ctx.isSelected(b), "nor by Select All");
            m_ctx.selectOnly(b);
            expect(!m_commands.canPlaceSelection(), "nor moved by the menus");
        });
        click("lock.Beta");
        w.then(3, [this, expect] { expect(!isLocked(m_scene, b), "and the same button unlocks it"); m_ctx.setSelection({a, b}, a); });
        // What differs.
        w.then(5, [expect] {
            expect(w.find("combo.\xe2\x80\x94") != nullptr, "a cube and a sphere: the Mesh field says they differ");
            expect(mesh(a).mesh == render::MeshId::Cube && mesh(b).mesh == render::MeshId::Sphere, "and neither has changed");
        });
        click("combo.\xe2\x80\x94");
        click("menu.Cube"); // what the first one is already
        w.then(4, [expect] { expect(mesh(a).mesh == render::MeshId::Cube && mesh(b).mesh == render::MeshId::Cube, "picking Cube makes both cubes"); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(3, [expect] { expect(mesh(b).mesh == render::MeshId::Sphere, "in one step that undoes"); });
        // The reset.
        click("reset.Transform.scale");
        w.then(4, [this, expect] {
            const math::vec3 p = m_scene.exists(b) ? m_scene.transform(b).scale : math::vec3{};
            expect(p == math::vec3(1.0f), std::format("Scale's reset puts the other one back too, though the first is at its default ({:.1f})", p.y));
            expect(m_scene.transform(a).position.x == -1.5f && m_scene.transform(b).position.x == 1.5f, "and leaves the rest");
        });
        w.then(2, [this] { m_commands.undo(); });
        w.then(3, [this, expect] { expect(m_scene.exists(b) && m_scene.transform(b).scale.y == 2.0f, "and undoes"); });
        // What a component is for (D-396).
        w.then(3, [expect] { expect(w.find("help.tip") == nullptr, "no help until it's asked for"); });
        hover("help.MeshRenderer");
        w.then(4, [expect] { expect(w.find("help.tip") != nullptr, "the ? of a component says what it's for"); });
        click("add");
        hover("add.Light");
        w.then(4, [expect] { expect(w.find("help.tip") != nullptr, "and so does its row in Add Component"); });
    }

    if (name == "first-steps") { // the card for someone's first minutes (D-397)
        static scene::EntityId box;
        static const auto steps = [this] { return m_ctx.firstSteps; };
        w.then(3, [this, expect] {
            expect(steps() == FirstSteps::kClosed && !w.find("steps.card"), "a scripted run doesn't get the card");
            m_ctx.dimension = 0;
            box = m_scene.create("Box");
            m_scene.set(box, scene::MeshRenderer{});
            m_commands.markEdit("A box");
            m_ctx.selectOnly(scene::kNoEntity);
            m_ctx.firstSteps = 0;
        });
        w.then(4, [expect] {
            expect(w.find("steps.card") != nullptr && steps() == 0, "it opens with nothing done");
        });
        click("steps.card");
        w.then(3, [this, expect] { expect(m_ctx.selected == scene::kNoEntity, "a click on the card doesn't reach the scene"); });
        w.then(3, [this] { ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + m_ctx.viewportSize.x * 0.5f, m_ctx.viewportPos.y + m_ctx.viewportSize.y * 0.4f); });
        w.then(4, [this] { m_camera.position.x += 1.0f; }); // as a scene that opens does
        w.then(3, [this, expect] {
            expect(m_ctx.viewportHovered && steps() == 0, "a view that moves by itself doesn't count, though the mouse is over it");
            platform::Event wheel;
            wheel.type = platform::EventType::MouseWheel;
            wheel.wheelY = 1.0f;
            m_debugEvents.push_back(wheel);
        });
        w.then(3, [this, expect] {
            expect(steps() == 1 << FirstSteps::Look, "moved with the wheel, it does");
            m_ctx.selectOnly(box);
        });
        w.then(3, [this, expect] {
            expect(steps() == (1 << FirstSteps::Look | 1 << FirstSteps::Select), "a selected object ticks the second, and not the third");
            m_scene.transform(box).position.x += 1.0f;
            m_commands.markEdit("Move");
        });
        w.then(3, [this, expect] {
            expect(steps() >> FirstSteps::Move & 1, "moving it ticks the third");
            play();
        });
        w.then(5, [this, expect] {
            expect(m_ctx.playing && (steps() >> FirstSteps::Play & 1) && !(steps() >> FirstSteps::Save & 1), "Play ticks the fourth");
            stop();
        });
        w.then(4, [this, expect] {
            const std::string file = m_scenePath;
            m_scenePath = (std::filesystem::temp_directory_path() / "ayana-first-steps.scene").string(); // not over the sample's
            expect(saveScene() && steps() == FirstSteps::kAll, "and saving the last");
            std::error_code ec;
            std::filesystem::remove(m_scenePath, ec);
            m_scenePath = file;
            showPanel("Scene");
        });
        w.then(4, [] {});
        click("steps.done");
        w.then(4, [expect] { expect(steps() == FirstSteps::kClosed && !w.find("steps.card"), "Done puts it away"); });
        w.then(1, [this] { m_ctx.firstSteps = 0; });
        w.then(4, [] {});
        click("steps.close");
        w.then(4, [expect] {
            expect(steps() == FirstSteps::kClosed, "and so does its close button");
            Preferences p;
            expect(p.firstSteps == FirstSteps::kClosed && p.set("first_steps=3") && p.firstSteps == 3, "settings remember how far it is");
        });
    }

    if (name == "network") { // Play with two players: a real second window joins this game (D-402)
        static const auto status = [this] { return m_scripts.onlineStatus(); };
        w.then(3, [this] { showPanel("Network"); });
        w.then(6, [] {});
        hover("network.players", 0.375f); // the 2
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(3, [this, expect] {
            expect(m_ctx.playWith == 2, "the panel's 2 is Play with two players");
            scene::addScript(m_scene, m_scene.create("Together"), scene::ScriptLanguage::Lua, "Scripts/together.lua");
            m_scene.create("OnlyOnScreen"); // not in the file
            m_commands.markEdit("A game for two");
        });
        w.then(3, [this, expect] {
            expect(m_commands.dirty(), "the scene has changes that aren't saved");
            play();
            expect(status().hosting && status().players.size() == 1 && m_others.running() == 1, "Play hosts, and starts one more player");
            m_scripts.execute("events.on('net:unsaved', function() game.state.told = net.sender() end)");
        });
        w.until([] { return status().players.size() == 2; });
        w.then(1, [this, expect] {
            expect(status().players.size() == 2, "who joins");
            showPanel("Network");
        });
        w.until([this] { return m_scripts.execute("game.state.told").text == "2"; });
        w.then(1, [this, expect] {
            expect(m_scripts.execute("game.state.told").text == "2", "and plays the scene that's on screen, not the file's");
            expect(status().objects == 2, "each has a shared hero");
        });
        hover("network.lag", 0.4f);
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(2, [this, expect] { expect(m_ctx.playLag >= 150.0f && m_ctx.playLag <= 250.0f, std::format("the Lag slider ({} ms)", m_ctx.playLag)); });
        w.until([this] { return status().players.size() == 2 && static_cast<float>(status().players[1].pingMs) >= m_ctx.playLag * 0.8f; });
        w.then(1, [this, expect] {
            const auto s = status();
            const int ping = s.players.size() == 2 ? s.players[1].pingMs : -1;
            expect(static_cast<float>(ping) >= m_ctx.playLag * 0.8f, std::format("makes the ping what it says ({} ms)", ping));
            m_scripts.execute("game.restart()");
        });
        w.then(60, [] {});
        w.until([] { return status().objects == 2; });
        w.then(1, [this, expect] {
            expect(m_ctx.playing && status().players.size() == 2 && status().objects == 2 && m_others.running() == 1, "game.restart() keeps everyone, with a hero each");
            if (m_options.screenshotPath.empty()) stop();
        });
        w.then(1, [this, expect] {
            if (!m_options.screenshotPath.empty()) return;
            expect(!m_ctx.playing && m_others.running() == 0 && !status().online, "Stop ends it for everyone");
            m_ctx.playWith = 1;
            m_ctx.playLag = 0.0f;
        });
    }

    if (name == "shapes") { // a path's points and curves with the mouse, and the other kinds of shape (D-379)
        static scene::EntityId ground;
        static const auto shape = [this]() -> scene::Shape2D& { // never null: an undo too many removes it
            static scene::Shape2D none;
            scene::Shape2D* s = m_scene.exists(ground) ? m_scene.get<scene::Shape2D>(ground) : nullptr;
            return s ? *s : none;
        };
        static const auto point = [](usize i) { return i < shape().points.size() ? shape().points[i] : scene::PathPoint{}; };
        const auto aim = [this](std::function<math::vec2()> at) {
            w.then(2, [this, at] {
                const math::vec2 p = m_ctx.camera2D->worldToScreen(at(), {m_ctx.viewportSize.x, m_ctx.viewportSize.y}, m_ctx.framebufferScale);
                ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + p.x, m_ctx.viewportPos.y + p.y);
            });
        };
        const auto press = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        const auto off = [](math::vec2 a, math::vec2 b) { return math::length(a - b); };
        w.then(1, [this] {
            m_ctx.dimension = 1;
            m_ctx.snapEnabled = false;
            for (const scene::EntityId e : m_scene.all()) // nothing else to click on
                if (m_scene.parent(e) == scene::kNoEntity) m_scene.info(e).active = false;
            ground = m_commands.create(EditorCommands::Create::Ground2D, scene::kNoEntity, math::vec3{});
            m_ctx.camera2D->position = {0.0f, 0.0f};
            m_ctx.camera2D->zoom = 40.0f;
            showPanel("Inspector");
        });
        w.then(4, [this, expect] {
            expect(shape().points.size() == 6 && m_scene.has<scene::Collider2D>(ground), "a Ground is a path with a collider that follows it");
            m_ctx.selectOnly(scene::kNoEntity);
        });
        aim([] { return math::vec2{0.0f, -1.0f}; });
        press(true);
        press(false);
        w.then(2, [this, expect] { expect(m_ctx.selected == ground, "a click on its inside selects it"); });
        aim([] { return math::vec2{0.0f, 2.5f}; });
        press(true);
        press(false);
        w.then(2, [this, expect] {
            expect(m_ctx.selected == scene::kNoEntity, "and one above it doesn't");
            m_ctx.selectOnly(ground);
        });
        // A shape under it that cuts a hole (D-461), by the Inspector.
        static scene::EntityId hole;
        const auto collides = [this](math::vec2 at) {
            const scene::Collider2D c = scene::colliderAsMade(m_scene, ground, *m_scene.get<scene::Collider2D>(ground));
            return !c.region || scene::inRegion(*c.region, at);
        };
        w.then(2, [this] {
            hole = m_commands.create(EditorCommands::Create::Shape2D, ground, math::vec3{0.0f, -1.0f, 0.0f});
            m_scene.get<scene::Shape2D>(hole)->size = {1.0f, 1.0f};
            m_commands.markEdit("Make It Small");
        });
        w.then(6, [] {});
        click("check.hole");
        w.then(4, [this, expect, collides] {
            const scene::Shape2D* s = m_scene.get<scene::Shape2D>(hole);
            expect(s && s->hole && !collides({0.0f, -1.0f}) && collides({1.5f, -1.0f}), "Cuts a Hole makes one in the shape above it, and in its collision");
            m_ctx.selectOnly(scene::kNoEntity);
        });
        aim([] { return math::vec2{0.0f, -1.0f}; });
        press(true);
        press(false);
        w.then(2, [this, expect] { expect(m_ctx.selected == hole, "a click in the hole selects what cuts it"); });
        aim([] { return math::vec2{-1.5f, -1.0f}; }); // (not where the Move tool's arrow is)
        press(true);
        press(false);
        w.then(2, [this, expect] { expect(m_ctx.selected == ground, "and one beside it the ground"); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(2, [this, expect, collides] { expect(m_scene.exists(hole) && !m_scene.get<scene::Shape2D>(hole)->hole && collides({0.0f, -1.0f}), "undone, it's whole again"); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(2, [this, expect] {
            expect(!m_scene.exists(hole) && m_scene.exists(ground), "and then without the shape");
            m_ctx.selectOnly(ground);
        });
        click("scene.task.shape");
        // A point dragged, and undone.
        aim([] { return point(3).at; });
        press(true);
        aim([] { return math::vec2{2.0f, 2.0f}; });
        press(false);
        w.then(3, [expect, off] { expect(off(point(3).at, {2.0f, 2.0f}) < 0.06f, "a point goes where it's dragged"); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(3, [expect, off] { expect(off(point(3).at, {2.5f, 0.9f}) < 0.01f, "and undo puts it back"); });
        // One more on the line, which keeps its form; taken out with Delete.
        aim([] { return math::vec2{0.0f, -2.0f}; });
        press(true);
        press(false);
        press(true);
        press(false);
        w.then(3, [expect, off] { expect(shape().points.size() == 7 && off(point(1).at, {0.0f, -2.0f}) < 0.06f, "a double-click on the line adds a point"); });
        w.then(2, [this] { deleteCommand(); }); // Edit > Delete (the Del key), as the menu runs it
        w.then(3, [this, expect] { expect(m_scene.exists(ground) && shape().points.size() == 6, "Delete removes the point, not the object"); });
        // The kinds of a point, and a handle.
        aim([] { return point(4).at; });
        press(true);
        press(false);
        click("path.Free");
        w.then(3, [expect] { expect(point(4).joint == scene::PathJoint::Free && math::length(point(4).handleOut) > 0.5f, "Free gives a point the handles of the curve it had"); });
        aim([] { return point(4).at + point(4).handleOut; });
        press(true);
        aim([] { return point(4).at + math::vec2{-1.0f, 1.0f}; });
        press(false);
        w.then(3, [expect, off] {
            const scene::PathPoint p = point(4);
            expect(off(p.handleOut, {-1.0f, 1.0f}) < 0.06f, "a handle goes where it's dragged");
            const float across = p.handleIn.x * p.handleOut.y - p.handleIn.y * p.handleOut.x;
            expect(std::abs(across) < 0.02f && p.handleIn.x > 0.0f, "and the other one stays in line with it");
        });
        click("path.Corner");
        w.then(3, [expect] { expect(point(4).joint == scene::PathJoint::Corner, "Corner makes its sides straight"); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(2, [expect] { expect(point(4).joint == scene::PathJoint::Free, "and undo makes them curves again"); });
        // A star, by the Inspector; its size with the mouse.
        w.then(4, [] {});
        click("combo.Path");
        click("menu.Star");
        w.then(4, [expect] { expect(shape().kind == scene::ShapeKind::Star, "the Inspector makes it a star"); });
        static math::vec2 before;
        w.then(1, [] { before = shape().size; });
        aim([] { return shape().size * 0.5f; });
        press(true);
        aim([] { return math::vec2{1.5f, 2.0f}; });
        press(false);
        w.then(3, [expect, off] { expect(off(shape().size, {3.0f, 4.0f}) < 0.12f, std::format("a corner of its box makes it larger: {:.2f} x {:.2f}, was {:.2f} x {:.2f}", shape().size.x, shape().size.y, before.x, before.y)); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(4, [this, expect] {
            expect(shape().kind == scene::ShapeKind::Path && shape().points.size() == 6, "undone, it's the ground again");
            m_ctx.showColliders = true;
        });
        aim([] { return point(4).at; });
        press(true);
        press(false);
        w.then(6, [] {});
    }

    if (name == "cloth") { // a part of a character picked as cloth, and what's pinned (D-462), in the Windswept sample
        static scene::EntityId cape;
        static usize whole = 0; // triangles of the character as it's drawn
        static const auto cloth = [this]() -> scene::Cloth& {
            static scene::Cloth none;
            scene::Cloth* c = m_scene.exists(cape) ? m_scene.get<scene::Cloth>(cape) : nullptr;
            return c ? *c : none;
        };
        const auto drawn = [this] { // of the explorer: its parts that it draws itself
            render::RenderWorld world;
            m_scene.buildRenderWorld(world, &m_textures, &m_models, nullptr, nullptr, &m_materials);
            usize n = 0;
            for (const render::DrawItem& d : world.draws)
                if (d.firstJoint >= 0 && d.gpuMesh) n += d.gpuMesh->indexCount / 3;
            return std::pair(n, world.cloths.size());
        };
        w.then(1, [this] {
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Cape") cape = e;
            m_ctx.selectOnly(cape);
            showPanel("Inspector");
        });
        w.then(8, [expect, drawn] {
            whole = drawn().first;
            expect(whole > 0 && drawn().second == 4 && cloth().part == "Cape", std::format("the explorer, its cape, a flag, a screen and a curtain ({} triangles, {} cloths)", whole, drawn().second));
            expect(w.find("combo.Cape") != nullptr && w.find("combo.Painted") != nullptr, "the Inspector names the part, and how it's pinned");
        });
        click("combo.Cape");
        w.then(3, [expect] { expect(w.find("menu.Figure") != nullptr && w.find("menu.Hips") == nullptr, "it offers the model's parts, and not its joints"); });
        click("menu.None");
        w.then(4, [expect, drawn] {
            expect(cloth().part.empty(), "None: a plain sheet again");
            expect(drawn().first == whole + 14 * 14 * 2 && drawn().second == 4, std::format("and the explorer draws its cape itself ({} triangles)", drawn().first));
        });
        w.then(2, [this] { m_commands.undo(); });
        w.then(4, [expect, drawn] { expect(cloth().part == "Cape" && drawn().first == whole, "undone, it's cloth"); });
        click("combo.Painted");
        click("menu.TopEdge");
        w.then(4, [expect] { expect(cloth().pin == scene::Cloth::Pin::TopEdge, "its top edge can hold it too"); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(4, [expect] { expect(cloth().pin == scene::Cloth::Pin::Painted, "which undoes"); });
        w.then(4, [] {});
    }

    if (name == "spine") { // a character made in Spine: placed, dressed, given an animator of its own, and saved again (D-378)
        static scene::EntityId hero;
        static std::string original;
        static const auto skin = [this]() -> scene::SpriteSkin& { // never null: an undo too many removes it
            static scene::SpriteSkin none;
            scene::SpriteSkin* s = m_scene.exists(hero) ? m_scene.get<scene::SpriteSkin>(hero) : nullptr;
            return s ? *s : none;
        };
        const auto write = [this](const std::string& file, const std::string& text) { std::ofstream(m_assets.absolutePath(file), std::ios::binary) << text; };
        const auto character = [](const char* headY) {
            return std::string(R"({"skeleton":{"spine":"4.1.0"},"bones":[{"name":"root"},{"name":"body","parent":"root","y":50,"length":60,"rotation":90},{"name":"head","parent":"body","length":40,"x":)") + headY +
                   R"(}],"slots":[{"name":"body","bone":"body","attachment":"body"},{"name":"head","bone":"head","attachment":"head"}],
"skins":[{"name":"default","attachments":{"body":{"body":{"x":30,"rotation":-90,"width":64,"height":64}}}},
{"name":"grass","attachments":{"head":{"head":{"path":"grass","x":20,"rotation":-90,"width":32,"height":32}}}},
{"name":"stone","attachments":{"head":{"head":{"path":"stone","x":20,"rotation":-90,"width":32,"height":32}}}}],
"animations":{"idle":{},"nod":{"bones":{"head":{"rotate":[{},{"time":0.5,"value":20},{"time":1}]}}}}})";
        };
        w.then(1, [this, write, character] {
            m_ctx.dimension = 1;
            for (const scene::EntityId e : m_scene.all()) // nothing in front of it
                if (m_scene.parent(e) == scene::kNoEntity) m_scene.info(e).active = false;
            original = character("60");
            write("hero.json", original);
            write("hero.atlas", "Textures/tileset.png\nsize: 128,64\nfilter: Nearest,Nearest\nbody\nbounds: 0,0,64,64\ngrass\nbounds: 64,0,32,32\nstone\nbounds: 96,0,32,32\n");
            m_ctx.assetOps.refresh();
            hero = m_commands.instantiatePrefab("hero.json", scene::kNoEntity, math::vec3{});
        });
        w.then(4, [this, expect] {
            expect(skin().bones.size() == 3 && skin().parts.size() == 3 && skin().slots.size() == 2, "a Spine character is placed as a prefab");
            const scene::Animator2D* a = m_scene.exists(hero) ? m_scene.get<scene::Animator2D>(hero) : nullptr;
            expect(a && a->animator == "hero.json", "and the file is its animator");
            m_ctx.selected = hero;
            m_ctx.camera2D->position = {0.0f, 1.0f};
            showPanel("Inspector");
        });
        w.then(4, [this, expect] {
            const std::string error = m_commands.applyPrefab(hero);
            expect(!error.empty() && readTextFile(m_assets.absolutePath("hero.json")).value_or(std::string()) == original, "Apply leaves Spine's file as it is: " + error);
        });
        click("combo.Nothing more");
        click("menu.stone");
        w.then(4, [expect] { expect(skin().outfit == "stone", "an outfit is picked in the Inspector: " + skin().outfit); });
        w.then(2, [this] { m_commands.undo(); });
        w.then(3, [this, expect] {
            expect(skin().outfit.empty(), "which undoes");
            m_commands.redo();
        });
        w.then(2, [write, character] { write("hero.json", character("90")); }); // as Spine does when it exports again
        w.until([] { return skin().bones.size() == 3 && skin().bones[2].start.y > 1.3f; });
        w.then(1, [expect] {
            expect(skin().bones.size() == 3 && std::abs(skin().bones[2].start.y - 1.4f) < 0.01f, "exporting it again updates the scene");
            expect(skin().outfit == "stone", "and it keeps what it wears");
        });
        w.then(2, [this] { showPanel("Animator"); });
        w.then(4, [expect] { expect(w.find("animator.fromSpine") != nullptr, "the Animator panel says whose animations they are"); });
        click("animator.fromSpine");
        w.then(6, [this, expect] {
            const scene::Animator2D* a = m_scene.exists(hero) ? m_scene.get<scene::Animator2D>(hero) : nullptr;
            const std::string path = a ? a->animator : std::string();
            const std::string text = path.ends_with(".animator") ? readTextFile(m_assets.absolutePath(path)).value_or(std::string()) : std::string();
            expect(text.find("hero.json#nod") != std::string::npos && text.find("start = idle") != std::string::npos, "it starts an animator with them: " + path);
        });
        w.then(4, [] {});
    }

    if (name == "ground") { // a terrain shaped and painted with the mouse (D-367)
        static scene::EntityId land;
        static usize steps = 0;
        const auto ground = [this]() -> assets::TerrainData {
            std::string error;
            return assets::readTerrain(readTextFile(m_assets.absolutePath(m_scene.get<scene::Terrain3D>(land)->asset)).value_or(std::string()), error).value_or(assets::TerrainData::flat(1, 0.0f));
        };
        const auto aim = [this](float x, float y) {
            w.then(2, [this, x, y] { ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + m_ctx.viewportSize.x * x, m_ctx.viewportPos.y + m_ctx.viewportSize.y * y); });
        };
        const auto mouse = [](bool down) { w.then(2, [down] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }); };
        const auto stroke = [aim, mouse](int frames) { // in the middle of the Scene view, which looks at the ground's middle
            aim(0.48f, 0.5f);
            mouse(true);
            w.then(frames, [] {});
            aim(0.5f, 0.5f);
            mouse(false);
        };
        static const float flat = 10.0f / 60.0f;
        w.then(1, [this] {
            m_ctx.dimension = 0;
            steps = m_commands.undoCount();
            land = m_commands.create(EditorCommands::Create::Terrain, scene::kNoEntity, math::vec3{});
        });
        w.then(4, [this, expect, ground] {
            const scene::Collider3D* c = m_scene.get<scene::Collider3D>(land);
            expect(ground().points() == 257 && std::abs(ground().heightAt({0.5f, 0.5f}) - flat) < 1e-3f && c && c->shape == scene::ColliderShape3D::Terrain, "Create > 3D Object > Terrain makes a flat ground to stand on");
            expect(m_commands.undoCount() == steps + 1 && m_ctx.isSelected(land), std::format("as one undo step, and selected ({})", m_commands.undoCount() - steps));
            m_ctx.camera->position = {0, 84, 8}; // from above: a hill, higher the slower the frames, then stays under the mouse
            m_ctx.camera->lookAt({0, 0, 0});
        });
        click("ground.raise");
        stroke(20);
        w.then(4, [this, expect, ground] {
            expect(ground().heightAt({0.5f, 0.5f}) > flat + 0.01f && ground().heightAt({0.1f, 0.1f}) < flat + 1e-3f, std::format("dragging with Raise makes a hill there ({:.3f}), and only there", ground().heightAt({0.5f, 0.5f})));
            expect(m_commands.undoCount() == steps + 2 && m_ctx.isSelected(land), "a stroke is one undo step, and keeps the terrain selected");
            m_commands.undo();
        });
        w.then(4, [this, expect, ground] {
            expect(std::abs(ground().heightAt({0.5f, 0.5f}) - flat) < 1e-3f && std::abs(m_materials.terrains->data(m_scene.get<scene::Terrain3D>(land)->asset)->heightAt({0.5f, 0.5f}) - flat) < 1e-3f,
                   "undo takes the hill away, in the file and in the view");
            m_commands.redo();
        });
        w.then(4, [expect, ground] { expect(ground().heightAt({0.5f, 0.5f}) > flat + 0.01f, "redo brings it back"); });
        click("ground.paint");
        w.then(2, [this] { m_ctx.ground.layer = 2; });
        stroke(30);
        w.then(4, [expect, ground] { expect(ground().layerAt({0.5f, 0.5f}) == 2 && ground().layerAt({0.1f, 0.1f}) == 0, "dragging with Paint puts the chosen layer there"); });
        click("ground.hole"); // D-468
        stroke(4);
        w.then(4, [this, expect, ground] {
            expect(ground().openAt({0.5f, 0.5f}) && !ground().openAt({0.1f, 0.1f}), "dragging with Hole cuts one there");
            m_commands.undo();
        });
        w.then(4, [expect, ground] { expect(ground().holes.empty(), "undo closes it"); });
        click("ground.cave");
        // Weak, so that a slow computer, whose frames count for more, doesn't dig through to the bottom; and held in one place, the one that's looked at.
        // On a steep hill, where such thin slices once fell between the ground's points and it dug nothing.
        w.then(2, [this, expect] {
            m_ctx.ground.size = 5.0f, m_ctx.ground.strength = 0.05f;
            const std::string path = m_scene.get<scene::Terrain3D>(land)->asset;
            const std::shared_ptr<assets::TerrainData> g = m_materials.terrains->data(path);
            const float more = 26.0f / 60.0f - g->heightAt({0.5f, 0.5f});
            if (more > 0.0f) m_materials.terrains->changed(path, assets::dab(*g, {.kind = assets::TerrainBrush::Kind::Raise, .place = {0.5f, 0.5f}, .radius = 12.0f / 256.0f, .amount = more}), render::TerrainCache::What::Heights);
            expect(g->heightAt({0.5f, 0.5f}) > 25.0f / 60.0f, "a steep hill to dig in");
        });
        const auto hold = [aim, mouse](int frames) {
            aim(0.5f, 0.5f);
            mouse(true);
            w.then(frames, [] {});
            mouse(false);
        };
        hold(40);
        w.then(4, [this, expect, ground] {
            const assets::TerrainData g = ground();
            const float top = g.heightAt({0.5f, 0.5f});
            expect(!g.caves.empty() && g.openAt({0.5f, 0.5f}) && !g.solidAt({0.5f, 0.5f}, top - 0.5f / 60.0f) && g.solidAt({0.5f, 0.5f}, 2.5f / 60.0f), "holding with Cave digs into the ground there, and not out at the bottom");
            m_commands.undo();
        });
        w.then(4, [this, expect, ground] {
            expect(ground().caves.empty() && m_materials.terrains->data(m_scene.get<scene::Terrain3D>(land)->asset)->caves.empty(), "undo fills it, in the file and in the view");
            m_commands.redo();
        });
        w.then(4, [this, expect, ground] {
            expect(!ground().caves.empty(), "redo digs it again");
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, true);
            m_ctx.ground.strength = 0.5f;
        });
        hold(60);
        w.then(4, [this, expect, ground] {
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, false);
            const assets::TerrainData g = ground();
            expect(g.solidAt({0.5f, 0.5f}, g.heightAt({0.5f, 0.5f}) - 0.5f / 60.0f), "with Alt it fills");
            m_commands.undo();
            m_commands.undo();
            m_ctx.ground.size = 12.0f;
        });
        w.then(4, [] {});
        click("ground.hills");
        w.then(4, [] {});
        click("ground.make-hills");
        w.then(6, [this, expect, ground] {
            const auto [low, high] = std::ranges::minmax(ground().heights);
            expect(high - low > 30000 && ground().layerAt({0.5f, 0.5f}) < 4, std::format("Make Hills covers it with hills ({} to {})", low, high));
            m_commands.undo();
        });
        w.then(4, [this, expect, ground] {
            expect(ground().layerAt({0.5f, 0.5f}) == 2, "which undoes too");
            m_commands.beginStep("Add Foliage"); // D-368
            m_scene.set<scene::Foliage>(land, {.kinds = {scene::PlantKind{.name = "Grass"}, scene::PlantKind{.name = "Reeds", .growsOn = "", .density = 5.0f}}});
            m_commands.endStep();
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true); // the hills' popup
        });
        w.then(4, [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false); });
        click("scene.task.ground.plant");
        w.then(2, [this] { m_ctx.ground.plant = 1; });
        stroke(30);
        const auto reeds = [this] {
            usize n = 0;
            if (const scene::Terrain3D* t = m_scene.get<scene::Terrain3D>(land))
                if (const render::GrownPlants* g = m_materials.terrains->plants(land.bits(), t->asset, scene::terrainShape(*t), scene::plantRules(*m_scene.get<scene::Foliage>(land), *t), 1); g && g->all)
                    n = static_cast<usize>(std::ranges::count_if(*g->all, [](const assets::Plant& p) { return (p.kind & 0xFF) == 1; }));
            return n;
        };
        w.then(4, [this, expect, ground, reeds] {
            expect(!ground().plants.empty() && ground().plants[ground().at(128, 128)][1] > 200 && reeds() > 100, std::format("dragging with the plant brush grows the chosen kind there ({})", reeds()));
            m_commands.undo();
        });
        w.then(4, [this, expect, ground, reeds] {
            expect(ground().plants.empty() && reeds() == 0, "undo takes them away, as one step");
            m_commands.redo();
        });
        w.then(4, [expect, reeds] { expect(reeds() > 100, "redo brings them back"); });
        hover("ground.points"); // the Foliage is further down in the Inspector
        for (int i = 0; i < 40; ++i)
            w.then(2, [] {
                const ui::DebugRect* r = w.find("foliage.reset");
                if (!r || r->max.y - r->min.y < 20.0f) ImGui::GetIO().AddMouseWheelEvent(0.0f, -1.0f);
            });
        w.then(6, [] {});
        click("foliage.reset");
        w.then(4, [this, expect, ground, reeds] {
            expect(ground().plants.empty() && reeds() == 0, "Clear Painting leaves only what grows by itself");
            m_commands.undo();
            m_commands.undo(); // the painting
            m_commands.redo();
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        });
        w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false); });
        w.then(1, [this] { m_ctx.ground.kind = EditorContext::GroundTool::Kind::Raise; });
        aim(0.5f, 0.6f);
        w.then(6, [] {});
    }

    if (name == "packages") { // the Packages panel (D-406)
        static std::filesystem::path away;
        away = m_project->root.parent_path() / "talk";
        const auto write = [](const char* version, const char* script) {
            std::filesystem::create_directories(away / "Assets" / "Scripts");
            std::ofstream(away / "package.ayana") << "id = studio.talk\nname = Talk\nversion = " << version
                                                  << "\ndescription = People who say things\nauthor = A Studio\nlicense = MIT\nneeds.studio.quests = 1.0\n";
            std::ofstream(away / "Assets" / "Scripts" / "talk.lua") << script;
            std::ofstream(away / "Assets" / "Scripts" / "Talker.cs") << "// nothing yet\n";
        };
        // Its thread works beside the editor: at most ten seconds.
        const auto until = [expect](std::string what, std::function<bool()> yes) {
            for (int i = 0; i < 100; ++i)
                w.then(1, [yes] { if (!yes()) std::this_thread::sleep_for(std::chrono::milliseconds(100)); });
            w.then(1, [expect, what, yes] { expect(yes(), what); });
        };
        const auto version = [this]() -> std::string {
            const auto info = m_packages->info();
            return info->items.size() == 1 ? info->items[0].package.version : std::string();
        };
        const auto script = [this] { return m_assets.find("Packages/studio.talk/Scripts/talk.lua"); };
        const auto shown = [](const char* rect) { return [rect] { return w.find(rect) != nullptr; }; };
        w.then(1, [this, write] {
            write("1.0", "-- one\n");
            showPanel("Packages");
        });
        until("a project without packages says so", [this] { return m_packages->info()->looked && m_packages->info()->items.empty(); });
        w.then(1, [this] { m_packages->fetch(away.string()); });
        until("what a package holds is shown first", shown("dialog.ok"));
        w.then(4, [this, expect] { expect(!std::filesystem::exists(m_project->packagesDir()), "and nothing is in the project yet"); });
        click("dialog.ok");
        until("Install puts it in the project", [version, script] { return version() == "1.0" && script(); });
        w.then(1, [this, expect] {
            expect(m_packages->info()->problems.size() == 1, "what it needs and isn't there is said");
            m_commands.undo();
        });
        until("undo takes it out", [this, script] { return m_packages->info()->items.empty() && !script(); });
        w.then(1, [this, expect] {
            expect(!std::filesystem::exists(m_project->packagesDir() / "packages.lock"), "with its lock file");
            m_commands.redo();
        });
        until("redo puts it back", [version, script] { return version() == "1.0" && script(); });
        w.then(1, [write] { write("1.1", "-- two\n"); });
        w.then(4, [] {});
        click("packages.update");
        until("an update is shown first too", shown("dialog.ok"));
        w.then(4, [] {});
        click("dialog.ok");
        until("Update replaces it", [version] { return version() == "1.1"; });
        w.then(1, [this] { m_commands.undo(); });
        until("one undo goes back to the version before", [version] { return version() == "1.0"; });
        w.then(1, [this] { std::filesystem::remove_all(m_project->packagesDir() / "studio.talk"); });
        w.then(1, [write] { write("1.0", "-- one\n"); });
        until("one that's missing is noticed", [this] { return m_packages->info()->items.size() == 1 && m_packages->info()->items[0].missing; });
        w.then(4, [] {});
        click("packages.restore");
        until("Get It brings it back, and asks nothing", [this, version] { return version() == "1.0" && !m_packages->info()->items[0].missing; });
        w.then(4, [this, expect] {
            expect(!w.find("dialog.ok"), "no dialog is left");
            expect(m_packages->error().empty(), "and no error");
        });
        click("packages.remove");
        w.then(6, [] {});
        click("dialog.ok");
        until("Remove takes it out", [this, script] { return m_packages->info()->items.empty() && !script(); });
        w.then(1, [this] { m_commands.undo(); });
        until("and undo brings it back", [version] { return version() == "1.0"; });
        w.then(4, [] {});
    }

    if (name == "workbench") { // the sample's package in the editor (D-409)
        static usize steps = 0;
        const auto belts = [this] {
            std::vector<scene::EntityId> out;
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.get<scene::EntityInfo>(e)->tag == "Belt") out.push_back(e);
            return out;
        };
        const auto backwards = [this, belts] {
            return std::ranges::count_if(belts(), [this](scene::EntityId e) {
                const scene::ScriptProperty* p = m_scene.get<scene::Scripts>(e)->entries.front().findProperty("forwards");
                return p && !p->flag;
            });
        };
        w.until([this] { return std::ranges::any_of(m_panels, [](const auto& p) { return std::string_view(p->id()) == "Ext.workshop.belts.Belts"; }); });
        w.then(1, [this, expect, belts] {
            expect(m_extensions.problem("workshop.belts").empty(), "the package's Lua is read: " + m_extensions.problem("workshop.belts"));
            expect(belts().size() == 7, "the scene has its seven belts");
            showPanel("Ext.workshop.belts.Belts");
        });
        w.then(8, [this] { steps = m_commands.undoCount(); });
        click("ext.workshop.belts.Reverse all");
        w.then(4, [this, expect, backwards] { expect(backwards() == 7 && m_commands.undoCount() == steps + 1, "the panel reverses them all, as one step"); });
        click("ext.workshop.belts.Add a row");
        w.then(4, [this, expect, belts] { expect(belts().size() == 10 && m_commands.undoCount() == steps + 2, "and adds three, as one step"); });
        w.then(1, [this] {
            m_commands.undo();
            m_commands.undo();
        });
        w.then(3, [this, expect, belts, backwards] {
            expect(belts().size() == 7 && backwards() == 0, "undo takes both back");
            m_ctx.selectOnly(belts().front());
            showPanel("Inspector");
        });
        w.then(6, [] {});
        click("ext.workshop.belts.Reverse");
        w.then(4, [expect, backwards] { expect(backwards() == 1, "a belt's Inspector section reverses that one"); });
    }

    if (name == "gameplay") { // the panels of the gameplay packages, in the Caravan sample (D-414 to D-416)
        static scene::EntityId object = scene::kNoEntity;
        static usize steps = 0;
        const auto file = [this](const char* path) { return readTextFile(m_assets.root() / path).value_or(""); };
        const auto with = [this](const char* script) { // an object with that script alone, chosen
            w.then(2, [this, script] {
                object = m_scene.create("Someone");
                scene::addScript(m_scene, object, scene::makeScript(scene::ScriptLanguage::Lua, script));
                m_commands.markEdit("Add Someone");
                m_ctx.selectOnly(object);
                showPanel("Inspector");
            });
            w.then(8, [this] { steps = m_commands.undoCount(); });
        };
        w.then(1, [this] { newScene(); }); // the desert takes seconds a frame where the processor draws it (CI), and the panels don't need it
        w.until([this] { return std::ranges::any_of(m_panels, [](const auto& p) { return std::string_view(p->id()) == "Ext.ayana.dialogue.Dialogue"; }); });
        w.then(1, [this, expect] {
            for (const char* p : {"ayana.stats", "ayana.items", "ayana.quests", "ayana.dialogue"})
                expect(m_extensions.problem(p).empty(), std::string(p) + " is read: " + m_extensions.problem(p));
        });

        with("Packages/ayana.stats/Scripts/stats.lua");
        click("ext.ayana.stats.New one");
        w.then(2, [] { ImGui::GetIO().AddInputCharactersUTF8("luck"); });
        w.then(3, [] {});
        click("ext.ayana.stats.Add a number");
        w.then(6, [this, expect, file] {
            expect(file("Data/stats.json").find("\"luck\": 1") != std::string::npos && m_commands.undoCount() == steps + 1, "a new number is in the stats' file, as one step");
            m_commands.undo();
        });
        w.then(4, [expect, file] { expect(file("Data/stats.json").find("luck") == std::string::npos, "and undo takes it out"); });

        with("Packages/ayana.items/Scripts/inventory.lua");
        click("ext.ayana.items.hat");
        w.then(3, [] {});
        click("ext.ayana.items.Add to what it begins with");
        w.then(4, [this, expect] {
            const scene::ScriptProperty* p = m_scene.get<scene::Scripts>(object)->entries.front().findProperty("starts_with");
            expect(p && p->text == "hat 1" && m_commands.undoCount() == steps + 1, "an item chosen from the file is what the inventory begins with");
        });

        with("Packages/ayana.quests/Scripts/quests.lua");
        click("ext.ayana.quests.skins");
        w.then(3, [expect] { expect(w.find("ext.ayana.quests.welcome") != nullptr, "the quests of the file are listed"); });

        w.then(2, [this] { showPanel("Ext.ayana.dialogue.Dialogue"); });
        w.then(6, [this] { steps = m_commands.undoCount(); });
        click("ext.ayana.dialogue.New conversation");
        w.then(6, [this, expect, file] { expect(file("Talks/talk1.txt").starts_with("== start") && m_commands.undoCount() == steps + 1, "a new conversation is a file"); });
        w.until([] { return w.find("ext.ayana.dialogue.Talks/talk1.txt") != nullptr; });
        click("ext.ayana.dialogue.Talks/talk1.txt");
        w.then(4, [] {});
        click("ext.ayana.dialogue.Give keys");
        w.then(6, [this, expect, file] {
            expect(file("Talks/talk1.txt").find("* Hello. Who are you? @talk1.start.2 -> who") != std::string::npos, "its lines get their keys");
            expect(file("Localization/en.strings").find("talk1.who.1 = Mira. I keep the well.") != std::string::npos && m_commands.undoCount() == steps + 2, "and the words go to the translators' file, as one step");
            m_commands.undo();
        });
        w.then(4, [expect, file] {
            expect(file("Talks/talk1.txt").find('@') == std::string::npos && file("Localization/en.strings").find("talk1") == std::string::npos, "which one undo takes back");
        });
    }

    if (name == "extensions") { // what a package adds to the editor (D-407)
        static std::filesystem::path package;
        package = m_project->packagesDir() / "studio.fence";
        static const char* const kLua = R"lua(
local gap, placed, seen = 2, 0, "none"
editor.panel { title = "Fence", icon = "box", draw = function(ui)
    ui.heading("Posts")
    ui.note("Puts posts in a row.")
    gap = ui.number("Gap", gap, { min = 0.5, max = 10, step = 0.5, tip = "Between two posts" })
    seen = ui.choice("Kind", seen, { "none", "wood", "iron" })
    ui.toggle("Snap", true)
    ui.field("Name", "Post")
    ui.progress("Done", placed / 4)
    ui.row(2)
    if ui.button("Place", { icon = "box" }) then
        editor.step("Place Posts", function()
            for i = 1, 3 do
                local post = editor.create("Cube", vec(i * gap, 0, 0))
                post.name = "Post " .. i
            end
        end)
        placed += 3
    end
    if ui.button("Break") then error("broken on purpose") end
    ui.separator()
    ui.list({ "One", "Two", "Three" }, 2)
end }
editor.menu { path = "Tools/Fence/Lift", run = function()
    for _, e in editor.selection() do e.position += vec(0, 1, 0) end
end, enabled = function() return #editor.selection() > 0 end }
editor.menu { path = "Edit/Nothing", run = function() end }
editor.menu { path = "Taken", keys = "Mod+S", run = function() end }
editor.inspector { title = "Gate", script = "Packages/studio.fence/Scripts/gate.lua", draw = function(ui, gate)
    local script = "Packages/studio.fence/Scripts/gate.lua"
    local width = editor.property(gate, script, "width")
    ui.text("It is " .. width .. " wide")
    if ui.button("Widen") then editor.set_property(gate, script, "width", width + 1) end
end }
editor.importer { files = { "fence" }, run = function(file)
    local posts = {}
    for name in string.gmatch(file.text, "%a+") do table.insert(posts, name) end
    return { [file.stem .. ".json"] = json.encode(posts) }
end }
editor.tool { name = "Fence Tool", icon = "box", help = "Click to set a post", press = function(hit)
    local post = editor.create("Cube", hit.point)
    post.name = "Set by the tool"
end, draw = function(view, hit)
    if hit then view.circle(hit.point, 1) view.line(hit.point, hit.point + vec(0, 1, 0), "good") view.text(hit.point, "post") end
end }
)lua";
        const auto write = [](const std::string& lua) {
            std::filesystem::create_directories(package / "Editor");
            std::filesystem::create_directories(package / "Assets" / "Scripts");
            std::ofstream(package / "package.ayana") << "id = studio.fence\nname = Fence\nversion = 1.0\n";
            std::ofstream(package / "Assets" / "Scripts" / "gate.lua") << "properties = { width = 3 }\n";
            std::ofstream(package / "Editor" / "fence.lua") << lua;
        };
        const auto count = [this](std::string_view start) {
            usize n = 0;
            for (const scene::EntityId e : m_scene.all()) n += m_scene.name(e).starts_with(start);
            return n;
        };
        const auto panel = [this]() -> Panel* {
            for (auto& p : m_panels)
                if (std::string_view(p->id()) == "Ext.studio.fence.Fence") return p.get();
            return nullptr;
        };
        const auto entry = [this](std::string_view path) -> const platform::MenuItem* {
            const std::vector<platform::MenuItem>* in = &m_menus;
            const platform::MenuItem* found = nullptr;
            for (usize from = 0; from <= path.size();) {
                const usize to = std::min(path.find('/', from), path.size());
                const auto it = std::ranges::find(*in, path.substr(from, to - from), &platform::MenuItem::label);
                if (it == in->end()) return nullptr;
                found = &*it;
                in = &it->children;
                from = to + 1;
            }
            return found;
        };
        static usize steps = 0;
        static scene::EntityId gate = scene::kNoEntity;
        w.then(1, [this, write] {
            expectErrors(9); // one on purpose, a typing mistake, six that aren't allowed, one while it's read
            write(kLua);
        });
        w.until([panel] { return panel() != nullptr; });
        w.then(1, [this, expect, panel, entry] {
            expect(m_extensions.problem("studio.fence").empty(), "a package's Lua is read: " + m_extensions.problem("studio.fence"));
            expect(panel() && !panel()->open, "its panel is in the Window menu, closed");
            expect(entry("Tools/Fence/Lift") && !entry("Tools/Fence/Lift")->isEnabled(), "its menu item is there, and knows when it can't be chosen");
            expect(entry("Edit/Nothing") && entry("Tools/Taken") && entry("Tools/Taken")->shortcut.empty(), "it can't take the keys of Save");
            showPanel("Ext.studio.fence.Fence");
        });
        w.then(8, [this] { steps = m_commands.undoCount(); });
        click("ext.studio.fence.Place");
        w.then(4, [this, expect, count] {
            expect(count("Post ") == 3 && m_commands.undoCount() == steps + 1 && m_commands.undoName(steps) == "Place Posts", "a button makes three objects, as one step");
            m_commands.undo();
        });
        w.then(3, [this, expect, count] {
            expect(count("Post ") == 0 && m_commands.undoCount() == steps, "which one undo takes back");
            m_commands.redo();
        });
        w.then(3, [this, expect, entry] {
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Post 1") gate = e;
            m_ctx.selectOnly(gate);
            expect(entry("Tools/Fence/Lift")->isEnabled(), "with something selected the menu item can be chosen");
            entry("Tools/Fence/Lift")->action();
        });
        w.then(3, [this, expect] {
            expect(std::abs(m_scene.get<scene::Transform>(gate)->position.y - 1.0f) < 1e-4f && m_commands.undoName(m_commands.undoCount() - 1) == "Lift", "it changes the object, as a step with its name");
            scene::addScript(m_scene, gate, scene::makeScript(scene::ScriptLanguage::Lua, "Packages/studio.fence/Scripts/gate.lua"));
            m_commands.markEdit("Add Gate");
            showPanel("Inspector");
        });
        w.then(6, [] {});
        click("ext.studio.fence.Widen");
        w.then(4, [this, expect] {
            const scene::ScriptProperty* p = m_scene.get<scene::Scripts>(gate)->entries.front().findProperty("width");
            expect(p && p->number == 4.0, "an Inspector section sets a script's property");
            m_commands.undo();
        });
        w.then(3, [this, expect] {
            expect(m_scene.get<scene::Scripts>(gate)->entries.front().properties.empty(), "and that's undoable");
            const auto from = m_project->root.parent_path() / "garden.fence";
            std::ofstream(from) << "oak ash elm";
            steps = m_commands.undoCount();
            m_ctx.files.import({from}, m_assets.root());
        });
        w.then(3, [this, expect] {
            expect(readTextFile(m_assets.root() / "garden.json").value_or("").find("\"ash\"") != std::string::npos && !std::filesystem::exists(m_assets.root() / "garden.fence"), "an importer makes a file of its own kind");
            expect(m_commands.undoCount() == steps + 1, "as one step");
            m_commands.undo();
        });
        w.then(3, [this, expect] {
            expect(!std::filesystem::exists(m_assets.root() / "garden.json"), "which undo takes back");
            showPanel("Scene");
            steps = m_commands.undoCount();
        });
        w.then(6, [] {});
        click("scene.task.Ext.studio.fence.FenceTool");
        w.then(3, [this, expect] { expect(m_ctx.extensionTool == "Ext.studio.fence.FenceTool", "its tool is in the Scene view's strip"); });
        const auto inView = [this] { ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + m_ctx.viewportSize.x * 0.5f, m_ctx.viewportPos.y + m_ctx.viewportSize.y * 0.7f); };
        w.then(3, inView);
        w.then(3, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(3, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(4, [this, expect, count] {
            expect(count("Set by the tool") == 1 && m_commands.undoCount() == steps + 1, "a click with it makes an object, as one step");
            showPanel("Ext.studio.fence.Fence");
        });
        w.then(6, [] {});
        click("ext.studio.fence.Break");
        w.then(4, [this, expect, panel] {
            expect(panel() && m_extensions.problem("studio.fence").find("broken on purpose") != std::string::npos, "a panel that raises an error stops, and says why");
        });
        w.then(1, [write] { write(std::string(kLua) + "\n-- mended\n"); });
        w.until([this] { return m_extensions.problem("studio.fence").empty(); });
        w.then(8, [expect, panel] { expect(panel() && panel()->open && w.find("ext.studio.fence.Place"), "and works again once its file has changed, still open"); });
        w.then(1, [write] { write("editor.panel { titel = 'x' }"); });
        w.until([this] { return !m_extensions.problem("studio.fence").empty(); });
        w.then(1, [this, expect, panel] {
            expect(m_extensions.problem("studio.fence").find("doesn't take titel") != std::string::npos, "a typing mistake is an error that says which");
            expect(!panel(), "and its panel is gone");
        });
        for (const char* bad : {"editor.write('../out.txt', 'x')", "editor.write('Packages/a.txt', 'x')", "editor.write('C:/a.txt', 'x')", "editor.write('a/.hidden', 'x')", "io.open('x')", "while true do end"}) {
            w.then(1, [this, write, bad] {
                write(std::format("editor.menu {{ path = 'Bad', run = function() {} end }}", bad));
                m_extensions.sceneChanged(); // read at once
            });
            w.then(3, [this, expect, bad, entry] {
                expect(m_extensions.problem("studio.fence").empty() && entry("Tools/Bad"), "it's read");
                if (entry("Tools/Bad")) entry("Tools/Bad")->action();
                expect(!m_extensions.problem("studio.fence").empty(), std::format("not allowed: {}", bad));
            });
        }
        w.then(1, [this, write] {
            write("editor.create('Cube')");
            m_extensions.sceneChanged();
        });
        w.then(3, [this, expect] { expect(m_extensions.problem("studio.fence").find("called later") != std::string::npos, "reading a file changes nothing in the project"); });
        w.then(1, [] { std::filesystem::remove_all(package); });
        w.until([this] { return m_extensions.all().empty(); });
        w.then(2, [this, expect, entry] { expect(m_extensions.all().empty() && !entry("Tools"), "without the package it's all gone"); });
    }

    if (name == "git") {
        static bool has = false;
        const auto git = [this](std::vector<std::string> args) {
            args.insert(args.begin(), {"git", "-C", m_project->root.string()});
            return m_platform->runProcess(args);
        };
        // Waits for Git, which runs beside the editor: at most ten seconds.
        const auto until = [expect](std::string what, std::function<bool()> yes) {
            for (int i = 0; i < 100; ++i)
                w.then(1, [yes] { if (has && !yes()) std::this_thread::sleep_for(std::chrono::milliseconds(100)); });
            w.then(1, [expect, what, yes] { if (has) expect(yes(), what); });
        };
        const auto write = [this](const char* file, const char* text) { std::ofstream(m_project->root / file) << text; };
        w.then(1, [this, git, write] { // in a repository of its own, wherever the project is
            has = git({"init", "-b", "main"}) == 0;
            if (!has) return log::warn("git: not installed, or too old for this check");
            for (const auto& [k, v] : {std::pair{"user.name", "Check"}, {"user.email", "check@example.com"}, {"commit.gpgsign", "false"}, {"core.autocrlf", "false"}}) git({"config", k, v});
            write("notes.txt", "one\ntwo\n");
            m_git->refresh();
            showPanel("SourceControl");
        });
        until("the panel has the project's repository", [this] { return m_git->info()->branch == "main" && !m_git->info()->files.empty(); });
        w.then(4, [this] { m_git->commit(m_git->info()->files, "The first one"); });
        until("committing takes the files, and it's the newest commit", [this] { return m_git->info()->files.empty() && m_git->info()->commits.size() == 1 && m_git->error().empty(); });
        w.then(1, [this, write] {
            if (!has) return;
            write("notes.txt", "one\nTWO\n");
            write("a new [file].txt", "hello\n");
            m_git->refresh();
        });
        until("changed and new files are listed", [this] { return m_git->info()->files.size() == 2 && m_git->info()->files[0].state == SourceControl::State::New && m_git->info()->files[1].state == SourceControl::State::Changed; });
        w.then(4, [] {});
        if (m_platform->runProcess({"git", "--version"}) == 0) {
            click("git.file.notes.txt");
            until("a click on a file shows what changed in it", [this] { return m_git->difference("notes.txt").find("+TWO") != std::string::npos; });
            click("git.back");
            click("git.in.a new [file].txt");
            click("git.message");
            w.then(2, [] { ImGui::GetIO().AddInputCharactersUTF8("Louder"); });
            w.then(4, [] {});
            click("git.commit");
            until("only the checked file is committed", [this] { return m_git->info()->commits.size() == 2 && m_git->info()->commits[0].title == "Louder" && m_git->info()->files.size() == 1; });
        }
        w.then(1, [this, write] {
            if (!has) return;
            write("notes.txt", "three\n");
            m_git->discard({{"notes.txt", SourceControl::State::Changed, true}});
            m_git->branchOff("other");
            m_git->branchOff("not a..name");
        });
        until("discarding brings back the last commit's, a new branch is the current one, and a bad name is refused", [this] {
            return m_git->done() >= 5 && readTextFile(m_project->root / "notes.txt").value_or("").starts_with("one") && m_git->info()->branch == "other" && !m_git->error().empty();
        });
    }

    if (name == "shading") {
        w.then(1, [this] { m_ctx.dimension = 0; m_ctx.shading3D = render::Shading::Lit; });
        w.then(6, [] {});
        for (const auto& [label, shading] : {std::pair{"Unlit", render::Shading::Unlit}, {"Wireframe", render::Shading::Wireframe}}) {
            click("scene.shading");
            w.then(6, [] {});
            click(std::format("scene.shading.{}", label));
            w.then(8, [this, expect, shading, label] { expect(m_ctx.shading3D == shading && m_world.shading == shading, std::format("the Lit menu of the 3D view has {}", label)); });
        }
        w.then(12, [this] { m_ctx.shading3D = render::Shading::Lit; });
        w.then(4, [this, expect] { expect(m_world.shading == render::Shading::Lit && m_world.drawSky, "and Lit brings everything back"); });
    }

    if (name == "assist-type") {
        const auto press = [](ImGuiKey k, bool shift) {
            if (shift) w.then(1, [] { ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true); ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftShift, true); });
            w.then(1, [k] { ImGui::GetIO().AddKeyEvent(k, true); });
            w.then(1, [k] { ImGui::GetIO().AddKeyEvent(k, false); });
            if (shift) w.then(1, [] { ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false); ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftShift, false); });
        };
        w.then(1, [this] { showPanel("Assist"); });
        w.then(6, [] {});
        click("assist.prompt");
        w.then(2, [] { ImGui::GetIO().AddInputCharactersUTF8("Create a cube called Crate"); });
        w.then(2, [] {});
        press(ImGuiKey_Enter, true);
        w.then(4, [this, expect] { expect(m_assist && m_assist->entries().empty(), "Shift+Enter doesn't send"); });
        w.then(1, [] { ImGui::GetIO().AddInputCharactersUTF8("at (2, 0, 0)"); });
        w.then(2, [] {});
        press(ImGuiKey_Enter, false);
        w.then(4, [this, expect] {
            expect(m_assist && !m_assist->entries().empty() && m_assist->entries().front().text == "Create a cube called Crate\nat (2, 0, 0)",
                   "Enter sends both lines");
        });
        w.then(2, [] { ImGui::GetIO().AddInputCharactersUTF8("next"); });
        w.then(4, [expect] { expect(ImGui::GetIO().WantTextInput, "and the next one can be typed at once"); });
    }

    if (name == "scroll-tabs") {
        // Seven panels in the Inspector's group, which has room for three.
        static constexpr const char* kMore[] = {"FileSystem", "Assets", "TilePalette", "Console"};
        const auto barOf = []() -> ImGuiTabBar* {
            const ImGuiWindow* i = ImGui::FindWindowByName("###Inspector");
            return i && i->DockNode ? i->DockNode->TabBar : nullptr;
        };
        const auto panel = [this](std::string_view id) { return std::ranges::find_if(m_panels, [id](const auto& p) { return id == p->id(); })->get(); };
        // Tabs glide by the clock, and frames can go by faster than on a screen: when it sleeps, nothing holds them back.
        const auto settle = [] {
            for (int i = 0; i < 30; ++i) w.then(1, [] { std::this_thread::sleep_for(std::chrono::milliseconds(16)); });
        };
        const auto wheel = [settle](float x, float y) {
            for (int i = 0; i < 12; ++i) w.then(1, [x, y] { ImGui::GetIO().AddMouseWheelEvent(x, y); });
            settle();
        };
        w.then(5, [] {
            const ImGuiWindow* i = ImGui::FindWindowByName("###Inspector");
            if (i && i->DockNode)
                for (const char* id : kMore) ImGui::DockBuilderDockWindow((std::string("###") + id).c_str(), i->DockNode->ID);
        });
        w.then(10, [this] { showPanel("Inspector"); });
        w.then(30, [expect, barOf] {
            const ImGuiTabBar* bar = barOf();
            expect(bar && bar->Tabs.Size >= 7 && bar->WidthAllTabs > bar->BarRect.GetWidth(), "there are more tabs than fit");
            expect(bar && std::ranges::all_of(bar->Tabs, [](const ImGuiTabItem& t) { return t.Width >= t.ContentWidth; }), "each keeps its whole width");
            expect(w.find("tab.Inspector") && !w.find("tab.Console"), "the shown one is in sight, and the last isn't");
        });
        hover("tab.Inspector");
        wheel(-1.0f, 0.0f);
        w.then(1, [expect, barOf] {
            const ImGuiTabBar* bar = barOf();
            const ui::DebugRect* r = w.find("tab.Console");
            expect(r && bar && r->max.x - r->min.x >= bar->Tabs.back().ContentWidth - 1.0f, "scrolling sideways brings all of the last one");
            expect(!w.find("tab.Inspector"), "and takes the first away");
        });
        wheel(0.0f, 1.0f);
        w.then(1, [expect] { expect(w.find("tab.Inspector") && !w.find("tab.Console"), "a mouse's wheel scrolls too"); });
        wheel(0.0f, -1.0f);
        click("tab.Console");
        w.then(10, [expect, panel] { expect(panel("Console")->tabSelected(), "a click shows it"); });
        w.then(1, [] { // its close button, at its right end
            if (const ui::DebugRect* r = w.find("tab.Console"))
                ImGui::GetIO().AddMousePosEvent(r->max.x - tabs::kInnerSpacingX - tabs::closeCenterFromRight(), (r->min.y + r->max.y) * 0.5f);
        });
        w.then(3, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(10, [expect, panel] { expect(!panel("Console")->open, "and its close button closes it"); });
        w.then(1, [this] { showPanel("TilePalette"); });
        settle();
        w.then(1, [expect, barOf] {
            const ImGuiTabBar* bar = barOf();
            const ui::DebugRect* r = w.find("tab.TilePalette");
            expect(r && bar && r->max.x - r->min.x >= bar->Tabs.back().ContentWidth - 1.0f, "a panel shown from elsewhere scrolls into sight");
        });
        click("tab.add");
        w.then(8, [expect] { expect(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup), "+ still opens its menu"); });
        w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true); });
        w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false); });
        // Every panel but the ones at the sides in the Scene view's group: + stays in sight, and doesn't cover the last tab.
        w.then(5, [this] {
            const ImGuiWindow* scene = ImGui::FindWindowByName("###Scene");
            for (const auto& p : m_panels) {
                const std::string_view id = p->id();
                if (!scene || !scene->DockNode || id == "Hierarchy" || id == "Inspector" || id == "Scene") continue;
                p->open = true;
                ImGui::DockBuilderDockWindow((std::string("###") + p->id()).c_str(), scene->DockNode->ID);
            }
        });
        w.then(10, [this] { showPanel("Scene"); });
        w.then(30, [] {});
        hover("tab.Scene");
        wheel(-4.0f, 0.0f); // to the end, however many panels there are
        w.then(1, [expect] {
            const ImGuiWindow* scene = ImGui::FindWindowByName("###Scene");
            const ImGuiTabBar* bar = scene && scene->DockNode ? scene->DockNode->TabBar : nullptr;
            const ImGuiTabItem* tab = nullptr; // the last one, before +
            for (int i = 0; bar && i < bar->Tabs.Size; ++i)
                if (bar->Tabs[i].Window) tab = &bar->Tabs[i];
            const ui::DebugRect* add = w.find("tab.add");
            const ui::DebugRect* last = tab ? w.find(std::string("tab.") + (std::strstr(tab->Window->Name, "###") + 3)) : nullptr;
            expect(bar && bar->WidthAllTabs > bar->BarRect.GetWidth(), "the Scene view's group has more than fit");
            expect(add && scene && add->max.x <= scene->DockNode->Pos.x + scene->DockNode->Size.x, "+ stays in sight");
            expect(last && add && last->max.x <= add->min.x && last->max.x - last->min.x >= tab->ContentWidth - 1.0f, "and all of the last tab is beside it");
        });
    }

    if (name == "project-settings") {
        const auto at = [this](ProjectPage page) { return m_projectUi.open && m_projectUi.page == static_cast<int>(page); };
        w.then(1, [this] { openProjectSettings(ProjectPage::Game); });
        w.then(8, [expect, at] { expect(at(ProjectPage::Game), "it opens on the page asked for"); });
        static constexpr std::pair<const char*, ProjectPage> kPages[] = {{"Input", ProjectPage::Input}, {"Physics", ProjectPage::Physics},
                                                                         {"Collision Layers", ProjectPage::CollisionLayers},
                                                                         {"Sorting Layers", ProjectPage::SortingLayers}, {"AI", ProjectPage::Ai}};
        for (const auto& [label, page] : kPages) {
            click(std::string("project.") + label);
            w.then(5, [expect, at, page, label] { expect(at(page), std::format("a click shows {}", label)); });
        }
        w.then(1, [this] { std::snprintf(m_projectUi.search, sizeof(m_projectUi.search), "friction"); });
        w.then(6, [expect, at] { expect(at(ProjectPage::Materials) && !w.find("project.Input"), "a search shows the page that has it, and only that"); });
        const auto escape = [] {
            w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true); });
            w.then(2, [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false); });
        };
        escape();
        w.then(2, [this, expect] { expect(m_projectUi.open && !m_projectUi.search[0], "Escape clears the search"); });
        escape();
        w.then(2, [this, expect] { expect(!m_projectUi.open, "and then closes the window"); });
    }

    if (name == "console-search") {
        const auto shows = [](int n) { return w.find(std::format("console.shown.{}", n)) != nullptr; };
        w.then(1, [this] {
            showPanel("Console");
            log::info("A teapot is ready");
            log::warn("The TEAPOT is hot");
            log::info("Nothing else");
        });
        w.then(4, [] {});
        click("console.search");
        w.then(2, [] { ImGui::GetIO().AddInputCharactersUTF8("teapot"); });
        w.then(4, [expect, shows] { expect(shows(2), "a search keeps the messages with it, capitals or not"); });
        w.then(1, [] { ImGui::GetIO().AddInputCharactersUTF8("zz"); });
        w.then(4, [expect, shows] { expect(shows(0), "and none when no message has it"); });
    }

    if (name == "shortcuts") {
        const auto press = [](std::vector<ImGuiKey> keys) {
            for (const ImGuiKey k : keys) w.then(1, [k] { ImGui::GetIO().AddKeyEvent(k, true); });
            for (const ImGuiKey k : keys) w.then(1, [k] { ImGui::GetIO().AddKeyEvent(k, false); });
        };
        w.then(1, [this] {
            m_prefs.shortcuts.clear();
            openPreferences();
            m_prefsUi.page = 3;
        });
        w.then(3, [] {});
        click("keys.Scene View/Move");
        w.then(2, [this, expect] { expect(m_prefsUi.capture == "Scene View/Move", "a click on a command's keys waits for new ones"); });
        press({ImGuiKey_E});
        w.then(2, [this, expect] {
            expect(shortcutOf("Scene View/Move") == "E" && m_ctx.toolKeys[1] == "E", "the key pressed is the command's");
            expect(shortcutOf("Scene View/Rotate").empty() && !m_prefsUi.shortcutNote.empty(), "and the command that had it has none, which it says");
            setShortcut("File/Save", "Mod+Alt+S");
            Preferences kept;
            const auto file = std::filesystem::temp_directory_path() / "ayana-shortcuts-check.cfg";
            expect(m_prefs.save(file) && (kept.load(file), true) && kept.shortcuts == m_prefs.shortcuts, "they're kept in the preferences");
            std::filesystem::remove(file);
            expect(ui::menuShortcut("Mod+S") == ui::menuShortcut("=Mod+Alt+S"), "other menus show the new keys too");
        });
        click("keys.reset-all");
        w.then(2, [this, expect] { expect(m_prefs.shortcuts.empty() && m_ctx.toolKeys[1] == "W", "Reset All brings back the usual ones"); });
        w.then(1, [this] { m_prefsUi.open = false; });
        w.then(4, [this, expect] {
            expect(parseShortcut("Mod+Shift+F5") == (ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_F5) && parseShortcut("Hello") == ImGuiKey_None, "shortcuts are read");
            for (const auto& [command, keys] : m_defaultKeys)
                if (!keys.empty()) expect(parseShortcut(keys) != ImGuiKey_None, std::format("{} has keys that work ({})", command, keys));
        });
    }

    if (name == "view-navigation") { // whose mouse buttons move the Scene view, and the ball of axes (D-470)
        static math::vec3 eye;
        static math::quat turn;
        static const auto send = [this](platform::EventType type, platform::MouseButton b, float dx, float dy) { // what the camera hears
            platform::Event e;
            e.type = type;
            e.mouseButton = b;
            e.dx = dx;
            e.dy = dy;
            m_debugEvents.push_back(e);
        };
        static const auto look = [this] {
            eye = m_camera.position;
            turn = m_camera.rotation;
        };
        static const auto turned = [this] { return std::abs(math::dot(math::rotate(turn, {0, 0, -1}), m_camera.forward()) - 1.0f) > 1e-3f; };
        using platform::EventType;
        using platform::MouseButton;
        const auto middleDrag = [this] { // over the middle of the view
            w.then(3, [this] {
                ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + m_ctx.viewportSize.x * 0.5f, m_ctx.viewportPos.y + m_ctx.viewportSize.y * 0.5f);
                look();
            });
            w.then(3, [] { send(EventType::MouseButtonDown, MouseButton::Middle, 0, 0); });
            w.then(1, [] { send(EventType::MouseMove, MouseButton::Left, 40, 10); });
            w.then(1, [] { send(EventType::MouseButtonUp, MouseButton::Middle, 0, 0); });
        };
        w.then(1, [this] {
            m_ctx.dimension = 0;
            m_ctx.selectOnly(scene::kNoEntity);
            m_camera.position = {4, 4, 8};
            m_camera.lookAt({0, 0, 0});
        });
        middleDrag();
        w.then(3, [this, expect] {
            expect(!turned() && math::length(m_camera.position - eye) > 0.01f, "in Ayana's style the middle mouse slides the view");
            openPreferences(2);
        });
        hover("prefs.navigation", 0.75f);
        w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(3, [this, expect] {
            expect(m_prefs.blenderNavigation && m_ctx.navigation == render::NavigationStyle::Blender, "the Preferences change it to Blender's");
            Preferences kept;
            const auto file = std::filesystem::temp_directory_path() / "ayana-navigation-check.cfg";
            expect(m_prefs.save(file) && (kept.load(file), true) && kept.blenderNavigation, "which is kept");
            std::filesystem::remove(file);
            m_prefsUi.open = false;
        });
        middleDrag();
        w.then(3, [expect] { expect(turned(), "and the middle mouse turns the view"); });

        w.then(1, [this] { // two fingers on a trackpad
            look();
            send(EventType::MouseWheel, MouseButton::Left, 30, 10);
            m_debugEvents.back().trackpad = m_debugEvents.back().began = true;
            m_debugEvents.back().wheelY = 1.0f;
        });
        w.then(3, [this, expect] { expect(turned() && !m_ctx.flying, "and so do two fingers on a trackpad"); });
#if defined(__APPLE__)
        static bool heard; // the system's own event, and what's made of it
        static const auto listen = [this] {
            for (const platform::Event& e : m_events)
                if (e.type == EventType::MouseWheel && e.trackpad && e.began && std::abs(e.dx) > 1.0f) heard = true;
        };
        w.then(1, [this] { heard = false; m_window->postTestScroll(12.0f, 0.0f); });
        for (int i = 0; i < 10; ++i) w.then(1, [] { listen(); });
        w.then(1, [expect] { expect(heard, "macOS says that it was a trackpad"); });
#endif

        click("scene.axis.Z");
        w.then(4, [this, expect] { expect(m_ctx.viewSide == SceneViewSide::Front, "a click on Z looks from the front"); });
        click("scene.axis.Z");
        w.then(4, [this, expect] { expect(m_ctx.viewSide == SceneViewSide::Back, "and again, from the back"); });
        click("scene.axis.-Y");
        w.then(4, [this, expect] { expect(m_ctx.viewSide == SceneViewSide::Bottom, "a click on an empty end looks from the other side"); });
        click("scene.axis.X");
        w.then(4, [this, expect] { expect(m_ctx.viewSide == SceneViewSide::Right && m_ctx.selected == scene::kNoEntity, "and none of them reaches the scene"); });

        // Pressed on an end and dragged: the view turns, and it wasn't a click.
        hover("scene.axis.Y");
        w.then(2, [button] { look(); button(ImGuiMouseButton_Left, true); });
        w.then(2, [] { const ImVec2 p = ImGui::GetIO().MousePos; ImGui::GetIO().AddMousePosEvent(p.x - 8.0f, p.y + 6.0f); });
        w.then(3, [] { send(EventType::MouseMove, MouseButton::Left, 60, 20); });
        w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        w.then(4, [this, expect] { expect(turned() && m_ctx.viewSide == SceneViewSide::Perspective && !m_ctx.flying, "a drag on the ball turns the view, out of a flat one, and ends with the button"); });
        for (const bool zoom : {true, false}) {
            hover(zoom ? "scene.zoom" : "scene.pan");
            w.then(2, [button] { look(); button(ImGuiMouseButton_Left, true); });
            w.then(3, [] { send(EventType::MouseMove, MouseButton::Left, 0, -50); });
            w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
            w.then(4, [this, expect, zoom] {
                const float ahead = math::dot(m_camera.position - eye, m_camera.forward()), up = math::dot(m_camera.position - eye, m_camera.up());
                expect(!turned() && (zoom ? ahead > 0.1f && std::abs(up) < 0.01f : std::abs(ahead) < 0.01f && up < -0.1f), zoom ? "the magnifier comes closer" : "and the hand slides it");
            });
        }
        hover("scene.axis.-X"); // for the screenshot
        w.then(20, [] {});
    }

    if (name == "selection") { // a line around what's selected, and handles only with a tool that has them (D-471)
        static scene::EntityId box, under;
        static math::vec3 was;
        static const auto at = [this](float dx) { // beside the middle of the view, which looks at the box
            ImGui::GetIO().AddMousePosEvent(m_ctx.viewportPos.x + m_ctx.viewportSize.x * 0.5f + dx, m_ctx.viewportPos.y + m_ctx.viewportSize.y * 0.5f);
        };
        const auto dragHandle = [this, button] { // where the Move tool's x handle is
            w.then(3, [this] { was = m_scene.worldMatrix(box).cols[3].xyz(); at(45.0f); });
            w.then(2, [button] { button(ImGuiMouseButton_Left, true); });
            w.then(2, [] { at(65.0f); });
            w.then(2, [] { at(85.0f); });
            w.then(2, [button] { button(ImGuiMouseButton_Left, false); });
        };
        static const auto moved = [this] { return math::length(m_scene.worldMatrix(box).cols[3].xyz() - was) > 0.01f; };
        w.then(1, [this, expect] {
            expect(m_ctx.activeTool == 0, "the Select tool is the one at the start");
            m_ctx.dimension = 0;
            box = m_ctx.commands->create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{0, 50, 0});
            under = m_ctx.commands->create(EditorCommands::Create::Sphere, box, math::vec3{0, 51, 0});
            m_camera.position = {0, 50, 8};
            m_camera.lookAt({0, 50, 0});
            m_ctx.selectOnly(box);
        });
        w.then(4, [this, expect] {
            const std::vector<u64>& lined = m_world.outline.objects;
            expect(m_scene.exists(box) && m_scene.exists(under) && std::ranges::find(lined, box.bits()) != lined.end(), "what's selected has a line around it");
            expect(lined.size() == 2 && m_world.outline.draws.size() == 2, "and so has what's under it");
        });
        dragHandle();
        w.then(3, [expect] { expect(!moved(), "the Select tool has no handles to drag"); });
        w.then(2, [this] { m_ctx.selectOnly(box); m_ctx.activeTool = 1; });
        dragHandle();
        w.then(3, [this, expect] { expect(moved(), "the Move tool has"); m_ctx.activeTool = 0; m_ctx.selectOnly(scene::kNoEntity); });
        w.then(4, [this, expect] { expect(m_world.outline.objects.empty() && m_world.outline.draws.empty(), "without a selection there's no line"); });
        w.then(20, [this] { m_ctx.selectOnly(box); }); // for the screenshot
        w.then(20, [] {});
    }

    if (name == "asset-info") {
        const auto pick = [this](const std::string& path) {
            w.then(1, [this, path] {
                m_ctx.selectedAsset = path;
                showPanel("Inspector");
            });
        };
        const auto shown = [expect](const std::string& rect, const std::string& what) {
            w.then(12, [expect, rect, what] { expect(w.find(rect) != nullptr, what); });
        };
        pick("Scripts/player.lua");
        shown("asset.open", "a script shows in the Inspector");
        pick("Fonts/Inter-Regular.ttf");
        shown("asset.open", "and a font");
        pick("Prefabs/Slime.prefab");
        shown("asset.open", "and a prefab");
        pick("Audio/music.wav");
        shown("asset.wave", "and a sound");
        click("asset.play");
        w.then(3, [this, expect] { expect(m_ctx.previewing == "Audio/music.wav" || !m_audio.initialized(), "Play plays it"); });
        click("asset.play");
        w.then(3, [this, expect] { expect(m_ctx.previewing.empty(), "and Stop stops it"); });
    }

    if (name == "about") {
        w.then(1, [this] { showAbout(); });
        click("about.copy");
        w.then(3, [expect] { expect(std::string_view(ImGui::GetClipboardText()).starts_with("Ayana "), "Copy Details copies the version"); });
        w.then(1, [this, expect] {
            const rhi::DeviceInfo& gpu = m_device->info();
            expect(std::string_view(ImGui::GetClipboardText()).find(std::format("{} on {}", rhi::toString(gpu.backend), gpu.adapterName)) != std::string_view::npos, "and the graphics backend in use");
        });
        click("about.licenses");
        w.then(3, [this, expect] { expect((m_about.text.find("MIT License") != std::string::npos) && (m_about.text.find("SDL3") != std::string::npos), "the licenses are shown"); });
        click("about.licenses");
        click("about.close");
        w.then(3, [this, expect] { expect(!m_about.open, "Close closes it"); });
    }
}

} // namespace ayana::editor
