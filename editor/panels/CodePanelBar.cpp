// The Code panel's foot, the box its buttons open at the top of the text, and finding (TODO 8.9, D-421).

#include "CodePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <format>

namespace ayana::editor {

namespace {

usize at(int i) { return static_cast<usize>(i); }

constexpr float kPickWide = 480.0f;
constexpr int kPickRows = 12;

bool pressed(ImGuiKeyChord chord) { return ImGui::IsKeyChordPressed(chord, ImGuiInputFlags_Repeat); }

int letterOf(const std::string& line, int column) { // how many letters are before it
    int n = 0;
    for (int i = 0; i < column && at(i) < line.size(); ++i) n += (static_cast<unsigned char>(line[at(i)]) & 0xC0) != 0x80;
    return n;
}

bool contains(std::string_view text, std::string_view part) { // whatever its capitals
    const auto low = [](char c) { return std::tolower(static_cast<unsigned char>(c)); };
    return !std::ranges::search(text, part, [&](char a, char b) { return low(a) == low(b); }).empty() || part.empty();
}

std::string counted(usize n, const char* one) { return std::format("{} {}{}", n, one, n == 1 ? "" : "s"); }

} // namespace

bool CodePanel::codeInput(const char* id, std::string& value, const char* hint, float wide, ImFont* font) {
    const ThemeMetrics& m = metrics();
    char buffer[512];
    const usize n = std::min(value.size(), sizeof buffer - 1);
    std::copy_n(value.begin(), n, buffer);
    buffer[n] = '\0';
    ImGui::PushFont(font, m.fontMono);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - ImGui::GetFontSize()) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, colors().bgInput.vec4());
    ImGui::SetNextItemWidth(wide);
    const bool edited = ImGui::InputTextWithHint(id, hint, buffer, sizeof buffer);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    if (edited) value = buffer;
    return edited;
}

// --- The foot ---

void CodePanel::drawFoot(File& f) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const CodeBuffer& t = f.text;
    ImFont* font = fonts().regular;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x, high = m.fontCaption + 8.0f, y = from.y + 3.0f;
    const auto button = [&](const char* id, float x, float w, const char* about) {
        ImGui::SetCursorScreenPos({x, y});
        const bool click = ImGui::InvisibleButton(id, {w, high});
        const bool over = ImGui::IsItemHovered();
        if (over) dl->AddRectFilled({x, y}, {x + w, y + high}, c.bgHover.u32(), m.radiusSmall);
        if (over && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", about);
        ui::debugRect(std::string("code.foot.") + (id + 2));
        return std::pair{click, over};
    };

    // At the left: how many mistakes there are. Each number has room for three digits, so nothing moves as they come and go.
    const auto errors = static_cast<usize>(std::ranges::count_if(f.problems, [](const CodeProblem& p) { return p.error; }));
    const float icon = m.fontCaption + 1.0f, digits = std::ceil(ui::textSize(font, m.fontCaption, "000").x);
    constexpr float kEdge = 6.0f, kGap = 5.0f;
    const float room = std::round(kEdge * 2.0f + (icon + digits) * 2.0f + kGap * 3.0f);
    const auto [toProblems, overProblems] = button("##problems", from.x, room, "Errors and warnings in this file");
    if (toProblems) openPick(f, Pick::Problems);
    const float cy = y + high * 0.5f;
    const float ty = textTop(font, m.fontCaption, cy);
    float x = from.x + kEdge;
    const auto count = [&](const char* id, const char* glyph, usize n, const Color& color) {
        ui::drawIcon(dl, glyph, {x + icon * 0.5f, cy}, icon, (n ? color : c.textMuted).u32());
        ui::drawText(dl, font, m.fontCaption, {x + icon + kGap, ty}, (n || overProblems ? c.textPrimary : c.textMuted).u32(), n < 1000 ? std::to_string(n) : "1k+");
        ui::debugRect(id, {x, y}, {x + icon + kGap + digits, y + high});
        x += icon + kGap + digits + kGap;
    };
    count("code.foot.errors", icons::kCircleX, errors, c.statusError);
    count("code.foot.warnings", icons::kTriangleAlert, f.problems.size() - errors, c.statusWarning);

    // At the right: where the cursor is, and how the file is written. When it's narrow, the first ones go.
    const CodePos p = t.main().head;
    std::string place = std::format("Ln {}, Col {}", p.line + 1, letterOf(t.lines()[at(p.line)], p.column) + 1);
    if (t.cursors().size() > 1) place += std::format(" ({} cursors)", t.cursors().size());
    else if (t.main().selects()) place += std::format(" ({} selected)", letterOf(t.text(t.main().range()), INT32_MAX));
    struct Part {
        const char* id;
        std::string text;
        const char* about;
        Pick pick;
    };
    const Part parts[] = {{"##language", codeLanguageName(t.language()), "The file's language", Pick::Language},
                          {"##ends", t.crlf() ? "CRLF" : "LF", "How lines end", Pick::Ends},
                          {"##indent", std::format("{}: {}", t.tabs() ? "Tab Size" : "Spaces", t.tabWidth()), "What a line further in begins with", Pick::Indent},
                          {"##place", place, "Go to a line", Pick::Line}};
    float right = from.x + wide;
    for (const Part& part : parts) {
        const float w2 = ui::textSize(font, m.fontCaption, part.text).x + 14.0f;
        if (right - w2 < from.x + room) break;
        right -= w2;
        const auto [click, over] = button(part.id, right, w2, part.about);
        ui::drawText(dl, font, m.fontCaption, {right + 7.0f, ty}, (over ? c.textPrimary : c.textMuted).u32(), part.text);
        if (click) openPick(f, part.pick);
    }

    // Between them: what there is to say.
    std::string note;
    const auto say = [&](std::string_view s) { note += (note.empty() ? "" : "   ") + std::string(s); };
    if (f.readOnly) say("Part of Ayana: it can be read here, not changed");
    if (f.gone) say("The file isn't there any more: saving writes it again");
    if (const std::string help = ImGui::GetTime() < m_helpNoteUntil ? m_helpNote : m_help.notice(languageForHelp(f)); !help.empty()) say(help);
    const float left = from.x + room + 8.0f, space = right - left - 8.0f;
    if (!note.empty() && space > 40.0f) {
        const std::string fits = ui::shortened(font, m.fontCaption, note, space);
        ui::drawText(dl, font, m.fontCaption, {left, ty}, c.textMuted.u32(), fits);
        if (fits != note && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({left, y}, {right - 8.0f, y + high}) && !ui::anyPopupOpen()) ui::helpTooltip(note);
    }
    ImGui::SetCursorScreenPos(from);
    ImGui::Dummy({wide, high + 3.0f});
    ui::debugRect("code.foot");
}

// --- The box at the top of the text ---

void CodePanel::openPick(File& f, Pick what) {
    (void)f;
    m_pick = what;
    m_pickOpens = true;
    m_pickText.clear();
    m_pickChosen = -1;
}

// "12", "12:7", and from the end "-1". False: that's no place.
bool CodePanel::placeFrom(const File& f, std::string_view typed, CodePos& to) const {
    const std::string s(typed);
    char* end = nullptr;
    const long line = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || line == 0) return false;
    const long lines = static_cast<long>(f.text.lines().size());
    to.line = static_cast<int>(std::clamp(line < 0 ? lines + line : line - 1, 0L, lines - 1));
    long letter = 1;
    if (*end == ':' || *end == ',') letter = std::max(1L, std::strtol(end + 1, nullptr, 10));
    const std::string& text = f.text.lines()[at(to.line)];
    usize i = 0;
    for (; letter > 1 && i < text.size(); --letter)
        do ++i;
        while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80);
    to.column = static_cast<int>(i);
    return true;
}

std::vector<CodePanel::PickRow> CodePanel::pickRows(File& f) {
    std::vector<PickRow> rows;
    CodeBuffer& t = f.text;
    const auto redraw = [this, &f] { // the text is as it was, but it's shown in another way
        f.longest = 0;
        for (const std::string& line : f.text.lines()) f.longest = std::max(f.longest, widthOf(line, f.text.tabWidth()));
        m_foundOf = nullptr;
    };
    if (m_pick == Pick::Indent) {
        const bool can = !f.readOnly;
        rows.push_back({"Indent with Spaces", "", !t.tabs(), can, false, [&f, redraw] { f.text.setIndent(false, f.text.tabWidth()), redraw(); }});
        rows.push_back({"Indent with Tabs", "", t.tabs(), can, false, [&f, redraw] { f.text.setIndent(true, f.text.tabWidth()), redraw(); }});
        for (const int n : {2, 3, 4, 8}) rows.push_back({std::format("{} Columns Wide", n), "", t.tabWidth() == n, true, n == 2, [&f, n, redraw] { f.text.setIndent(f.text.tabs(), n), redraw(); }});
        rows.push_back({"Detect from the Text", "", false, true, true, [&f, redraw] { f.text.detectIndent(), redraw(); }});
        rows.push_back({"Change the File to Spaces", "Every line's start", false, can, true, [&f] { f.text.convertIndent(false); }});
        rows.push_back({"Change the File to Tabs", "Every line's start", false, can, false, [&f] { f.text.convertIndent(true); }});
        rows.push_back({"Remove Spaces at Line Ends", "", false, can, false, [this, &f] {
                            const int n = f.text.trimLineEnds();
                            m_helpNote = n == 0 ? "No line ends with spaces" : std::format("Removed at the end of {}", counted(at(n), "line"));
                            m_helpNoteUntil = ImGui::GetTime() + 6.0;
                        }});
    } else if (m_pick == Pick::Ends) {
        rows.push_back({"LF", "macOS and Linux; fine on Windows too", !t.crlf(), !f.readOnly, false, [&f] { f.text.setCrlf(false); }});
        rows.push_back({"CRLF", "Windows", t.crlf(), !f.readOnly, false, [&f] { f.text.setCrlf(true); }});
    } else if (m_pick == Pick::Language) {
        const CodeLanguage own = codeLanguageOf(f.name);
        rows.push_back({"Detect from the Name", codeLanguageName(own), !f.languageChosen, true, false, [this, &f, own] { setLanguage(f, own, false); }});
        for (const CodeLanguage l : kCodeLanguages) rows.push_back({codeLanguageName(l), "", f.languageChosen && t.language() == l, true, l == kCodeLanguages[0], [this, &f, l] { setLanguage(f, l, true); }});
    } else if (m_pick == Pick::Problems) {
        std::vector<const CodeProblem*> all;
        for (const CodeProblem& p : f.problems) all.push_back(&p);
        std::ranges::stable_sort(all, [](const CodeProblem* a, const CodeProblem* b) { return a->error != b->error ? a->error : a->range.from < b->range.from; });
        for (const CodeProblem* p : all)
            rows.push_back({p->message, std::format("Line {}", p->range.from.line + 1), false, true, false, [this, &f, to = p->range.from] { goTo(f, to); }, p->error ? 2 : 1});
    }
    return rows;
}

void CodePanel::goTo(File& f, CodePos to) {
    f.text.setCursor(f.text.clamp(to));
    changed(f);
    f.center = true;
}

void CodePanel::setLanguage(File& f, CodeLanguage language, bool chosen) {
    f.languageChosen = chosen;
    if (f.text.language() == language) return;
    f.text.setLanguage(language);
    f.colors.reset(language);
    f.checked.clear();
    m_mix = true;
    f.asked = 0;
    closeHelp();
}

CodeLanguage CodePanel::languageForHelp(const File& f) const { // what knows a language would read "a.lua" as Lua whatever is chosen here
    return f.text.language() == codeLanguageOf(f.name) ? f.text.language() : CodeLanguage::Plain;
}

void CodePanel::drawPick(File& f, ImVec2 min, ImVec2 max) {
    if (m_pickOpens) ImGui::OpenPopup("##pick");
    const bool appears = m_pickOpens;
    m_pickOpens = false;
    if (!ImGui::IsPopupOpen("##pick")) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const HubColors& h = hubColors();
    const float wide = std::min(kPickWide, max.x - min.x - 16.0f), high = m.inputHeight + 1.0f;
    ImGui::SetNextWindowPos({std::round((min.x + max.x) * 0.5f), min.y + 4.0f}, ImGuiCond_Always, {0.5f, 0.0f});
    ImGui::SetNextWindowSize({wide, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_PopupBg, h.menu.u32());
    ImGui::PushStyleColor(ImGuiCol_Border, h.menuBorder.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6.0f, 6.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, m.radiusInput);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4.0f, 4.0f});
    const bool visible = ImGui::BeginPopup("##pick", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    if (!visible) return;

    if (appears) ImGui::SetKeyboardFocusHere();
    const char* hint = m_pick == Pick::Line ? "Line, or line:column" : m_pick == Pick::Indent ? "Indentation" : m_pick == Pick::Ends ? "How lines end" : m_pick == Pick::Language ? "Language" : "Errors and warnings";
    if (codeInput("##what", m_pickText, hint, ImGui::GetContentRegionAvail().x, fonts().regular)) m_pickChosen = -1;
    ui::debugRect("code.pick");
    ImGui::Dummy({0.0f, 4.0f});
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    bool done = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    const auto said = [&](const std::string& s) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8.0f);
        ui::text(s, fonts().regular, m.fontCaption, c.textMuted.u32());
        ImGui::Dummy({0.0f, 0.0f});
    };
    if (m_pick == Pick::Line) {
        CodePos to;
        const bool there = placeFrom(f, m_pickText, to);
        const usize lines = f.text.lines().size();
        said(there ? std::format("Return goes to line {} of {}", to.line + 1, lines) : std::format("This file has {}. The cursor is on line {}", counted(lines, "line"), f.text.main().head.line + 1));
        if (enter) {
            if (there) goTo(f, to);
            done = true;
        }
    } else {
        std::vector<PickRow> rows = pickRows(f);
        const bool none = rows.empty();
        std::erase_if(rows, [&](const PickRow& r) { return !contains(r.name, m_pickText) && !contains(r.detail, m_pickText); });
        const int count = static_cast<int>(rows.size());
        m_pickNames.clear();
        for (const PickRow& r : rows) m_pickNames.push_back(r.name);
        if (m_pickChosen < 0) { // the one that's in use, or the first
            const auto on = std::ranges::find_if(rows, [](const PickRow& r) { return r.on; });
            m_pickChosen = on != rows.end() && m_pickText.empty() ? static_cast<int>(on - rows.begin()) : 0;
        }
        bool follow = appears;
        for (const auto& [key, by] : {std::pair{ImGuiKey_DownArrow, 1}, std::pair{ImGuiKey_UpArrow, -1}})
            if (count > 0 && pressed(key)) m_pickChosen = (m_pickChosen + by + count) % count, follow = true;
        m_pickChosen = std::clamp(m_pickChosen, 0, std::max(count - 1, 0));
        if (none && m_pick == Pick::Problems) said(CodeHelp::knows(languageForHelp(f)) ? "Nothing wrong was found in this file" : "Ayana doesn't look for mistakes in this kind of file");
        else if (rows.empty()) said("Nothing fits");
        const float list = high * static_cast<float>(std::min(count, kPickRows));
        int taken = -1;
        if (count > 0) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
            ImGui::BeginChild("##rows", {0.0f, list}, ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | (count <= kPickRows ? ImGuiWindowFlags_NoScrollbar : 0));
            ImGui::PopStyleVar();
            if (follow) {
                const float y = static_cast<float>(m_pickChosen) * high, seen = ImGui::GetScrollY();
                if (y < seen) ImGui::SetScrollY(y);
                else if (y + high > seen + list) ImGui::SetScrollY(y + high - list);
            }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float w = ImGui::GetContentRegionAvail().x;
            for (int i = 0; i < count; ++i) {
                const PickRow& r = rows[at(i)];
                const ImVec2 p{ImGui::GetWindowPos().x, ImGui::GetWindowPos().y - ImGui::GetScrollY() + static_cast<float>(i) * high};
                ImGui::SetCursorScreenPos(p);
                ImGui::PushID(i);
                if (ImGui::InvisibleButton("##row", {w, high}) && r.can) taken = i;
                const bool over = ImGui::IsItemHovered();
                ui::debugRect("code.pick." + r.name);
                ImGui::PopID();
                if (r.can && (i == m_pickChosen || over)) dl->AddRectFilled(p, {p.x + w, p.y + high}, (i == m_pickChosen ? c.codeSelection : c.bgHover).u32(), m.radiusSmall);
                if (r.line && i > 0) dl->AddLine({p.x + 4.0f, p.y}, {p.x + w - 4.0f, p.y}, h.menuLine.u32());
                const float mid = p.y + high * 0.5f, ty = std::round(mid - m.fontUi * 0.5f - 1.0f);
                if (r.problem > 0) ui::drawIcon(dl, r.problem == 2 ? icons::kCircleX : icons::kTriangleAlert, {p.x + 14.0f, mid}, 13.0f, (r.problem == 2 ? c.statusError : c.statusWarning).u32());
                else if (r.on) ui::drawIcon(dl, icons::kCheck, {p.x + 14.0f, mid}, 13.0f, c.textSecondary.u32());
                const float dw = r.detail.empty() ? 0.0f : ui::textSize(fonts().regular, m.fontCaption, r.detail).x + 16.0f;
                const std::string name = ui::shortened(fonts().regular, m.fontUi, r.name, w - 28.0f - 8.0f - dw);
                ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 28.0f, ty}, (r.can ? c.textPrimary : c.textFaint).u32(), name);
                if (over && name != r.name) ui::helpTooltip(r.name);
                if (dw > 0.0f) ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + w - dw + 8.0f, ty + 1.0f}, c.textMuted.u32(), r.detail);
            }
            ImGui::EndChild();
        }
        if (enter && count > 0 && rows[at(m_pickChosen)].can) taken = m_pickChosen;
        if (taken >= 0) {
            rows[at(taken)].run();
            const bool center = f.center;
            changed(f);
            f.reveal = center;
            f.center = center;
            done = true;
        }
    }
    if (done) {
        ImGui::CloseCurrentPopup();
        m_focusText = true;
    }
    ImGui::EndPopup();
}

// --- Finding ---

void CodePanel::openFind(File& f, bool replace) {
    const CodeCursor& c = f.text.main();
    if (c.selects() && c.anchor.line == c.head.line) m_find.text = f.text.text(c.range());
    m_finding = true;
    m_replacing = replace;
    m_focusFind = true;
    m_foundOf = nullptr;
}

void CodePanel::find(File& f, bool back, bool stay) {
    const std::vector<CodeRange> all = f.text.findAll(m_find);
    if (all.empty()) return;
    const CodeRange here = f.text.main().range();
    const CodeRange* to = nullptr;
    if (back) {
        for (const CodeRange& r : all)
            if (r.from < here.from) to = &r;
        if (!to) to = &all.back();
    } else {
        const auto next = std::ranges::find_if(all, [&](const CodeRange& r) { return stay ? r.from >= here.from : r.from >= here.to && r != here; });
        to = next == all.end() ? &all.front() : &*next;
    }
    f.text.select(*to);
    changed(f);
    f.center = true;
}

float CodePanel::findHeight() const { // of the box over the text
    if (!m_finding) return 0.0f;
    const float row = metrics().inputHeight;
    return 12.0f + row + (m_replacing ? row + 4.0f : 0.0f);
}

void CodePanel::drawFind(File& f, ImVec2 min, ImVec2 max) {
    if (!m_finding) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const HubColors& h = hubColors();
    const float b = m.inputHeight, bar = ImGui::GetStyle().ScrollbarSize;
    constexpr float kArrow = 18.0f, kCount = 62.0f;
    const float wide = std::min(420.0f, max.x - min.x - bar - 12.0f);
    const float typed = std::max(60.0f, wide - 12.0f - kArrow - 4.0f - 5.0f * (b + 2.0f) - kCount);
    if (m_foundOf != &f || m_foundIn != f.text.state()) {
        m_found = f.text.findAll(m_find);
        m_foundOf = &f;
        m_foundIn = f.text.state();
    }
    const ImVec2 back = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({max.x - bar - 6.0f - wide, min.y});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, h.menu.u32());
    ImGui::PushStyleColor(ImGuiCol_Border, h.menuBorder.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6.0f, 6.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusInput);
    ImGui::BeginChild("##findBox", {wide, findHeight()}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ui::debugRect("code.findBox", ImGui::GetWindowPos(), {ImGui::GetWindowPos().x + wide, ImGui::GetWindowPos().y + findHeight()});

    const auto again = [&] {
        m_foundOf = nullptr;
        find(f, false, true);
    };
    const auto endFind = [&] {
        m_finding = false;
        m_focusText = true;
    };
    const bool can = !f.readOnly;
    // The arrow that opens the second line, as high as what's open.
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float tall = findHeight() - 12.0f;
    if (ImGui::InvisibleButton("##replacing", {kArrow, tall})) m_replacing = !m_replacing;
    const bool over = ImGui::IsItemHovered();
    ui::debugRect("code.find.replace");
    if (over) ImGui::GetWindowDrawList()->AddRectFilled(p, {p.x + kArrow, p.y + tall}, c.bgHover.u32(), m.radiusSmall);
    if (over && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", m_replacing ? "Only find" : "Replace too");
    ui::drawIcon(ImGui::GetWindowDrawList(), m_replacing ? icons::kChevronDown : icons::kChevronRight, {p.x + kArrow * 0.5f, p.y + tall * 0.5f}, 12.0f, (over ? c.textPrimary : c.iconDefault).u32());

    const float x = p.x + kArrow + 4.0f;
    ImGui::SetCursorScreenPos({x, p.y});
    if (m_focusFind) ImGui::SetKeyboardFocusHere();
    m_focusFind = false;
    if (codeInput("##find", m_find.text, "Find", typed, fonts().mono)) again();
    ui::debugRect("code.find");
    const bool typing = ImGui::IsItemFocused();
    if (typing && pressed(ImGuiKey_Enter)) find(f, false);
    if (typing && pressed(ImGuiMod_Shift | ImGuiKey_Enter)) find(f, true);
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##case", icons::kCaseSensitive, b, "Match capital letters", m_find.matchCase)) {
        m_find.matchCase = !m_find.matchCase;
        again();
    }
    ui::debugRect("code.match-case");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##word", icons::kWholeWord, b, "Whole words only", m_find.wholeWord)) {
        m_find.wholeWord = !m_find.wholeWord;
        again();
    }
    const CodeRange here = f.text.main().range();
    const auto mine = std::ranges::find(m_found, here);
    const std::string count = m_find.text.empty() ? "" : m_found.empty() ? "None" : mine == m_found.end() ? std::to_string(m_found.size()) : std::format("{} of {}", mine - m_found.begin() + 1, m_found.size());
    const float cx = ImGui::GetItemRectMax().x + 6.0f;
    ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontCaption, {cx, std::round(p.y + (b - m.fontCaption) * 0.5f - 1.0f)}, (m_found.empty() && !m_find.text.empty() ? c.statusWarning : c.textMuted).u32(), ui::shortened(fonts().regular, m.fontCaption, count, kCount - 6.0f));
    ImGui::SetCursorScreenPos({ImGui::GetWindowPos().x + wide - 6.0f - 3.0f * b - 4.0f, p.y});
    if (ui::iconButton("##before", icons::kChevronUp, b, "The one before (Shift+Return)")) find(f, true);
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##next", icons::kChevronDown, b, "The next one (Return)")) find(f, false);
    ui::debugRect("code.find.next");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##endFind", icons::kX, b, "Close (Esc)")) endFind();
    ui::debugRect("code.find.close");

    bool typingWith = false;
    if (m_replacing && tall > b) {
        ImGui::SetCursorScreenPos({x, p.y + b + 4.0f});
        codeInput("##with", m_with, "Replace with", typed, fonts().mono);
        ui::debugRect("code.with");
        typingWith = ImGui::IsItemFocused();
        ImGui::BeginDisabled(m_found.empty() || !can);
        ImGui::SameLine(0.0f, 2.0f);
        const bool one = ui::iconButton("##one", icons::kReplace, b, "Replace this one (Return)");
        ui::debugRect("code.replace");
        ImGui::SameLine(0.0f, 2.0f);
        const bool every = ui::iconButton("##every", icons::kReplaceAll, b, "Replace all");
        ui::debugRect("code.replace-all");
        ImGui::EndDisabled();
        if ((one || (typingWith && pressed(ImGuiKey_Enter))) && !m_found.empty() && can) {
            if (mine != m_found.end()) {
                f.text.replace(here, m_with);
                changed(f);
            }
            find(f, false, true);
        }
        if (every && can) {
            f.text.replaceEvery(m_find, m_with);
            changed(f);
        }
    }
    if ((typing || typingWith || ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) endFind();
    ImGui::EndChild();
    ImGui::SetCursorScreenPos(back);
}

} // namespace ayana::editor
