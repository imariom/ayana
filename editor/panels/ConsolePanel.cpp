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

constexpr float kInputHeight = 24.0f;      // the command line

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

// A small filter pill (D-075): the level's icon and its count; toggles `on`. The full label is the tooltip.
void filterChip(const char* id, const char* glyph, Color iconCol, int count, const char* what, bool& on) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float h = m.fieldHeight; // the panels' first line
    ImFont* font = fonts().medium;
    const float fs = m.fontCaption;
    const std::string label = std::to_string(count);
    const ImVec2 ts = ui::textSize(font, fs, label);
    const float icon = 12.0f;
    const float w = 7.0f + icon + 5.0f + ts.x + 8.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton(id, {w, h})) on = !on;
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered || on)
        dl->AddRectFilled(p, {p.x + w, p.y + h}, hovered ? c.bgHover.u32() : c.bgTabActive.u32(), m.radiusChip);
    const float alpha = on ? 1.0f : 0.4f;
    ui::drawIcon(dl, glyph, {p.x + 7.0f + icon * 0.5f, p.y + h * 0.5f}, icon, iconCol.withAlpha(alpha).u32());
    ui::drawText(dl, font, fs, {p.x + 7.0f + icon + 5.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                 c.textSecondary.withAlpha(alpha).u32(), label);
    if (hovered && !ui::anyPopupOpen())
        ImGui::SetTooltip("%d %s (%s)", count, what, on ? "shown; click to hide" : "hidden; click to show");
}

// A small text pill (Clear).
bool textChip(const char* id, const char* label, const char* tip) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float h = m.fieldHeight; // the panels' first line
    const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, label);
    const float w = ts.x + 16.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {w, h});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) dl->AddRectFilled(p, {p.x + w, p.y + h}, c.bgHover.u32(), m.radiusChip);
    ui::drawText(dl, fonts().medium, m.fontCaption, {p.x + 8.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                 hovered ? c.textPrimary.u32() : c.textMuted.u32(), label);
    if (hovered && tip && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", tip);
    return pressed;
}

// Whether `text` has `part` in it, however they're written: capitals or not.
bool containsText(std::string_view text, std::string_view part) {
    const auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + 32) : ch; };
    return !std::ranges::search(text, part, {}, lower, lower).empty();
}

} // namespace

ConsolePanel::ConsolePanel() : Panel("Console", "Console", icons::kTerminal) {}


void ConsolePanel::pullNewEntries() {
    std::vector<LogEntry> fresh;
    m_lastSequence = Logger::get().ring().copySince(m_lastSequence, fresh);
    if (fresh.empty()) return;
    for (LogEntry& e : fresh) {
        // A repeat counted on a row that is here already: it replaces that row.
        if (!m_entries.empty() && m_entries.back().first == e.first) m_entries.back() = std::move(e);
        else m_entries.push_back(std::move(e));
    }
    constexpr usize kMax = 4096;
    if (m_entries.size() > kMax) m_entries.erase(m_entries.begin(), m_entries.begin() + static_cast<long>(m_entries.size() - kMax));
    m_scrollToBottom = true;
}

void ConsolePanel::clear() {
    m_entries.clear();
    Logger::get().ring().endRepeats(); // a message that goes on repeating starts a new row, counted from here
}

void ConsolePanel::execute(EditorContext& ctx, const std::string& cmd) {
    log::info("> {}", cmd);
    if (cmd == "help") {
        log::info("Commands: help, clear, theme dark-gray|light-gray, grid on|off, select <name>, quit");
        log::info("Anything else runs as Lua (Play mode: the running game), e.g. scene.find('Cube').position");
    } else if (cmd == "clear") {
        clear();
    } else if (cmd == "theme dark-gray" || cmd == "theme light-gray" || cmd == "theme dark" || cmd == "theme gray" ||
               cmd == "theme light") {
        if (ctx.setTheme) ctx.setTheme(themeModeFromString(cmd.substr(6)));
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

    int errors = 0, warnings = 0, infos = 0, debugs = 0;
    for (const LogEntry& e : m_entries) {
        int& count = e.level == LogLevel::Error ? errors : e.level == LogLevel::Warn ? warnings : e.level == LogLevel::Info ? infos : debugs;
        count += static_cast<int>(std::min<u32>(e.repeats, 1000000));
    }

    // --- Filter pills + Clear: one compact row (D-075) ---
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.0f, 0.0f});
    filterChip("##err", icons::kCircleAlert, c.statusError, errors, "errors", m_showErrors);
    ImGui::SameLine();
    filterChip("##warn", icons::kTriangleAlert, c.statusWarning, warnings, "warnings", m_showWarnings);
    ImGui::SameLine();
    filterChip("##info", icons::kInfo, c.statusInfo, infos, "info messages", m_showInfo);
    if (debugs > 0) { // the engine's notes to itself, hidden until asked for (D-394)
        ImGui::SameLine();
        filterChip("##debug", icons::kTerminal, c.textMuted, debugs, "debug messages", m_showDebug);
        ui::debugRect("console.debug");
    }
    ImGui::SameLine(0.0f, 8.0f);
    if (textChip("##clear", "Clear", "Clear the Console")) clear();
    { // on the right: only the messages with this text in them (D-335)
        const float left = ImGui::GetItemRectMax().x + 12.0f, right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        const float width = std::min(right - left, 240.0f), height = ImGui::GetItemRectSize().y;
        if (width >= 80.0f) {
            ImGui::SetCursorScreenPos({right - width, ImGui::GetItemRectMin().y});
            if (ui::searchField("##search", m_search, sizeof(m_search), "Search", width, height)) m_scrollToBottom = true;
            ui::debugRect("console.search");
        } else {
            m_search[0] = 0; // nothing hides behind a search that isn't there
        }
    }
    ImGui::PopStyleVar();

    // --- Log rows ---
    const float inputH = kInputHeight;
    {
        ImGui::Dummy({0, 2.0f});
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        ImGui::GetWindowDrawList()->AddLine({w->Pos.x, p.y}, {w->Pos.x + w->Size.x, p.y}, c.borderPanel.u32());
        ImGui::Dummy({0, 2.0f});
    }
    ImGui::BeginChild("##log", {0, -(inputH + 4.0f)}, ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f}); // rows touch (D-075)
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* mono = fonts().mono;
    const float fs = m.fontMono;
    const float rowH = std::round(fs + 5.0f); // ~17px: a compact log, like VS Code's output
    m_linkRows.clear();
    int rows = 0;
    for (const LogEntry& e : m_entries) {
        if (e.level == LogLevel::Error && !m_showErrors) continue;
        if (e.level == LogLevel::Warn && !m_showWarnings) continue;
        if (e.level == LogLevel::Info && !m_showInfo) continue;
        if (e.level == LogLevel::Debug && !m_showDebug) continue;
        if (m_search[0] && !containsText(e.message, m_search) && !(e.diagnostic && containsText(locationLabel(*e.diagnostic), m_search))) continue;
        ++rows;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        // Rows with a diagnostic open its file at the line (M3-B readiness item e).
        const bool link = e.diagnostic.has_value() && !e.diagnostic->file.empty();
        bool hovered = false;
        if (link) {
            ImGui::PushID(static_cast<int>(e.first)); // stays while the row counts repeats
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
        ui::drawIcon(dl, levelIcon(e.level), {p.x + 9.0f, cy}, 12.0f, iconCol);
        const char* lvl = toString(e.level);
        const ImVec2 ls = ui::textSize(mono, fs, lvl);
        ui::drawText(dl, mono, fs, {p.x + 22.0f, IM_ROUND(cy - ls.y * 0.5f)}, levelColor(e.level), lvl);
        const std::string ts = timeOfDay(e.time);
        const ImVec2 tss = ui::textSize(mono, fs, ts);
        const float msgX = p.x + 22.0f + ui::textSize(mono, fs, "ERROR").x + 10.0f;
        float msgMax = p.x + w - tss.x - 16.0f;
        if (e.repeats > 1) { // a pill with the count, before the time
            const std::string count = std::to_string(e.repeats);
            const ImVec2 cs = ui::textSize(mono, fs, count);
            const float pillW = std::max(cs.x + 10.0f, rowH);
            const ImVec2 at{msgMax + 8.0f - pillW, p.y + 1.0f};
            dl->AddRectFilled(at, {at.x + pillW, p.y + rowH - 1.0f}, c.bgBadge.u32(), metrics().radiusChip);
            ui::drawText(dl, mono, fs, {IM_ROUND(at.x + (pillW - cs.x) * 0.5f), IM_ROUND(cy - cs.y * 0.5f)},
                         c.textSecondary.u32(), count);
            msgMax = at.x - 10.0f;
        }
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
        const float msgW = ui::textSize(mono, fs, shown).x, dots = ui::textSize(mono, fs, "…").x;
        const bool cut = msgX + msgW > msgMax;
        dl->PushClipRect({msgX, p.y}, {cut ? msgMax - dots : msgMax, p.y + rowH}, true);
        ui::drawText(dl, mono, fs, {msgX, IM_ROUND(cy - ls.y * 0.5f)}, msgCol, shown);
        dl->PopClipRect();
        if (cut)
            ui::drawText(dl, mono, fs, {msgMax - dots, IM_ROUND(cy - ls.y * 0.5f)}, msgCol, "…");
        ui::drawText(dl, mono, fs, {p.x + w - tss.x - 4.0f, IM_ROUND(cy - tss.y * 0.5f)}, c.textFaint.u32(), ts);
    }
    if (!rows && m_search[0]) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 4.0f, p.y + 4.0f}, c.textMuted.u32(), std::format("No message has \"{}\".", m_search));
    }
    ui::debugRect(std::format("console.shown.{}", rows), ImGui::GetWindowPos(), {ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y + ImGui::GetWindowHeight()});
    if (m_scrollToBottom) {
        ImGui::SetScrollHereY(1.0f);
        m_scrollToBottom = false;
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();

    // --- Command input ---
    {
        // VS Code-like: on the panel's own background, a hairline above it and a chevron (D-075).
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImDrawList* wdl = ImGui::GetWindowDrawList();
        ImGuiWindow* win = ImGui::GetCurrentWindow();
        wdl->AddLine({win->Pos.x, p.y + 0.5f}, {win->Pos.x + win->Size.x, p.y + 0.5f}, c.borderPanel.u32());
        ui::drawIcon(wdl, icons::kChevronRight, {p.x + 7.0f, p.y + inputH * 0.5f + 1.0f}, 12.0f, c.textMuted.u32());
        ImGui::SetCursorScreenPos({p.x + 18.0f, p.y + 1.0f});
        ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
        ImGui::PushStyleColor(ImGuiCol_Border, 0);
        ImGui::PushFont(fonts().mono, m.fontMono);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, (inputH - 1.0f - m.fontMono) * 0.5f});
        ImGui::SetNextItemWidth(w - 22.0f);
        if (ImGui::InputTextWithHint("##cmd", "Run Lua or a console command…", m_command, sizeof(m_command),
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            std::string cmd = m_command;
            m_command[0] = 0;
            if (!cmd.empty()) execute(ctx, cmd);
            ImGui::SetKeyboardFocusHere(-1);
        }
        ImGui::PopStyleVar();
        ImGui::PopFont();
        ImGui::PopStyleColor(2);
    }
}

} // namespace ayana::editor
