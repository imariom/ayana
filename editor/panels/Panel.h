#pragma once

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

    // Window name passed to ImGui::Begin: padding spaces sized for the custom
    // tab content, then "###id" so the ID stays stable.
    const std::string& windowName();

    // Begin/End wrap ImGui::Begin with the panel's padding and flags.
    bool begin();
    void end();
    virtual void draw(EditorContext& ctx) = 0;

    virtual std::vector<HeaderAction> headerActions() const { return {}; }
    virtual void onHeaderAction(EditorContext&, int) {}

protected:
    virtual ImGuiWindowFlags windowFlags() const { return ImGuiWindowFlags_NoCollapse; }
    virtual ImVec2 windowPadding() const;

private:
    const char* m_id;
    const char* m_title;
    const char* m_icon;
    std::string m_windowName;
};

// Placeholder for panels that arrive in later milestones (Game, Animation, Profiler).
class PlaceholderPanel final : public Panel {
public:
    PlaceholderPanel(const char* id, const char* title, const char* icon, const char* milestone)
        : Panel(id, title, icon), m_milestone(milestone) {}
    void draw(EditorContext& ctx) override;

private:
    const char* m_milestone;
};

} // namespace ayana::editor
