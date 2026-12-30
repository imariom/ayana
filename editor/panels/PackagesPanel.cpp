#include "PackagesPanel.h"

#include "../app/Extensions.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/Project.h>

#include <imgui_internal.h>

#include <algorithm>
#include <format>
#include <utility>

namespace ayana::editor {
namespace {

void wrapped(std::string_view text, ImU32 color, ImFont* font = nullptr, float size = 0.0f) {
    ImGui::PushFont(font ? font : fonts().regular, size > 0.0f ? size : metrics().fontUi);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

std::string sizeText(u64 bytes) {
    if (bytes < 1000) return std::format("{} bytes", bytes);
    if (bytes < 1'000'000) return std::format("{:.0f} KB", static_cast<double>(bytes) / 1e3);
    return std::format("{:.1f} MB", static_cast<double>(bytes) / 1e6);
}

std::string counted(usize n, std::string_view kind) { // "1 scene", "3 Lua scripts"
    std::string word(kind);
    if (n == 1 && word.ends_with('s')) word.pop_back();
    if (n == 1 && word == "Materials and shader") word = "Material or shader";
    if (word.size() > 1 && word[1] >= 'a' && word[1] <= 'z' && !word.starts_with("Lua")) word[0] = static_cast<char>(word[0] - 'A' + 'a');
    return std::format("{} {}", n, word);
}

std::string holdsText(const packaging::PackageHolds& h) {
    std::string out;
    for (const auto& [kind, n] : h.kinds) out += (out.empty() ? "" : ", ") + counted(n, kind);
    return out.empty() ? "Nothing yet" : std::format("{} ({})", out, sizeText(h.bytes));
}

// "Author" and what it is, beside it.
void fact(const char* name, std::string_view value, ImFont* font = nullptr) {
    if (value.empty()) return;
    const float x = ImGui::GetCursorPosX();
    ui::text(name, fonts().regular, metrics().fontUi, colors().textMuted.u32());
    ImGui::SameLine(x + 78.0f);
    ImGui::BeginGroup();
    wrapped(value, colors().textPrimary.u32(), font, font ? metrics().fontMono : 0.0f);
    ImGui::EndGroup();
}

// A card in a warning's or a plain color, with a button when it's given one. True when it's pressed.
bool card(const char* id, const char* icon, Color tint, Color back, std::string_view text, const char* button = nullptr, bool disabled = false) {
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, textW = w - 42.0f;
    const ImVec2 size = fonts().regular->CalcTextSizeA(m.fontUi, FLT_MAX, textW, text.data(), text.data() + text.size());
    const float h = size.y + 14.0f + (button ? m.inputHeight + 6.0f : 0.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, {p.x + w, p.y + h}, back.u32(), m.radiusButton);
    ui::drawIcon(dl, icon, {p.x + 17.0f, p.y + 7.0f + m.fontUi * 0.65f}, 14.0f, tint.u32());
    dl->AddText(fonts().regular, m.fontUi, {p.x + 32.0f, p.y + 7.0f}, colors().textPrimary.u32(), text.data(), text.data() + text.size(), textW);
    bool pressed = false;
    if (button) {
        ImGui::SetCursorScreenPos({p.x + 32.0f, p.y + size.y + 12.0f});
        pressed = ui::secondaryButton(id, nullptr, button, {ui::textSize(fonts().medium, m.fontUi, button).x + 28.0f, m.inputHeight}, disabled);
        ui::debugRect(std::string("packages.") + (id + 2));
    }
    ImGui::SetCursorScreenPos({p.x, p.y + h + 6.0f});
    ImGui::Dummy({0.0f, 0.0f});
    return pressed;
}

std::string revisionOf(const std::string& from) {
    const usize hash = from.find('#');
    if (hash == from.npos) return {};
    const std::string rest = from.substr(hash + 1);
    return rest.substr(0, rest.find(':'));
}
bool fromGit(const Packages::Item& i) { return i.locked && !i.locked->commit.empty(); }

} // namespace

PackagesPanel::PackagesPanel() : Panel("Packages", "Packages", icons::kBox) {}

void PackagesPanel::draw(EditorContext& ctx) {
    if (!ctx.project || !ctx.packages) {
        ui::emptyState(icons::kBox, "No project", "Open one to see its packages.");
        return;
    }
    const std::shared_ptr<const Packages::Info> info = ctx.packages->info();
    if (!m_ask)
        if (auto next = ctx.packages->take()) {
            if (next->restored) m_error = ctx.packageOps.place(next->what);
            else m_ask = std::move(next);
        }
    if (!info->looked) {
        ui::emptyState(icons::kBox, "Looking...", "");
    } else {
        drawToolbar(ctx);
        drawMessages(ctx, *info);
        if (info->items.empty()) {
            ui::emptyState(icons::kBox, "No packages", "A package adds scenes, scripts and more to the project. Add one from a folder, a .zip or a Git address.");
        } else {
            const auto it = std::ranges::find(info->items, m_selected, [](const Packages::Item& i) { return i.package.id; });
            const ImVec2 room = ImGui::GetContentRegionAvail();
            const bool beside = room.x > 620.0f;
            if (it == info->items.end()) m_selected.clear();
            const float rows = static_cast<float>(info->items.size()) * (metrics().fontUi * 2.4f + 12.0f) + 4.0f;
            ImGui::BeginChild("##list", m_selected.empty() ? room : beside ? ImVec2(std::clamp(room.x * 0.4f, 260.0f, 420.0f), room.y) : ImVec2(room.x, std::min(rows, room.y * 0.5f)));
            drawList(ctx, *info);
            ImGui::EndChild();
            if (it != info->items.end() && !m_selected.empty()) {
                if (beside) ImGui::SameLine(0.0f, 14.0f);
                ImGui::BeginChild("##details");
                drawDetails(ctx, *it);
                ImGui::EndChild();
            }
        }
    }
    drawDialogs(ctx);
}

void PackagesPanel::drawToolbar(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    const std::string running = ctx.packages->running();
    const bool busy = !running.empty();
    if (ui::secondaryButton("##add", icons::kPlus, "Add Package", {126.0f, m.inputHeight}, busy || ctx.playing)) ui::openMenu("##sources");
    ui::debugRect("packages.add");
    if (ui::beginPopup("##sources")) {
        if (ui::menuItem("From a Folder...")) ctx.packageOps.choose(false);
        if (ui::menuItem("From a .zip File...")) ctx.packageOps.choose(true);
        if (ui::menuItem("From a Git Address...")) m_askAddress = true;
        ui::debugRect("packages.git");
        ui::endPopup();
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::iconButton("##refresh", icons::kRefreshCw, m.inputHeight, "Look again")) ctx.packages->refresh();
    if (busy) {
        ImGui::SameLine(0.0f, 8.0f);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const std::string shown = ui::shortened(fonts().regular, m.fontUi, running + "...", ImGui::GetContentRegionAvail().x);
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {p.x, IM_ROUND(p.y + (m.inputHeight - m.fontUi * 1.2f) * 0.5f)}, colors().textMuted.u32(), shown);
        ImGui::Dummy({1.0f, m.inputHeight});
    }
    ImGui::Dummy({0.0f, 2.0f});
}

void PackagesPanel::drawMessages(EditorContext& ctx, const Packages::Info& info) {
    const ThemeColors& c = colors();
    std::string error = ctx.packages->error();
    if (!m_error.empty()) error = m_error;
    if (!error.empty() && card("##hide", icons::kTriangleAlert, c.statusError, c.statusWarningRowBg, error, "Hide")) {
        ctx.packages->clearError();
        m_error.clear();
    }
    if (const auto missing = std::ranges::count(info.items, true, &Packages::Item::missing))
        if (card("##restore", icons::kTriangleAlert, c.statusWarning, c.statusWarningRowBg,
                 missing == 1 ? "A package that the project uses isn't here." : std::format("{} packages that the project uses aren't here.", missing), missing == 1 ? "Get It" : "Get Them",
                 !ctx.packages->running().empty() || ctx.playing))
            ctx.packages->restore();
    for (usize i = 0; i < info.problems.size(); ++i) card("##problem", icons::kTriangleAlert, c.statusWarning, c.statusWarningRowBg, info.problems[i] + ".");
}

void PackagesPanel::drawList(EditorContext& ctx, const Packages::Info& info) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    const float w = ImGui::GetContentRegionAvail().x, rowH = m.fontUi * 2.4f + 12.0f;
    for (const Packages::Item& i : info.items) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i.package.id.c_str());
        if (ImGui::InvisibleButton("##row", {w, rowH})) m_selected = m_selected == i.package.id ? std::string() : i.package.id;
        ui::debugRect("packages.row." + i.package.id);
        ui::rowBackground(dl, p, {p.x + w, p.y + rowH}, m_selected == i.package.id, ImGui::IsItemHovered());
        if (ui::beginPopupContextItem("##menu")) {
            m_selected = i.package.id;
            if (ui::menuItem(ui::revealLabel(), nullptr, false, !i.missing)) ctx.revealFile(i.package.root.string());
            ui::menuSeparator();
            if (ui::menuItem("Remove...", nullptr, false, !ctx.playing)) {
                m_remove = i.package.id;
                m_removeLoses = i.changed || !i.locked;
                m_askRemove = true;
            }
            ui::endPopup();
        }
        ui::drawIcon(dl, icons::kBox, {p.x + 17.0f, p.y + rowH * 0.5f}, 16.0f, (i.missing ? c.textMuted : c.accentText).u32());
        const float versionW = ui::textSize(fonts().mono, m.fontMono, i.package.version).x, x = p.x + 34.0f, right = p.x + w - 10.0f;
        ui::drawText(dl, fonts().mono, m.fontMono, {right - versionW, p.y + 6.0f}, c.textSecondary.u32(), i.package.version);
        ui::drawText(dl, fonts().regular, m.fontUi, {x, p.y + 5.0f}, (i.missing ? c.textMuted : c.textPrimary).u32(),
                     ui::shortened(fonts().regular, m.fontUi, i.package.name, right - versionW - 10.0f - x));
        const std::string state = i.missing ? "Isn't here" : !i.locked ? "The project's own" : i.changed ? "Changed since it was installed" : i.package.description.empty() ? i.package.id : i.package.description;
        ui::drawText(dl, fonts().regular, m.fontCaption, {x, p.y + 7.0f + m.fontUi * 1.25f}, (i.missing || i.changed ? c.statusWarning : c.textMuted).u32(),
                     ui::shortened(fonts().regular, m.fontCaption, state, right - x));
        ImGui::PopID();
    }
    ImGui::Dummy({0.0f, 0.0f});
    ImGui::PopStyleVar();
}

void PackagesPanel::drawDetails(EditorContext& ctx, const Packages::Item& i) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const bool busy = !ctx.packages->running().empty() || ctx.playing;
    ImGui::Dummy({0.0f, 4.0f});
    ui::text(i.package.name, fonts().semibold, m.fontUi + 2.0f, c.textPrimary.u32());
    if (!i.package.description.empty()) wrapped(i.package.description, c.textSecondary.u32());
    ImGui::Dummy({0.0f, 2.0f});
    if (i.locked && !i.missing) {
        if (ui::secondaryButton("##update", icons::kRefreshCw, "Update", {92.0f, m.inputHeight}, busy)) ctx.packages->update(i.package.id);
        ui::debugRect("packages.update");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::helpTooltip("Gets it from the same place again, and shows what it is before anything changes.");
        ImGui::SameLine(0.0f, 6.0f);
        if (fromGit(i)) {
            const std::string at = revisionOf(i.locked->from);
            if (ui::secondaryButton("##version", icons::kGitBranch, "Version", {92.0f, m.inputHeight}, busy)) {
                ctx.packages->findVersions(i.package.id);
                ui::openMenu("##versions");
            }
            ui::debugRect("packages.version");
            if (ui::beginPopup("##versions")) {
                const auto known = ctx.packages->versions(i.package.id);
                if (!known) ui::menuItem(ctx.packages->error().empty() ? "Looking..." : "Can't reach it", nullptr, false, false);
                else if (known->empty()) ui::menuItem("It has no tags like v1.2.0", nullptr, false, false);
                else
                    for (usize k = 0; k < std::min<usize>(known->size(), 20); ++k)
                        if (ui::menuItem((*known)[k].c_str(), nullptr, (*known)[k] == at) && (*known)[k] != at) ctx.packages->update(i.package.id, (*known)[k]);
                ui::endPopup();
            }
            ImGui::SameLine(0.0f, 6.0f);
        }
    }
    if (ui::secondaryButton("##remove", icons::kTrash, "Remove", {92.0f, m.inputHeight}, busy)) {
        m_remove = i.package.id;
        m_removeLoses = !i.missing && (i.changed || !i.locked);
        m_askRemove = true;
    }
    ui::debugRect("packages.remove");
    ImGui::Dummy({0.0f, 4.0f});
    fact("Version", i.package.version);
    fact("Holds", i.missing ? "" : holdsText(i.holds));
    if (ctx.extensions) {
        fact("Adds here", ctx.extensions->adds(i.package.id));
        if (const std::string problem = ctx.extensions->problem(i.package.id); !problem.empty())
            card("##extension", icons::kTriangleAlert, c.statusError, c.bgInput, "What it adds to the editor doesn't work: " + problem);
    }
    fact("From", i.locked ? i.locked->from : "This project", i.locked ? fonts().path : nullptr);
    fact("Commit", i.locked ? i.locked->commit.substr(0, 10) : "", fonts().mono);
    fact("Author", i.package.author);
    fact("License", i.package.license);
    std::string needs = i.package.engine.empty() ? "" : "Ayana " + i.package.engine;
    for (const auto& [id, version] : i.package.needs) needs += (needs.empty() ? "" : ", ") + id + " " + version;
    fact("Needs", needs);
    fact("Id", i.package.id, fonts().mono);
}

void PackagesPanel::drawDialogs(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (std::exchange(m_askAddress, false)) ImGui::OpenPopup("Add from Git");
    if (std::exchange(m_askRemove, false)) ImGui::OpenPopup("Remove Package");
    if (m_ask && !ImGui::IsPopupOpen("Install Package")) ImGui::OpenPopup("Install Package");
    // Cancel and `label`: 0 while neither is pressed, 1 or 2.
    const auto buttons = [&](const char* label, bool ready) {
        ImGui::Dummy({0.0f, 6.0f});
        const float w = std::max(90.0f, ui::textSize(fonts().medium, m.fontUi, label).x + 32.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w - 88.0f);
        int pressed = ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? 1 : 0;
        ImGui::SameLine(0.0f, 8.0f);
        if (ready ? ui::primaryButton("##ok", nullptr, label, {w, m.inputHeight}) : (ui::secondaryButton("##ok", nullptr, label, {w, m.inputHeight}, true), false)) pressed = 2;
        ui::debugRect("dialog.ok");
        return pressed;
    };
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({460.0f, 0.0f});
    if (ui::beginDialog("Add from Git", nullptr, kFlags)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1.0f);
        const bool enter = ImGui::InputTextWithHint("##address", "https://host/talk.git#v1.2.0", m_address, sizeof(m_address), ImGuiInputTextFlags_EnterReturnsTrue);
        std::string error;
        const std::string_view typed = m_address;
        const auto source = typed.empty() ? std::nullopt : packaging::parsePackageSource(typed, ctx.project->root, error);
        const bool ready = source && source->kind == packaging::PackageSource::Kind::Git;
        wrapped("After # comes a tag, a branch or a commit; after : the package's folder, when it isn't at the top: #v1.2.0:packages/talk", c.textMuted.u32());
        if (!typed.empty() && !ready && !ImGui::IsItemActive()) wrapped(source ? "That's a folder or a .zip, not a Git address." : error, c.statusWarning.u32());
        const int pressed = buttons("Get It", ready);
        if ((pressed == 2 || enter) && ready) {
            ctx.packages->fetch(m_address);
            m_address[0] = 0;
            ImGui::CloseCurrentPopup();
        } else if (pressed == 1) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize({460.0f, 0.0f});
    if (ui::beginDialog("Install Package", nullptr, kFlags, false)) {
        if (!m_ask) {
            ImGui::CloseCurrentPopup();
        } else {
            const packaging::FetchedPackage& f = m_ask->what;
            ui::text(std::format("{} {}", f.package.name, f.package.version), fonts().semibold, m.fontUi + 2.0f, c.textPrimary.u32());
            if (!f.package.description.empty()) wrapped(f.package.description, c.textSecondary.u32());
            ImGui::Dummy({0.0f, 4.0f});
            fact("Holds", holdsText(m_ask->holds));
            if (m_ask->holds.extendsEditor) fact("Adds", "To the editor: panels, menus or tools");
            fact("From", f.entry.from, fonts().path);
            fact("Commit", f.entry.commit.substr(0, 10), fonts().mono);
            fact("Author", f.package.author);
            fact("License", f.package.license.empty() ? "It doesn't say" : f.package.license);
            fact("Replaces", f.before);
            ImGui::Dummy({0.0f, 4.0f});
            if (m_ask->holds.unlimitedCode)
                card("##code", icons::kTriangleAlert, c.statusWarning, c.statusWarningRowBg, "Its C#, C++ or programs can do anything on this computer that you can. Install it only if you trust who made it.");
            if (!f.loses.empty()) card("##loses", icons::kTriangleAlert, c.statusWarning, c.statusWarningRowBg, f.loses + ". Undo brings it back until the project is closed.");
            for (const std::string& p : m_ask->problems) card("##problem", icons::kInfo, c.textSecondary, c.bgInput, p + ".");
            const int pressed = buttons(f.before.empty() ? "Install" : f.before == f.package.version ? "Replace" : "Update", !ctx.playing);
            if (pressed == 2) {
                m_error = ctx.packageOps.place(f);
                m_selected = f.package.id;
            }
            if (pressed) {
                m_ask.reset(); // and its temporary files
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize({400.0f, 0.0f});
    if (ui::beginDialog("Remove Package", nullptr, kFlags)) {
        wrapped(std::format("Remove {} from the project?", m_remove), c.textPrimary.u32());
        wrapped(m_removeLoses ? "It has work that is nowhere else. Undo brings it back until the project is closed; then it's in the Trash."
                              : "What uses its files won't find them. Undo brings it back.",
                m_removeLoses ? c.statusWarning.u32() : c.textMuted.u32());
        const int pressed = buttons("Remove", true);
        if (pressed == 2) m_error = ctx.packageOps.remove(m_remove);
        if (pressed) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

} // namespace ayana::editor
