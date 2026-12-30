#pragma once

#include "../code/CodeBuffer.h"
#include "../code/CodeHelp.h"
#include "Panel.h"

#include <algorithm>
#include <filesystem>
#include <functional>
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
    bool isWrong(std::string_view what) const { // something is said about it
        return m_shown < m_files.size() && std::ranges::any_of(m_files[m_shown]->problems, [&](const CodeProblem& p) { return p.message.find(what) != std::string::npos; });
    }
    usize problems() const { return m_shown < m_files.size() ? m_files[m_shown]->problems.size() : 0; }
    std::vector<std::string> offered() const; // the names in the list, the best first
    const std::vector<std::string>& pickedNames() const { return m_pickNames; } // what the box at the top lists
    const std::string& tip() const { return m_call.title; } // what the call takes that's being written
    const std::string& about() const { return m_hover.title; }
    bool helping() const { return m_help.busy(); }
    std::filesystem::path shownFile() const { return m_shown < m_files.size() ? m_files[m_shown]->path : std::filesystem::path(); }
    float scroll() const { return m_shown < m_files.size() ? m_files[m_shown]->scroll.y : 0.0f; }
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
        float row = 0.0f, scrollMost = 0.0f; // how high a line is, and how far the text can be scrolled
        float pad = 0.0f;        // above the first line
        bool languageChosen = false; // in the list, and not from the name
        bool readOnly = false;   // the engine's own, shown because a name in a script leads there
        std::vector<CodeProblem> problems;
        u64 asked = 0; // the state of the text that was looked through, or is
    };

    // --- Help while writing (TODO 8.2, D-420; CodePanelHelp.cpp) ---
    struct Offers { // the list at the cursor
        bool open = false, names = false; // names: of the project's own things, inside a text
        CodePos from;                     // where what's typed begins
        std::vector<CodeOffer> all;
        std::vector<usize> shown; // those that fit what's typed, the best first
        std::string typed;
        int chosen = 0;
        bool follow = false; // the chosen one comes into view
    };
    struct Call { // the one the cursor is in
        std::string title, doc;
        std::vector<std::pair<int, int>> params;
        int param = -1;
        CodePos at;
    };
    struct Hover {
        std::string title, doc;
        CodePos at{-1, 0};  // the letter under the mouse
        double since = 0.0; // it's there
        bool asked = false;
    };
    void setUpHelp(EditorContext& ctx);
    void ask(File& f, CodeQuestion::Ask what, CodePos at);
    void takeAnswers(EditorContext& ctx);
    void typedForHelp(EditorContext& ctx, File& f, const std::string& typed, bool moved); // after each key
    void openOffers(EditorContext& ctx, File& f, bool wanted);
    void sortOffers(File& f);
    bool offerKeys(File& f); // true: the list took the key
    void accept(File& f, usize which);
    void closeHelp();
    void goToPlace(EditorContext& ctx, const CodeAnswer& a);
    void nextProblem(File& f);
    void drawOffers(File& f, ImVec2 at, float row);
    void drawCall(ImVec2 at, float row);
    void drawHover(File& f, CodePos under, bool over);
    CodeHelp m_help;
    CodeNames m_names;
    Offers m_offers;
    Call m_call;
    Hover m_hover;
    std::string m_helpNote; // what the last question had for an answer, when it wasn't found
    double m_helpNoteUntil = 0.0;
    bool m_offersFocused = false;

    File* shown() { return m_shown < m_files.size() ? m_files[m_shown].get() : nullptr; }
    bool save(EditorContext& ctx, File& f);
    void askClose(usize i);
    void close(usize i);
    void show(usize i);
    void followDisk();
    void drawTabs(EditorContext& ctx);
    void drawConflict(EditorContext& ctx, File& f);
    void drawText(EditorContext& ctx, File& f, ImVec2 size);

    // --- The foot, what its buttons open, and finding (TODO 8.9, D-421; CodePanelBar.cpp) ---
    enum class Pick : u8 { Line, Indent, Ends, Language, Problems };
    struct PickRow {
        std::string name, detail;
        bool on = false, can = true, line = false; // in use now; can be chosen; a line above it
        std::function<void()> run;
        int problem = 0; // 1: a warning, 2: an error
    };
    void drawFoot(File& f);
    void openPick(File& f, Pick what);
    std::vector<PickRow> pickRows(File& f);
    void drawPick(File& f, ImVec2 min, ImVec2 max); // the text's corners
    void drawFind(File& f, ImVec2 min, ImVec2 max);
    float findHeight() const;
    bool placeFrom(const File& f, std::string_view typed, CodePos& to) const;
    void goTo(File& f, CodePos to);
    void setLanguage(File& f, CodeLanguage language, bool chosen);
    CodeLanguage languageForHelp(const File& f) const;
    static int widthOf(std::string_view line, int tab); // in letters

    // --- The map, and the size of the letters (D-422; CodePanelMap.cpp) ---
    float mapWidth(const EditorContext& ctx, float room) const;
    void drawMap(EditorContext& ctx, File& f, ImVec2 min, ImVec2 max);
    void setTextSize(EditorContext& ctx, float size);
    static Color tokenColor(CodeToken t);
    float m_mapHeldAt = 0.0f, m_mapHeldFrom = 0.0f; // where the mouse went down on it, and what was in view then
    float m_turned = 0.0f;                          // the wheel, less than a step

    Pick m_pick = Pick::Line;
    bool m_pickOpens = false;
    std::string m_pickText;
    int m_pickChosen = -1;
    std::vector<std::string> m_pickNames;

    void drawCloseDialog(EditorContext& ctx);
    void drawNew(EditorContext& ctx); // the menu of the "+"
    void create(EditorContext& ctx, CodeLanguage language);
    bool keys(EditorContext& ctx, File& f, int pageLines, std::string& typed); // true: something was done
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
    char m_newName[64] = {};
};

} // namespace ayana::editor
