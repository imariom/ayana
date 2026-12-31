// Assist in the Code panel (TODO 8.4, D-424): asking about a line, the menu of the text, and a Proposal seen as a difference above the
// script it changes. The panel changes nothing itself: Accept goes to the conversation, as its card's button does.

#include "CodePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/Project.h>

#include <algorithm>
#include <filesystem>
#include <format>

namespace ayana::editor {

namespace fs = std::filesystem;
using Ask = assist::ScriptQuestion::Ask;

const CodeProblem* CodePanel::problemOn(const File& f, int line) const {
    const CodeProblem* worst = nullptr;
    for (const CodeProblem& p : f.problems)
        if (p.range.from.line == line && (!worst || (p.error && !worst->error))) worst = &p;
    return worst;
}

void CodePanel::askAbout(EditorContext& ctx, File& f, Ask what, int line, bool selection) {
    if (!askAssist) return;
    assist::ScriptQuestion q;
    q.ask = what;
    const fs::path inside = f.path.lexically_relative(ctx.project ? ctx.project->root.lexically_normal() : fs::path());
    q.file = inside.empty() || *inside.begin() == ".." ? f.name : inside.generic_string();
    q.language = f.text.language();
    q.line = line + 1;
    const CodeRange chosen = f.text.main().range();
    if (selection && !chosen.empty()) {
        q.line = chosen.from.line + 1;
        q.selected = f.text.text(chosen);
    } else {
        // Everything that's said about the line: one mistake can show as several.
        for (const CodeProblem& p : f.problems)
            if (p.range.from.line == line && q.error.find(p.message) == std::string::npos) q.error += (q.error.empty() ? "" : "; ") + p.message;
    }
    q.text = f.text.text({{0, 0}, f.text.end()});
    if (const std::string why = askAssist(q); !why.empty()) {
        m_helpNote = why;
        m_helpNoteUntil = ImGui::GetTime() + 6.0;
    }
}

void CodePanel::drawAskButtons(EditorContext& ctx, File& f, ImVec2 p, float row) {
    if (!askAssist) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int line = f.text.main().head.line;
    float x = p.x;
    const auto button = [&](const char* id, const char* icon, const char* label, const char* about) {
        const float wide = ui::textSize(fonts().regular, m.fontCaption, label).x + 12.0f + (icon ? 15.0f : 0.0f), high = std::min(row - 2.0f, m.fontCaption + 8.0f), y = std::round(p.y + (row - high) * 0.5f);
        ImGui::SetCursorScreenPos({x, y});
        const bool click = ImGui::InvisibleButton(id, {wide, high});
        const bool over = ImGui::IsItemHovered();
        ui::debugRect(std::string("code.ask.") + (id + 2));
        if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
        if (over && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", about);
        dl->AddRectFilled({x, y}, {x + wide, y + high}, (over ? c.bgHover : c.bgRaised).u32(), m.radiusSmall);
        dl->AddRect({x, y}, {x + wide, y + high}, c.borderControl.u32(), m.radiusSmall);
        if (icon) ui::drawIcon(dl, icon, {x + 12.0f, y + high * 0.5f}, m.fontCaption, c.brand.u32());
        ui::drawText(dl, fonts().regular, m.fontCaption, {x + 6.0f + (icon ? 15.0f : 0.0f), std::round(y + (high - m.fontCaption) * 0.5f - 1.0f)}, (over ? c.textPrimary : c.textSecondary).u32(), label);
        x += wide + 4.0f;
        return click;
    };
    if (!f.readOnly && button("##fix", icons::kSparkles, "Fix with AI", "Assist suggests a change, which you see first")) askAbout(ctx, f, Ask::Fix, line, false);
    if (button("##explain", f.readOnly ? icons::kSparkles : nullptr, "Explain", "Assist says what's wrong here")) askAbout(ctx, f, Ask::Explain, line, false);
}

void CodePanel::drawTextMenu(EditorContext& ctx, File& f, CodePos under) {
    CodeBuffer& t = f.text;
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        m_menuAt = under;
        const CodeRange chosen = t.main().range();
        if (chosen.empty() || under < chosen.from || under > chosen.to) { // elsewhere: it's about what's there
            t.setCursor(under);
            changed(f);
            f.reveal = false;
        }
        closeHelp();
        m_focusText = true;
    }
    if (!ui::beginPopupContextItem("##textMenu")) return;
    const bool mac = ImGui::GetIO().ConfigMacOSXBehaviors, write = !f.readOnly, chosen = t.main().selects();
    const u64 before = t.state();
    if (ui::menuItem("Cut", mac ? "Cmd+X" : "Ctrl+X", false, write)) ImGui::SetClipboardText(t.cut().c_str());
    if (ui::menuItem("Copy", mac ? "Cmd+C" : "Ctrl+C")) ImGui::SetClipboardText(t.copy().c_str());
    if (ui::menuItem("Paste", mac ? "Cmd+V" : "Ctrl+V", false, write))
        if (const char* clip = ImGui::GetClipboardText()) t.paste(clip);
    ui::menuSeparator();
    if (ui::menuItem("Go to Where It's Made", "F12", false, CodeHelp::knows(languageForHelp(f)))) ask(f, CodeQuestion::Ask::Place, m_menuAt);
    if (ui::menuItem("Find in All Scripts")) openSearch();
    ui::menuSeparator();
    if (ui::iconMenuItem(icons::kSparkles, chosen ? "Explain What's Selected" : "Explain This Line", nullptr, false, askAssist != nullptr)) askAbout(ctx, f, Ask::Explain, m_menuAt.line, chosen);
    ui::debugRect("code.menu.explain");
    if (ui::iconMenuItem(icons::kSparkles, "Fix with AI", nullptr, false, askAssist && write && problemOn(f, m_menuAt.line))) askAbout(ctx, f, Ask::Fix, m_menuAt.line, false);
    ui::debugRect("code.menu.fix");
    ui::endPopup();
    if (t.state() != before) {
        changed(f);
        m_foundOf = nullptr;
    }
}

// --- What Assist suggests ---

void CodePanel::suggest(Suggestion s, const fs::path& project) {
    const bool fresh = s.id != 0 && s.id != m_suggestion.id;
    m_suggestion = std::move(s);
    m_suggestionRoot = project;
    if (!fresh || m_suggestion.changes.empty()) return;
    // The script it's about comes to the front, at the place.
    const assist::ScriptChange& first = m_suggestion.changes.front();
    const auto place = std::ranges::find_if(first.lines, [](const assist::DiffLine& l) { return l.sign != ' '; });
    openFile(project / first.file, place != first.lines.end() && place->line > 0 ? static_cast<u32>(place->line) : 0);
}

std::optional<std::string> CodePanel::unsavedText(const fs::path& file) const {
    for (const auto& f : m_files)
        if (f->path == file && f->text.dirty()) return f->text.file();
    return std::nullopt;
}

void CodePanel::written(const fs::path& file, const std::string& text) {
    for (const auto& f : m_files) {
        if (f->path != file) continue;
        f->text.replaceAll(text);
        f->text.setSaved();
        f->onDisk = text;
        f->conflict = f->gone = false;
        std::error_code ec;
        f->written = fs::last_write_time(file, ec);
        changed(*f);
        f->reveal = false;
        m_foundOf = nullptr;
    }
}

void CodePanel::drawSuggestion(File& f) {
    const Suggestion& s = m_suggestion;
    if (s.id == 0) return;
    std::vector<const assist::ScriptChange*> here;
    for (const assist::ScriptChange& change : s.changes)
        if ((m_suggestionRoot / change.file).lexically_normal() == f.path) here.push_back(&change);
    if (here.empty()) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    usize lines = here.size() - 1; // a gap between two places
    for (const assist::ScriptChange* change : here) lines += change->lines.size();
    const float row = std::round(m.fontMono * 1.5f), list = row * static_cast<float>(std::min<usize>(lines, 10)), head = m.inputHeight;
    const float high = 6.0f + head + 6.0f + list + 6.0f, wide = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.sectionBody.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, c.accent.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 6.0f});
    ImGui::BeginChild("##suggestion", {wide, high}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float room = ImGui::GetContentRegionAvail().x;
    constexpr float kAccept = 84.0f, kReject = 78.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::drawIcon(dl, icons::kSparkles, {p.x + 7.0f, p.y + head * 0.5f}, m.iconSize - 1.0f, c.brand.u32());
    std::string title = s.title.empty() ? std::string("Assist suggests a change") : s.title;
    if (s.operations > here.size()) title += std::format("  (and {} more, in Assist)", s.operations - here.size());
    const std::string fits = ui::shortened(fonts().semibold, m.fontUi, title, std::max(room - 20.0f - kAccept - kReject - 14.0f, 20.0f));
    ui::drawText(dl, fonts().semibold, m.fontUi, {p.x + 20.0f, std::round(p.y + (head - m.fontUi) * 0.5f - 1.0f)}, c.textPrimary.u32(), fits);
    int decided = 0;
    ImGui::SetCursorScreenPos({p.x + room - kAccept - kReject - 6.0f, p.y});
    ImGui::BeginDisabled(!m_canAccept);
    if (ui::primaryButton("##accept", icons::kCheck, "Accept", {kAccept, head})) decided = 1;
    ImGui::EndDisabled();
    ui::debugRect("code.suggestion.accept");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !m_canAccept ? "Changes wait until you Stop: then they can be undone." : f.text.dirty() ? "Make this change, as one undo step. What you wrote here is saved with it." : "Make this change, as one undo step");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::secondaryButton("##reject", icons::kX, "Reject", {kReject, head})) decided = -1;
    ui::debugRect("code.suggestion.reject");
    ImGui::SetCursorScreenPos({p.x, p.y + head + 6.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::BeginChild("##lines", {room, list});
    for (usize i = 0; i < here.size(); ++i) {
        if (i > 0) ui::diffLine(' ', 0, "...");
        for (const assist::DiffLine& l : here[i]->lines) ui::diffLine(l.sign, l.line, l.text);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ui::debugRect("code.suggestion");
    if (decided != 0 && onSuggestion) {
        const u64 id = s.id;
        m_suggestion = {};
        onSuggestion(id, decided > 0);
        m_focusText = true;
    }
}

} // namespace ayana::editor
