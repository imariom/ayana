// --debug-layouts (D-153): hiding and showing panel areas, saving and loading a layout, Focus Mode and
// Fullscreen Panel, each giving the layout back.
#include "../TabLayout.h"
#include "../../panels/Panel.h"
#include "../EditorApp.h"
#include "../Widgets.h"

#include <fstream>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>

namespace ayana::editor {

namespace {
ImVec2 windowSize(const char* name) {
    const ImGuiWindow* w = ImGui::FindWindowByName(name);
    return w ? w->Size : ImVec2{0.0f, 0.0f};
}
std::string text(ImVec2 v) { return std::format("{:.0f} x {:.0f}", v.x, v.y); }
// Splitters land on whole pixels, so a layout that comes back can be a few points off.
bool near(ImVec2 a, ImVec2 b) { return std::abs(a.x - b.x) <= 6.0f && std::abs(a.y - b.y) <= 6.0f; }
} // namespace

void EditorApp::debugLayouts(u64 frame) {
    static ImVec2 base, leftShown; // the Default layout's Scene view, and the one saved as "Debug Test"
    const ImVec2 scene = windowSize("###Scene");
    auto isOpen = [this](std::string_view id) {
        for (auto& p : m_panels)
            if (p->id() == id) return p->open;
        return false;
    };
    auto openCount = [this] {
        int n = 0;
        for (auto& p : m_panels) n += p->open ? 1 : 0;
        return n;
    };
    switch (frame) {
    case 10:
        base = scene;
        check(m_currentLayout == "Default", "layouts: starts in the Default layout");
        check(base.x > 200.0f && base.y > 200.0f, "layouts: the Scene view has room (" + text(base) + ")");
        check(panelAreaVisible(0) && panelAreaVisible(1) && panelAreaVisible(2), "layouts: every panel area shows");
        break;
    case 11:
        togglePanelArea(0);
        togglePanelArea(1);
        break;
    case 14:
        check(!panelAreaVisible(0) && !panelAreaVisible(1), "layouts: the left and bottom areas hide");
        check(scene.x > base.x + 100.0f && scene.y > base.y + 50.0f,
              "layouts: the Scene view grows into them (" + text(scene) + ")");
        check(panelAreaVisible(2) && isOpen("Inspector"), "layouts: the right area stays");
        break;
    case 15: togglePanelArea(0); break;
    case 18:
        leftShown = scene;
        check(panelAreaVisible(0) && isOpen("Hierarchy"), "layouts: the left area comes back with the Hierarchy");
        check(!panelAreaVisible(1), "layouts: the bottom area stays hidden");
        check(near({scene.x, 0}, {base.x, 0}) && scene.y > base.y + 50.0f,
              "layouts: the Scene view is as wide as before, still taller (" + text(scene) + ")");
        break;
    case 19: saveCurrentLayoutAs("Debug Test"); break;
    case 20: requestLayout("2D"); break;
    case 24: check(m_currentLayout == "2D", "layouts: the 2D layout loads"); break;
    case 25: requestLayout("Debug Test"); break;
    case 29:
        check(m_currentLayout == "Debug Test", "layouts: the saved layout loads");
        check(near(scene, leftShown), "layouts: with the size it was saved at (" + text(scene) + ")");
        check(panelAreaVisible(0) && !panelAreaVisible(1), "layouts: with the bottom area still hidden");
        togglePanelArea(1);
        break;
    case 31:
        check(panelAreaVisible(1) && isOpen("Console"), "layouts: the bottom area shows again");
        m_layoutStore.remove("Debug Test");
        requestLayout("Default");
        break;
    case 35:
        check(m_currentLayout == "Default" && near(scene, base),
              "layouts: Default gives the first layout back (" + text(scene) + ")");
        break;
    case 36: toggleFocusMode(); break;
    case 39:
        check(m_focusMode && !panelAreaVisible(0) && !panelAreaVisible(1) && !panelAreaVisible(2),
              "layouts: Focus Mode hides every panel area");
        check(scene.x > base.x + 200.0f && scene.y > base.y + 50.0f,
              "layouts: the Scene view fills the window (" + text(scene) + ")");
        break;
    case 40: toggleFocusMode(); break;
    case 43:
        check(!m_focusMode && panelAreaVisible(0) && panelAreaVisible(1) && panelAreaVisible(2),
              "layouts: Focus Mode off brings every area back");
        check(near(scene, base), "layouts: at their sizes (" + text(scene) + ")");
        // Fullscreen Panel takes the panel under the mouse first: put the mouse there too, so the real
        // pointer's position doesn't matter.
        ImGui::SetWindowFocus("###Console");
        if (const ImGuiWindow* w = ImGui::FindWindowByName("###Console"))
            ImGui::GetIO().AddMousePosEvent(w->Pos.x + w->Size.x * 0.5f, w->Pos.y + w->Size.y * 0.5f);
        break;
    case 44: toggleFullscreenPanel(); break;
    case 48: {
        const ImVec2 console = windowSize("###Console");
        check(m_fullscreenPanel == "Console" && openCount() == 1 && isOpen("Console"),
              "layouts: Fullscreen Panel leaves only the focused Console");
        check(console.x > base.x + 200.0f && console.y > base.y + 50.0f,
              "layouts: the Console fills the window (" + text(console) + ")");
        toggleFullscreenPanel();
        break;
    }
    case 52:
        check(m_fullscreenPanel.empty() && m_currentLayout == "Default" && near(scene, base),
              "layouts: Fullscreen Panel off gives the layout back (" + text(scene) + ")");
        check(isOpen("Hierarchy") && isOpen("Inspector") && isOpen("Console"), "layouts: with every panel");
        break;
    case 53: endCheck(); break;
    default: break;
    }
}

// --debug-quit-layout fullscreen|focus|check (D-156, polish 6.4; with --settings-dir, so the run saves its settings
// there; tests/editor/test_quit_layout.py runs the stages). fullscreen / focus: the mode is turned on, then the editor
// quits as File > Quit does. check: the next start has the whole layout back, not the mode's.
// designer (D-389): the side panels keep their width between the Scene view and the UI Designer, and the editor quits
// with the UI Designer showing. hub-check (with --hub): what "check" does, for a project opened from the Hub.
void EditorApp::debugQuitLayout(u64 frame) {
    const std::string& stage = m_options.debugQuitLayout;
    const auto isOpen = [this](std::string_view id) {
        for (auto& p : m_panels)
            if (p->id() == id) return p->open;
        return false;
    };
    const auto openPanels = [this] {
        std::string out;
        for (auto& p : m_panels)
            if (p->open) out += (out.empty() ? "" : " ") + std::string(p->id());
        return out;
    };
    if (frame == 10) check(!m_options.settingsDir.empty(), "quit-layout: runs with a settings folder of its own");
    // A panel in a window of its own comes back as one, where it was (D-241). Its place is kept in a file beside the
    // settings for the next stage.
    if (stage == "window" || stage == "window-check") {
        const std::string note = m_options.settingsDir + "/window-place.txt";
        const ImGuiWindow* w = ImGui::FindWindowByName("###Inspector");
        if (!w || !m_ctx.panelWindows) {
            if (frame == 20) endCheck();
            return;
        }
        if (stage == "window" && frame == 20) undockPanel("Inspector");
        if (frame != 32) return;
        const bool own = w->ViewportOwned && w->Viewport->PlatformWindowCreated;
        if (stage == "window") {
            check(own, "quit-layout: the Inspector is in a window of its own");
            std::ofstream(note) << w->Pos.x << ' ' << w->Pos.y << ' ' << w->Size.x << ' ' << w->Size.y;
            requestQuit();
            return;
        }
        ImVec2 pos, size;
        std::ifstream(note) >> pos.x >> pos.y >> size.x >> size.y;
        check(own && std::abs(w->Pos.x - pos.x) < 2.0f && std::abs(w->Pos.y - pos.y) < 2.0f && std::abs(w->Size.x - size.x) < 2.0f && std::abs(w->Size.y - size.y) < 2.0f,
              std::format("quit-layout: the next start has the Inspector's window where it was ({:.0f}, {:.0f}, {:.0f} x {:.0f} / {:.0f}, {:.0f}, {:.0f} x {:.0f})",
                          w->Pos.x, w->Pos.y, w->Size.x, w->Size.y, pos.x, pos.y, size.x, size.y));
        endCheck();
        return;
    }
    if (stage == "designer") {
        static float left = 0.0f, right = 0.0f;
        const auto same = [&](const char* leftPanel, const char* when) {
            const float l = windowSize(leftPanel).x, r = windowSize("###Inspector").x;
            check(l == left && r == right, std::format("quit-layout: the side panels are as wide {} ({:.1f} and {:.1f}; before {:.1f} and {:.1f})", when, l, r, left, right));
        };
        if (frame == 20) { // as if the splitter had been dragged
            for (ImGuiDockNode* n = ImGui::FindWindowByName("###Hierarchy")->DockNode; n; n = n->ParentNode)
                if (n->ParentNode && n->ParentNode->SplitAxis == ImGuiAxis_X) {
                    n->Size.x = n->SizeRef.x = 283.0f;
                    n->WantLockSizeOnce = true;
                    break;
                }
        }
        if (frame == 24) {
            left = windowSize("###Hierarchy").x;
            right = windowSize("###Inspector").x;
            check(left > 270.0f, std::format("quit-layout: the Hierarchy was made wider ({:.1f})", left));
            showPanel("UiDesigner");
        }
        if (frame == 34) {
            check(m_uiWorkspace && isOpen("UiElements"), "quit-layout: the UI Designer brings UI Elements");
            same("###UiElements", "with the UI Designer");
            showPanel("Scene");
        }
        if (frame == 44) {
            check(!m_uiWorkspace && !isOpen("UiElements"), "quit-layout: the Scene view puts UI Elements away");
            same("###Hierarchy", "back in the Scene view");
            showPanel("UiDesigner");
        }
        if (frame == 54) {
            same("###UiElements", "with the UI Designer again");
            requestQuit();
        }
        return;
    }
    const bool fromHub = stage == "hub-check";
    if (fromHub && frame == 20) {
        check(m_showHub, "quit-layout: starts in the Project Hub");
        openProjectFromHub(m_options.projectPath);
    }
    if (stage == "check" || fromHub) {
        if (frame != (fromHub ? 40u : 20u)) return;
        const std::optional<Layout> layout = m_layoutStore.load(m_currentLayout);
        std::string expected;
        if (layout)
            for (auto& p : m_panels)
                if (std::find(layout->closed.begin(), layout->closed.end(), p->id()) == layout->closed.end())
                    expected += (expected.empty() ? "" : " ") + std::string(p->id());
        check(layout && openPanels() == expected,
              "quit-layout: the next start has every panel of the '" + m_currentLayout + "' layout (" + openPanels() +
                  "; expected " + expected + ")");
        const auto joined = [](std::vector<std::string> ids) {
            std::ranges::sort(ids);
            std::string out;
            for (const std::string& id : ids) out += (out.empty() ? "" : " ") + id;
            return out;
        };
        const std::string selected = joined(selectedTabs());
        const std::string expectedSelected = layout ? joined(selectedPanels(*layout)) : std::string();
        check(selected == expectedSelected,
              "quit-layout: with the layout's tabs selected (" + selected + "; expected " + expectedSelected + ")");
        const ImVec2 scene = windowSize("###Scene");
        const ImVec2 view = ImGui::GetMainViewport()->Size;
        check(scene.x > 0.0f && scene.x < view.x * 0.8f,
              "quit-layout: the Scene view shares the window again (" + text(scene) + " of " + text(view) + ")");
        endCheck();
        return;
    }
    if (frame == 20) {
        if (stage == "fullscreen") {
            ImGui::SetWindowFocus("###Scene");
            ImGui::GetIO().AddMousePosEvent(-1.0f, -1.0f); // not over a panel: the focused one goes fullscreen
        }
    }
    if (frame == 22) {
        if (stage == "fullscreen") toggleFullscreenPanel();
        else if (stage == "focus") toggleFocusMode();
        else check(false, "quit-layout: the stage is fullscreen, focus or check ('" + stage + "')");
    }
    if (frame == 30) {
        const std::string open = openPanels();
        check(stage == "fullscreen" ? open == "Scene" : !isOpen("Hierarchy") && !isOpen("Inspector"),
              "quit-layout: " + stage + " is on (" + open + ")");
        requestQuit(); // File > Quit
    }
}

// --debug-resize (polish 6.6, D-158): the window from below its minimum size up to 3840 x 2160 points (4K pixels at
// 2x, and more). At each size: the window is never below its minimum, it got the size asked unless the screen holds
// it smaller, and every open panel lies inside it. Run it again with --pref ui_scale=2 for the larger UI.
// --debug-resize-shots DIR saves a picture of each size.
void EditorApp::debugResize(u64 frame) {
    static constexpr std::array<std::array<i32, 2>, 7> kSizes{{
        {600, 400}, {960, 640}, {1280, 800}, {1440, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}}};
    constexpr u64 kStart = 20, kEach = 16;
    if (frame < kStart) return;
    const u64 i = (frame - kStart) / kEach;
    const u64 step = (frame - kStart) % kEach;
    if (i >= kSizes.size()) {
        endCheck();
        return;
    }
    const auto [askW, askH] = kSizes[i];
    if (step == 0) m_window->setSize(askW, askH);
    if (step != kEach - 2) return;
    i32 w = 0, h = 0;
    m_window->sizeInPoints(w, h);
    const ImVec2 view = ImGui::GetMainViewport()->Size;
    // Each side: the size asked, raised to the minimum; or held smaller by the screen, which can only be as small as
    // at the last, smaller size (the sizes only grow).
    static i32 lastW = 0, lastH = 0;
    bool held = false;
    const auto side = [&](i32 got, i32 ask, i32 minimum, i32 last) {
        const i32 wanted = std::max(ask, minimum);
        if (std::abs(got - wanted) <= 1) return true;
        held = true;
        return got < wanted && got >= last - 1;
    };
    const bool ok = side(w, askW, m_minWindowW, lastW) && side(h, askH, m_minWindowH, lastH);
    lastW = w;
    lastH = h;
    check(ok, std::format("resize: asked {} x {}, got {} x {} (minimum {} x {}{})", askW, askH, w, h, m_minWindowW,
                          m_minWindowH, held ? ", held by the screen" : ""));
    std::string outside;
    for (auto& p : m_panels) {
        if (!p->open) continue;
        const ImGuiWindow* win = ImGui::FindWindowByName(p->windowId().c_str());
        if (!win || win->Hidden) continue;
        const ImVec2 a = win->Pos, b{win->Pos.x + win->Size.x, win->Pos.y + win->Size.y};
        if (a.x < -1.0f || a.y < -1.0f || b.x > view.x + 1.0f || b.y > view.y + 1.0f || win->Size.x < 1.0f || win->Size.y < 1.0f)
            outside += std::format(" {} ({:.0f},{:.0f})-({:.0f},{:.0f})", p->id(), a.x, a.y, b.x, b.y);
    }
    check(outside.empty(), std::format("resize: at {} x {} every panel is inside the window{}", w, h,
                                       outside.empty() ? "" : ":" + outside));
    if (!m_options.debugResizeShots.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(m_options.debugResizeShots, ec);
        m_shotNow = (std::filesystem::path(m_options.debugResizeShots) /
                     std::format("resize-{}x{}-ui{:.0f}.png", w, h, m_prefs.uiScale * 100.0f)).string();
    }
}

// --debug-windows (D-241; a Sandbox copy; with --screenshot, the panel's window goes to <it>.window.png): the Inspector leaves the
// editor's window by its tab's menu, is used there, and comes back by being dragged and by the menu.
void EditorApp::debugWindows(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static ImVec2 from, to, place;
    ImGuiIO& io = ImGui::GetIO();
    if (frame == 4 && !m_ctx.panelWindows) {
        log::info("check skipped: windows: this system can't place windows");
        endCheck();
        return;
    }
    const auto rect = [&](const char* name) -> const ui::DebugRect* {
        const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
        if (!check(r != rects.end(), std::format("windows: {} is there", name))) return nullptr;
        return &*r;
    };
    const auto point = [&](const char* name) {
        if (const ui::DebugRect* r = rect(name)) io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
    };
    const auto button = [&](int b, bool down) { io.AddMouseButtonEvent(b, down); };
    const auto windowOf = [](const char* id) { return ImGui::FindWindowByName((std::string("###") + id).c_str()); };
    const auto outside = [&](const char* id) { // in a window of the system's that's not the main one, and that can be drawn into
        const ImGuiWindow* w = windowOf(id);
        return w && w->Viewport && w->Viewport != ImGui::GetMainViewport() && w->Viewport->PlatformWindowCreated && w->Viewport->RendererUserData;
    };
    const auto docked = [&](const char* id) {
        const ImGuiWindow* w = windowOf(id);
        return w && w->DockNode && ImGui::DockNodeGetRootNode(w->DockNode)->ID == m_dockspace;
    };
    if ((frame > 103 && frame <= 115) || (frame > 127 && frame <= 139)) { // the drags
        const float k = static_cast<float>(frame <= 115 ? frame - 103 : frame - 127) / 12.0f;
        io.AddMousePosEvent(from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k);
    }
    switch (frame) {
    case 8: ui::collectDebugRects(&rects); break;
    case 12: check(docked("Inspector"), "windows: the Inspector starts docked"); point("tab.Inspector"); break;
    case 13: button(1, true); break;
    case 14: button(1, false); break;
    case 18: point("tab-menu.dock"); break;
    case 19: button(0, true); break;
    case 20: button(0, false); break;
    case 28: {
        check(outside("Inspector") && !docked("Inspector"), "windows: Open in Its Own Window gives it one");
        const ImGuiWindow* w = windowOf("Inspector");
        check(w->Size.x >= 310.0f && w->Size.y >= 200.0f, std::format("windows: of a useful size ({:.0f} x {:.0f})", w->Size.x, w->Size.y));
        check(!docked("Inspector") && docked("History"), "windows: the panels it was with stay");
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") m_ctx.selectOnly(e);
        break;
    }
    case 32: if (!m_options.screenshotPath.empty()) m_windowShot = m_options.screenshotPath + ".window.png"; break;
    case 36: { // moved by its title, clear of the main window
        const ui::DebugRect* r = rect("title.Inspector");
        if (!r) return endCheck();
        from = {r->min.x + 100.0f, (r->min.y + r->max.y) * 0.5f};
        to = {from.x - 60.0f, from.y + 50.0f};
        io.AddMousePosEvent(from.x, from.y);
        break;
    }
    case 37: button(0, true); break;
    case 39: case 40: case 41: case 42: {
        const float k = static_cast<float>(frame - 38) / 4.0f;
        io.AddMousePosEvent(from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k);
        break;
    }
    case 45: button(0, false); break;
    case 48: {
        const ui::DebugRect* r = rect("title.Inspector");
        if (!r) return endCheck();
        check(std::abs(r->min.x + 100.0f - to.x) < 2.0f && outside("Inspector"), std::format("windows: dragging its title moves the window ({:.0f}, wanted {:.0f})", r->min.x + 100.0f, to.x));
        const ImGuiViewport* v = windowOf("Inspector")->Viewport;
        const ImVec2 real = ImGui::GetPlatformIO().Platform_GetWindowPos(const_cast<ImGuiViewport*>(v));
        check(std::abs(real.x - v->Pos.x) <= 1.5f && std::abs(real.y - v->Pos.y) <= 1.5f,
              std::format("windows: and the system's window is where it's drawn ({:.0f}, {:.0f} / {:.0f}, {:.0f})", real.x, real.y, v->Pos.x, v->Pos.y));
        point("title.Inspector"); // its menu, to put it back
        break;
    }
    case 49: button(1, true); break;
    case 50: button(1, false); break;
    case 54: point("tab-menu.dock"); break;
    case 55: button(0, true); break;
    case 56: button(0, false); break;
    case 64: {
        check(docked("Inspector"), "windows: Dock puts it back");
        const ImGuiWindow *a = windowOf("Inspector"), *b = windowOf("History");
        check(a->DockNode && a->DockNode == b->DockNode, "windows: beside the panels it was with");
        check(ImGui::GetPlatformIO().Viewports.Size == 1, std::format("windows: and its window is closed ({} left)", ImGui::GetPlatformIO().Viewports.Size));
        place = windowOf("Hierarchy")->Size;
        undockPanel("Hierarchy"); // alone in its place, which goes with it
        break;
    }
    case 72: {
        check(outside("Hierarchy"), "windows: a panel that was alone can leave too");
        m_prefs.uiScale = 1.25f;
        applyPreferences();
        break;
    }
    case 78: {
        const ImGuiViewport* v = windowOf("Hierarchy")->Viewport;
        const ImVec2 size = ImGui::GetPlatformIO().Platform_GetWindowSize(const_cast<ImGuiViewport*>(v));
        check(outside("Hierarchy") && std::abs(size.x - v->Size.x) <= 1.5f, std::format("windows: the interface scale fits its window ({:.0f} / {:.0f})", size.x, v->Size.x));
        m_prefs.uiScale = 1.0f;
        m_options.panelWindows = false; // as the switch in Preferences does
        applyPreferences();
        break;
    }
    case 86:
        check(!outside("Hierarchy") && !docked("Hierarchy") && ImGui::GetPlatformIO().Viewports.Size == 1,
              std::format("windows: switched off, it floats inside the editor ({} windows)", ImGui::GetPlatformIO().Viewports.Size));
        dockPanel("Hierarchy");
        break;
    case 92:
        check(docked("Hierarchy"), "windows: and can still be docked");
        check(panelArea(*std::ranges::find(m_panels, std::string_view("Hierarchy"), [](const auto& p) { return std::string_view(p->id()); })->get()) == 0 &&
                  std::abs(windowOf("Hierarchy")->Size.x - place.x) < 12.0f,
              std::format("windows: on the side it was on, as wide ({:.0f} / {:.0f})", windowOf("Hierarchy")->Size.x, place.x));
        m_options.panelWindows = true;
        applyPreferences();
        break;
    // By the mouse alone: a tab torn off, and dropped in the middle of a panel.
    case 100: {
        const ui::DebugRect* r = rect("tab.Inspector");
        if (!r) return endCheck();
        from = {(r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f};
        to = {from.x - 220.0f, from.y + 260.0f};
        io.AddMousePosEvent(from.x, from.y);
        break;
    }
    case 101: button(0, true); break;
    case 120: button(0, false); break;
    case 124: {
        check(outside("Inspector"), "windows: a tab dragged off its group is a window");
        const ui::DebugRect* r = rect("title.Inspector");
        const ImGuiWindow* console = windowOf("Console");
        if (!r || !console) return endCheck();
        from = {r->min.x + 100.0f, (r->min.y + r->max.y) * 0.5f};
        to = {console->Pos.x + console->Size.x * 0.5f, console->Pos.y + console->Size.y * 0.5f};
        if (console->DockNode) to = {console->DockNode->Pos.x + console->DockNode->Size.x * 0.5f, console->DockNode->Pos.y + console->DockNode->Size.y * 0.5f};
        io.AddMousePosEvent(from.x, from.y);
        break;
    }
    case 125: button(0, true); break;
    case 144: button(0, false); break;
    case 150: {
        const ImGuiWindow *a = windowOf("Inspector"), *b = windowOf("Console");
        check(docked("Inspector") && a->DockNode == b->DockNode, "windows: dropped on a panel, it joins that one's group");
        undockPanel("Inspector");
        break;
    }
    // Layouts keep it, and a dialog is above it.
    case 156: {
        const ImGuiWindow* w = windowOf("Inspector");
        from = w->Pos;
        check(outside("Inspector"), "windows: out again");
        toggleFullscreenPanel();
        break;
    }
    case 164: toggleFullscreenPanel(); break;
    case 174: {
        const ImGuiWindow* w = windowOf("Inspector");
        check(outside("Inspector") && std::abs(w->Pos.x - from.x) < 2.0f && std::abs(w->Pos.y - from.y) < 2.0f,
              std::format("windows: after Fullscreen Panel it's a window again, where it was ({:.0f}, {:.0f} / {:.0f}, {:.0f})", w->Pos.x, w->Pos.y, from.x, from.y));
        m_openSaveLayout = true;
        break;
    }
    case 180: {
        const ImGuiWindow* w = ImGui::FindWindowByName("Save Layout");
        check(w && w->Active && w->ViewportOwned && w->Viewport->PlatformWindowCreated, "windows: a dialog has one too, so that it isn't behind");
        io.AddKeyEvent(ImGuiKey_Escape, true);
        break;
    }
    case 181: io.AddKeyEvent(ImGuiKey_Escape, false); break;
    case 188: requestLayout("Default"); break;
    case 198:
        check(docked("Inspector") && ImGui::GetPlatformIO().Viewports.Size == 1, std::format("windows: the Default layout docks everything ({} left)", ImGui::GetPlatformIO().Viewports.Size));
        place = windowOf("Inspector")->Size;
        for (const char* id : {"Inspector", "History", "Assist"}) undockPanel(id); // the whole right side
        break;
    case 206: dockPanel("Inspector"); break;
    case 214: {
        const ImGuiWindow *w = windowOf("Inspector"), *scene = windowOf("Scene");
        check(docked("Inspector") && w->Pos.x > scene->Pos.x && std::abs(w->Size.x - place.x) < 12.0f,
              std::format("windows: and one from the right goes back there, as wide ({:.0f} / {:.0f})", w->Size.x, place.x));
        dockPanel("History");
        break;
    }
    case 222:
        check(windowOf("History")->DockNode == windowOf("Inspector")->DockNode, "windows: with the others after it");
        // Its close button, a margin in from the right edge, takes the click where it's drawn.
        if (const ui::DebugRect* r = rect("title.Assist")) {
            from = {r->max.x - tabs::kLeftPad - tabs::closeSize() * 0.5f, (r->min.y + r->max.y) * 0.5f};
            check(r->max.x - from.x >= tabs::kLeftPad + 4.0f, "windows: the close button keeps a margin from the right edge");
            io.AddMousePosEvent(from.x, from.y);
        }
        break;
    case 224: button(0, true); break;
    case 225: button(0, false); break;
    case 232: {
        const auto assist = std::ranges::find(m_panels, std::string_view("Assist"), [](const auto& p) { return std::string_view(p->id()); });
        check(assist != m_panels.end() && !(*assist)->open, "windows: a click on the close button closes the panel");
        ui::collectDebugRects(nullptr);
        endCheck();
        break;
    }
    default: break;
    }
    rects.clear(); // only this frame's
}

} // namespace ayana::editor
