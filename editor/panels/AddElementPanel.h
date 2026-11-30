#pragma once

// The Add Element panel (polish 3.13, mockup 09): the game UI's twelve element kinds as tiles. Click one to add it
// under the selected element (or the canvas), or drag it onto the UI Designer's canvas or the UI Elements tree.

#include "Panel.h"

namespace ayana::editor {

class AddElementPanel final : public Panel {
public:
    AddElementPanel();
    SizeLimits sizeLimits() const override { return {{200.0f, 120.0f}, {520.0f, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
};

} // namespace ayana::editor
