#include "CodeBuffer.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iterator>
#include <utility>

namespace ayana::editor {

namespace {

constexpr usize kMostSteps = 2000;

usize at(int i) { return static_cast<usize>(i); }
bool blank(char c) { return c == ' ' || c == '\t'; }
bool inLetter(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; } // a later byte of a letter
int indentBytes(std::string_view line) {
    usize n = 0;
    while (n < line.size() && blank(line[n])) ++n;
    return static_cast<int>(n);
}
bool isBlank(std::string_view line) { return indentBytes(line) == static_cast<int>(line.size()); }

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
char closing(char c) {
    switch (c) {
    case '(': return ')';
    case '[': return ']';
    case '{': return '}';
    case '"': return '"';
    case '\'': return '\'';
    default: return '\0';
    }
}

// Where `p` is after `was` became text that ends at `end`. What was inside goes to the end.
CodePos follow(CodePos p, const CodeRange& was, CodePos end) {
    if (p <= was.from) return p;
    if (p < was.to) return end;
    if (p.line == was.to.line) return {end.line, end.column + p.column - was.to.column};
    return {p.line + end.line - was.to.line, p.column};
}

} // namespace

// --- The file ---

void CodeBuffer::readFile(std::string_view file, std::vector<std::string>& lines) {
    m_mark = file.starts_with("\xEF\xBB\xBF");
    if (m_mark) file.remove_prefix(3);
    lines.clear();
    usize crlf = 0, from = 0;
    while (true) {
        const usize to = file.find('\n', from);
        std::string_view line = file.substr(from, to == std::string_view::npos ? to : to - from);
        if (to != std::string_view::npos && line.ends_with('\r')) {
            ++crlf;
            line.remove_suffix(1);
        }
        lines.emplace_back(line);
        if (to == std::string_view::npos) break;
        from = to + 1;
    }
    m_crlf = lines.size() > 1 && crlf * 2 > lines.size() - 1;
}

void CodeBuffer::open(std::string_view file, CodeLanguage language) {
    m_language = language;
    readFile(file, m_lines);
    m_cursors = {CodeCursor{}};
    m_main = 0;
    m_steps.clear();
    m_done = 0;
    m_state = m_saved = ++m_last;
    m_changed = 0;
    detectIndent();
}

std::string CodeBuffer::file() const {
    std::string out = m_mark ? "\xEF\xBB\xBF" : "";
    for (usize i = 0; i < m_lines.size(); ++i) {
        if (i > 0) out += m_crlf ? "\r\n" : "\n";
        out += m_lines[i];
    }
    return out;
}

void CodeBuffer::replaceAll(std::string_view file) {
    std::vector<std::string> now;
    const bool crlf = m_crlf;
    readFile(file, now);
    if (now == m_lines) return;
    // Only the lines between the first and the last that differ: the cursors elsewhere stay on their words.
    usize head = 0, tail = 0;
    const usize least = std::min(now.size(), m_lines.size());
    while (head < least && now[head] == m_lines[head]) ++head;
    while (tail < least - head && now[now.size() - 1 - tail] == m_lines[m_lines.size() - 1 - tail]) ++tail;
    const auto part = [&](const std::vector<std::string>& lines) {
        std::string s;
        for (usize i = head; i < lines.size() - tail; ++i) s += lines[i] + "\n";
        return s;
    };
    std::string with = part(now);
    CodeRange range{{static_cast<int>(head), 0}, {static_cast<int>(m_lines.size() - tail), 0}};
    if (tail == 0) { // up to the end, which has no line after it
        range.to = end();
        if (!with.empty()) with.pop_back();
        if (head == m_lines.size() || head == now.size()) { // lines only added, or only taken away
            const int last = static_cast<int>(head) - 1;
            range.from = {last, static_cast<int>(m_lines[at(last)].size())};
            if (head < now.size()) with.insert(0, "\n");
        }
    }
    std::vector<CodeCursor> cursors = m_cursors;
    const CodePos ends = apply({{range, std::move(with)}}).front();
    m_steps.back().crlfBefore = crlf;
    for (CodeCursor& c : cursors) c = {follow(c.anchor, range, ends), follow(c.head, range, ends)};
    finish(std::move(cursors));
}

void CodeBuffer::setCrlf(bool crlf) {
    if (crlf == m_crlf) return;
    apply({});
    m_steps.back().crlfAfter = m_crlf = crlf;
    finish(m_cursors);
}

// The lines' starts, in spaces or in tabs, as wide as they were.
void CodeBuffer::convertIndent(bool tabs) {
    m_tabs = tabs;
    std::vector<Edit> edits;
    std::vector<CodeCursor> cursors = m_cursors;
    for (int i = 0; i < static_cast<int>(m_lines.size()); ++i) {
        const int n = indentBytes(m_lines[at(i)]), wide = indentOf(i);
        const std::string put = tabs ? std::string(at(wide / m_width), '\t') + std::string(at(wide % m_width), ' ') : std::string(at(wide), ' ');
        if (std::string_view(m_lines[at(i)]).substr(0, at(n)) == put) continue;
        for (CodeCursor& k : cursors)
            for (CodePos* p : {&k.anchor, &k.head})
                if (p->line == i) p->column = p->column >= n ? p->column - n + static_cast<int>(put.size()) : std::min(p->column, static_cast<int>(put.size()));
        edits.push_back({{{i, 0}, {i, n}}, put});
    }
    if (edits.empty()) return;
    apply(std::move(edits));
    finish(std::move(cursors));
}

int CodeBuffer::trimLineEnds() {
    std::vector<Edit> edits;
    std::vector<CodeCursor> cursors = m_cursors;
    for (int i = 0; i < static_cast<int>(m_lines.size()); ++i) {
        const std::string& line = m_lines[at(i)];
        int n = static_cast<int>(line.size());
        while (n > 0 && blank(line[at(n - 1)])) --n;
        if (n == static_cast<int>(line.size())) continue;
        for (CodeCursor& k : cursors)
            for (CodePos* p : {&k.anchor, &k.head})
                if (p->line == i) p->column = std::min(p->column, n);
        edits.push_back({{{i, n}, {i, static_cast<int>(line.size())}}, ""});
    }
    if (edits.empty()) return 0;
    const int lines = static_cast<int>(edits.size());
    apply(std::move(edits));
    finish(std::move(cursors));
    return lines;
}

void CodeBuffer::detectIndent() {
    m_tabs = false;
    m_width = 4;
    int tabs = 0, spaces = 0, two = 0, four = 0, before = 0;
    for (const std::string& line : m_lines) {
        if (isBlank(line)) continue;
        const int n = indentBytes(line);
        if (n > 0 && line[0] == '\t') ++tabs;
        else if (n > 0) ++spaces;
        if (n == 0 || line[0] == ' ') {
            two += n - before == 2;
            four += n - before == 4;
            before = n;
        }
    }
    m_tabs = tabs > spaces;
    if (!m_tabs && two > four) m_width = 2;
}

CodePos CodeBuffer::end() const { return {static_cast<int>(m_lines.size()) - 1, static_cast<int>(m_lines.back().size())}; }

CodePos CodeBuffer::clamp(CodePos p) const {
    if (p.line < 0) return {};
    if (p.line >= static_cast<int>(m_lines.size())) return end();
    const std::string& line = m_lines[at(p.line)];
    p.column = std::clamp(p.column, 0, static_cast<int>(line.size()));
    while (p.column > 0 && p.column < static_cast<int>(line.size()) && inLetter(line[at(p.column)])) --p.column;
    return p;
}

std::string CodeBuffer::text(CodeRange r) const {
    if (r.from.line == r.to.line) return m_lines[at(r.from.line)].substr(at(r.from.column), at(r.to.column - r.from.column));
    std::string out = m_lines[at(r.from.line)].substr(at(r.from.column));
    for (int i = r.from.line + 1; i < r.to.line; ++i) out += "\n" + m_lines[at(i)];
    return out + "\n" + m_lines[at(r.to.line)].substr(0, at(r.to.column));
}

std::optional<int> CodeBuffer::takeChanged() { return std::exchange(m_changed, std::nullopt); }

// --- Changes ---

CodePos CodeBuffer::raw(CodeRange r, std::string_view with) {
    m_changed = std::min(m_changed.value_or(r.from.line), r.from.line);
    const std::string tail = m_lines[at(r.to.line)].substr(at(r.to.column));
    std::string& first = m_lines[at(r.from.line)];
    first.resize(at(r.from.column));
    std::vector<std::string> more;
    usize from = 0, nl;
    while ((nl = with.find('\n', from)) != std::string_view::npos) {
        const std::string_view part = with.substr(from, nl - from);
        if (from == 0) first += part;
        else more.emplace_back(part);
        from = nl + 1;
    }
    CodePos ends;
    if (from == 0) {
        first += with;
        ends = {r.from.line, static_cast<int>(first.size())};
        first += tail;
    } else {
        more.emplace_back(with.substr(from));
        ends = {r.from.line + static_cast<int>(more.size()), static_cast<int>(more.back().size())};
        more.back() += tail;
    }
    // Lines that are there already are reused: a change to one line of a long file moves nothing.
    const auto begin = m_lines.begin() + r.from.line + 1;
    const usize old = at(r.to.line - r.from.line), same = std::min(old, more.size());
    std::move(more.begin(), more.begin() + static_cast<std::ptrdiff_t>(same), begin);
    if (old > same) m_lines.erase(begin + static_cast<std::ptrdiff_t>(same), begin + static_cast<std::ptrdiff_t>(old));
    else m_lines.insert(begin + static_cast<std::ptrdiff_t>(same), std::make_move_iterator(more.begin() + static_cast<std::ptrdiff_t>(same)), std::make_move_iterator(more.end()));
    return ends;
}

std::vector<CodePos> CodeBuffer::apply(std::vector<Edit> edits, bool typing) {
    Done done;
    done.before = m_cursors;
    done.stateBefore = m_state;
    done.typing = typing;
    done.crlfBefore = done.crlfAfter = m_crlf;
    std::vector<CodePos> ends(edits.size());
    // From the last to the first, so that the places of those still to come are right.
    for (usize i = edits.size(); i-- > 0;) {
        done.changes.push_back({edits[i].range.from, text(edits[i].range), edits[i].text});
        ends[i] = raw(edits[i].range, edits[i].text);
    }
    // Then where each ended moves with those before it: only the last lines of what's above count, so one pass is enough.
    int lines = 0, line = -1, columns = 0; // how much what's above added; on the old line `line`, columns
    for (usize i = 0; i < edits.size(); ++i) {
        const CodeRange& r = edits[i].range;
        const CodePos own = ends[i];
        ends[i].line += lines;
        if (own.line == r.from.line && r.from.line == line) ends[i].column += columns;
        const int across = ends[i].column - r.to.column;
        lines += own.line - r.to.line;
        line = r.to.line;
        columns = across;
    }
    m_steps.resize(m_done);
    // Letters typed one after another are one step, up to a pause in the word.
    Done* last = m_steps.empty() ? nullptr : &m_steps.back();
    m_state = ++m_last;
    done.stateAfter = m_state;
    const auto starts = [&] { // a new word
        const std::string& now = done.changes.front().added; // typing has one always
        const std::string& was = last->changes.back().added;
        return !now.empty() && !was.empty() && !blank(now.front()) && blank(was.back());
    };
    if (last && typing && last->typing && last->after == done.before && last->stateAfter != m_saved && !starts()) {
        std::ranges::move(done.changes, std::back_inserter(last->changes));
        last->stateAfter = m_state;
    } else {
        m_steps.push_back(std::move(done));
        if (m_steps.size() > kMostSteps) m_steps.erase(m_steps.begin());
    }
    m_done = m_steps.size();
    return ends;
}

void CodeBuffer::finish(std::vector<CodeCursor> cursors) {
    m_cursors = std::move(cursors);
    m_main = std::min(m_main, m_cursors.size() - 1);
    tidy();
    if (m_done > 0) m_steps[m_done - 1].after = m_cursors;
}

bool CodeBuffer::undo() {
    if (!canUndo()) return false;
    const Done& d = m_steps[--m_done];
    for (usize i = d.changes.size(); i-- > 0;) {
        const Change& c = d.changes[i];
        CodePos to = c.at;
        for (const char x : c.added) to = x == '\n' ? CodePos{to.line + 1, 0} : CodePos{to.line, to.column + 1};
        raw({c.at, to}, c.removed);
    }
    m_state = d.stateBefore;
    m_crlf = d.crlfBefore;
    m_cursors = d.before;
    m_main = m_cursors.size() - 1;
    return true;
}

bool CodeBuffer::redo() {
    if (!canRedo()) return false;
    const Done& d = m_steps[m_done++];
    for (const Change& c : d.changes) {
        CodePos to = c.at;
        for (const char x : c.removed) to = x == '\n' ? CodePos{to.line + 1, 0} : CodePos{to.line, to.column + 1};
        raw({c.at, to}, c.added);
    }
    m_state = d.stateAfter;
    m_crlf = d.crlfAfter;
    m_cursors = d.after;
    m_main = m_cursors.size() - 1;
    return true;
}

void CodeBuffer::type(std::string_view text) {
    if (text.empty()) return;
    const char c = text.size() == 1 ? text[0] : '\0';
    const char close = m_language == CodeLanguage::Plain ? '\0' : closing(c);
    const bool quote = c == '"' || c == '\'';
    const auto nextOf = [&](CodePos p) {
        const std::string& line = m_lines[at(p.line)];
        return at(p.column) < line.size() ? line[at(p.column)] : '\0';
    };
    // A closing one that's there already is stepped over.
    if ((c == ')' || c == ']' || c == '}' || quote) && m_language != CodeLanguage::Plain &&
        std::ranges::all_of(m_cursors, [&](const CodeCursor& k) { return !k.selects() && nextOf(k.head) == c; })) {
        for (CodeCursor& k : m_cursors) k = {{k.head.line, k.head.column + 1}, {k.head.line, k.head.column + 1}};
        return;
    }
    if (close && std::ranges::all_of(m_cursors, [](const CodeCursor& k) { return k.selects(); })) { // around the selection
        std::vector<Edit> edits;
        std::vector<CodeCursor> cursors = m_cursors;
        for (const CodeCursor& k : m_cursors) edits.push_back({k.range(), std::string(1, c) + this->text(k.range()) + close});
        const std::vector<CodeRange> were = [&] {
            std::vector<CodeRange> r;
            for (const CodeCursor& k : m_cursors) r.push_back(k.range());
            return r;
        }();
        const std::vector<CodePos> ends = apply(std::move(edits));
        for (usize i = 0; i < cursors.size(); ++i) {
            const CodePos to{ends[i].line, ends[i].column - 1};
            const CodePos from = were[i].from.line == were[i].to.line ? CodePos{to.line, to.column - (were[i].to.column - were[i].from.column)} : CodePos{to.line - (were[i].to.line - were[i].from.line), were[i].from.column + 1};
            cursors[i] = {from, to};
        }
        finish(std::move(cursors));
        return;
    }
    std::vector<Edit> edits;
    std::vector<int> back; // how far before the text's end the cursor is
    for (const CodeCursor& k : m_cursors) {
        std::string put(text);
        int behind = 0;
        if (close) {
            const CodePos p = k.range().from;
            const char next = nextOf(k.range().to), before = p.column > 0 ? m_lines[at(p.line)][at(p.column - 1)] : '\0';
            const bool room = next == '\0' || blank(next) || next == ')' || next == ']' || next == '}' || next == ',' || next == ';';
            if (room && !(quote && (isWordByte(before) || before == c))) {
                put += close;
                behind = 1;
            }
        }
        edits.push_back({k.range(), std::move(put)});
        back.push_back(behind);
    }
    const std::vector<CodePos> ends = apply(std::move(edits), true);
    std::vector<CodeCursor> cursors;
    for (usize i = 0; i < ends.size(); ++i) {
        const CodePos p{ends[i].line, ends[i].column - back[i]};
        cursors.push_back({p, p});
    }
    finish(std::move(cursors));

    // "}" or "end" just finished, alone on its line: it goes out by one, when it's as far in as the block.
    if (m_cursors.size() != 1) return;
    const CodePos p = main().head;
    const std::string line = m_lines[at(p.line)];
    if (p.column != static_cast<int>(line.size()) || !closesBlock(m_language, line)) return;
    const std::string_view word = std::string_view(line).substr(at(indentBytes(line)));
    const bool whole = closesAlone(m_language, word);
    // "else" that becomes "elseif" has gone out already.
    if (!whole || (word == "elseif")) return;
    int above = p.line - 1;
    while (above >= 0 && isBlank(m_lines[at(above)])) --above;
    if (above < 0) return;
    const int inside = indentOf(above) + (opensBlock(m_language, m_lines[at(above)]) ? m_width : 0);
    const int n = indentBytes(line);
    if (n == 0 || indentOf(p.line) != inside) return;
    const int cut = line[at(n - 1)] == '\t' ? 1 : std::min(n, m_width);
    const CodePos put = apply({{{{p.line, n - cut}, {p.line, n}}, ""}}, true).front();
    const CodePos head{p.line, p.column - cut};
    (void)put;
    finish({{head, head}});
}

void CodeBuffer::paste(std::string_view text) {
    if (text.empty()) return;
    std::string clean(text);
    std::erase(clean, '\r');
    std::vector<std::string> parts;
    if (m_cursors.size() > 1) {
        usize from = 0, nl;
        const std::string_view all = std::string_view(clean).ends_with('\n') ? std::string_view(clean).substr(0, clean.size() - 1) : std::string_view(clean);
        while ((nl = all.find('\n', from)) != std::string_view::npos) {
            parts.emplace_back(all.substr(from, nl - from));
            from = nl + 1;
        }
        parts.emplace_back(all.substr(from));
    }
    std::vector<Edit> edits;
    for (usize i = 0; i < m_cursors.size(); ++i) edits.push_back({m_cursors[i].range(), parts.size() == m_cursors.size() ? parts[i] : clean});
    std::vector<CodeCursor> cursors;
    for (const CodePos p : apply(std::move(edits))) cursors.push_back({p, p});
    finish(std::move(cursors));
}

void CodeBuffer::newLine() {
    std::vector<Edit> edits;
    std::vector<int> up; // columns of the line under the cursor's, when a bracket's other half goes there
    for (const CodeCursor& k : m_cursors) {
        const CodeRange r = k.range();
        const std::string before = m_lines[at(r.from.line)].substr(0, at(r.from.column));
        const std::string after = m_lines[at(r.to.line)].substr(at(r.to.column));
        const std::string indent = before.substr(0, at(indentBytes(before)));
        std::string put = "\n" + indent;
        int below = -1;
        if (opensBlock(m_language, before)) {
            put += unit();
            const usize next = at(indentBytes(after));
            if (next < after.size() && (after[next] == '}' || after[next] == ')' || after[next] == ']')) {
                below = static_cast<int>((indent + unit()).size());
                put += "\n" + indent;
            }
        }
        edits.push_back({r, std::move(put)});
        up.push_back(below);
    }
    const std::vector<CodePos> ends = apply(std::move(edits));
    std::vector<CodeCursor> cursors;
    for (usize i = 0; i < ends.size(); ++i) {
        const CodePos p = up[i] >= 0 ? CodePos{ends[i].line - 1, up[i]} : ends[i];
        cursors.push_back({p, p});
    }
    finish(std::move(cursors));
}

void CodeBuffer::erase(Step step, bool back) {
    std::vector<Edit> edits;
    for (const CodeCursor& k : m_cursors) {
        CodeRange r = k.range();
        if (r.empty()) {
            CodePos to;
            const std::string& line = m_lines[at(k.head.line)];
            if (step == Step::Line) {
                to = back ? CodePos{k.head.line, 0} : CodePos{k.head.line, static_cast<int>(line.size())};
                if (to == k.head) to = stepFrom(k.head, Step::Letter, back);
            } else {
                to = stepFrom(k.head, step, back);
            }
            // Spaces before the first letter go by a whole step in.
            const int n = k.head.column;
            if (step == Step::Letter && back && n > 0 && n <= indentBytes(line) && line[at(n - 1)] == ' ' && !m_tabs) {
                to.column = (n - 1) / m_width * m_width;
                for (int i = to.column; i < n; ++i)
                    if (line[at(i)] != ' ') to.column = n - 1;
            }
            r = to < k.head ? CodeRange{to, k.head} : CodeRange{k.head, to};
            // An empty pair goes together.
            if (step == Step::Letter && back && m_language != CodeLanguage::Plain && n > 0 && at(n) < line.size() && closing(line[at(n - 1)]) == line[at(n)] && closing(line[at(n - 1)]) != '\0') r.to.column = n + 1;
        }
        if (!edits.empty() && r.from < edits.back().range.to) r.from = edits.back().range.to; // two cursors in one word
        if (r.to < r.from) r.to = r.from;
        edits.push_back({r, ""});
    }
    if (std::ranges::all_of(edits, [](const Edit& e) { return e.range.empty(); })) return;
    std::vector<CodeCursor> cursors;
    for (const CodePos p : apply(std::move(edits))) cursors.push_back({p, p});
    finish(std::move(cursors));
}

std::vector<int> CodeBuffer::cursorLines() const {
    std::vector<int> lines;
    for (const CodeCursor& k : m_cursors) {
        const CodeRange r = k.range();
        // A selection that ends where a line begins doesn't have that line.
        const int last = r.to.line > r.from.line && r.to.column == 0 ? r.to.line - 1 : r.to.line;
        for (int i = r.from.line; i <= last; ++i)
            if (lines.empty() || lines.back() < i) lines.push_back(i);
    }
    return lines;
}

void CodeBuffer::tab(bool back) {
    const bool lines = back || std::ranges::any_of(m_cursors, [](const CodeCursor& k) { return k.anchor.line != k.head.line; });
    std::vector<Edit> edits;
    if (!lines) {
        for (const CodeCursor& k : m_cursors) {
            const CodePos p = k.range().from;
            edits.push_back({k.range(), m_tabs ? "\t" : std::string(at(m_width - letterOf(p) % m_width), ' ')});
        }
        std::vector<CodeCursor> cursors;
        for (const CodePos p : apply(std::move(edits))) cursors.push_back({p, p});
        finish(std::move(cursors));
        return;
    }
    std::vector<std::pair<int, int>> moved; // line, bytes
    for (const int i : cursorLines()) {
        const std::string& line = m_lines[at(i)];
        if (!back) {
            if (isBlank(line)) continue;
            edits.push_back({{{i, 0}, {i, 0}}, unit()});
            moved.emplace_back(i, static_cast<int>(unit().size()));
            continue;
        }
        const int n = indentBytes(line);
        int cut = 0, columns = 0;
        while (cut < n && columns < m_width) columns += line[at(cut++)] == '\t' ? m_width : 1;
        if (cut == 0) continue;
        edits.push_back({{{i, 0}, {i, cut}}, ""});
        moved.emplace_back(i, -cut);
    }
    if (edits.empty()) return;
    std::vector<CodeCursor> cursors = m_cursors;
    apply(std::move(edits));
    for (CodeCursor& k : cursors)
        for (CodePos* p : {&k.anchor, &k.head})
            for (const auto& [line, by] : moved)
                if (p->line == line && (p->column > 0 || !k.selects())) p->column = std::max(0, p->column + by);
    finish(std::move(cursors));
}

void CodeBuffer::toggleComment() {
    const std::string mark = lineComment(m_language);
    if (mark.empty()) return;
    std::vector<int> lines = cursorLines();
    if (lines.size() > 1) std::erase_if(lines, [this](int i) { return isBlank(m_lines[at(i)]); });
    if (lines.empty()) return;
    const auto body = [&](int i) { return std::string_view(m_lines[at(i)]).substr(at(indentBytes(m_lines[at(i)]))); };
    const bool off = std::ranges::all_of(lines, [&](int i) { return body(i).starts_with(mark); });
    int least = INT32_MAX;
    for (const int i : lines) least = std::min(least, indentBytes(m_lines[at(i)]));
    std::vector<Edit> edits;
    std::vector<CodeRange> changed;
    for (const int i : lines) {
        if (off) {
            const int n = indentBytes(m_lines[at(i)]), size = static_cast<int>(mark.size()) + (body(i).substr(mark.size()).starts_with(' ') ? 1 : 0);
            edits.push_back({{{i, n}, {i, n + size}}, ""});
        } else {
            edits.push_back({{{i, least}, {i, least}}, mark + " "});
        }
        changed.push_back(edits.back().range);
    }
    std::vector<CodeCursor> cursors = m_cursors;
    apply(std::move(edits));
    const int put = off ? 0 : static_cast<int>(mark.size()) + 1;
    for (CodeCursor& k : cursors)
        for (CodePos* p : {&k.anchor, &k.head})
            for (const CodeRange& r : changed)
                if (p->line == r.from.line && p->column >= r.from.column && !(k.selects() && p->column == r.from.column && !off)) p->column = std::max(r.from.column, p->column - (r.to.column - r.from.column)) + put;
    finish(std::move(cursors));
}

void CodeBuffer::moveLines(bool up) {
    const std::vector<int> lines = cursorLines();
    if (up ? lines.front() == 0 : lines.back() == static_cast<int>(m_lines.size()) - 1) return;
    std::vector<Edit> edits;
    for (usize i = 0; i < lines.size();) { // each run of lines trades places with the line beside it
        usize j = i;
        while (j + 1 < lines.size() && lines[j + 1] == lines[j] + 1) ++j;
        const int first = lines[i], last = lines[j];
        const auto whole = [&](int a, int b) { return CodeRange{{a, 0}, {b, static_cast<int>(m_lines[at(b)].size())}}; };
        const std::string block = text(whole(first, last));
        if (up) edits.push_back({whole(first - 1, last), block + "\n" + m_lines[at(first - 1)]});
        else edits.push_back({whole(first, last + 1), m_lines[at(last + 1)] + "\n" + block});
        i = j + 1;
    }
    // Two runs with one line between them want the same line.
    for (usize i = 1; i < edits.size(); ++i)
        if (edits[i].range.from.line <= edits[i - 1].range.to.line) return;
    std::vector<CodeCursor> cursors = m_cursors;
    apply(std::move(edits));
    for (CodeCursor& k : cursors)
        for (CodePos* p : {&k.anchor, &k.head}) *p = clamp({p->line + (up ? -1 : 1), p->column});
    finish(std::move(cursors));
}

void CodeBuffer::copyLines() {
    std::vector<Edit> edits;
    const std::vector<int> lines = cursorLines();
    for (const int i : lines) {
        // A run of lines is copied together, behind its last.
        if (!edits.empty() && edits.back().range.from.line == i - 1) {
            const CodePos p{i, static_cast<int>(m_lines[at(i)].size())};
            edits.back() = {{p, p}, edits.back().text + "\n" + m_lines[at(i)]};
        } else {
            const CodePos p{i, static_cast<int>(m_lines[at(i)].size())};
            edits.push_back({{p, p}, "\n" + m_lines[at(i)]});
        }
    }
    std::vector<CodeCursor> cursors = m_cursors;
    apply(std::move(edits));
    // The cursors go to the copies: past every line copied up to theirs.
    for (CodeCursor& k : cursors)
        for (CodePos* p : {&k.anchor, &k.head}) {
            int by = 0;
            for (usize i = 0; i < lines.size();) {
                usize j = i;
                while (j + 1 < lines.size() && lines[j + 1] == lines[j] + 1) ++j;
                if (lines[i] <= p->line) by += static_cast<int>(j - i) + 1;
                i = j + 1;
            }
            p->line += by;
        }
    finish(std::move(cursors));
}

void CodeBuffer::deleteLines() {
    std::vector<Edit> edits;
    const std::vector<int> lines = cursorLines();
    for (usize i = 0; i < lines.size();) {
        usize j = i;
        while (j + 1 < lines.size() && lines[j + 1] == lines[j] + 1) ++j;
        CodeRange r{{lines[i], 0}, {lines[j] + 1, 0}};
        if (lines[j] + 1 == static_cast<int>(m_lines.size())) { // the last one: with the line end before it
            r.to = end();
            if (lines[i] > 0) r.from = {lines[i] - 1, static_cast<int>(m_lines[at(lines[i] - 1)].size())};
        }
        edits.push_back({r, ""});
        i = j + 1;
    }
    std::vector<CodeCursor> cursors;
    for (const CodePos p : apply(std::move(edits))) cursors.push_back({{p.line, 0}, {p.line, 0}});
    finish(std::move(cursors));
}

std::string CodeBuffer::copy() const {
    std::string out;
    const bool any = std::ranges::any_of(m_cursors, [](const CodeCursor& k) { return k.selects(); });
    if (!any) {
        for (const int i : cursorLines()) out += m_lines[at(i)] + "\n";
        return out;
    }
    for (const CodeCursor& k : m_cursors) {
        if (!k.selects()) continue;
        if (!out.empty()) out += "\n";
        out += text(k.range());
    }
    return out;
}

std::string CodeBuffer::cut() {
    std::string out = copy();
    if (std::ranges::any_of(m_cursors, [](const CodeCursor& k) { return k.selects(); })) {
        std::vector<Edit> edits;
        for (const CodeCursor& k : m_cursors) edits.push_back({k.range(), ""});
        std::vector<CodeCursor> cursors;
        for (const CodePos p : apply(std::move(edits))) cursors.push_back({p, p});
        finish(std::move(cursors));
    } else {
        deleteLines();
    }
    return out;
}

void CodeBuffer::replace(CodeRange range, std::string_view with) {
    range = {clamp(range.from), clamp(range.to)};
    const CodePos p = apply({{range, std::string(with)}}).front();
    finish({{p, p}});
}

// --- Cursors ---

void CodeBuffer::tidy() {
    const CodeCursor mine = m_cursors[m_main];
    std::ranges::sort(m_cursors, [](const CodeCursor& a, const CodeCursor& b) { return a.range().from < b.range().from; });
    std::vector<CodeCursor> kept;
    for (const CodeCursor& k : m_cursors) {
        if (!kept.empty()) {
            const CodeRange was = kept.back().range(), now = k.range();
            if (now.from < was.to || now.from == was.from || (now.from == was.to && (now.empty() || was.empty()))) {
                const CodeRange both{was.from, std::max(was.to, now.to)};
                const bool back = kept.back().head < kept.back().anchor || k.head < k.anchor;
                kept.back() = back ? CodeCursor{both.to, both.from} : CodeCursor{both.from, both.to};
                continue;
            }
        }
        kept.push_back(k);
    }
    m_cursors = std::move(kept);
    m_main = 0;
    for (usize i = 0; i < m_cursors.size(); ++i)
        if (m_cursors[i].range().from <= mine.head && mine.head <= m_cursors[i].range().to) m_main = i;
}

void CodeBuffer::setCursor(CodePos head, bool keepAnchor) {
    head = clamp(head);
    m_cursors = {{keepAnchor ? main().anchor : head, head}};
    m_main = 0;
}
void CodeBuffer::select(CodeRange r) {
    m_cursors = {{clamp(r.from), clamp(r.to)}};
    m_main = 0;
}
void CodeBuffer::addCursor(CodePos p) {
    p = clamp(p);
    m_cursors.push_back({p, p});
    m_main = m_cursors.size() - 1;
    tidy();
}
void CodeBuffer::addCursorBeside(int lines) {
    CodeCursor from = lines < 0 ? m_cursors.front() : m_cursors.back();
    const int line = from.head.line + lines;
    if (line < 0 || line >= static_cast<int>(m_lines.size())) return;
    const int wanted = from.wanted >= 0 ? from.wanted : letterOf(from.head);
    const CodePos p = atLetter(line, wanted);
    m_cursors.push_back({p, p, wanted});
    m_main = m_cursors.size() - 1;
    tidy();
}
void CodeBuffer::oneCursor() {
    if (m_cursors.size() > 1) m_cursors = {CodeCursor(main())};
    else m_cursors = {{main().head, main().head}};
    m_main = 0;
}
void CodeBuffer::selectAll() { select({{}, end()}); }
void CodeBuffer::selectLine(int line) {
    line = std::clamp(line, 0, static_cast<int>(m_lines.size()) - 1);
    select({{line, 0}, line + 1 < static_cast<int>(m_lines.size()) ? CodePos{line + 1, 0} : end()});
}
void CodeBuffer::selectWord(CodePos p) {
    p = clamp(p);
    const std::string& line = m_lines[at(p.line)];
    int from = p.column, to = p.column;
    while (from > 0 && isWordByte(line[at(from - 1)])) --from;
    while (at(to) < line.size() && isWordByte(line[at(to)])) ++to;
    if (from == to && at(to) < line.size()) ++to;
    select({{p.line, from}, {p.line, to}});
}
std::string CodeBuffer::wordAt(CodePos p) const {
    p = clamp(p);
    const std::string& line = m_lines[at(p.line)];
    int from = p.column, to = p.column;
    while (from > 0 && isWordByte(line[at(from - 1)])) --from;
    while (at(to) < line.size() && isWordByte(line[at(to)])) ++to;
    return line.substr(at(from), at(to - from));
}

void CodeBuffer::selectNext() {
    if (!main().selects()) {
        if (!wordAt(main().head).empty()) {
            const std::vector<CodeCursor> others = m_cursors;
            const usize mine = m_main;
            selectWord(main().head);
            const CodeCursor word = main();
            m_cursors = others;
            m_cursors[mine] = word;
            m_main = mine;
            tidy();
        }
        return;
    }
    const std::string what = text(main().range());
    const std::vector<CodeRange> all = findAll({what, true, false});
    const auto taken = [&](const CodeRange& r) { return std::ranges::any_of(m_cursors, [&](const CodeCursor& k) { return k.range() == r; }); };
    const CodePos from = main().range().to;
    const auto next = std::ranges::find_if(all, [&](const CodeRange& r) { return r.from >= from && !taken(r); });
    const auto found = next != all.end() ? next : std::ranges::find_if(all, [&](const CodeRange& r) { return !taken(r); });
    if (found == all.end()) return;
    m_cursors.push_back({found->from, found->to});
    m_main = m_cursors.size() - 1;
    tidy();
}

int CodeBuffer::letterOf(CodePos p) const {
    int n = 0;
    const std::string& line = m_lines[at(p.line)];
    for (int i = 0; i < p.column; ++i) {
        if (line[at(i)] == '\t') n += m_width - n % m_width;
        else if (!inLetter(line[at(i)])) ++n;
    }
    return n;
}
CodePos CodeBuffer::atLetter(int lineIndex, int letter) const {
    const std::string& line = m_lines[at(lineIndex)];
    int n = 0;
    usize i = 0;
    while (i < line.size()) {
        const int wide = line[i] == '\t' ? m_width - n % m_width : 1;
        if (n + wide > letter) break;
        n += wide;
        ++i;
        while (i < line.size() && inLetter(line[i])) ++i;
    }
    return {lineIndex, static_cast<int>(i)};
}
int CodeBuffer::indentOf(int line) const { return letterOf({line, indentBytes(m_lines[at(line)])}); }

CodePos CodeBuffer::stepFrom(CodePos p, Step step, bool back) const {
    const std::string* line = &m_lines[at(p.line)];
    if (back) {
        if (p.column == 0) return p.line == 0 ? p : CodePos{p.line - 1, static_cast<int>(m_lines[at(p.line - 1)].size())};
        int i = p.column;
        if (step == Step::Word) {
            while (i > 0 && blank((*line)[at(i - 1)])) --i;
            if (i > 0) {
                const bool word = isWordByte((*line)[at(i - 1)]);
                while (i > 0 && !blank((*line)[at(i - 1)]) && isWordByte((*line)[at(i - 1)]) == word) --i;
            }
        } else {
            --i;
            while (i > 0 && inLetter((*line)[at(i)])) --i;
        }
        return {p.line, i};
    }
    const int size = static_cast<int>(line->size());
    if (p.column >= size) return p.line + 1 >= static_cast<int>(m_lines.size()) ? p : CodePos{p.line + 1, 0};
    int i = p.column;
    if (step == Step::Word) {
        while (i < size && blank((*line)[at(i)])) ++i;
        if (i < size) {
            const bool word = isWordByte((*line)[at(i)]);
            while (i < size && !blank((*line)[at(i)]) && isWordByte((*line)[at(i)]) == word) ++i;
        }
    } else {
        ++i;
        while (i < size && inLetter((*line)[at(i)])) ++i;
    }
    return {p.line, i};
}

CodePos CodeBuffer::vertical(CodeCursor& k, int by) const {
    if (k.wanted < 0) k.wanted = letterOf(k.head);
    const int line = k.head.line + by, last = static_cast<int>(m_lines.size()) - 1;
    if (line < 0) return k.head.line == 0 ? CodePos{} : atLetter(0, k.wanted);
    if (line > last) return k.head.line == last ? end() : atLetter(last, k.wanted);
    return atLetter(line, k.wanted);
}

void CodeBuffer::move(Step step, bool back, bool selecting, int pageLines) {
    for (CodeCursor& k : m_cursors) {
        CodePos to;
        const bool across = step == Step::Letter || step == Step::Word;
        if (across) {
            // Without Shift, an arrow goes to the selection's end first.
            to = !selecting && k.selects() && step == Step::Letter ? (back ? k.range().from : k.range().to) : stepFrom(k.head, step, back);
            k.wanted = -1;
        } else if (step == Step::File) {
            to = back ? CodePos{} : end();
            k.wanted = -1;
        } else {
            to = vertical(k, (back ? -1 : 1) * (step == Step::Page ? pageLines : 1));
        }
        k.head = to;
        if (!selecting) k.anchor = to;
    }
    tidy();
}

void CodeBuffer::home(bool selecting) {
    for (CodeCursor& k : m_cursors) {
        const int first = indentBytes(m_lines[at(k.head.line)]);
        k.head.column = k.head.column == first ? 0 : first;
        k.wanted = -1;
        if (!selecting) k.anchor = k.head;
    }
    tidy();
}
void CodeBuffer::lineEnd(bool selecting) {
    for (CodeCursor& k : m_cursors) {
        k.head.column = static_cast<int>(m_lines[at(k.head.line)].size());
        k.wanted = -1;
        if (!selecting) k.anchor = k.head;
    }
    tidy();
}

// --- Finding ---

std::vector<CodeRange> CodeBuffer::findAll(const Find& find, usize most) const {
    std::vector<CodeRange> found;
    if (find.text.empty()) return found;
    if (find.text.find('\n') != std::string::npos) { // over lines: a selection that's looked for as it is
        std::string all = text({{}, end()});
        CodePos p;
        usize seen = 0, i = 0;
        const auto place = [&](usize to) {
            for (; seen < to; ++seen) p = all[seen] == '\n' ? CodePos{p.line + 1, 0} : CodePos{p.line, p.column + 1};
            return p;
        };
        while (found.size() < most && (i = all.find(find.text, i)) != std::string::npos) {
            const CodePos from = place(i);
            found.push_back({from, place(i += find.text.size())});
        }
        return found;
    }
    std::string want = find.text, line;
    if (!find.matchCase) std::ranges::transform(want, want.begin(), lower);
    for (usize n = 0; n < m_lines.size(); ++n) {
        line = m_lines[n];
        if (!find.matchCase) std::ranges::transform(line, line.begin(), lower);
        for (usize i = line.find(want); i != std::string::npos;) {
            const usize to = i + want.size();
            const bool whole = (i == 0 || !isWordByte(line[i - 1]) || !isWordByte(want.front())) && (to == line.size() || !isWordByte(line[to]) || !isWordByte(want.back()));
            if (find.wholeWord && !whole) {
                i = line.find(want, i + 1);
                continue;
            }
            found.push_back({{static_cast<int>(n), static_cast<int>(i)}, {static_cast<int>(n), static_cast<int>(to)}});
            if (found.size() >= most) return found;
            i = line.find(want, to);
        }
    }
    return found;
}

int CodeBuffer::replaceEvery(const Find& find, std::string_view with) {
    const std::vector<CodeRange> all = findAll(find, SIZE_MAX);
    if (all.empty()) return 0;
    std::vector<Edit> edits;
    for (const CodeRange& r : all) edits.push_back({r, std::string(with)});
    const CodePos p = main().head;
    apply(std::move(edits));
    finish({{clamp(p), clamp(p)}});
    return static_cast<int>(all.size());
}

std::optional<std::pair<CodePos, CodePos>> CodeBuffer::brackets() const {
    if (m_language == CodeLanguage::Plain || main().selects()) return std::nullopt;
    const std::string open = "([{", close = ")]}";
    const auto on = [&](CodePos p) {
        const std::string& line = m_lines[at(p.line)];
        return p.column >= 0 && at(p.column) < line.size() && (open + close).find(line[at(p.column)]) != std::string::npos;
    };
    CodePos p = main().head;
    if (!on(p)) --p.column;
    if (!on(p)) return std::nullopt;
    // Those in texts and notes don't count, but by the lines alone: what an earlier line left open isn't known here.
    const auto counts = [&](int line) {
        CodeState state;
        std::string s = m_lines[at(line)];
        for (const CodeSpan& span : colorLine(m_language, s, state))
            if (span.token == CodeToken::String || span.token == CodeToken::Comment) std::fill(s.begin() + span.from, s.begin() + span.to, ' ');
        return s;
    };
    std::string line = counts(p.line);
    const char c = line[at(p.column)];
    const bool forward = open.find(c) != std::string::npos;
    if (!forward && close.find(c) == std::string::npos) return std::nullopt; // it's in a text
    const char other = forward ? close[open.find(c)] : open[close.find(c)];
    constexpr int kFar = 2000; // lines
    int depth = 0, i = p.column;
    for (int n = p.line, seen = 0; n >= 0 && n < static_cast<int>(m_lines.size()) && seen < kFar; ++seen) {
        for (; i >= 0 && at(i) < line.size(); i += forward ? 1 : -1) {
            if (line[at(i)] == c) ++depth;
            else if (line[at(i)] == other && --depth == 0) return std::pair{p, CodePos{n, i}};
        }
        n += forward ? 1 : -1;
        if (n < 0 || n >= static_cast<int>(m_lines.size())) break;
        line = counts(n);
        i = forward ? 0 : static_cast<int>(line.size()) - 1;
    }
    return std::nullopt;
}

int CodeBuffer::foldEnd(int line) const {
    if (line < 0 || line >= static_cast<int>(m_lines.size()) || isBlank(m_lines[at(line)])) return line;
    const int own = indentOf(line);
    int last = line;
    for (int i = line + 1; i < static_cast<int>(m_lines.size()); ++i) {
        if (isBlank(m_lines[at(i)])) continue;
        if (indentOf(i) <= own) break;
        last = i;
    }
    return last;
}

} // namespace ayana::editor
