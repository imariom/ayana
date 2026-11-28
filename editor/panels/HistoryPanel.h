#pragma once

#include "Panel.h"

namespace ayana::editor {

// The undo history (D-036): every step since the scene was opened, newest at
// the bottom; undone steps are dimmed. Click a step to go back (or forward) to it.
class HistoryPanel final : public Panel {
public:
    HistoryPanel();
    SizeLimits sizeLimits() const override { return {{220.0f, 120.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

private:
    usize m_lastCount = 0; // scroll to the newest step when one is added
};

} // namespace ayana::editor
