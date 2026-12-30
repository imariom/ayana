#pragma once

#include "Panel.h"

#include <string>
#include <utility>

namespace ayana::editor {

class Extensions;

struct ExtensionPanelNames { // before Panel, which keeps pointers to them
    std::string idText, titleText;
};

// A panel that a package or the project adds, drawn by its Lua (D-407).
class ExtensionPanel final : ExtensionPanelNames, public Panel {
public:
    ExtensionPanel(Extensions& extensions, std::string id, std::string title, const char* icon)
        : ExtensionPanelNames{std::move(id), std::move(title)}, Panel(idText.c_str(), titleText.c_str(), icon), m_extensions(extensions) {}
    SizeLimits sizeLimits() const override { return {{220.0f, 140.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

private:
    Extensions& m_extensions;
};

} // namespace ayana::editor
