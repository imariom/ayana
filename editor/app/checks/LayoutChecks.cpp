// --debug-layouts (D-153): hiding and showing panel areas, saving and loading a layout, Focus Mode and
// Fullscreen Panel, each giving the layout back.
#include "../../panels/Panel.h"
#include "../EditorApp.h"

#include <imgui_internal.h>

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

} // namespace ayana::editor
