#include "ConsolePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <format>
#include <string>

namespace ayana::editor {

namespace {

ImU32 levelColor(LogLevel l) {
    const ThemeColors& c = colors();
    switch (l) {
    case LogLevel::Error: return c.statusError.u32();
    case LogLevel::Warn: return c.statusWarning.u32();
    case LogLevel::Info: return c.statusInfoText.u32();
    case LogLevel::Debug: return c.textFaint.u32();
    }
    return c.textPrimary.u32();
}

const char* levelIcon(LogLevel l) {
    switch (l) {
    case LogLevel::Error: return icons::kCircleAlert;
    case LogLevel::Warn: return icons::kTriangleAlert;
    default: return icons::kInfo;
    }
}

// "player.lua:12" / "PlayerController.cs:14:9": the file name and location a diagnostic row links to.
std::string locationLabel(const Diagnostic& d) {
    std::string_view file = d.file;
    if (const usize slash = file.find_last_of("/\\"); slash != std::string_view::npos) file.remove_prefix(slash + 1);
    std::string out(file);
    if (d.line) out += std::format(":{}", d.line);
    if (d.line && d.column) out += std::format(":{}", d.column);
    return out;
}

std::string timeOfDay(std::chrono::system_clock::time_point tp) {
    const std::time_t t = std::chrono::system_clock::to_time_t(tp);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return std::format("{:02}:{:02}:{:02}", tm.tm_hour, tm.tm_min, tm.tm_sec);
}

// Filter chip: colored icon + "N label"; toggles `on`.
void filterChip(const char* id, const char* glyph, ImU32 iconCol, const std::string& label, bool& on) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float h = m.fieldHeight;
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, label);
    const float w = ts.x + m.iconSize + 28.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton(id, {w, h})) on = !on;
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, {p.x + w, p.y + h}, hovered ? c.bgHover.u32() : (on ? c.bgTabActive.u32() : c.bgPanel.u32()),
                      m.radiusInput + 1.0f);
    dl->AddRect(p, {p.x + w, p.y + h}, c.borderControl.u32(), m.radiusInput + 1.0f);
    const float alpha = on ? 1.0f : 0.45f;
    ImVec4 ic = ImGui::ColorConvertU32ToFloat4(iconCol);
    ic.w *= alpha;
    ui::drawIcon(dl, glyph, {p.x + 10.0f + m.iconSize * 0.5f, p.y + h * 0.5f}, m.iconSize, ImGui::ColorConvertFloat4ToU32(ic));
    ImVec4 tc = c.textPrimary.vec4();
    tc.w *= alpha;
    ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {p.x + m.iconSize + 18.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                 ImGui::ColorConvertFloat4ToU32(tc), label);
}

} // namespace

ConsolePanel::ConsolePanel() : Panel("Console", "Console", icons::kTerminal) {}

std::vector<HeaderAction> ConsolePanel::headerActions() const { return {{icons::kX, "Close panel"}}; }

void ConsolePanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) open = false;
}

void ConsolePanel::pullNewEntries() {
    const usize before = m_entries.size();
    m_lastSequence = Logger::get().ring().copySince(m_lastSequence, m_entries);
    constexpr usize kMax = 4096;
    if (m_entries.size() > kMax) m_entries.erase(m_entries.begin(), m_entries.begin() + static_cast<long>(m_entries.size() - kMax));
    if (m_entries.size() != before) m_scrollToBottom = true;
}

void ConsolePanel::clear() { m_entries.clear(); }

void ConsolePanel::execute(EditorContext& ctx, const std::string& cmd) {
    log::info("> {}", cmd);
    if (cmd == "help") {
        log::info("Commands: help, clear, theme dark|gray|light, grid on|off, select <name>, quit");
        log::info("Anything else runs as Lua (Play mode: the running game), e.g. scene.find('Cube').position");
    } else if (cmd == "clear") {
        clear();
    } else if (cmd == "theme dark" || cmd == "theme gray" || cmd == "theme light") {
        if (ctx.setTheme)
            ctx.setTheme(cmd == "theme light" ? ThemeMode::Light : cmd == "theme gray" ? ThemeMode::DarkGray : ThemeMode::Dark);
    } else if (cmd == "grid on" || cmd == "grid off") {
        ctx.showGrid = cmd == "grid on";
    } else if (cmd.rfind("select ", 0) == 0) {
        const std::string name = cmd.substr(7);
        ctx.selected = scene::kNoEntity;
        for (const scene::EntityId e : ctx.scene->all())
            if (ctx.scene->name(e) == name) ctx.selected = e;
        if (ctx.selected == scene::kNoEntity) log::warn("No object named '{}'", name);
    } else if (cmd == "quit") {
        if (ctx.requestQuit) ctx.requestQuit();
    } else if (ctx.runLua) {
        std::string out;
        if (!ctx.runLua(cmd, out)) log::scriptError(out);
        else if (!out.empty()) log::info("{}", out);
    } else {
        log::warn("Unknown command '{}'. Type 'help'.", cmd);
    }
}

void ConsolePanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    pullNewEntries();

    int errors = 0, warnings = 0, infos = 0;
    for (const LogEntry& e : m_entries) {
        if (e.level == LogLevel::Error) ++errors;
        else if (e.level == LogLevel::Warn) ++warnings;
        else ++infos;
    }

    // --- Filter chips + Clear ---
    filterChip("##err", icons::kCircleAlert, c.statusError.u32(), std::format("{} errors", errors), m_showErrors);
    ImGui::SameLine(0.0f, 8.0f);
    filterChip("##warn", icons::kTriangleAlert, c.statusWarning.u32(), std::format("{} warnings", warnings), m_showWarnings);
    ImGui::SameLine(0.0f, 8.0f);
    filterChip("##info", icons::kInfo, c.statusInfo.u32(), std::format("{} info", infos), m_showInfo);
    ImGui::SameLine(0.0f, 8.0f);
    if (ImGui::GetContentRegionAvail().x < 70.0f) ImGui::NewLine();
    if (ui::secondaryButton("##clear", nullptr, "Clear", {0.0f, m.fieldHeight})) clear();
    ImGui::Dummy({0, 2.0f});

    // --- Log rows ---
    const float inputH = m.fieldHeight + 2.0f;
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        ImGui::GetWindowDrawList()->AddLine({w->Pos.x, p.y}, {w->Pos.x + w->Size.x, p.y}, c.borderPanel.u32());
        ImGui::Dummy({0, 4.0f});
    }
    ImGui::BeginChild("##log", {0, -(inputH + 10.0f)}, ImGuiChildFlags_None);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* mono = fonts().mono;
    const float fs = m.fontMono + 0.5f;
    const float rowH = std::max(m.rowHeight - 1.0f, std::round(fs + 10.0f)); // taller for a large code font
    m_linkRows.clear();
    for (const LogEntry& e : m_entries) {
        if (e.level == LogLevel::Error && !m_showErrors) continue;
        if (e.level == LogLevel::Warn && !m_showWarnings) continue;
        if (e.level <= LogLevel::Info && !m_showInfo) continue;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        // Rows with a diagnostic open its file at the line (M3-B readiness item e).
        const bool link = e.diagnostic.has_value() && !e.diagnostic->file.empty();
        bool hovered = false;
        if (link) {
            ImGui::PushID(static_cast<int>(e.sequence));
            if (ImGui::InvisibleButton("##row", {w, rowH}) && ctx.openDiagnostic) ctx.openDiagnostic(*e.diagnostic);
            hovered = ImGui::IsItemHovered();
            ImGui::PopID();
        } else {
            ImGui::Dummy({w, rowH});
        }
        if (!ImGui::IsItemVisible()) continue;
        if (link) m_linkRows.push_back({e.sequence, e.diagnostic->file, p, {p.x + w, p.y + rowH}});
        if (e.level == LogLevel::Warn) dl->AddRectFilled(p, {p.x + w, p.y + rowH}, c.statusWarningRowBg.u32(), m.radiusSmall);
        if (hovered) {
            dl->AddRectFilled(p, {p.x + w, p.y + rowH}, c.bgHover.u32(), m.radiusSmall);
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const Diagnostic& d = *e.diagnostic;
            if (ImGui::BeginTooltip()) {
                // Tooltips size to their content, so wrapping needs an explicit width.
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::clamp(w * 0.8f, 320.0f, 560.0f));
                ImGui::TextUnformatted(e.message.c_str());
                ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
                const std::string hint = d.line ? std::format("Click to open {} at line {}", d.file, d.line)
                                                : std::format("Click to open {}", d.file);
                ImGui::TextUnformatted(hint.c_str());
                ImGui::PopStyleColor();
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        const float cy = p.y + rowH * 0.5f;
        ImU32 iconCol = e.level == LogLevel::Error ? c.statusError.u32()
                        : e.level == LogLevel::Warn ? c.statusWarning.u32()
                                                    : c.statusInfo.u32();
        ui::drawIcon(dl, levelIcon(e.level), {p.x + 12.0f, cy}, m.iconSize, iconCol);
        const char* lvl = toString(e.level);
        const ImVec2 ls = ui::textSize(mono, fs, lvl);
        ui::drawText(dl, mono, fs, {p.x + 28.0f, IM_ROUND(cy - ls.y * 0.5f)}, levelColor(e.level), lvl);
        const std::string ts = timeOfDay(e.time);
        const ImVec2 tss = ui::textSize(mono, fs, ts);
        const float msgX = p.x + 28.0f + ui::textSize(mono, fs, "ERROR").x + 10.0f;
        float msgMax = p.x + w - tss.x - 16.0f;
        if (link) {
            // The location, right-aligned before the time: muted, accent and underlined on hover.
            const std::string loc = locationLabel(*e.diagnostic);
            const ImVec2 lsz = ui::textSize(mono, fs, loc);
            const float lx = std::max(msgX + 40.0f, msgMax - lsz.x);
            const ImU32 lc = hovered ? c.accentText.u32() : c.textMuted.u32();
            const float ly = IM_ROUND(cy - lsz.y * 0.5f);
            dl->PushClipRect({lx, p.y}, {msgMax, p.y + rowH}, true);
            ui::drawText(dl, mono, fs, {lx, ly}, lc, loc);
            if (hovered) dl->AddLine({lx, ly + lsz.y}, {std::min(lx + lsz.x, msgMax), ly + lsz.y}, lc);
            dl->PopClipRect();
            msgMax = lx - 12.0f;
        }
        const ImU32 msgCol = e.level == LogLevel::Warn ? c.statusWarning.u32()
                             : e.level == LogLevel::Error ? c.statusError.u32()
                                                          : c.textPrimary.u32();
        // A located row shows "CODE: message"; its file and line are the link on the right, and the
        // tooltip has the original text.
        std::string compact;
        if (link && !e.diagnostic->message.empty())
            compact = e.diagnostic->code.empty() ? e.diagnostic->message
                                                 : std::format("{}: {}", e.diagnostic->code, e.diagnostic->message);
        const std::string& shown = compact.empty() ? e.message : compact;
        dl->PushClipRect({msgX, p.y}, {msgMax, p.y + rowH}, true);
        ui::drawText(dl, mono, fs, {msgX, IM_ROUND(cy - ls.y * 0.5f)}, msgCol, shown);
        dl->PopClipRect();
        // Fade long messages into an ellipsis-like gradient edge.
        const float msgW = ui::textSize(mono, fs, shown).x;
        if (msgX + msgW > msgMax)
            ui::drawText(dl, mono, fs, {msgMax - ui::textSize(mono, fs, "…").x, IM_ROUND(cy - ls.y * 0.5f)}, msgCol, "…");
        ui::drawText(dl, mono, fs, {p.x + w - tss.x - 4.0f, IM_ROUND(cy - tss.y * 0.5f)}, c.textFaint.u32(), ts);
    }
    if (m_scrollToBottom) {
        ImGui::SetScrollHereY(1.0f);
        m_scrollToBottom = false;
    }
    ImGui::EndChild();

    // --- Command input ---
    {
        ImGui::Dummy({0, 2.0f});
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImDrawList* wdl = ImGui::GetWindowDrawList();
        wdl->AddRectFilled(p, {p.x + w, p.y + inputH}, c.bgInput.u32(), m.radiusButton);
        wdl->AddRect(p, {p.x + w, p.y + inputH}, c.borderControl.u32(), m.radiusButton);
        ui::drawIcon(wdl, icons::kChevronRight, {p.x + 16.0f, p.y + inputH * 0.5f}, m.iconSize - 1.0f, c.textMuted.u32());
        ImGui::SetCursorScreenPos({p.x + 32.0f, p.y + 1.0f});
        ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
        ImGui::PushStyleColor(ImGuiCol_Border, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, (inputH - 2.0f - m.fontUi) * 0.5f});
        ImGui::SetNextItemWidth(w - 42.0f);
        if (ImGui::InputTextWithHint("##cmd", "Run Lua or a console command…", m_command, sizeof(m_command),
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            std::string cmd = m_command;
            m_command[0] = 0;
            if (!cmd.empty()) execute(ctx, cmd);
            ImGui::SetKeyboardFocusHere(-1);
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
}

} // namespace ayana::editor
