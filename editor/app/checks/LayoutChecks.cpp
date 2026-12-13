// --debug-layouts (D-153): hiding and showing panel areas, saving and loading a layout, Focus Mode and
// Fullscreen Panel, each giving the layout back.
#include "../../panels/Panel.h"
#include "../EditorApp.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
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
    if (stage == "check") {
        if (frame != 20) return;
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

} // namespace ayana::editor
