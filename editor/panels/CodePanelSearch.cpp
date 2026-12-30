// Finding in all of a project's scripts, and what builds and the running game say about a file (TODO 8.3, D-423).

#include "CodePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

usize at(int i) { return static_cast<usize>(i); }

constexpr double kWait = 0.15; // after the last change, before it's searched again

bool sameFile(const fs::path& a, const fs::path& b) { // a compiler may write a path in another way
    if (a == b) return true;
    std::error_code ec;
    return a.filename() == b.filename() && fs::equivalent(a, b, ec) && !ec;
}

} // namespace

// --- What builds and the running game say ---

void CodePanel::takeReports() {
    std::vector<LogEntry> fresh;
    m_reportsUntil = Logger::get().ring().copySince(m_reportsUntil, fresh);
    for (LogEntry& e : fresh) {
        if (!e.diagnostic || e.diagnostic->line == 0 || e.diagnostic->severity == DiagnosticSeverity::Info) continue;
        Diagnostic& d = *e.diagnostic;
        fs::path file = d.file;
        if (file.is_relative() && pathOf) file = pathOf(d.file);
        Report r{file.lexically_normal(), static_cast<int>(d.line) - 1, static_cast<int>(d.column) - 1, d.code.empty() ? d.message : d.code + ": " + d.message, d.severity == DiagnosticSeverity::Error};
        if (std::ranges::find(m_reports, r) != m_reports.end()) continue; // a script says it in every frame
        m_reports.push_back(std::move(r));
        m_mix = true;
    }
}

void CodePanel::building(std::string_view language, const std::vector<std::string>& files) {
    takeReports();
    m_mix = std::erase_if(m_reports, [&](const Report& r) {
        if (language != codeLanguageName(codeLanguageOf(r.file.filename().string()))) return false;
        return files.empty() || std::ranges::any_of(files, [&](const std::string& f) { return pathOf && sameFile(r.file, pathOf(f).lexically_normal()); });
    }) > 0 || m_mix;
}

void CodePanel::followReports(const File& f, int line, int lines) {
    for (auto it = m_reports.begin(); it != m_reports.end();) {
        if (!sameFile(it->file, f.path) || it->line < line) {
            ++it;
        } else if (it->line <= line + std::max(-lines, 0)) { // its line was changed, or is gone
            it = m_reports.erase(it);
            m_mix = true;
        } else {
            it->line += lines;
            m_mix = m_mix || lines != 0;
            ++it;
        }
    }
}

void CodePanel::mixProblems(File& f) {
    m_mix = false;
    f.problems = f.checked;
    for (const Report& r : m_reports) {
        if (r.line >= static_cast<int>(f.text.lines().size()) || !sameFile(r.file, f.path)) continue;
        // What's seen while writing knows better, as it's about the text as it is now: the same mistake isn't there twice. One without a
        // column may be another, that only showed as the game ran.
        if (std::ranges::any_of(f.checked, [&](const CodeProblem& p) { return p.range.from.line == r.line && p.error == r.error && (r.column >= 0 || p.message.find(r.message) != std::string::npos || r.message.find(p.message) != std::string::npos); })) continue;
        const std::string& text = f.text.lines()[at(r.line)];
        const int size = static_cast<int>(text.size());
        int from = r.column, to = size;
        if (from < 0 || from >= size) { // the whole line
            from = static_cast<int>(std::min(text.find_first_not_of(" \t"), text.size()));
        } else { // the word there
            from = f.text.clamp({r.line, from}).column;
            for (to = from; to < size && isWordByte(text[at(to)]);) ++to;
            if (to == from) ++to;
        }
        f.problems.push_back({{{r.line, from}, {r.line, to}}, r.message, r.error});
    }
}

// --- Finding in all scripts ---

CodePanel::Search::~Search() { stop = true; } // and its thread is waited for

void CodePanel::openSearch() {
    if (const File* f = shown()) {
        const CodeCursor& c = f->text.main();
        if (c.selects() && c.anchor.line == c.head.line) m_search.what.text = f->text.text(c.range());
    }
    m_search.open = true;
    m_search.focus = 4;
    searchAgain(0.0);
}

void CodePanel::searchAgain(double wait) {
    if (!m_search.open) return;
    m_search.wanted = true;
    m_search.when = ImGui::GetTime() + wait;
    m_search.stop = true; // what's being looked for now is out of date
}

void CodePanel::runSearch(EditorContext& ctx) {
    Search& s = m_search;
    if (ctx.assets && s.assets != ctx.assets->version()) { // a script came, went or was changed by something else
        s.assets = ctx.assets->version();
        searchAgain(kWait);
    }
    if (s.running.valid() && s.running.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        CodeFound found = s.running.get();
        if (!s.stop) {
            s.found = std::move(found);
            s.foundText = s.asked;
            s.chosen = 0;
        }
    }
    if (!s.wanted || s.running.valid() || ImGui::GetTime() < s.when) return;
    s.wanted = false;
    s.stop = false;
    s.asked = s.what.text;
    std::map<fs::path, std::string> texts;
    for (const auto& f : m_files)
        if (f->text.dirty()) texts.emplace(f->path, f->text.file());
    s.running = std::async(std::launch::async, [root = ctx.project->root, what = s.what, texts = std::move(texts), stop = &s.stop] { return findInScripts(root, what, texts, *stop); });
}

void CodePanel::goToHit(EditorContext& ctx, const CodeHits& hits, const CodeHit& hit) {
    const fs::path file = hits.file;
    const CodeRange range = hit.range;
    if (ctx.openDiagnostic) ctx.openDiagnostic({file.string(), static_cast<u32>(range.from.line) + 1, static_cast<u32>(range.from.column) + 1, DiagnosticSeverity::Info, {}, {}}); // in the outside editor, when one is set
    File* f = shown();
    if (!f || f->path != file) return;
    f->text.select({f->text.clamp(range.from), f->text.clamp(range.to)});
    changed(*f);
    f->center = true;
}

float CodePanel::searchHeight(float room) const {
    if (!m_search.open) return 0.0f;
    return std::round(std::clamp(room * m_search.share, 90.0f, std::max(90.0f, room - 120.0f)));
}

void CodePanel::drawSearch(EditorContext& ctx, float high) {
    Search& s = m_search;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    runSearch(ctx);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x, b = m.inputHeight;
    // The edge above it can be dragged.
    ImGui::InvisibleButton("##searchEdge", {wide, 6.0f});
    ui::debugRect("code.all.edge");
    const bool held = ImGui::IsItemActive(), overEdge = ImGui::IsItemHovered() || held;
    if (overEdge) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (held && ImGui::GetIO().MouseDelta.y != 0.0f && high > 0.0f) s.share = std::clamp(s.share * (1.0f - ImGui::GetIO().MouseDelta.y / high), 0.1f, 0.8f);
    ImGui::GetWindowDrawList()->AddLine({p.x, p.y + 3.0f}, {p.x + wide, p.y + 3.0f}, (overEdge ? c.accent : c.borderPanel).u32());

    ImGui::SetCursorScreenPos({p.x, p.y + 8.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::BeginChild("##all", {wide, high - 8.0f}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // What's looked for, how, and how much there is of it.
    if (s.focus > 0) --s.focus, ImGui::SetKeyboardFocusHere();
    if (codeInput("##findAll", s.what.text, "Find in all scripts", std::clamp(wide - 3.0f * (b + 2.0f) - 150.0f, 100.0f, 420.0f), fonts().mono)) searchAgain(kWait);
    ui::debugRect("code.all.find");
    const bool typing = ImGui::IsItemFocused();
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##allCase", icons::kCaseSensitive, b, "Match capital letters", s.what.matchCase)) {
        s.what.matchCase = !s.what.matchCase;
        searchAgain(0.0);
    }
    ui::debugRect("code.all.case");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##allWord", icons::kWholeWord, b, "Whole words only", s.what.wholeWord)) {
        s.what.wholeWord = !s.what.wholeWord;
        searchAgain(0.0);
    }
    ui::debugRect("code.all.word");
    const auto counted = [](usize n, const char* one, const char* more) { return std::format("{} {}", n, n == 1 ? one : more); };
    const std::string count = s.what.text.empty() || s.foundText.empty() ? "" : s.found.hits == 0 ? "None" : std::format("{}{} in {}", s.found.more ? "The first " : "", counted(s.found.hits, "place", "places"), counted(s.found.files.size(), "script", "scripts"));
    const float cx = ImGui::GetItemRectMax().x + 8.0f, closeX = p.x + wide - b;
    const std::string fits = ui::shortened(fonts().regular, m.fontCaption, count, std::max(closeX - cx - 6.0f, 0.0f));
    ui::drawText(dl, fonts().regular, m.fontCaption, {cx, std::round(p.y + 8.0f + (b - m.fontCaption) * 0.5f - 1.0f)}, c.textMuted.u32(), fits);
    ImGui::SetCursorScreenPos({closeX, p.y + 8.0f});
    bool close = ui::iconButton("##endAll", icons::kX, b, "Close (Esc)");
    ui::debugRect("code.all.close");

    // The files, and under each the lines where it is.
    const float row = b, top = p.y + 8.0f + b + 6.0f;
    ImGui::SetCursorScreenPos({p.x, top});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::BeginChild("##hits", {wide, std::max(high - 8.0f - b - 6.0f, 20.0f)}, ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImDrawList* rows = ImGui::GetWindowDrawList();
    const ImVec2 from = ImGui::GetCursorScreenPos(), view = ImGui::GetWindowSize(), corner = ImGui::GetWindowPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const int total = static_cast<int>(s.found.hits);
    bool follow = false, take = false;
    if (typing && total > 0) {
        for (const auto& [key, by] : {std::pair{ImGuiKey_DownArrow, 1}, std::pair{ImGuiKey_UpArrow, -1}})
            if (ImGui::IsKeyPressed(key)) s.chosen = (s.chosen + by + total) % total, follow = true;
        take = !s.wanted && !s.running.valid() && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
    }
    const CodeHits* toFile = nullptr;
    const CodeHit* toHit = nullptr;
    int hit = 0;
    float y = from.y;
    const auto seen = [&] { return y + row > corner.y && y < corner.y + view.y; };
    for (const CodeHits& file : s.found.files) {
        if (seen()) {
            const ImVec2 name = ui::textSize(fonts().medium, m.fontUi, file.name);
            const float mid = y + row * 0.5f;
            drawLogo(rows, file.file.filename().string(), {from.x + 12.0f, mid});
            ui::drawText(rows, fonts().medium, m.fontUi, {from.x + 24.0f, std::round(mid - m.fontUi * 0.5f - 1.0f)}, c.textSecondary.u32(), file.name);
            ui::drawText(rows, fonts().regular, m.fontCaption, {from.x + 24.0f + name.x + 8.0f, std::round(mid - m.fontCaption * 0.5f - 1.0f)}, c.textMuted.u32(), std::to_string(file.all.size()));
        }
        y += row;
        for (const CodeHit& h : file.all) {
            const int i = hit++;
            if (follow && i == s.chosen) {
                const float here = y - from.y;
                if (here < ImGui::GetScrollY() + row) ImGui::SetScrollY(std::max(0.0f, here - row));
                else if (here + row > ImGui::GetScrollY() + view.y) ImGui::SetScrollY(here + row - view.y);
            }
            if (take && i == s.chosen) toFile = &file, toHit = &h;
            if (seen()) {
                ImGui::SetCursorScreenPos({from.x, y});
                ImGui::PushID(i);
                if (ImGui::InvisibleButton("##hit", {w, row})) toFile = &file, toHit = &h, s.chosen = i;
                ui::debugRect(std::format("code.all.{}:{}", file.name, h.range.from.line + 1));
                const bool over = ImGui::IsItemHovered();
                ImGui::PopID();
                if (i == s.chosen || over) rows->AddRectFilled({from.x, y}, {from.x + w, y + row}, (i == s.chosen ? c.codeSelection : c.bgHover).u32(), m.radiusSmall);
                ImFont* font = fonts().mono;
                const float ty = std::round(y + (row - m.fontMono) * 0.5f - 1.0f), letter = ui::textSize(font, m.fontMono, "0").x;
                const std::string number = std::to_string(h.range.from.line + 1);
                ui::drawText(rows, font, m.fontMono, {from.x + 24.0f + (4.0f - static_cast<float>(std::min<usize>(number.size(), 4))) * letter, ty}, c.textMuted.u32(), number);
                const float tx = from.x + 24.0f + 6.0f * letter;
                rows->PushClipRect({tx, y}, {from.x + w, y + row}, true);
                const float before = ui::textSize(font, m.fontMono, std::string_view(h.line).substr(0, at(h.from))).x, found = ui::textSize(font, m.fontMono, std::string_view(h.line).substr(at(h.from), at(h.to - h.from))).x;
                // What was found is always in sight, however far into its line it is.
                const float shift = std::max(0.0f, tx + before + found - (from.x + w - 24.0f));
                rows->AddRectFilled({tx - shift + before, y + 2.0f}, {tx - shift + before + found, y + row - 2.0f}, c.codeFound.u32(), 2.0f);
                ui::drawText(rows, font, m.fontMono, {tx - shift, ty}, c.textPrimary.u32(), h.line);
                rows->PopClipRect();
            }
            y += row;
        }
    }
    ImGui::SetCursorScreenPos({from.x, y});
    ImGui::Dummy({1.0f, 1.0f});
    if (total == 0) {
        const std::string said = s.what.text.empty() ? "What's typed is looked for in every Lua, C# and C++ script and shader of the project." : s.running.valid() || s.wanted ? "" : std::format("\"{}\" is in none of the {}.", s.foundText, counted(s.found.searched, "script", "scripts"));
        ImGui::SetCursorScreenPos({from.x + 4.0f, from.y + 2.0f});
        ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(said.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) close = true;
    ImGui::EndChild();
    ui::debugRect("code.all", p, {p.x + wide, p.y + high});
    if (toHit) goToHit(ctx, *toFile, *toHit);
    if (close) {
        s.open = false;
        s.stop = true;
        m_focusText = true;
    }
}

} // namespace ayana::editor
