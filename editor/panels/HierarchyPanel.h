#pragma once

#include "Panel.h"

#include <imgui_internal.h>

#include <ayana/scene/Scene.h>

#include <functional>
#include <unordered_set>

namespace ayana::editor {

// Parts of the menus for the selected objects, shared by the Hierarchy and the Scene view (D-315). `later` runs what
// changes the scene once it's safe to.
void editItems(EditorContext& ctx, const std::function<void(std::function<void()>)>& later); // Cut, Copy, Paste
void placeItems(EditorContext& ctx);                                                         // Frame, Move to View, Align with View
// Selects the objects that use `what`, or says in the Console that none does.
void selectReferences(EditorContext& ctx, std::vector<scene::EntityId> found, const std::string& what);

class HierarchyPanel final : public Panel {
public:
    // `uiElements`: the UI Elements panel (polish 3.13): the scene's UI canvases and their elements only, with
    // type labels, adding from the Add Element panel.
    explicit HierarchyPanel(bool uiElements = false);
    SizeLimits sizeLimits() const override { return {{200.0f, 140.0f}, {520.0f, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    const char* headerBadge(const EditorContext& ctx) const override { return ctx.playing ? "LIVE" : nullptr; }
    void onHeaderAction(EditorContext& ctx, int index) override;
    bool uiElements() const { return m_ui; }
    // More > Collapse All.
    void collapseAll(const scene::Scene& s) {
        for (const scene::EntityId e : s.all()) m_collapsed.insert(e);
    }

private:
    void drawEntity(EditorContext& ctx, scene::EntityId id, int depth);
    bool row(EditorContext& ctx, const char* id, int depth, const char* icon, ImU32 iconColor, const char* label,
             bool selected, bool hasChildren, bool& expanded, bool bold = false, const char* trailing = nullptr,
             float trailingInset = 0.0f, bool faint = false, bool prefab = false);
    // UI Elements: the row's lock and eye (D-128). True when the click was on one of them.
    bool rowToggles(EditorContext& ctx, scene::EntityId id, ImRect rect, bool clicked);
    bool matchesFilter(const scene::Scene& s, scene::EntityId id) const;
    void rowInteractions(EditorContext& ctx, scene::EntityId id, int depth, ImRect rect);
    void contextMenu(EditorContext& ctx, scene::EntityId id);

    // Scene changes requested while drawing the tree run after it (the tree
    // holds entity pointers while it is drawn).
    std::function<void()> m_pending;
    scene::EntityId m_renaming = scene::kNoEntity;
    char m_renameBuf[128] = {};
    bool m_renameFocus = false;
    bool m_focusFilter = false;
    bool m_showMoreMenu = false;
    bool m_showCreateMenu = false;

    void uiCreateItems(EditorContext& ctx, scene::EntityId parent);
    bool m_ui = false;
    char m_filter[128] = {};
    bool m_rootExpanded = true;
    std::unordered_set<scene::EntityId> m_collapsed;
    // Rows in the order they were drawn (last frame), for Shift-click ranges.
    std::vector<scene::EntityId> m_rowOrder, m_rowOrderNext;
    void clickRow(EditorContext& ctx, scene::EntityId id);
    // Selected elsewhere (the canvas, the Scene view): its parents expand and its row scrolls into view.
    scene::EntityId m_revealed = scene::kNoEntity, m_scrollTo = scene::kNoEntity;
};

// Icon and color for an entity, shared with other panels (STYLE.md: same
// icon and color for an object type everywhere).
const char* entityIcon(const scene::Scene& s, scene::EntityId id);
ImU32 entityIconColor(const scene::Scene& s, scene::EntityId id);

} // namespace ayana::editor
