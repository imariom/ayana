#pragma once

#include "Panel.h"

#include <ayana/scene/Scene.h>

#include <unordered_set>

namespace ayana::editor {

class HierarchyPanel final : public Panel {
public:
    HierarchyPanel();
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

    char m_filter[128] = {};
    bool m_rootExpanded = true;
    std::unordered_set<scene::EntityId> m_collapsed;
};

// Icon and color for an entity, shared with other panels (STYLE.md: same
// icon and color for an object type everywhere).
const char* entityIcon(const scene::Entity& e);
ImU32 entityIconColor(const scene::Entity& e);

} // namespace ayana::editor
