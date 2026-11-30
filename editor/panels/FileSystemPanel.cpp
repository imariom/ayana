#include "FileSystemPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/Project.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <string_view>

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
    if (ext == "scene") return {icons::kCuboid, nullptr, c.iconFolderScene.u32()};
    if (ext == "prefab") return {icons::kPackage, nullptr, c.accentText.u32()};
    if (ext == "ui") return {icons::kLayoutTemplate, nullptr, c.accentText.u32()};
    if (ext == "ttf" || ext == "otf" || ext == "ttc") return {icons::kType, nullptr, c.iconDefault.u32()};
    if (ext == "ayana") return {icons::kCog, nullptr, c.accentText.u32()};
    if (ext == "slang" || ext == "hlsl" || ext == "glsl" || ext == "metal" || ext == "wgsl")
        return {icons::kSparkles, nullptr, c.iconCpp.u32()};
    // Media.
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "tga" || ext == "bmp" || ext == "psd" || ext == "gif" ||
        ext == "webp" || ext == "hdr" || ext == "ktx2" || ext == "svg")
        return {icons::kImage, nullptr, c.iconCamera.u32()};
    if (ext == "wav" || ext == "ogg" || ext == "mp3" || ext == "flac") return {icons::kVolume, nullptr, c.iconLight.u32()};
    if (ext == "gltf" || ext == "glb" || ext == "obj" || ext == "fbx") return {icons::kBox, nullptr, c.iconTerrain.u32()};
    if (ext == "ttf" || ext == "otf") return {icons::kFileText, nullptr, c.textSecondary.u32()};
    // Build and project files.
    if (lname == "cmakelists.txt" || ext == "cmake") return {icons::kHammer, nullptr, c.iconCpp.u32()};
    if (ext == "csproj" || ext == "sln" || ext == "props" || ext == "targets") return {icons::kHammer, nullptr, c.iconCSharp.u32()};
    if (ext == "json" || ext == "yaml" || ext == "yml" || ext == "toml" || ext == "xml")
        return {icons::kBraces, nullptr, c.iconDefault.u32()};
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

void FileSystemPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    m_visible.clear();
    if (!ctx.project) {
        ui::text("Open a project to see its files.", fonts().regular, m.fontUi, c.textMuted.u32());
        return;
    }
    const fs::path root = ctx.project->root;
    if (root != m_root) { // another project
        m_root = root;
        m_folders.clear();
        m_expanded = {""};
        m_selected.clear();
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
    ImGui::EndChild();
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
    const float rh = m.rowHeight - 3.0f;
    ImGui::PushID(rel.empty() ? "<root>" : rel.c_str());
    const bool clicked = ImGui::InvisibleButton("##row", {w, rh});
    const bool hovered = ImGui::IsItemHovered();
    const bool doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    if (m_scrollTo == rel) {
        ImGui::SetScrollHereY(0.5f);
        m_scrollTo.clear();
    }
    contextMenu(ctx, abs, rel, e.directory);
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool selected = m_selected == rel && !rel.empty();
    if (selected) dl->AddRectFilled(p, {p.x + w, p.y + rh}, c.bgSelected.u32(), m.radiusInput);
    else if (hovered) dl->AddRectFilled(p, {p.x + w, p.y + rh}, c.bgHover.u32(), m.radiusInput);
    const float x = p.x + 6.0f + static_cast<float>(depth) * 14.0f;
    const float cy = p.y + rh * 0.5f;
    const bool expanded = e.directory && m_expanded.contains(rel);
    const bool onChevron = e.directory && ImGui::GetIO().MousePos.x < x + 14.0f;
    if (e.directory)
        ui::drawIcon(dl, expanded ? icons::kChevronDown : icons::kChevronRight, {x + 5.0f, cy}, 11.0f,
                     c.textSecondary.u32());
    // Library/ is the editor's per-machine cache: shown, but faint.
    const bool cache = rel == "Library" || rel.rfind("Library/", 0) == 0;
    const float iconX = x + 22.0f;
    if (e.directory) {
        ui::drawIcon(dl, rel.empty() ? icons::kFolderTree : expanded ? icons::kFolderOpen : icons::kFolder, {iconX, cy},
                     m.iconSize - 1.0f, cache ? c.textFaint.u32() : c.iconFolder.u32());
    } else {
        const FileIcon fi = iconFor(e.name);
        if (fi.label) {
            ImFont* mono = fonts().monoMedium;
            const float fs = m.fontCaption - 0.5f;
            const ImVec2 ts = ui::textSize(mono, fs, fi.label);
            ui::drawText(dl, mono, fs, {IM_ROUND(iconX - ts.x * 0.5f), IM_ROUND(cy - ts.y * 0.5f)}, fi.color, fi.label);
        } else {
            ui::drawIcon(dl, fi.icon, {iconX, cy}, m.iconSize - 1.0f, fi.color);
        }
    }
    const float fsz = m.fontUi + 0.5f;
    const ImVec2 ts = ui::textSize(fonts().regular, fsz, e.name);
    const ImU32 textColor = selected ? c.textOnSelected.u32() : cache || hiddenName(e.name) ? c.textMuted.u32()
                                                                                          : c.textPrimary.u32();
    ui::drawText(dl, rel.empty() ? fonts().medium : fonts().regular, fsz, {x + 36.0f, IM_ROUND(cy - ts.y * 0.5f)},
                 textColor, e.name);
    if (hovered && cache && rel == "Library" && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("The editor's cache for this machine: builds, generated files (not version-controlled)");

    if (clicked) {
        if (!rel.empty()) m_selected = rel;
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
        ImGui::Dummy({0.0f, 4.0f});
        ui::text("No files match.", fonts().regular, m.fontUi, c.textMuted.u32());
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
    if (!rel.empty()) m_selected = rel;
    if (!directory && ui::menuItem("Open") && ctx.openFile) ctx.openFile(abs.string());
    if (directory && ui::menuItem(m_expanded.contains(rel) ? "Collapse" : "Expand")) {
        if (m_expanded.contains(rel)) m_expanded.erase(rel);
        else m_expanded.insert(rel);
    }
#if defined(__APPLE__)
    const char* revealLabel = "Show in Finder";
#else
    const char* revealLabel = "Show in Explorer";
#endif
    if (ui::menuItem(revealLabel) && ctx.revealFile) ctx.revealFile(abs.string());
    ui::menuSeparator();
    if (ui::menuItem("Copy Path")) ImGui::SetClipboardText(abs.string().c_str());
    if (ui::menuItem("Copy Relative Path")) ImGui::SetClipboardText((rel.empty() ? "." : rel).c_str());
    ui::endPopup();
}

} // namespace ayana::editor
