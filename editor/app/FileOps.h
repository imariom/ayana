#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Moving, renaming, deleting and making files by hand, the same in the Assets and FileSystem panels (D-330). The work is
// done by EditorContext::files (EditorApp::installFileOps); every one of them is one undo step.

namespace ayana::editor {

struct EditorContext;

// The questions both panels ask. Each panel has one, drawn in its own window.
class FileDialogs {
public:
    void rename(std::filesystem::path file);
    void remove(std::vector<std::filesystem::path> files);
    void draw(EditorContext& ctx); // at the end of the panel; what was confirmed is done here

private:
    std::filesystem::path m_rename;
    std::vector<std::filesystem::path> m_remove;
    char m_name[256] = {};
    std::string m_error; // why the name can't be used
    bool m_openRename = false, m_openRemove = false;
};

// After an item: drags these files, onto a folder in either panel. Assets also go where one is used (kPayloadAsset).
void dragFiles(EditorContext& ctx, const std::vector<std::filesystem::path>& files);
// After a folder's item: files dropped on it move there, through `later` (the move changes the list being drawn).
void dropFilesInto(EditorContext& ctx, const std::filesystem::path& folder, std::function<void()>& later);

// Inside a scrolling list: scrolls it while something is dragged near its top or bottom.
void scrollWhileDragging();

} // namespace ayana::editor
