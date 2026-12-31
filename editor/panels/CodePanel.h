#pragma once

#include "../code/CodeBuffer.h"
#include "../code/CodeHelp.h"
#include "../code/CodeSearch.h"
#include "assist/Proposal.h"
#include "assist/ScriptHelp.h"
#include "Panel.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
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

    void openSearch(); // in all of the project's scripts, for what's selected
    // A build begins: what the last one said is out of date. `files`: of these alone; none: of the whole language ("C#").
    void building(std::string_view language, const std::vector<std::string>& files = {});
    std::function<std::filesystem::path(const std::string& asset)> pathOf; // where an asset is on disk

    // --- Assist (TODO 8.4, D-424) ---
    std::function<std::string(const assist::ScriptQuestion&)> askAssist; // why it isn't asked, or ""
    std::function<void(u64 card, bool accept)> onSuggestion;
    struct Suggestion { // a waiting Proposal that changes scripts
        u64 id = 0;
        std::string title;
        std::vector<assist::ScriptChange> changes;
        usize operations = 0; // with those that aren't about a script
    };
    void suggest(Suggestion s, const std::filesystem::path& project); // id 0: there's none
    void canAccept(bool can) { m_canAccept = can; }
    const Suggestion& suggestion() const { return m_suggestion; }
    std::optional<std::string> unsavedText(const std::filesystem::path& file) const; // when there are changes here
    void written(const std::filesystem::path& file, const std::string& text);        // by an accepted Proposal: it's what's here now, saved

    static Color tokenColor(CodeToken t);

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
    bool searching() const { return m_search.wanted || m_search.running.valid(); }
    const CodeFound& foundInAll() const { return m_search.found; }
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
        int lineCount = 0;     // as it was at the last change
        int longest = 0;       // the longest line, in letters
        ImVec2 scroll{};
        bool scrollBack = false; // to `scroll`, it's shown again
        bool reveal = false;     // the cursor has to come into view
        bool center = false;     // in the middle
        float row = 0.0f, scrollMost = 0.0f; // how high a line is, and how far the text can be scrolled
        float pad = 0.0f;        // above the first line
        bool languageChosen = false; // in the list, and not from the name
        bool readOnly = false;   // the engine's own, shown because a name in a script leads there
        bool placed = false;     // whether it's the project's own is known
        std::vector<CodeProblem> checked;  // what's wrong in the text as it is
        std::vector<CodeProblem> problems; // and with it what builds and the running game said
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
    static float textTop(ImFont* font, float size, float middle); // where a line of it goes so that its capitals and digits are in the middle

    // --- The map, and the size of the letters (D-422; CodePanelMap.cpp) ---
    float mapWidth(const EditorContext& ctx, float room) const;
    void drawMap(EditorContext& ctx, File& f, ImVec2 min, ImVec2 max);
    void setTextSize(EditorContext& ctx, float size);
    float m_mapHeldAt = 0.0f, m_mapHeldFrom = 0.0f; // where the mouse went down on it, and what was in view then
    float m_turned = 0.0f;                          // the wheel, less than a step

    // --- Finding in all scripts, and what builds and the running game say (TODO 8.3, D-423; CodePanelSearch.cpp) ---
    struct Report {
        std::filesystem::path file;
        int line = 0, column = -1; // -1: only the line is known
        std::string message;
        bool error = true;
        bool operator==(const Report&) const = default;
    };
    void takeReports();                                       // from the Console's messages
    void followReports(const File& f, int line, int lines);   // from `line` on the text changed, and has so many lines more
    void mixProblems(File& f);
    std::vector<Report> m_reports;
    u64 m_reportsUntil = 0;
    bool m_mix = true; // the shown file's problems are to be put together again

    struct Search {
        ~Search();
        bool open = false;
        int focus = 0; // for so many frames: the panel coming to the front takes the keyboard too
        CodeBuffer::Find what;
        float share = 0.38f; // of the panel's height
        bool wanted = false; // once `when` has come
        double when = 0.0;
        u64 assets = 0;      // the assets' version it was searched at
        int chosen = 0;
        CodeFound found;
        std::string asked, foundText;
        std::atomic<bool> stop = false;
        std::future<CodeFound> running;
    } m_search;
    void searchAgain(double wait);
    void runSearch(EditorContext& ctx);
    void goToHit(EditorContext& ctx, const CodeHits& hits, const CodeHit& hit);
    float searchHeight(float room) const;
    void drawSearch(EditorContext& ctx, float high);
    static void drawLogo(ImDrawList* dl, const std::string& name, ImVec2 center); // the kind of file, as a picture
    static bool codeInput(const char* id, std::string& value, const char* hint, float wide, ImFont* font);

    // --- Assist (CodePanelAssist.cpp) ---
    void askAbout(EditorContext& ctx, File& f, assist::ScriptQuestion::Ask what, int line, bool selection);
    const CodeProblem* problemOn(const File& f, int line) const; // the worst one
    void drawAskButtons(EditorContext& ctx, File& f, ImVec2 at, float row); // behind a line with a mistake
    void drawTextMenu(EditorContext& ctx, File& f, CodePos under);
    void drawSuggestion(File& f); // above the text
    Suggestion m_suggestion;
    std::filesystem::path m_suggestionRoot;
    bool m_canAccept = true;
    CodePos m_menuAt;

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
