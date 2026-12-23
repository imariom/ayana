#include "SourceControlPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>

namespace ayana::editor {
namespace {

std::string ago(i64 time) {
    const i64 s = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count() - time;
    if (s < 60) return "now";
    if (s < 3600) return std::format("{} min", s / 60);
    if (s < 86400) return std::format("{} h", s / 3600);
    if (s < 86400 * 60) return std::format("{} d", s / 86400);
    return std::format("{:%Y-%m-%d}", std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds(std::chrono::seconds(time))));
}

struct Mark {
    const char* letter;
    const char* what;
    Color color;
};
Mark markOf(SourceControl::State s) {
    const ThemeColors& c = colors();
    switch (s) {
    case SourceControl::State::New: return {"N", "New", c.statusOk};
    case SourceControl::State::Deleted: return {"D", "Deleted", c.statusError};
    case SourceControl::State::Conflict: return {"!", "Changed on both sides: open it, choose, save and commit", c.statusError};
    default: return {"M", "Changed", c.statusWarning};
    }
}

bool changed(const SourceControl::Info& info, const std::string& path) { return std::ranges::find(info.files, path, &SourceControl::File::path) != info.files.end(); }

// Text on one line, cut with dots where it doesn't fit.
void drawCut(ImDrawList* dl, ImFont* font, float size, ImVec2 at, float right, ImU32 color, std::string_view text) {
    if (right <= at.x) return;
    const bool cut = at.x + ui::textSize(font, size, text).x > right;
    const float dots = cut ? ui::textSize(font, size, "…").x : 0.0f;
    dl->PushClipRect({at.x, at.y - 4.0f}, {right - dots, at.y + size * 2.0f}, true);
    ui::drawText(dl, font, size, at, color, text);
    dl->PopClipRect();
    if (cut) ui::drawText(dl, font, size, {right - dots, at.y}, color, "…");
}

} // namespace

SourceControlPanel::SourceControlPanel() : Panel("SourceControl", "Git", icons::kGitBranch) {}

void SourceControlPanel::draw(EditorContext& ctx) {
    if (!ctx.project || !ctx.git) {
        ui::emptyState(icons::kGitBranch, "No project", "Open one to see its Git repository.");
        return;
    }
    const std::shared_ptr<const SourceControl::Info> info = ctx.git->info();
    if (m_done != ctx.git->done()) {
        m_done = ctx.git->done();
        if (std::exchange(m_committing, false) && ctx.git->error().empty()) m_message[0] = 0;
    }
    if (!info->looked) {
        ui::emptyState(icons::kGitBranch, "Looking...", "");
        return;
    }
    if (!info->installed) {
        ui::emptyState(icons::kGitBranch, "Git isn't installed", "Ayana uses the Git on this computer. Get it from git-scm.com.");
        return;
    }
    if (info->branch.empty()) {
        if (ui::emptyState(icons::kGitBranch, "No repository", "Git keeps every version of the project, and shares it.", {{"start", icons::kPlus, "Start a Repository"}}) == 0) ctx.git->start();
        return;
    }
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    drawToolbar(ctx, *info);
    if (const std::string error = ctx.git->error(); !error.empty()) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, textW = w - 44.0f;
        const float h = std::min(ImGui::CalcTextSize(error.c_str(), nullptr, false, textW).y, 90.0f) + 12.0f;
        ImGui::GetWindowDrawList()->AddRectFilled(p, {p.x + w, p.y + h}, c.statusWarningRowBg.u32(), m.radiusButton);
        ImGui::SetCursorScreenPos({p.x + 10.0f, p.y + 6.0f});
        ImGui::BeginChild("##error", {textW + 8.0f, h - 12.0f});
        ImGui::PushTextWrapPos(textW);
        ImGui::TextUnformatted(error.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        ImGui::SetCursorScreenPos({p.x + w - 26.0f, p.y + 5.0f});
        if (ui::iconButton("##hide", icons::kX, 20.0f, "Hide")) ctx.git->clearError();
        ImGui::SetCursorScreenPos({p.x, p.y + h + 6.0f});
        ImGui::Dummy({0.0f, 0.0f});
    }

    // The list, and beside it, under it, or in its place where there's no room for both, what changed.
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const bool chosen = m_view == 0 ? !m_file.empty() : !m_commit.empty();
    const bool beside = room.x > 620.0f, instead = chosen && !beside && room.y < 440.0f;
    const ImVec2 list = !chosen ? room : beside ? ImVec2(std::clamp(room.x * 0.4f, 260.0f, 420.0f), room.y) : ImVec2(room.x, room.y * 0.5f);
    if (!instead) {
        ImGui::BeginChild("##list", list);
        if (m_view == 0) {
            drawMessage(ctx, *info);
            drawFiles(ctx, *info);
        } else {
            drawCommits(*info);
        }
        ImGui::EndChild();
    } else if (m_view == 0 && !changed(*info, m_file)) {
        m_file.clear();
    }
    if (chosen) {
        if (beside) ImGui::SameLine(0.0f, 10.0f);
        ImGui::BeginGroup();
        drawDifference(ctx, *info, instead);
        ImGui::EndGroup();
    }
    drawDialogs(ctx);
}

void SourceControlPanel::drawToolbar(EditorContext& ctx, const SourceControl::Info& info) {
    const ThemeMetrics& m = metrics();
    SourceControl& git = *ctx.git;
    const std::string running = git.running();
    const bool busy = !running.empty();
    const float h = m.inputHeight, right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x, top = ImGui::GetCursorScreenPos().y;

    static constexpr const char* kViews[] = {"Changes", "Commits"};
    ui::segmented("##view", kViews, m_view, h, 74.0f);
    ImGui::SameLine(0.0f, 8.0f);
    // The branch, and the others in its menu.
    const std::string shown = info.branch.size() > 28 ? info.branch.substr(0, 26) + "…" : info.branch;
    const float branchW = ui::textSize(fonts().medium, m.fontUi + 0.5f, shown).x + 46.0f;
    const float syncW = 74.0f, others = (info.upstream ? syncW + 6.0f : 0.0f) + (info.remote ? syncW + 6.0f : 0.0f) + h;
    if (right - ImGui::GetCursorScreenPos().x < branchW + others + 8.0f) ImGui::NewLine();
    if (ui::secondaryButton("##branch", icons::kGitBranch, shown, {branchW, h}, busy)) ui::openMenu("##branches");
    ui::debugRect("git.branch");
    if (ui::beginPopup("##branches")) {
        const auto go = [&](std::function<void()> run) { ctx.beforeFilesChange ? ctx.beforeFilesChange(std::move(run)) : run(); };
        for (const std::string& b : info.branches)
            if (ui::menuItem(b.c_str(), nullptr, b == info.branch, !ctx.playing) && b != info.branch) go([&git, b] { git.switchTo(b); });
        ui::menuSeparator();
        if (ui::menuItem("New Branch...")) {
            m_askBranch = true;
            m_branch[0] = 0;
        }
        ui::endPopup();
    }
    const float x = right - others;
    const float y = ImGui::GetItemRectMin().y;
    ImGui::SetCursorScreenPos({std::max(x, ImGui::GetItemRectMax().x + 8.0f), y});
    if (info.upstream) {
        if (ui::secondaryButton("##pull", nullptr, info.behind ? std::format("Pull {}", info.behind) : std::string("Pull"), {syncW, h}, busy || ctx.playing)) {
            const auto pull = [&git] { git.pull(); };
            ctx.beforeFilesChange ? ctx.beforeFilesChange(pull) : pull();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Get the commits that others pushed");
        ImGui::SameLine(0.0f, 6.0f);
    }
    if (info.remote) {
        const bool nothing = info.commits.empty() || (info.upstream && info.ahead == 0);
        if (ui::secondaryButton("##push", nullptr, info.ahead ? std::format("Push {}", info.ahead) : std::string("Push"), {syncW, h}, busy || nothing)) git.push();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", nothing ? "Every commit is there already" : "Send your commits to the remote repository");
        ImGui::SameLine(0.0f, 6.0f);
    }
    if (ui::iconButton("##refresh", icons::kRefreshCw, h, busy ? (running + "...").c_str() : "Look again")) git.refresh();
    ImGui::SetCursorScreenPos({ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x, std::max(top, y) + h + 8.0f});
}

void SourceControlPanel::drawMessage(EditorContext& ctx, const SourceControl::Info& info) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (info.files.empty()) return;
    const bool low = ImGui::GetContentRegionAvail().y < 240.0f; // the button goes beside the message then
    const float room = ImGui::GetContentRegionAvail().x, w = low ? 130.0f : room;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::InputTextMultiline("##message", m_message, sizeof(m_message), {low ? room - w - 8.0f : room, low ? m.inputHeight : m.inputHeight * 2.4f});
    ui::debugRect("git.message");
    if (!m_message[0] && !ImGui::IsItemActive())
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {at.x + ImGui::GetStyle().FramePadding.x, at.y + ImGui::GetStyle().FramePadding.y}, c.textMuted.u32(), "What did you change?");
    std::vector<SourceControl::File> files;
    for (const SourceControl::File& f : info.files)
        if (!m_left.contains(f.path)) files.push_back(f);
    const bool message = std::string_view(m_message).find_first_not_of(" \n\t") != std::string_view::npos;
    const std::string running = ctx.git->running();
    const std::string label = !running.empty() ? running + "..." : files.size() == info.files.size() ? "Commit All" : std::format("Commit {} File{}", files.size(), files.size() == 1 ? "" : "s");
    if (low) ImGui::SameLine(0.0f, 8.0f);
    const bool ready = message && !files.empty() && running.empty();
    const bool pressed = ready ? ui::primaryButton("##commit", icons::kCheck, label, {w, m.inputHeight}) : ui::secondaryButton("##commit", icons::kCheck, label, {w, m.inputHeight}, true);
    ui::debugRect("git.commit");
    if (pressed && ready) {
        const auto commit = [this, git = ctx.git, files] {
            m_committing = true;
            git->commit(files, m_message);
        };
        // The scene as it is now belongs in it.
        ctx.beforeFilesChange ? ctx.beforeFilesChange(commit) : commit();
    }
    ImGui::Dummy({0.0f, 2.0f});
}

void SourceControlPanel::drawFiles(EditorContext& ctx, const SourceControl::Info& info) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (info.files.empty()) {
        m_file.clear();
        ui::emptyState(icons::kCheck, "Nothing changed", "Everything is in the last commit.");
        return;
    }
    if (!changed(info, m_file)) m_file.clear();
    std::erase_if(m_left, [&](const std::string& p) { return !changed(info, p); });
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowH = std::max(m.rowHeight, 24.0f);
    { // all of them
        const ImVec2 p = ImGui::GetCursorScreenPos();
        bool all = m_left.empty();
        ImGui::SetCursorScreenPos({p.x + 6.0f, p.y + (rowH - 16.0f) * 0.5f});
        if (ui::checkbox("##all", all)) {
            m_left.clear();
            if (!all)
                for (const SourceControl::File& f : info.files) m_left.insert(f.path);
        }
        ui::drawText(dl, fonts().semibold, m.fontUi, {p.x + 32.0f, IM_ROUND(p.y + (rowH - m.fontUi * 1.2f) * 0.5f)}, c.textSecondary.u32(), std::format("{} changed file{}", info.files.size(), info.files.size() == 1 ? "" : "s"));
        ImGui::SetCursorScreenPos({p.x, p.y + rowH});
        ImGui::Dummy({0.0f, 0.0f});
    }
    ImGui::BeginChild("##files");
    dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    const float rowW = ImGui::GetContentRegionAvail().x;
    for (const SourceControl::File& f : info.files) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (!ImGui::IsRectVisible(p, {p.x + rowW, p.y + rowH})) {
            ImGui::Dummy({rowW, rowH});
            continue;
        }
        ImGui::PushID(f.path.c_str());
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("##row", {rowW, rowH})) m_file = m_file == f.path ? std::string() : f.path;
        ui::debugRect("git.file." + f.path);
        const bool hovered = ImGui::IsItemHovered();
        const std::filesystem::path full = ctx.project->root / std::filesystem::path(std::u8string(f.path.begin(), f.path.end()));
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && f.state != SourceControl::State::Deleted && ctx.openFile) ctx.openFile(full.string());
        ui::rowBackground(dl, p, {p.x + rowW, p.y + rowH}, m_file == f.path, hovered);
        if (ui::beginPopupContextItem("##menu")) {
            m_file = f.path;
            const bool there = f.state != SourceControl::State::Deleted;
            if (ui::menuItem("Open", nullptr, false, there) && ctx.openFile) ctx.openFile(full.string());
            if (ui::menuItem(ui::revealLabel(), nullptr, false, there) && ctx.revealFile) ctx.revealFile(full.string());
            ui::menuSeparator();
            if (ui::menuItem("Discard Changes...", nullptr, false, !ctx.playing)) {
                m_discard = {f};
                m_askDiscard = true;
            }
            if (ui::menuItem("Discard All Changes...", nullptr, false, !ctx.playing)) {
                m_discard = info.files;
                m_askDiscard = true;
            }
            ui::endPopup();
        }
        const Mark mark = markOf(f.state);
        const float textY = IM_ROUND(p.y + (rowH - m.fontUi * 1.2f) * 0.5f);
        bool in = !m_left.contains(f.path);
        ImGui::SetCursorScreenPos({p.x + 6.0f, p.y + (rowH - 16.0f) * 0.5f});
        if (ui::checkbox("##in", in)) {
            if (in) m_left.erase(f.path);
            else m_left.insert(f.path);
        }
        ui::debugRect("git.in." + f.path);
        // The name first, then its folder.
        const size_t slash = f.path.rfind('/');
        const std::string name = slash == std::string::npos ? f.path : f.path.substr(slash + 1), folder = slash == std::string::npos ? "" : f.path.substr(0, slash);
        const float end = p.x + rowW - 26.0f, nameW = ui::textSize(fonts().regular, m.fontUi, name).x;
        const ImU32 color = (f.state == SourceControl::State::Deleted ? c.textMuted : c.textPrimary).u32();
        drawCut(dl, fonts().regular, m.fontUi, {p.x + 32.0f, textY}, end, color, name);
        if (f.state == SourceControl::State::Deleted) dl->AddLine({p.x + 32.0f, p.y + rowH * 0.5f}, {std::min(p.x + 32.0f + nameW, end), p.y + rowH * 0.5f}, color);
        if (p.x + 44.0f + nameW < end) drawCut(dl, fonts().path, m.fontCaption, {p.x + 42.0f + nameW, textY + 1.0f}, end, c.textMuted.u32(), folder);
        ui::drawText(dl, fonts().mono, m.fontUi, {p.x + rowW - 18.0f, textY}, mark.color.u32(), mark.letter);
        if (hovered && ImGui::GetIO().MousePos.x > p.x + rowW - 24.0f) ImGui::SetTooltip("%s", mark.what);
        ImGui::SetCursorScreenPos({p.x, p.y + rowH});
        ImGui::PopID();
    }
    ImGui::Dummy({0.0f, 0.0f});
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void SourceControlPanel::drawCommits(const SourceControl::Info& info) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (info.commits.empty()) {
        m_commit.clear();
        ui::emptyState(icons::kHistory, "No commits yet", "Commit your changes to make the first.");
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    const float w = ImGui::GetContentRegionAvail().x, rowH = m.fontUi * 2.4f + 12.0f;
    for (usize i = 0; i < info.commits.size(); ++i) {
        const SourceControl::Commit& commit = info.commits[i];
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(commit.id.c_str());
        if (ImGui::InvisibleButton("##commit", {w, rowH})) m_commit = m_commit == commit.id ? std::string() : commit.id;
        ui::debugRect(std::format("git.commit.{}", i));
        ui::rowBackground(dl, p, {p.x + w, p.y + rowH}, m_commit == commit.id, ImGui::IsItemHovered());
        const bool here = info.upstream && static_cast<int>(i) < info.ahead; // only on this computer
        dl->AddCircleFilled({p.x + 14.0f, p.y + 6.0f + m.fontUi * 0.65f}, 3.5f, (here ? c.statusWarning : c.textMuted).u32());
        const std::string when = ago(commit.time);
        const float whenW = ui::textSize(fonts().regular, m.fontCaption, when).x;
        ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + w - whenW - 10.0f, p.y + 6.0f}, c.textMuted.u32(), when);
        drawCut(dl, fonts().regular, m.fontUi, {p.x + 28.0f, p.y + 5.0f}, p.x + w - whenW - 18.0f, c.textPrimary.u32(), commit.title);
        drawCut(dl, fonts().regular, m.fontCaption, {p.x + 28.0f, p.y + 7.0f + m.fontUi * 1.25f}, p.x + w - 10.0f, c.textMuted.u32(),
                std::format("{}  ·  {}{}", commit.author, commit.id.substr(0, 7), here ? "  ·  not pushed" : ""));
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
}

void SourceControlPanel::drawDifference(EditorContext& ctx, const SourceControl::Info& info, bool instead) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    { // what it's of, and the way out
        std::string title = m_file;
        if (m_view == 1)
            for (const SourceControl::Commit& commit : info.commits)
                if (commit.id == m_commit) title = commit.title;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = 24.0f;
        ImGui::SetCursorScreenPos({instead ? p.x : p.x + w - h, p.y});
        const bool close = ui::iconButton("##close", instead ? icons::kChevronLeft : icons::kX, h, instead ? "Back to the list" : "Close");
        ui::debugRect("git.back");
        const float x = instead ? p.x + h + 6.0f : p.x + 2.0f;
        drawCut(ImGui::GetWindowDrawList(), fonts().semibold, m.fontUi, {x, IM_ROUND(p.y + (h - m.fontUi * 1.2f) * 0.5f)}, instead ? p.x + w : p.x + w - h - 6.0f, c.textPrimary.u32(), title);
        ImGui::SetCursorScreenPos({p.x, p.y + h + 4.0f});
        if (close) {
            m_file.clear();
            m_commit.clear();
            ImGui::Dummy({0.0f, 0.0f});
            return;
        }
    }
    const std::string text = m_view == 0 ? ctx.git->difference(m_file) : ctx.git->difference({}, m_commit);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
    ImGui::BeginChild("##difference", {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
    ui::debugRect("git.difference", ImGui::GetWindowPos(), {ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y + ImGui::GetWindowHeight()});
    ImGui::PushFont(fonts().mono, m.fontMono);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 2.0f});
    std::vector<std::string_view> lines;
    bool header = false; // "diff --git" and what follows it, up to the first part
    for (std::string_view rest = text; !rest.empty();) {
        const size_t end = rest.find('\n');
        const std::string_view line = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        if (line.starts_with("diff --git")) header = true;
        else if (line.starts_with("@@")) header = false;
        if (header && !line.starts_with("diff --git") && !line.starts_with("Binary")) continue; // index, ---, +++: the file is known
        if (header && line.starts_with("diff --git") && m_view == 0) continue;
        lines.push_back(line);
    }
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(lines.size()));
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const std::string_view line = lines[static_cast<usize>(i)];
            const Color color = line.starts_with("+") ? c.statusOk : line.starts_with("-") ? c.statusError : line.starts_with("@@") ? c.accentText : line.starts_with("diff --git") ? c.textPrimary : c.textSecondary;
            ImGui::PushStyleColor(ImGuiCol_Text, color.vec4());
            if (line.empty()) ImGui::NewLine();
            else ImGui::TextUnformatted(line.data(), line.data() + line.size());
            ImGui::PopStyleColor();
        }
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void SourceControlPanel::drawDialogs(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    if (std::exchange(m_askDiscard, false)) ImGui::OpenPopup("Discard Changes");
    if (std::exchange(m_askBranch, false)) ImGui::OpenPopup("New Branch");
    const auto buttons = [&](const char* label, bool ready) {
        ImGui::Dummy({0.0f, 6.0f});
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 178.0f);
        if (ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight})) ImGui::CloseCurrentPopup();
        ImGui::SameLine(0.0f, 8.0f);
        const bool ok = ready ? ui::primaryButton("##ok", nullptr, label, {90.0f, m.inputHeight}) : (ui::secondaryButton("##ok", nullptr, label, {90.0f, m.inputHeight}, true), false);
        ui::debugRect("dialog.ok");
        return ok;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({400.0f, 0.0f});
    if (ui::beginDialog("Discard Changes", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (m_discard.size() == 1) ImGui::TextWrapped("Discard what changed in %s?", m_discard[0].path.c_str());
        else ImGui::TextWrapped("Discard what changed in these %d files?", static_cast<int>(m_discard.size()));
        const auto added = std::ranges::count(m_discard, false, &SourceControl::File::committed);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", added == static_cast<std::ptrdiff_t>(m_discard.size()) ? "New files are deleted; Undo brings them back until the project is closed."
                                  : added ? "Files go back to the last commit, which can't be undone. New ones are deleted; Undo brings those back until the project is closed."
                                          : "They go back to the last commit. This can't be undone.");
        ImGui::PopTextWrapPos();
        if (buttons("Discard", true)) {
            const auto discard = [&ctx, files = m_discard] {
                std::vector<std::filesystem::path> added_;
                std::error_code ec;
                for (const SourceControl::File& f : files)
                    if (const auto full = ctx.project->root / std::filesystem::path(std::u8string(f.path.begin(), f.path.end())); !f.committed && std::filesystem::exists(full, ec)) added_.push_back(full);
                if (!added_.empty())
                    if (const std::string error = ctx.files.remove(added_); !error.empty()) log::error("{}", error);
                ctx.git->discard(files);
            };
            ctx.beforeFilesChange ? ctx.beforeFilesChange(discard) : discard();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize({380.0f, 0.0f});
    if (ui::beginDialog("New Branch", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1.0f);
        const bool enter = ImGui::InputTextWithHint("##name", "Its name, like new-level", m_branch, sizeof(m_branch), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::TextDisabled("It starts here, with your changes.");
        if ((buttons("Create", m_branch[0] != 0) || enter) && m_branch[0]) {
            ctx.git->branchOff(m_branch);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

} // namespace ayana::editor
