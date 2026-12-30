// The Code panel's map: the whole file, small, beside the text (TODO 8.9, D-422). And the size of the letters.

#include "CodePanel.h"

#include "../app/EditorContext.h"
#include "../app/Fonts.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace ayana::editor {

namespace {

usize at(int i) { return static_cast<usize>(i); }

constexpr float kRow = 4.0f, kLetters = 3.4f; // a line of the map, and its letters

} // namespace

float CodePanel::mapWidth(const EditorContext& ctx, float room) const { // none in a narrow panel: the text needs the room
    const auto wide = static_cast<float>(ctx.codeLook.mapWidth);
    return ctx.codeLook.map && room > wide * 2.0f + 160.0f ? wide : 0.0f;
}

void CodePanel::setTextSize(EditorContext& ctx, float size) {
    size = std::clamp(std::round(size), CodeLook::kSmallest, CodeLook::kLargest);
    m_helpNote = size == ctx.codeLook.size ? std::format("Text size {:g}: the {}", size, size == CodeLook::kSmallest ? "smallest" : size == CodeLook::kLargest ? "largest" : "normal one") : std::format("Text size {:g}", size);
    m_helpNoteUntil = ImGui::GetTime() + 2.0;
    ctx.codeLook.size = size;
    closeHelp();
}

void CodePanel::drawMap(EditorContext& ctx, File& f, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    CodeLook& look = ctx.codeLook;
    CodeBuffer& t = f.text;
    const float wide = max.x - min.x, high = max.y - min.y;
    const int rows = static_cast<int>(f.rows.empty() ? t.lines().size() : f.rows.size());
    const auto lineAt = [&](int r) { return f.rows.empty() ? r : f.rows[at(r)]; };
    const auto rowOf = [&](int line) { return f.rows.empty() ? line : static_cast<int>(std::ranges::upper_bound(f.rows, line) - f.rows.begin()) - 1; };

    // The part in view goes from the top to the bottom as the text does; a file longer than the map moves under it.
    const float part = std::min(high / std::max(f.row, 1.0f) * kRow, high);
    const float all = static_cast<float>(rows) * kRow + part * 0.5f, travel = std::max(0.0f, std::min(high, all) - part);
    const float along = f.scrollMost > 0.0f ? std::clamp(f.scroll.y / f.scrollMost, 0.0f, 1.0f) : 0.0f;
    const float viewY = min.y + along * travel, from = viewY - f.scroll.y / std::max(f.row, 1.0f) * kRow; // of the first line

    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("##map", {wide, high});
    const bool over = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ui::debugRect("code.map");
    const float mouse = ImGui::GetIO().MousePos.y;
    const auto scrollTo = [&](float y) {
        f.scroll.y = std::clamp(y, 0.0f, f.scrollMost);
        f.scrollBack = true;
        f.reveal = f.center = false;
    };
    if (ImGui::IsItemActivated()) {
        if (mouse < viewY || mouse > viewY + part) scrollTo((mouse - from) / kRow * f.row - high * 0.5f); // there, in the middle
        m_mapHeldAt = mouse;
        m_mapHeldFrom = f.scroll.y;
        m_focusText = true;
    } else if (held && travel > 0.0f && mouse != m_mapHeldAt) {
        scrollTo(m_mapHeldFrom + (mouse - m_mapHeldAt) / travel * f.scrollMost);
    }
    if (over && ImGui::GetIO().MouseWheel != 0.0f && !ImGui::GetIO().KeyCtrl) scrollTo(f.scroll.y - ImGui::GetIO().MouseWheel * f.row * 5.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(min, max, c.bgInput.u32(), m.radiusInput);
    dl->PushClipRect(min, max, true);
    const float x0 = min.x + 6.0f, letter = fonts().mono->CalcTextSizeA(kLetters, FLT_MAX, 0.0f, "0").x;
    const int columns = static_cast<int>((wide - 8.0f) / letter), tab = t.tabWidth();
    const int first = std::clamp(static_cast<int>((min.y - from) / kRow), 0, std::max(rows - 1, 0)), last = std::min(rows - 1, first + static_cast<int>(high / kRow) + 1);
    const auto y = [&](int r) { return std::round(from + static_cast<float>(r) * kRow); };
    const auto mark = [&](int line, ImU32 color) { // a whole line of the map
        const int r = rowOf(line);
        if (r >= first && r <= last) dl->AddRectFilled({min.x, y(r)}, {max.x, y(r) + kRow}, color);
    };
    if (m_finding && m_foundOf == &f)
        for (const CodeRange& r : m_found) mark(r.from.line, c.codeFound.u32());
    for (const CodeCursor& k : t.cursors())
        if (k.selects())
            for (int i = std::max(k.range().from.line, lineAt(first)); i <= std::min(k.range().to.line, lineAt(last)); ++i) mark(i, c.codeSelection.u32());
    for (int r = first; r <= last; ++r) {
        const int i = lineAt(r);
        const std::string& line = t.lines()[at(i)];
        const std::vector<CodeSpan>& spans = f.colors.of(t.lines(), i);
        usize s = 0;
        int place = 0;
        // Words, each in its color: no spaces are drawn, and nothing past the map's edge.
        for (int k = 0; at(k) < line.size() && place < columns;) {
            if (line[at(k)] == ' ' || line[at(k)] == '\t') {
                place += line[at(k++)] == '\t' ? tab - place % tab : 1;
                continue;
            }
            while (s < spans.size() && spans[s].to <= k) ++s;
            const bool in = s < spans.size() && spans[s].from <= k;
            const int until = in ? spans[s].to : s < spans.size() ? spans[s].from : static_cast<int>(line.size());
            const int start = k, was = place;
            while (k < until && line[at(k)] != ' ' && line[at(k)] != '\t' && place < columns)
                do ++k, place += (static_cast<unsigned char>(line[at(k - 1)]) & 0xC0) != 0x80;
                while (at(k) < line.size() && (static_cast<unsigned char>(line[at(k)]) & 0xC0) == 0x80);
            const Color color = tokenColor(in ? spans[s].token : CodeToken::Plain);
            const float x = x0 + static_cast<float>(was) * letter;
            if (look.mapBlocks) dl->AddRectFilled({x, y(r) + 1.0f}, {x + static_cast<float>(place - was) * letter, y(r) + kRow - 1.0f}, color.withAlpha(0.5f).u32());
            else dl->AddText(fonts().mono, kLetters, {x, y(r)}, color.withAlpha(0.85f).u32(), line.data() + start, line.data() + k);
        }
    }
    // What's wrong, once for each line: a strip at the edge, and the line behind it a little.
    std::map<int, bool> wrong;
    for (const CodeProblem& p : f.problems) wrong[rowOf(p.range.from.line)] |= p.error;
    for (const auto& [r, error] : wrong) {
        if (r < first || r > last) continue;
        const Color color = error ? c.statusError : c.statusWarning;
        dl->AddRectFilled({min.x, y(r)}, {max.x, y(r) + kRow}, color.withAlpha(0.18f).u32());
        dl->AddRectFilled({max.x - 5.0f, y(r)}, {max.x, y(r) + kRow}, color.u32());
    }
    if (look.mapViewAlways || over || held) dl->AddRectFilled({min.x, viewY}, {max.x, viewY + part}, c.textMuted.withAlpha(held ? 0.32f : over ? 0.25f : 0.16f).u32());
    if (rowOf(t.main().head.line) >= first) {
        const float cy = y(rowOf(t.main().head.line));
        dl->AddRectFilled({min.x, cy}, {min.x + 2.0f, cy + kRow}, c.textPrimary.u32());
    }
    dl->PopClipRect();

    if (ui::beginPopupContextItem("##mapMenu")) {
        if (ui::menuItem("Show the Map", nullptr, true)) {
            look.map = false;
            m_helpNote = "The map is in Preferences > Code when you want it back";
            m_helpNoteUntil = ImGui::GetTime() + 8.0;
        }
        ui::debugRect("code.map.show");
        ui::menuSeparator();
        if (ui::menuItem("At the Right", nullptr, !look.mapLeft)) look.mapLeft = false;
        if (ui::menuItem("At the Left", nullptr, look.mapLeft)) look.mapLeft = true;
        ui::debugRect("code.map.left");
        ui::menuSeparator();
        for (const auto& [name, w] : {std::pair{"Narrow", CodeLook::kNarrow}, std::pair{"Medium", CodeLook::kMedium}, std::pair{"Wide", CodeLook::kWide}})
            if (ui::menuItem(name, nullptr, look.mapWidth == w)) look.mapWidth = w;
        ui::debugRect("code.map.wide");
        ui::menuSeparator();
        if (ui::menuItem("Letters", nullptr, !look.mapBlocks)) look.mapBlocks = false;
        if (ui::menuItem("Blocks", nullptr, look.mapBlocks)) look.mapBlocks = true;
        ui::debugRect("code.map.blocks");
        ui::menuSeparator();
        if (ui::menuItem("Always Mark the Part in View", nullptr, look.mapViewAlways)) look.mapViewAlways = !look.mapViewAlways;
        ui::debugRect("code.map.always");
        ui::endPopup();
    }
}

} // namespace ayana::editor
