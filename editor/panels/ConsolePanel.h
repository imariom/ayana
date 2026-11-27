#pragma once

#include "Panel.h"

#include <ayana/core/Log.h>

#include <vector>

namespace ayana::editor {

// Shows the engine log (Logger ring buffer) with level filters, and runs
// console commands typed into the bottom field.
class ConsolePanel final : public Panel {
public:
    ConsolePanel();
    SizeLimits sizeLimits() const override { return {{300.0f, 150.0f}, {FLT_MAX, 640.0f}}; }
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;

private:
    void pullNewEntries();
    void execute(EditorContext& ctx, const std::string& command);
    void clear();

    std::vector<LogEntry> m_entries;
    u64 m_lastSequence = 0;
    bool m_showErrors = true, m_showWarnings = true, m_showInfo = true;
    bool m_scrollToBottom = true;
    char m_command[256] = {};
};

} // namespace ayana::editor
