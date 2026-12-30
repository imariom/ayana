#include "Extensions.h"
#include "FileOps.h"

#include "EditorApp.h"
#include "flow/FlowScript.h"
#include "Fonts.h"
#include "Theme.h"
#include "Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Files.h>
#include <ayana/core/Log.h>

#include <algorithm>
#include <format>
#include <fstream>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {

fs::path freeName(const fs::path& dir, const std::string& stem, const std::string& ext) {
    fs::path p = dir / (stem + ext);
    for (int i = 1; fs::exists(p); ++i) p = dir / std::format("{} {}{}", stem, i, ext);
    return p;
}

bool within(const fs::path& path, const fs::path& folder) {
    const fs::path rel = path.lexically_relative(folder);
    return !rel.empty() && *rel.begin() != "..";
}

// Not a file whose folder is in the list too: it goes with that.
std::vector<fs::path> topmost(const std::vector<fs::path>& files) {
    std::vector<fs::path> out;
    for (const fs::path& f : files)
        if (std::ranges::none_of(files, [&](const fs::path& other) { return other != f && within(f, other); })) out.push_back(f);
    return out;
}

std::string listed(const std::vector<fs::path>& files) {
    return files.size() == 1 ? files[0].filename().string() : std::format("{} files", files.size());
}

} // namespace

void EditorApp::installFileOps() {
    EditorContext::FileOps& ops = m_ctx.files;
    const auto changed = [this] {
        if (m_assets.isOpen()) applyAssetChanges(m_assets.refresh());
    };
    // What the project can't do without, and the editor's cache, stay where they are.
    ops.fixed = [this](const fs::path& p) {
        if (!m_project) return true;
        const fs::path root = m_project->root;
        for (const assets::Package& pack : m_assets.packages()) // a package goes as a whole
            if (p == pack.root || p == pack.root / "Assets") return true;
        return p == root || p == m_project->packagesDir() || p == root / "project.ayana" || p == m_assets.root() || within(p, root / "Library") || !within(p, root);
    };
    const auto move = [this](const fs::path& from, const fs::path& to) -> std::string {
        std::error_code ec;
        fs::rename(from, to, ec);
        if (ec) return std::format("{}: {}", from.filename().string(), ec.message());
        m_commands.recordMove(from, to); // undo moves it (and its .meta) back (D-052)
        // The .meta sidecar moves with the file, so the asset keeps its Guid, and what uses it still finds it (D-034).
        if (const fs::path meta = fs::path(from) += assets::kMetaExtension; fs::exists(meta, ec)) {
            fs::rename(meta, fs::path(to) += assets::kMetaExtension, ec);
            if (ec) log::warn("Couldn't move {}: {}", meta.filename().string(), ec.message());
        }
        return {};
    };

    ops.rename = [this, move, changed](const fs::path& from, const std::string& name) -> std::string {
        if (m_ctx.files.fixed(from)) return "This can't be renamed.";
        if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:*?\"<>|") != std::string::npos) return "A name can't be empty or hold / \\ : * ? \" < > |";
        fs::path to = from.parent_path() / name;
        std::error_code ec;
        if (!fs::is_directory(from, ec) && to.extension().empty()) to += from.extension(); // keep the extension
        if (to == from) return {};
        // On a disk that doesn't tell upper case from lower, "Hero" for "hero" is the same file: that's fine.
        if (fs::exists(to, ec) && !fs::equivalent(from, to, ec)) return "There's already a file with that name.";
        m_commands.beginStep(std::format("Rename {} to {}", from.filename().string(), to.filename().string()));
        const std::string error = move(from, to);
        if (error.empty() && to.extension() == ".flow" && from.extension() == ".flow") flowRenamed(from, to, move);
        m_commands.endStep();
        if (error.empty()) log::info("Renamed {} to {}", from.filename().string(), to.filename().string());
        changed();
        return error;
    };

    ops.move = [this, move, changed](const std::vector<fs::path>& files, const fs::path& folder) -> std::string {
        std::string errors;
        std::vector<fs::path> moving;
        for (const fs::path& f : topmost(files)) {
            if (f.parent_path() == folder) continue; // it's there
            if (m_ctx.files.fixed(f)) errors += std::format("{} can't be moved. ", f.filename().string());
            else if (f == folder || within(folder, f)) errors += std::format("{} can't move into itself. ", f.filename().string());
            else if (fs::exists(folder / f.filename())) errors += std::format("{} already has a {}. ", folder.filename().string(), f.filename().string());
            else moving.push_back(f);
        }
        for (usize i = 0; i < moving.size(); ++i) { // a graph's script stays beside it
            if (moving[i].extension() != ".flow") continue;
            for (const flow::Language l : {flow::Language::Lua, flow::Language::CSharp}) {
                const fs::path script = flowScript(moving[i], l);
                if (fs::exists(script) && !fs::exists(folder / script.filename()) && std::ranges::find(moving, script) == moving.end())
                    if (const auto text = readTextFile(script); text && flow::writtenByFlow(*text)) moving.push_back(script);
            }
        }
        if (!moving.empty()) {
            m_commands.beginStep(std::format("Move {} to {}", listed(moving), folder.filename().string()));
            for (const fs::path& f : moving) errors += move(f, folder / f.filename());
            m_commands.endStep();
            log::info("Moved {} to {}", listed(moving), folder.filename().string());
            changed();
        }
        return errors;
    };

    ops.remove = [this, changed](const std::vector<fs::path>& files) -> std::string {
        // Undoable (D-052): a file and its .meta wait in Library/Deleted, and go to the Trash when the project closes.
        const std::vector<fs::path> all = topmost(files);
        std::string errors;
        m_commands.beginStep("Delete " + listed(all));
        for (const fs::path& f : all) errors += m_ctx.files.fixed(f) ? std::format("{} can't be deleted. ", f.filename().string()) : m_commands.removeToStaging(f);
        m_commands.endStep();
        log::info("Deleted {}", listed(all));
        changed();
        return errors;
    };

    ops.create = [this, changed](const fs::path& folder, const std::string& name) -> fs::path {
        const bool directory = fs::path(name).extension().empty();
        const fs::path p = freeName(folder, fs::path(name).stem().string(), fs::path(name).extension().string());
        std::error_code ec;
        if (directory) fs::create_directory(p, ec);
        else if (!std::ofstream(p, std::ios::binary)) ec = std::make_error_code(std::errc::io_error);
        if (ec) {
            log::error("Couldn't create {}: {}", p.filename().string(), ec.message());
            return {};
        }
        m_commands.beginStep("New " + p.filename().string());
        m_commands.recordCreated(p);
        m_commands.endStep();
        changed();
        return p;
    };

    ops.import = [this, changed](const std::vector<fs::path>& from, const fs::path& folder) {
        std::vector<fs::path> made;
        m_commands.beginStep("Import " + listed(from));
        for (const fs::path& src : from) {
            if (m_ctx.extensions->imports(src)) { // a package reads these (D-407)
                m_ctx.extensions->import(src, folder, made);
                continue;
            }
            const fs::path to = freeName(folder, src.stem().string(), src.extension().string());
            std::error_code ec;
            if (within(folder, src)) ec = std::make_error_code(std::errc::invalid_argument); // a folder into itself
            else fs::copy(src, to, fs::copy_options::recursive, ec);
            if (ec) {
                log::error("Import {}: {}", src.string(), ec.message());
                continue;
            }
            m_commands.recordCreated(to);
            made.push_back(to);
        }
        m_commands.endStep();
        if (!made.empty()) log::info("Imported {} into {}", listed(made), folder.filename().string());
        changed();
    };
}

void FileDialogs::rename(fs::path file) {
    m_rename = std::move(file);
    std::snprintf(m_name, sizeof(m_name), "%s", m_rename.filename().string().c_str());
    m_error.clear();
    m_openRename = true;
}

void FileDialogs::remove(std::vector<fs::path> files) {
    if (files.empty()) return;
    m_remove = std::move(files);
    m_openRemove = true;
}

void FileDialogs::draw(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    if (std::exchange(m_openRename, false)) ImGui::OpenPopup("Rename");
    if (std::exchange(m_openRemove, false)) ImGui::OpenPopup("Delete");
    const auto buttons = [&](const char* label) { // on the right: Cancel, then what it's for
        ImGui::Dummy({0.0f, 6.0f});
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 178.0f);
        if (ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight})) ImGui::CloseCurrentPopup();
        ImGui::SameLine(0.0f, 8.0f);
        const bool ok = ui::primaryButton("##ok", nullptr, label, {90.0f, m.inputHeight});
        ui::debugRect("dialog.ok");
        return ok;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({380.0f, 0.0f});
    if (ui::beginDialog("Rename", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1.0f);
        // The part before the extension is selected, as in Finder and Explorer.
        const auto select = [](ImGuiInputTextCallbackData* d) {
            bool& done = *static_cast<bool*>(d->UserData);
            if (done) return 0;
            done = true;
            const std::string_view text(d->Buf, static_cast<size_t>(d->BufTextLen));
            const size_t dot = text.rfind('.');
            d->SelectionStart = 0;
            d->SelectionEnd = d->CursorPos = dot == std::string_view::npos || dot == 0 ? d->BufTextLen : static_cast<int>(dot);
            return 0;
        };
        static bool selected = false;
        if (ImGui::IsWindowAppearing()) selected = false;
        const bool enter = ImGui::InputText("##name", m_name, sizeof(m_name), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways, select, &selected);
        if (!m_error.empty()) ui::text(m_error, fonts().regular, m.fontCaption, colors().statusError.u32());
        if (buttons("Rename") || enter) {
            m_error = ctx.files.rename(m_rename, m_name);
            if (m_error.empty()) ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize({380.0f, 0.0f});
    if (ui::beginDialog("Delete", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (m_remove.size() == 1) ImGui::TextWrapped("Delete %s?", m_remove[0].filename().string().c_str());
        else ImGui::TextWrapped("Delete these %d files?", static_cast<int>(m_remove.size()));
        for (usize i = 0; m_remove.size() > 1 && i < std::min<usize>(m_remove.size(), 6); ++i) ImGui::TextDisabled("%s", m_remove[i].filename().string().c_str());
        if (m_remove.size() > 6) ImGui::TextDisabled("and %d more", static_cast<int>(m_remove.size()) - 6);
        ImGui::TextDisabled("Undo brings it back until the project is closed.");
        if (buttons("Delete") || ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
            if (const std::string error = ctx.files.remove(m_remove); !error.empty()) log::error("{}", error);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void dragFiles(EditorContext& ctx, const std::vector<fs::path>& files) {
    if (files.empty() || !ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) return;
    ctx.draggedFiles = files;
    // The first one is what a scene or a field takes, when it's an asset.
    const std::string asset = ctx.assets ? ctx.assets->assetPath(files[0]) : std::string();
    if (!asset.empty() && ctx.assets->find(asset)) ImGui::SetDragDropPayload(kPayloadAsset, asset.data(), asset.size());
    else ImGui::SetDragDropPayload(kPayloadFile, "", 1);
    { // the font goes before the tooltip does
        ui::PathFont pathFont;
        if (files.size() == 1) ImGui::TextUnformatted((asset.empty() ? files[0].filename().string() : asset).c_str());
        else ImGui::Text("%d files", static_cast<int>(files.size()));
    }
    ImGui::EndDragDropSource();
}

void scrollWhileDragging() {
    if (!ImGui::GetDragDropPayload() || !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) return;
    constexpr float kEdge = 24.0f, kSpeed = 420.0f; // points a second, at the very edge
    const float y = ImGui::GetIO().MousePos.y - ImGui::GetWindowPos().y, bottom = ImGui::GetWindowHeight() - y;
    const float push = y < kEdge ? y / kEdge - 1.0f : bottom < kEdge ? 1.0f - bottom / kEdge : 0.0f;
    if (push != 0.0f) ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + push * kSpeed * ImGui::GetIO().DeltaTime, 0.0f, ImGui::GetScrollMaxY()));
}

void dropFilesInto(EditorContext& ctx, const fs::path& folder, std::function<void()>& later) {
    if (!ImGui::BeginDragDropTarget()) return;
    const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset);
    if (!p) p = ImGui::AcceptDragDropPayload(kPayloadFile);
    if (p)
        later = [&ctx, files = ctx.draggedFiles, folder] {
            if (const std::string error = ctx.files.move(files, folder); !error.empty()) log::error("{}", error);
        };
    ImGui::EndDragDropTarget();
}

} // namespace ayana::editor
