#pragma once

#include "../app/DockConstraints.h"
#include "../app/EditorContext.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace ayana::editor {

// An action button drawn at the right of a panel header (STYLE.md section 6:
// view toggles -> more -> maximize -> close).
struct HeaderAction {
    const char* icon;
    const char* tooltip;
    bool active = false;
    bool disabled = false; // drawn faint; tooltip explains when it arrives
};

// Base class for dockable panels. Each panel is a Dear ImGui window whose
// tab and card chrome are drawn by DockChrome from the metadata here.
class Panel {
public:
    Panel(const char* id, const char* title, const char* icon) : m_id(id), m_title(title), m_icon(icon) {}
    virtual ~Panel() = default;

    const char* id() const { return m_id; }
    const char* title() const { return m_title; }
    const char* icon() const { return m_icon; }
    virtual ImU32 iconColor() const;

    bool open = true;

    // Window name passed to ImGui::Begin: blank padding sized for the custom
    // tab content (which depends on whether the tab is selected), then "###id"
    // so the window ID stays stable while the label changes.
    const std::string& windowName();
    // "###id": stable name for DockBuilder / focus calls.
    std::string windowId() const { return std::string("###") + m_id; }

    // Set by DockChrome each frame; drives the tab width for the next frame.
    void setTabSelected(bool selected) { m_tabSelected = selected; }
    bool tabSelected() const { return m_tabSelected; }
    // Panels that show a "+" (add tab) button after their node's tabs.
    virtual bool showsAddTabButton() const { return false; }

    // Begin/End wrap ImGui::Begin with the panel's padding and flags.
    bool begin();
    void end();
    virtual void draw(EditorContext& ctx) = 0;

    // Minimum and maximum size in points, docked or floating (DockConstraints).
    virtual SizeLimits sizeLimits() const { return {{240.0f, 140.0f}, {FLT_MAX, FLT_MAX}}; }

    // The panel's own actions (view toggles, refresh, create, lock...). Panels draw them on their first line, next
    // to their search box or field, with drawActions (D-080, Unreal-like); the tab strip only holds the tabs.
    virtual std::vector<HeaderAction> headerActions() const { return {}; }
    float actionsWidth() const;              // the width drawActions takes (0 without actions)
    void drawActions(EditorContext& ctx);    // at the cursor, on one line, fieldHeight tall
    // Short status label drawn in the header before the actions (e.g. "LIVE" in Play mode).
    virtual const char* headerBadge(const EditorContext&) const { return nullptr; }
    virtual void onHeaderAction(EditorContext&, int) {}

protected:
    virtual ImGuiWindowFlags windowFlags() const { return ImGuiWindowFlags_NoCollapse; }
    virtual ImVec2 windowPadding() const;

private:
    const char* m_id;
    const char* m_title;
    const char* m_icon;
    std::string m_windowName;
    bool m_tabSelected = true;
    bool m_nameSelected = false;
};

// Style pushed while ImGui updates dock tab bars / title bars (DockSpace()
// and Panel::begin()): header-height frames, invisible ImGui tab visuals.
void pushDockChromeStyle();
void popDockChromeStyle();

// Placeholder for panels that arrive in later milestones (Game, Animation, Profiler).
class PlaceholderPanel final : public Panel {
public:
    PlaceholderPanel(const char* id, const char* title, const char* icon, const char* milestone, SizeLimits limits)
        : Panel(id, title, icon), m_milestone(milestone), m_limits(limits) {}
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return m_limits; }

private:
    const char* m_milestone;
    SizeLimits m_limits;
};

} // namespace ayana::editor
