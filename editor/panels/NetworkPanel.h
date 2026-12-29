#pragma once

#include "Panel.h"

namespace ayana::editor {

// Multiplayer in Play (D-402): with how many players, on how bad a connection; and while playing, who's there and what goes over it.
class NetworkPanel final : public Panel {
public:
    NetworkPanel();
    SizeLimits sizeLimits() const override { return {{260.0f, 140.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

private:
    void drawSettings(EditorContext& ctx);
    void drawGame(EditorContext& ctx);

    double m_since = 0.0; // when the rates were last worked out
    u64 m_in = 0, m_out = 0;
    float m_inRate = 0.0f, m_outRate = 0.0f; // bytes a second
};

} // namespace ayana::editor
