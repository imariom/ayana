#pragma once

#include "Panel.h"

#include "../app/FileOps.h"

#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ayana::editor {

// The project folder as it is on disk (like Godot's FileSystem dock): Assets/, Source/ (C++ modules),
// project.ayana, Library/ (the editor's cache), everything. The Assets panel shows only assets; this shows
// every file with an icon for its type. Folders are read when they are expanded and re-read once a second
// while shown. Files are made, renamed, deleted and moved here too (D-331). Double-click opens a file (EditorContext::openFile); `.meta` sidecars and dotfiles are hidden
// unless "Show hidden files" is on.
class FileSystemPanel final : public Panel {
public:
    FileSystemPanel();
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;
    SizeLimits sizeLimits() const override { return {{220.0f, 140.0f}, {FLT_MAX, FLT_MAX}}; }

    // For scripted checks: the rows drawn last frame (paths relative to the project root, "/" separated).
    const std::vector<std::string>& visibleRows() const { return m_visible; }
    const std::string& selected() const { return m_selected; }

    struct Entry {
        std::string name;
        bool directory = false;
    };
    // A folder's entries as listed: folders first, then files, each sorted case-insensitively.
    static std::vector<Entry> list(const std::filesystem::path& dir, bool showHidden);
    // The icon and its color for a file name (folders: kFolder / kFolderOpen). Code files return a short label
    // instead ("C#", "C++", "H", "Lua"), drawn in the language's color.
    struct FileIcon {
        const char* icon = nullptr;
        const char* label = nullptr;
        ImU32 color = 0;
    };
    static FileIcon iconFor(const std::string& name);

private:
    struct Folder {
        std::vector<Entry> entries;
        double scannedAt = -1.0;
    };
    const std::vector<Entry>& entries(const std::filesystem::path& dir, const std::string& key);
    void drawTree(EditorContext& ctx, const std::filesystem::path& dir, const std::string& rel, int depth);
    void drawRow(EditorContext& ctx, const std::filesystem::path& abs, const std::string& rel, const Entry& e, int depth);
    void drawFiltered(EditorContext& ctx, const std::filesystem::path& root);
    void contextMenu(EditorContext& ctx, const std::filesystem::path& abs, const std::string& rel, bool directory);
    void reveal(const std::filesystem::path& root, const std::string& absolutePath);

    std::filesystem::path m_root;
    std::unordered_map<std::string, Folder> m_folders; // by path relative to the root ("" = the root)
    std::unordered_set<std::string> m_expanded{""};
    std::string m_selected;   // relative path: the last one clicked
    std::vector<std::string> m_selection; // and all of them, with it
    std::vector<std::string> m_lastRows;  // the rows of the last frame, for Shift
    void click(const std::string& rel);   // with Shift or Ctrl / Cmd: more than one
    std::vector<std::filesystem::path> selectedFiles(const std::string& with) const; // `with` alone, when it isn't selected
    void create(EditorContext& ctx, const std::filesystem::path& folder, const char* name);
    void panelCommands(EditorContext& ctx);
    FileDialogs m_dialogs;
    std::function<void()> m_later; // what a menu or a drop asked for, once the tree is drawn
    std::string m_scrollTo;   // relative path to scroll into view once
    bool m_showHidden = false;
    char m_filter[128] = {};
    std::vector<std::string> m_visible;
    std::vector<std::pair<std::string, bool>> m_matches; // filter results (rel, directory)
    std::string m_matchesFor;
    double m_matchesAt = -1.0;
};

} // namespace ayana::editor
