#pragma once

#include "Panel.h"

namespace ayana::editor {

class InspectorPanel final : public Panel {
public:
    InspectorPanel();
    SizeLimits sizeLimits() const override { return {{310.0f, 200.0f}, {600.0f, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    const char* headerBadge(const EditorContext& ctx) const override { return ctx.playing ? "LIVE VALUES" : nullptr; }
    void onHeaderAction(EditorContext& ctx, int index) override;

private:
    bool m_locked = false;
    audio::Voice m_preview; // Audio Source preview
    bool m_modelPicked = false;
    scene::EntityId m_lastEntity = scene::kNoEntity;
    scene::EntityId m_lockedEntity = scene::kNoEntity;
};

} // namespace ayana::editor
