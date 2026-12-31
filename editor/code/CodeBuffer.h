#pragma once

#include "CodeSyntax.h"

#include <compare>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A file being written in the code editor (TODO 8.1, D-418): its lines, the cursors, and its own undo. It doesn't draw.
namespace ayana::editor {

struct CodePos {
    int line = 0, column = 0; // the column in bytes, always where a letter begins
    auto operator<=>(const CodePos&) const = default;
};
struct CodeRange {
    CodePos from, to;
    bool empty() const { return from == to; }
    bool operator==(const CodeRange&) const = default;
};
struct CodeCursor {
    CodePos anchor, head; // the selection is between them; the head is where one types
    int wanted = -1;      // the letter it tries to be over, going up and down past short lines
    CodeRange range() const { return anchor < head ? CodeRange{anchor, head} : CodeRange{head, anchor}; }
    bool selects() const { return anchor != head; }
    bool operator==(const CodeCursor& o) const { return anchor == o.anchor && head == o.head; }
};

class CodeBuffer {
public:
    // The whole file as it's on disk: how its lines end and a mark at its start are kept. Forgets the undo.
    void open(std::string_view file, CodeLanguage language);
    std::string file() const; // to be written to disk
    // What it is on disk now, changed by something else: one undo step, and the cursors stay where they can.
    void replaceAll(std::string_view file);

    CodeLanguage language() const { return m_language; }
    void setLanguage(CodeLanguage language) { m_language = language; }
    const std::vector<std::string>& lines() const { return m_lines; }
    std::string text(CodeRange range) const; // with "\n"
    CodePos end() const;
    bool dirty() const { return m_state != m_saved; }
    void setSaved() { m_saved = m_state; }
    u64 state() const { return m_state; } // another number after each change
    std::optional<int> takeChanged();     // the first line that isn't what it was, since the last call

    // --- Cursors: always one or more, in order, none inside another ---
    const std::vector<CodeCursor>& cursors() const { return m_cursors; }
    const CodeCursor& main() const { return m_cursors[m_main]; } // the last one placed: what the view follows
    void setCursor(CodePos head, bool keepAnchor = false);       // one alone. keepAnchor: selects up to there
    void select(CodeRange range);
    void addCursor(CodePos at);
    void addCursorBeside(int lines); // one more above (-1) or below (1)
    void oneCursor();                // the main one alone; then without its selection
    void selectAll();
    void selectWord(CodePos at);
    void selectLine(int line);
    // The word under the cursor; when one is selected already, also the next place where it is.
    void selectNext();

    enum class Step : u8 { Letter, Word, Line, Page, File };
    // back: left or up. Line, Page: up and down. File: to its start or end.
    void move(Step step, bool back, bool select, int pageLines = 20);
    void home(bool select); // the line's first letter; there already: its start
    void lineEnd(bool select);

    // --- Changes: each is one undo step; letters typed one after another are one together ---
    void type(std::string_view text); // as typed: closes brackets, and moves "}" and "end" out
    void paste(std::string_view text); // as many lines as cursors: a line each
    void newLine();
    void erase(Step step, bool back); // the selection, or what `step` reaches: Letter, Word or Line (to its start or end)
    void tab(bool back);              // selected lines further in or out; without: spaces up to the next stop
    void toggleComment();
    void moveLines(bool up);
    void copyLines(); // each cursor's, below
    void deleteLines();
    std::string copy() const; // the selections, or the cursor's whole line
    std::string cut();
    void replace(CodeRange range, std::string_view with); // the cursor goes behind it
    bool undo(), redo();
    bool canUndo() const { return m_done > 0; }
    bool canRedo() const { return m_done < m_steps.size(); }

    // --- How the file is written ---
    bool crlf() const { return m_crlf; } // its lines end as Windows has it
    void setCrlf(bool crlf);             // one undo step
    bool tabs() const { return m_tabs; } // further in with a tab
    int tabWidth() const { return m_width; }
    void setIndent(bool tabs, int width) { m_tabs = tabs, m_width = width; } // from here on: the text stays
    void detectIndent();                                                      // from the text
    void convertIndent(bool tabs);                                            // the whole text; one undo step
    int trimLineEnds();                                                       // spaces there; one undo step. How many lines had some

    // --- Finding ---
    struct Find {
        std::string text;
        bool matchCase = false, wholeWord = false;
    };
    std::vector<CodeRange> findAll(const Find& find, usize most = 10000) const;
    int replaceEvery(const Find& find, std::string_view with); // one undo step; how many

    // The bracket that belongs with the one at the cursor, or before it: both.
    std::optional<std::pair<CodePos, CodePos>> brackets() const;
    // The last line of what can be folded away under `line`; `line` itself when nothing can.
    int foldEnd(int line) const;
    int indentOf(int line) const; // in columns; a tab goes to the next multiple of the tab's width
    std::string wordAt(CodePos at) const;
    CodePos clamp(CodePos p) const;

private:
    struct Edit {
        CodeRange range;
        std::string text;
    };
    struct Change { // one that was made: at `at`, `removed` became `added`
        CodePos at;
        std::string removed, added;
    };
    struct Done {
        std::vector<Change> changes; // in the order they were made
        std::vector<CodeCursor> before, after;
        u64 stateBefore = 0, stateAfter = 0;
        bool typing = false;
        bool crlfBefore = false, crlfAfter = false;
    };

    CodePos raw(CodeRange range, std::string_view with); // changes the lines; where the new text ends
    // Edits in order that don't overlap, as one step. Gives where each one's text ends, once all are made.
    std::vector<CodePos> apply(std::vector<Edit> edits, bool typing = false);
    void finish(std::vector<CodeCursor> cursors); // the cursors after apply()
    void tidy();                                  // in order, and those that touch become one
    CodePos stepFrom(CodePos p, Step step, bool back) const;
    CodePos vertical(CodeCursor& c, int lines) const;
    int letterOf(CodePos p) const; // how many columns are before it
    CodePos atLetter(int line, int letter) const;
    std::vector<int> cursorLines() const; // each once
    std::string unit() const { return m_tabs ? "\t" : std::string(static_cast<usize>(m_width), ' '); }
    void readFile(std::string_view file, std::vector<std::string>& lines);

    std::vector<std::string> m_lines{std::string()};
    std::vector<CodeCursor> m_cursors{CodeCursor{}};
    usize m_main = 0;
    CodeLanguage m_language = CodeLanguage::Plain;
    std::vector<Done> m_steps;
    usize m_done = 0;
    u64 m_state = 1, m_saved = 1, m_last = 1;
    std::optional<int> m_changed;
    bool m_crlf = false, m_mark = false, m_tabs = false;
    int m_width = 4;
};

} // namespace ayana::editor
