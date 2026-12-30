#pragma once

#include "../code/CodeBuffer.h"
#include "Panel.h"

#include <filesystem>
#include <memory>
#include <set>
#include <utility>
#include <string>
#include <vector>

namespace ayana::editor {

// The Code panel (TODO 8.1, D-418): scripts and other text files, written without leaving the editor. Each open file has its own undo;
// saving one is a step in the editor's.
class CodePanel final : public Panel {
public:
    CodePanel();
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return {{320.0f, 200.0f}, {FLT_MAX, FLT_MAX}}; }

    static bool canOpen(const std::filesystem::path& file); // a text of a size that can be written in
    // Opens a file, or shows it when it's open. Lines and columns from 1; 0: where it was. False when it can't be read.
    bool openFile(const std::filesystem::path& file, u32 line = 0, u32 column = 0);
    void closeAll();                         // what isn't saved is gone
    std::vector<std::string> unsaved() const; // the names of the files that have changes
    bool saveAll(EditorContext& ctx);         // false when one couldn't be written

    void moved(const std::filesystem::path& from, const std::filesystem::path& to); // a file, or a folder with files that are open
    std::vector<std::pair<std::filesystem::path, std::string>> changes() const;     // every file with changes, and its text here
    void restore(const std::filesystem::path& file, const std::string& text);       // opens it with this text, not saved

    // For scripted checks.
    const CodeBuffer* buffer() const { return m_shown < m_files.size() ? &m_files[m_shown]->text : nullptr; }
    usize files() const { return m_files.size(); }
    bool gone() const { return m_shown < m_files.size() && m_files[m_shown]->gone; }
    usize folded() const { return m_shown < m_files.size() ? m_files[m_shown]->folded.size() : 0; }

private:
    struct File {
        std::filesystem::path path;
        std::string name;
        CodeBuffer text;
        CodeColors colors;
        std::string onDisk;                      // as it was read or written last
        std::filesystem::file_time_type written; // and when
        bool conflict = false;                   // changed on disk while there were changes here
        bool gone = false;
        std::set<int> folded;  // lines whose block isn't shown
        std::vector<int> rows; // the lines that are shown, when some are folded; else empty
        int longest = 0;       // the longest line, in letters
        ImVec2 scroll{};
        bool scrollBack = false; // to `scroll`, it's shown again
        bool reveal = false;     // the cursor has to come into view
        bool center = false;     // in the middle
    };

    File* shown() { return m_shown < m_files.size() ? m_files[m_shown].get() : nullptr; }
    bool save(EditorContext& ctx, File& f);
    void askClose(usize i);
    void close(usize i);
    void show(usize i);
    void followDisk();
    void drawTabs(EditorContext& ctx);
    void drawConflict(EditorContext& ctx, File& f);
    void drawFind(File& f);
    void drawText(EditorContext& ctx, File& f, ImVec2 size);
    void drawFoot(File& f);
    void drawCloseDialog(EditorContext& ctx);
    void drawNew(EditorContext& ctx); // the menu of the "+"
    void create(EditorContext& ctx, CodeLanguage language);
    void keys(EditorContext& ctx, File& f, int pageLines);
    void find(File& f, bool back, bool stay = false); // the next place, or the one before; stay: the one here counts
    void openFind(File& f, bool replace);
    void changed(File& f); // after anything that may have changed the text or the cursors
    void unfold(File& f, int line);
    void rebuildRows(File& f);

    std::vector<std::unique_ptr<File>> m_files;
    usize m_shown = 0;
    bool m_focusText = false, m_revealTab = false;
    double m_checked = 0.0, m_typed = 0.0; // when the disk was looked at, and when something was done here: the cursor doesn't blink then

    bool m_finding = false, m_replacing = false, m_focusFind = false;
    CodeBuffer::Find m_find;
    std::string m_with;
    std::vector<CodeRange> m_found;
    u64 m_foundIn = 0; // the state of the text they were found in
    const File* m_foundOf = nullptr;

    enum class Drag : u8 { None, Letters, Words, Lines } m_drag = Drag::None;
    CodeRange m_dragFrom;
    usize m_closing = SIZE_MAX;
    bool m_askClose = false;
    char m_goTo[16] = {};
    char m_newName[64] = {};
};

} // namespace ayana::editor
