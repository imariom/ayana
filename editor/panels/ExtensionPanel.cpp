#include "ExtensionPanel.h"

#include "../app/Extensions.h"

namespace ayana::editor {

void ExtensionPanel::draw(EditorContext&) { m_extensions.drawPanel(idText); }

} // namespace ayana::editor
