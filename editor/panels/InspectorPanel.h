#pragma once

#include "Panel.h"

namespace ayana::editor {

class InspectorPanel final : public Panel {
public:
    InspectorPanel();
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;

private:
    bool m_locked = false;
    scene::EntityId m_lockedEntity = scene::kNoEntity;
};

} // namespace ayana::editor
