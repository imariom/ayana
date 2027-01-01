#include "FileSystemPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/Project.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>
#include <utility>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::string extensionOf(const std::string& name) {
    const auto dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? std::string() : lower(std::string_view(name).substr(dot + 1));
}

bool hiddenName(const std::string& name) {
    return name.empty() || name.front() == '.' || extensionOf(name) == "meta" || name == "Thumbs.db" ||
           name == "desktop.ini";
}

std::string join(const std::string& rel, const std::string& name) { return rel.empty() ? name : rel + "/" + name; }

constexpr double kRescanSeconds = 1.0;
constexpr size_t kMaxMatches = 400;

} // namespace

FileSystemPanel::FileSystemPanel() : Panel("FileSystem", "FileSystem", icons::kFolderTree) {}

std::vector<HeaderAction> FileSystemPanel::headerActions() const {
    return {{m_showHidden ? icons::kEye : icons::kEyeOff, "Show hidden files (.meta, dotfiles)", m_showHidden},
            {icons::kRefreshCw, "Refresh"}};
}

void FileSystemPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) {
        m_showHidden = !m_showHidden;
        m_folders.clear();
        m_matchesAt = -1.0;
    } else if (index == 1) {
        m_folders.clear();
        m_matchesAt = -1.0;
    }
}

std::vector<FileSystemPanel::Entry> FileSystemPanel::list(const fs::path& dir, bool showHidden) {
    std::vector<Entry> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        Entry e;
        e.name = it->path().filename().string();
        if (!showHidden && hiddenName(e.name)) continue;
        std::error_code tec;
        e.directory = it->is_directory(tec);
        out.push_back(std::move(e));
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        if (a.directory != b.directory) return a.directory;
        const std::string la = lower(a.name), lb = lower(b.name);
        return la != lb ? la < lb : a.name < b.name;
    });
    return out;
}

FileSystemPanel::FileIcon FileSystemPanel::iconFor(const std::string& name) {
    const ThemeColors& c = colors();
    const std::string ext = extensionOf(name);
    const std::string lname = lower(name);
    // Code: the language's short label in its color, as the Assets panel's script tiles show it.
    if (ext == "cs") return {nullptr, "C#", c.iconCSharp.u32()};
    if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c" || ext == "mm") return {nullptr, "C++", c.iconCpp.u32()};
    if (ext == "h" || ext == "hpp" || ext == "hh" || ext == "hxx" || ext == "inl") return {nullptr, "H", c.iconCpp.u32()};
    if (ext == "lua" || ext == "luau") return {nullptr, "Lua", c.iconLua.u32()};
    // Ayana's own formats, matching the Assets panel.
    if (ext == "scene") return {icons::kCuboid, nullptr, c.accentText.u32()};
    if (ext == "prefab") return {icons::kPackage, nullptr, c.accentText.u32()};
    if (ext == "ui") return {icons::kLayoutTemplate, nullptr, c.kindUi.u32()};
    if (ext == "ttf" || ext == "otf" || ext == "ttc") return {icons::kType, nullptr, c.kindUi.u32()};
    if (ext == "ayana") return {icons::kCog, nullptr, c.accentText.u32()};
    if (ext == "slang" || ext == "hlsl" || ext == "glsl" || ext == "metal" || ext == "wgsl")
        return {icons::kSparkles, nullptr, c.iconCpp.u32()};
    // Media.
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "tga" || ext == "bmp" || ext == "psd" || ext == "gif" ||
        ext == "webp" || ext == "hdr" || ext == "ktx2" || ext == "svg" || ext == "cube" || ext == "picture")
        return {icons::kImage, nullptr, c.kindSprite.u32()};
    if (ext == "wav" || ext == "ogg" || ext == "mp3" || ext == "flac") return {icons::kVolume, nullptr, c.kindAudio.u32()};
    if (ext == "gltf" || ext == "glb" || ext == "obj" || ext == "fbx") return {icons::kBox, nullptr, c.kindMesh.u32()};
    if (ext == "ttf" || ext == "otf") return {icons::kFileText, nullptr, c.textSecondary.u32()};
    // Build and project files.
    if (lname == "cmakelists.txt" || ext == "cmake") return {icons::kHammer, nullptr, c.iconCpp.u32()};
    if (ext == "csproj" || ext == "sln" || ext == "props" || ext == "targets") return {icons::kHammer, nullptr, c.iconCSharp.u32()};
    if (ext == "json" || ext == "yaml" || ext == "yml" || ext == "toml" || ext == "xml")
        return {icons::kBraces, nullptr, c.iconDefault.u32()};
    if (ext == "py" || ext == "sh" || ext == "bash" || ext == "zsh" || ext == "bat" || ext == "ps1") return {icons::kTerminal, nullptr, c.iconDefault.u32()};
    if (ext == "md" || ext == "txt" || ext == "log" || ext == "csv") return {icons::kFileText, nullptr, c.textSecondary.u32()};
    if (ext == "dll" || ext == "dylib" || ext == "so" || ext == "exe" || ext == "pdb" || ext == "a" || ext == "lib" ||
        ext == "o" || ext == "obj")
        return {icons::kBinary, nullptr, c.textFaint.u32()};
    if (ext == "zip" || ext == "gz" || ext == "tar" || ext == "7z") return {icons::kArchive, nullptr, c.iconDefault.u32()};
    if (ext == "meta") return {icons::kFile, nullptr, c.textFaint.u32()};
    return {icons::kFile, nullptr, c.iconDefault.u32()};
}

const std::vector<FileSystemPanel::Entry>& FileSystemPanel::entries(const fs::path& dir, const std::string& key) {
    Folder& f = m_folders[key];
    const double now = ImGui::GetTime();
    if (f.scannedAt < 0.0 || now - f.scannedAt >= kRescanSeconds) {
        f.entries = list(dir, m_showHidden);
        f.scannedAt = now;
    }
    return f.entries;
}

void FileSystemPanel::reveal(const fs::path& root, const std::string& absolutePath) {
    std::error_code ec;
    const fs::path rel = fs::relative(absolutePath, root, ec);
    if (ec || rel.empty() || *rel.begin() == "..") return;
    std::string key;
    for (const fs::path& part : rel.parent_path()) {
        key = join(key, part.generic_string());
        m_expanded.insert(key);
        m_folders.erase(key); // re-read: the file may be new
    }
    m_folders.erase("");
    m_selected = rel.generic_string();
    m_scrollTo = m_selected;
    m_filter[0] = 0;
}

void FileSystemPanel::click(const std::string& rel) {
    const ImGuiIO& io = ImGui::GetIO();
    const auto from = std::ranges::find(m_lastRows, m_selected), to = std::ranges::find(m_lastRows, rel);
    if (io.KeyShift && !m_selected.empty() && from != m_lastRows.end() && to != m_lastRows.end()) { // all between
        m_selection = {std::min(from, to), std::max(from, to) + 1};
        std::erase(m_selection, ""); // not the project itself
        return;
    }
    if (io.KeyCtrl && !m_selection.empty()) { // Cmd on macOS
        if (const auto it = std::ranges::find(m_selection, rel); it == m_selection.end()) {
            m_selection.push_back(rel);
            m_selected = rel;
        } else {
            m_selection.erase(it);
            if (m_selected == rel) m_selected = m_selection.empty() ? std::string() : m_selection.back();
        }
        return;
    }
    m_selected = rel;
    m_selection = {rel};
}

std::vector<fs::path> FileSystemPanel::selectedFiles(const std::string& with) const {
    std::vector<fs::path> out;
    if (!with.empty()) out.push_back(m_root / fs::path(with));
    if (with.empty() || std::ranges::find(m_selection, with) != m_selection.end())
        for (const std::string& rel : m_selection)
            if (rel != with) out.push_back(m_root / fs::path(rel));
    return out;
}

// Makes it, shows it, and asks for its name.
void FileSystemPanel::create(EditorContext& ctx, const fs::path& folder, const char* name) {
    const fs::path made = ctx.files.create(folder, name);
    if (made.empty()) return;
    reveal(m_root, made.string());
    m_dialogs.rename(made);
}

void FileSystemPanel::panelCommands(EditorContext& ctx) {
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) return;
    ctx.panelCommands.selectAll = [this] { // what's in the folder of the one that's selected
        const std::string folder = m_selected.substr(0, m_selected.find_last_of('/') == std::string::npos ? 0 : m_selected.find_last_of('/'));
        m_selection.clear();
        for (const std::string& rel : m_lastRows)
            if (!rel.empty() && fs::path(rel).parent_path().generic_string() == folder) m_selection.push_back(rel);
        if (!m_selection.empty() && std::ranges::find(m_selection, m_selected) == m_selection.end()) m_selected = m_selection.front();
    };
    std::vector<fs::path> files = selectedFiles({});
    std::erase_if(files, [&](const fs::path& f) { return ctx.files.fixed(f); });
    if (files.empty()) { // nothing to delete, but not the scene's object either
        ctx.panelCommands.remove = [] {};
        return;
    }
    ctx.panelCommands.remove = [this, files] { m_dialogs.remove(files); };
    if (files.size() == 1) ctx.panelCommands.rename = [this, file = files[0]] { m_dialogs.rename(file); };
}

void FileSystemPanel::draw(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    m_lastRows = std::exchange(m_visible, {});
    if (!ctx.project) {
        ui::emptyState(icons::kFolderTree, "No project open", "Open a project to see its files.");
        return;
    }
    const fs::path root = ctx.project->root;
    if (root != m_root) { // another project
        m_root = root;
        m_folders.clear();
        m_expanded = {""};
        m_selected.clear();
        m_selection.clear();
    }
    if (!m_selected.empty() && std::ranges::find(m_selection, m_selected) == m_selection.end()) m_selection = {m_selected}; // revealed
    panelCommands(ctx);
    if (!ctx.droppedFiles.empty() && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) { // from Finder or Explorer
        std::error_code ec;
        fs::path into = m_selected.empty() ? root : root / fs::path(m_selected);
        if (!fs::is_directory(into, ec)) into = into.parent_path();
        m_later = [&ctx, files = std::exchange(ctx.droppedFiles, {}), into] { ctx.files.import(files, into); };
    }
    if (!ctx.fileSystemReveal.empty()) {
        reveal(root, ctx.fileSystemReveal);
        ctx.fileSystemReveal.clear();
    }

    // First line: the filter and the panel's actions (D-080).
    ui::searchField("##fsfilter", m_filter, sizeof(m_filter), "Filter files...",
                    ImGui::GetContentRegionAvail().x - actionsWidth() - 6.0f, m.fieldHeight);
    ImGui::SameLine(0.0f, 6.0f);
    drawActions(ctx);
    ImGui::Dummy({0.0f, 2.0f});
    ImGui::BeginChild("##fstree", {0.0f, 0.0f}, ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    if (m_filter[0] != 0) {
        drawFiltered(ctx, root);
    } else {
        // The project folder itself, then its contents.
        Entry top{ctx.project->name.empty() ? root.filename().string() : ctx.project->name, true};
        drawRow(ctx, root, "", top, 0);
        if (m_expanded.contains("")) drawTree(ctx, root, "", 1);
    }
    ImGui::PopStyleVar();
    scrollWhileDragging();
    ImGui::EndChild();
    if (const std::function<void()> run = std::exchange(m_later, nullptr)) {
        run();
        m_folders.clear(); // read again at once
        m_matchesAt = -1.0;
    }
    m_dialogs.draw(ctx);
}

void FileSystemPanel::drawTree(EditorContext& ctx, const fs::path& dir, const std::string& rel, int depth) {
    // Copy: drawing a row may re-scan this folder (a context menu action).
    const std::vector<Entry> list = entries(dir, rel);
    for (const Entry& e : list) {
        const std::string childRel = join(rel, e.name);
        const fs::path childAbs = dir / e.name;
        drawRow(ctx, childAbs, childRel, e, depth);
        if (e.directory && m_expanded.contains(childRel)) drawTree(ctx, childAbs, childRel, depth + 1);
    }
}

void FileSystemPanel::drawRow(EditorContext& ctx, const fs::path& abs, const std::string& rel, const Entry& e, int depth) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    m_visible.push_back(rel);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImMax(ImGui::GetContentRegionAvail().x, 1.0f);
    const float rh = m.rowHeight;
    ImGui::PushID(rel.empty() ? "<root>" : rel.c_str());
    const bool clicked = ImGui::InvisibleButton("##row", {w, rh});
    const bool hovered = ImGui::IsItemHovered();
    const bool doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    if (!rel.empty() && m_scrollTo == rel) { // the project's own row has no path, and neither has "nowhere"
        ImGui::SetScrollHereY(0.5f);
        m_scrollTo.clear();
    }
    ui::debugRect("file." + rel);
    if (!ctx.files.fixed(abs)) dragFiles(ctx, selectedFiles(rel));
    if (e.directory && rel != "Library" && !rel.starts_with("Library/")) dropFilesInto(ctx, abs, m_later);
    contextMenu(ctx, abs, rel, e.directory);
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool selected = !rel.empty() && std::ranges::find(m_selection, rel) != m_selection.end();
    ui::rowBackground(dl, p, {p.x + w, p.y + rh}, selected, hovered);
    const float x = p.x + 8.0f + static_cast<float>(depth) * m.treeIndent; // as the Hierarchy's rows
    const float cy = p.y + rh * 0.5f;
    const bool expanded = e.directory && m_expanded.contains(rel);
    const bool onChevron = e.directory && ImGui::GetIO().MousePos.x < x + 14.0f;
    if (e.directory)
        ui::rowChevron(dl, {x + 6.0f, cy}, expanded);
    // Library/ is the editor's per-machine cache: shown, but faint.
    const bool cache = rel == "Library" || rel.rfind("Library/", 0) == 0;
    const float iconX = x + 20.0f + m.iconSize * 0.5f;
    if (e.directory) {
        ui::drawIcon(dl, expanded ? icons::kFolderOpen : icons::kFolder, {iconX, cy},
                     m.iconSize, cache ? c.textFaint.u32() : c.iconFolder.u32());
    } else {
        const FileIcon fi = iconFor(e.name);
        if (fi.label) {
            ImFont* mono = fonts().monoMedium;
            const float fs = m.fontCaption;
            const ImVec2 ts = ui::textSize(mono, fs, fi.label);
            ui::drawText(dl, mono, fs, {IM_ROUND(iconX - ts.x * 0.5f), IM_ROUND(cy - ts.y * 0.5f)}, fi.color, fi.label);
        } else {
            ui::drawIcon(dl, fi.icon, {iconX, cy}, m.iconSize, fi.color);
        }
    }
    const float fsz = m.fontUi;
    const ImVec2 ts = ui::textSize(fonts().regular, fsz, e.name);
    const ImU32 textColor = selected ? c.textOnSelected.u32() : cache || hiddenName(e.name) ? c.textMuted.u32()
                                                                                          : c.textPrimary.u32();
    ui::drawText(dl, rel.empty() ? fonts().medium : fonts().regular, fsz, {x + 28.0f + m.iconSize, IM_ROUND(cy - ts.y * 0.5f)},
                 textColor, e.name);
    if (hovered && cache && rel == "Library" && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("The editor's cache for this machine: builds, generated files (not version-controlled)");

    if (clicked) {
        if (!rel.empty() && !onChevron) click(rel);
        if (onChevron) {
            if (expanded) m_expanded.erase(rel);
            else m_expanded.insert(rel);
        }
    }
    if (doubleClicked && !onChevron) {
        if (e.directory) {
            if (expanded) m_expanded.erase(rel);
            else m_expanded.insert(rel);
        } else if (ctx.openFile) {
            ctx.openFile(abs.string());
        }
    }
}

void FileSystemPanel::drawFiltered(EditorContext& ctx, const fs::path& root) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    // Every file and folder whose name contains the filter (case-insensitive), as paths. Library/ is skipped:
    // it's the cache and can hold thousands of build files.
    const std::string needle = lower(m_filter);
    const double now = ImGui::GetTime();
    if (needle != m_matchesFor || m_matchesAt < 0.0 || now - m_matchesAt >= kRescanSeconds) {
        m_matches.clear();
        std::error_code ec;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end && m_matches.size() < kMaxMatches; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            std::error_code dec;
            const bool dir = it->is_directory(dec);
            const bool skip = (!m_showHidden && hiddenName(name)) || (it.depth() == 0 && name == "Library");
            if (skip) {
                if (dir) it.disable_recursion_pending();
                continue;
            }
            if (lower(name).find(needle) != std::string::npos)
                m_matches.emplace_back(fs::relative(it->path(), root, dec).generic_string(), dir);
        }
        m_matchesFor = needle;
        m_matchesAt = now;
    }
    if (m_matches.empty()) {
        ui::emptyState(icons::kSearch, "No files match", "Try fewer letters. Library isn't searched.");
        return;
    }
    for (const auto& [rel, dir] : m_matches) {
        Entry e{rel, dir}; // the row shows the path, so files with the same name are told apart
        drawRow(ctx, root / fs::path(rel), rel, e, 0);
    }
    if (m_matches.size() >= kMaxMatches)
        ui::text("More files match: refine the filter.", fonts().regular, m.fontCaption, c.textMuted.u32());
}

void FileSystemPanel::contextMenu(EditorContext& ctx, const fs::path& abs, const std::string& rel, bool directory) {
    if (!ui::beginPopupContextItem("##fsctx")) return;
    if (!rel.empty() && std::ranges::find(m_selection, rel) == m_selection.end()) m_selection = {rel};
    if (!rel.empty()) m_selected = rel;
    const bool several = m_selection.size() > 1, fixed = ctx.files.fixed(abs), cache = rel == "Library" || rel.starts_with("Library/");
    if (!cache && ui::beginMenu("Create")) { // beside a file, or in a folder
        const fs::path folder = directory ? abs : abs.parent_path();
        const auto make = [&](const char* label, const char* name) {
            if (ui::menuItem(label)) m_later = [this, &ctx, folder, name] { create(ctx, folder, name); };
        };
        make("Folder", "New Folder");
        ui::menuSeparator();
        make("Text File", "New Text.txt");
        make("Markdown File", "New Document.md");
        make("Empty Lua Script", "new_script.lua");
        make("Empty C++ Header", "NewHeader.h");
        make("Empty C++ Source", "NewSource.cpp");
        ui::endMenu();
    }
    if (ui::menuItem(ui::revealLabel()) && ctx.revealFile) ctx.revealFile(abs.string());
    if (!directory && ui::menuItem("Open") && ctx.openFile) ctx.openFile(abs.string());
    if (directory && ui::menuItem(m_expanded.contains(rel) ? "Collapse" : "Expand")) {
        if (m_expanded.contains(rel)) m_expanded.erase(rel);
        else m_expanded.insert(rel);
    }
    if (!fixed) {
        ui::menuSeparator();
        if (ui::menuItem(several ? std::format("Delete {} Files", m_selection.size()).c_str() : "Delete", "Del")) {
            std::vector<fs::path> files = selectedFiles(rel);
            std::erase_if(files, [&](const fs::path& f) { return ctx.files.fixed(f); });
            m_dialogs.remove(std::move(files));
        }
        if (ui::menuItem("Rename", "F2", false, !several)) m_dialogs.rename(abs);
    }
    ui::menuSeparator();
    if (ui::menuItem("Copy Path")) ImGui::SetClipboardText(abs.string().c_str());
    if (ui::menuItem("Copy Relative Path")) ImGui::SetClipboardText((rel.empty() ? "." : rel).c_str());
    ui::endPopup();
}

} // namespace ayana::editor
