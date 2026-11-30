#pragma once

#include "Panel.h"

#include <imgui_internal.h>

#include <ayana/scene/Scene.h>

#include <functional>
#include <unordered_set>

namespace ayana::editor {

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

private:
    void drawEntity(EditorContext& ctx, scene::EntityId id, int depth);
    bool row(EditorContext& ctx, const char* id, int depth, const char* icon, ImU32 iconColor, const char* label,
             bool selected, bool hasChildren, bool& expanded, bool bold = false, const char* trailing = nullptr);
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
};

// Icon and color for an entity, shared with other panels (STYLE.md: same
// icon and color for an object type everywhere).
const char* entityIcon(const scene::Scene& s, scene::EntityId id);
ImU32 entityIconColor(const scene::Scene& s, scene::EntityId id);

} // namespace ayana::editor
