// The colors of the other files one opens beside the scripts (TODO 8.9): CMake, Python, shell, YAML, XML and Markdown.
#include "CodeSyntaxText.h"

#include <algorithm>
#include <cctype>

namespace ayana::editor {

namespace {

constexpr std::string_view kCMakeKeywords[] = {"block", "break", "continue", "else", "elseif", "endblock", "endforeach", "endfunction", "endif",
                                               "endmacro", "endwhile", "foreach", "function", "if", "include", "macro", "return", "while"};
constexpr std::string_view kCMakeConstants[] = {"FALSE", "NO", "OFF", "ON", "TRUE", "YES"};
constexpr std::string_view kPythonKeywords[] = {"and", "as", "assert", "async", "await", "break", "case", "class", "continue", "def", "del", "elif",
                                                "else", "except", "finally", "for", "from", "global", "if", "import", "in", "is", "lambda", "match",
                                                "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield"};
constexpr std::string_view kPythonConstants[] = {"False", "None", "True", "self"};
constexpr std::string_view kPythonTypes[] = {"bool", "bytes", "dict", "float", "int", "list", "object", "set", "str", "tuple"};
constexpr std::string_view kShellKeywords[] = {"break", "case", "continue", "do", "done", "elif", "else", "esac", "exit", "export", "fi", "for",
                                               "function", "if", "in", "local", "readonly", "return", "select", "set", "shift", "source", "then",
                                               "unset", "until", "while"};
constexpr std::string_view kYamlConstants[] = {"false", "no", "null", "off", "on", "true", "yes", "~"};

template <usize N>
bool has(const std::string_view (&words)[N], std::string_view word) {
    return std::ranges::binary_search(words, word);
}
bool digit(char c) { return c >= '0' && c <= '9'; }
bool space(char c) { return c == ' ' || c == '\t'; }
bool isNumber(std::string_view s) { // 12, 1.5, 3.28.1, 0x1F, -4
    if (s.starts_with('-')) s.remove_prefix(1);
    if (s.empty() || !digit(s[0])) return false;
    if (s.starts_with("0x")) return s.size() > 2 && std::ranges::all_of(s.substr(2), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
    return std::ranges::all_of(s, [](char c) { return digit(c) || c == '.' || c == '_'; });
}
std::string_view trimmed(std::string_view s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

struct Line {
    std::string_view s;
    CodeState& state;
    std::vector<CodeSpan> spans;
    usize i = 0;

    char at(usize n) const { return n < s.size() ? s[n] : '\0'; }
    void add(usize to, CodeToken token) { // from here
        to = std::min(to, s.size());
        if (to > i) spans.push_back({static_cast<int>(i), static_cast<int>(to), token});
        i = std::max(i, to);
    }
    // From here to what ends it, here or on a later line; it's looked for from `from`.
    void until(CodeState::Kind kind, std::string_view close, usize from, CodeToken token) {
        const usize end = kind == CodeState::Kind::Text ? endOf(from, close[0]) : s.find(close, from);
        if (end == std::string_view::npos) state = {kind, std::string(close)};
        else state = {};
        add(end == std::string_view::npos ? s.size() : end + close.size(), token);
    }
    usize endOf(usize from, char quote) const { // not one behind a "\"
        for (usize n = from; n < s.size(); ++n) {
            if (s[n] == '\\') ++n;
            else if (s[n] == quote) return n;
        }
        return std::string_view::npos;
    }
    // A text that ends on this line, or with it.
    void text(CodeToken token = CodeToken::String) {
        const usize end = endOf(i + 1, s[i]);
        add(end == std::string_view::npos ? s.size() : end + 1, token);
    }
    // What an earlier line left open. True: this whole line belongs to it.
    bool goOn() {
        using Kind = CodeState::Kind;
        if (state.kind == Kind::None || state.kind == Kind::Tag) return false;
        if (state.kind == Kind::Here || state.kind == Kind::Fence) {
            const std::string_view line = trimmed(s);
            const bool ends = state.kind == Kind::Here ? line == state.close : line.starts_with(state.close) && line.find_first_not_of(state.close[0]) == std::string_view::npos;
            if (ends) state = {};
            add(s.size(), CodeToken::String);
            return true;
        }
        if (state.kind == Kind::Indented) { // YAML's "|": as long as it's further in
            const usize in = s.find_first_not_of(' ');
            if (in == std::string_view::npos) return true;
            if (in > state.close.size()) {
                i = in;
                add(s.size(), CodeToken::String);
                return true;
            }
            state = {};
            return false;
        }
        const CodeState was = state;
        until(was.kind, was.close, 0, was.kind == Kind::Comment ? CodeToken::Comment : CodeToken::String);
        return i >= s.size();
    }
};

void cmake(Line& l) {
    using Kind = CodeState::Kind;
    const std::string_view s = l.s;
    const auto bracket = [&](usize n) -> usize { // "[[" and "[=[": how long, or 0
        if (l.at(n) != '[') return 0;
        usize to = n + 1;
        while (l.at(to) == '=') ++to;
        return l.at(to) == '[' ? to + 1 - n : 0;
    };
    const auto closeOf = [](usize size) { return "]" + std::string(size - 2, '=') + "]"; };
    while (l.i < s.size()) {
        const char c = s[l.i];
        if (c == '#') {
            if (const usize n = bracket(l.i + 1)) l.until(Kind::Comment, closeOf(n), l.i + 1 + n, CodeToken::Comment);
            else l.add(s.size(), CodeToken::Comment);
        } else if (const usize n = bracket(l.i)) {
            l.until(Kind::Raw, closeOf(n), l.i + n, CodeToken::String);
        } else if (c == '"') {
            l.until(Kind::Text, "\"", l.i + 1, CodeToken::String);
        } else if (c == '$' && (l.at(l.i + 1) == '{' || s.substr(l.i).starts_with("$ENV{"))) {
            const usize end = s.find('}', l.i);
            l.add(end == std::string_view::npos ? s.size() : end + 1, CodeToken::Constant);
        } else if (isWordByte(c)) {
            usize end = l.i;
            while (end < s.size() && (isWordByte(s[end]) || s[end] == '-' || s[end] == '.' || s[end] == '/' || s[end] == '+')) ++end;
            const std::string_view word = s.substr(l.i, end - l.i);
            std::string low(word);
            for (char& x : low) x = static_cast<char>(std::tolower(static_cast<unsigned char>(x)));
            const usize after = s.find_first_not_of(" \t", end);
            const bool first = s.find_first_not_of(" \t") == l.i, call = first && l.at(after) == '(';
            const bool name = word.size() > 1 && std::ranges::all_of(word, [](char x) { return std::isupper(static_cast<unsigned char>(x)) || digit(x) || x == '_'; });
            if (call && has(kCMakeKeywords, low)) l.add(end, CodeToken::Keyword);
            else if (call) l.add(end, CodeToken::Function);
            else if (has(kCMakeConstants, word)) l.add(end, CodeToken::Constant);
            else if (isNumber(word)) l.add(end, CodeToken::Number);
            else if (name) l.add(end, CodeToken::Type); // PUBLIC, VERSION
            l.i = end;
        } else {
            ++l.i;
        }
    }
}

void python(Line& l) {
    const std::string_view s = l.s;
    while (l.i < s.size()) {
        const char c = s[l.i];
        usize q = l.i; // of a text, behind the letters that say which kind it is
        while (q < l.i + 2 && std::string_view("rRbBfFuU").find(l.at(q)) != std::string_view::npos && l.at(q) != '\0') ++q;
        if (c == '#') {
            l.add(s.size(), CodeToken::Comment);
        } else if (l.at(q) == '"' || l.at(q) == '\'') {
            const std::string three(3, s[q]);
            if (s.substr(q).starts_with(three)) {
                l.until(CodeState::Kind::Raw, three, q + 3, CodeToken::String);
            } else {
                const usize end = l.endOf(q + 1, s[q]);
                l.add(end == std::string_view::npos ? s.size() : end + 1, CodeToken::String);
            }
        } else if (c == '@' && s.find_first_not_of(" \t") == l.i) {
            usize end = l.i + 1;
            while (end < s.size() && (isWordByte(s[end]) || s[end] == '.')) ++end;
            l.add(end, CodeToken::Directive);
        } else if (digit(c)) {
            usize end = l.i;
            while (end < s.size() && (isWordByte(s[end]) || s[end] == '.' || ((s[end] == '-' || s[end] == '+') && (s[end - 1] == 'e' || s[end - 1] == 'E')))) ++end;
            l.add(end, CodeToken::Number);
        } else if (isWordByte(c)) {
            usize end = l.i;
            while (end < s.size() && isWordByte(s[end])) ++end;
            const std::string_view word = s.substr(l.i, end - l.i);
            const bool member = l.i > 0 && s[l.i - 1] == '.', call = l.at(end) == '(';
            const bool soft = (word == "match" || word == "case") && (s.find_first_not_of(" \t") != l.i || !trimmed(s).ends_with(':')); // a name elsewhere
            const bool behindClass = !l.spans.empty() && s.substr(static_cast<usize>(l.spans.back().from)).starts_with("class ");
            if (!member && !soft && has(kPythonKeywords, word)) l.add(end, CodeToken::Keyword);
            else if (!member && has(kPythonConstants, word)) l.add(end, CodeToken::Constant);
            else if (behindClass || (!member && has(kPythonTypes, word))) l.add(end, CodeToken::Type);
            else if (call) l.add(end, CodeToken::Function);
            l.i = end;
        } else {
            ++l.i;
        }
    }
}

void shell(Line& l) {
    using Kind = CodeState::Kind;
    const std::string_view s = l.s;
    std::string here; // the word that ends what follows this line
    while (l.i < s.size()) {
        const char c = s[l.i], before = l.i > 0 ? s[l.i - 1] : ' ';
        if (c == '#' && (space(before) || before == ';' || before == '(')) {
            l.add(s.size(), CodeToken::Comment);
        } else if (c == '\\') {
            l.i += 2;
        } else if (c == '"') {
            l.until(Kind::Text, "\"", l.i + 1, CodeToken::String);
        } else if (c == '\'') {
            l.until(Kind::Raw, "'", l.i + 1, CodeToken::String);
        } else if (c == '$' && l.at(l.i + 1) == '{') {
            const usize end = s.find('}', l.i);
            l.add(end == std::string_view::npos ? s.size() : end + 1, CodeToken::Constant);
        } else if (c == '$' && l.at(l.i + 1) != '(' && l.at(l.i + 1) != '\0') { // $name, $1, $?, $#
            usize end = l.i + 1;
            if (isWordByte(s[end]) && !digit(s[end]))
                while (end < s.size() && isWordByte(s[end])) ++end;
            else if (digit(s[end]) || std::string_view("?#@*!$-").find(s[end]) != std::string_view::npos) ++end;
            if (end > l.i + 1) l.add(end, CodeToken::Constant);
            else ++l.i; // $"..." and $'...'
        } else if (c == '<' && s.substr(l.i).starts_with("<<")) {
            usize n = l.i + 2;
            if (l.at(n) == '<') { // "<<< text"
                l.i = n + 1;
                continue;
            }
            if (l.at(n) == '-') ++n;
            while (n < s.size() && space(s[n])) ++n;
            const char quote = l.at(n) == '"' || l.at(n) == '\'' ? s[n++] : '\0';
            usize end = n;
            while (end < s.size() && isWordByte(s[end])) ++end;
            if (end > n && !digit(s[n])) {
                here = s.substr(n, end - n);
                l.add(quote && l.at(end) == quote ? end + 1 : end, CodeToken::String);
            } else {
                l.i += 2;
            }
        } else if (isWordByte(c) || c == '-') {
            usize end = l.i;
            while (end < s.size() && (isWordByte(s[end]) || s[end] == '-' || s[end] == '.' || s[end] == '/')) ++end;
            const std::string_view word = s.substr(l.i, end - l.i);
            const bool part = before == '/' || before == '.' || before == '~' || l.at(end) == '=';
            if (!part && has(kShellKeywords, word)) l.add(end, CodeToken::Keyword);
            else if (s.substr(end).starts_with("()")) l.add(end, CodeToken::Function);
            else if (!part && isNumber(word)) l.add(end, CodeToken::Number);
            l.i = end;
        } else {
            ++l.i;
        }
    }
    if (!here.empty() && l.state.kind == Kind::None) l.state = {Kind::Here, here};
}

void yaml(Line& l) {
    const std::string_view s = l.s;
    if (s.starts_with("---") || s.starts_with("...") || s.starts_with('%')) return l.add(s.size(), CodeToken::Directive);
    usize column = s.find_first_not_of(' '); // of the key, or the "-", that a text below would belong to
    bool begins = true;                      // of a key or a value
    while (l.i < s.size()) {
        const char c = s[l.i], before = l.i > 0 ? s[l.i - 1] : ' ';
        if (space(c)) {
            ++l.i;
        } else if (c == '#' && space(before)) {
            l.add(s.size(), CodeToken::Comment);
        } else if (begins && (c == '"' || c == '\'')) {
            const usize from = l.i;
            const usize end = c == '"' ? l.endOf(l.i + 1, c) : s.find(c, l.i + 1);
            const usize to = end == std::string_view::npos ? s.size() : end + 1;
            const bool key = l.at(to) == ':' && (to + 1 == s.size() || space(s[to + 1]));
            l.add(to, key ? CodeToken::Type : CodeToken::String);
            if (key) column = from;
            begins = l.at(l.i) == c; // 'it''s'
        } else if (begins && (c == '|' || c == '>')) {
            const std::string_view rest = trimmed(s.substr(l.i + 1, s.find(" #", l.i) - l.i - 1));
            if (rest.find_first_not_of("+-0123456789") == std::string_view::npos) l.state = {CodeState::Kind::Indented, std::string(column, ' ')};
            ++l.i;
            begins = false;
        } else if (begins && (c == '&' || c == '*' || c == '!')) {
            usize end = l.i;
            while (end < s.size() && !space(s[end]) && s[end] != ',' && s[end] != ']' && s[end] != '}') ++end;
            l.add(end, c == '!' ? CodeToken::Directive : CodeToken::Constant);
        } else if (begins && c == '-' && (l.i + 1 == s.size() || space(s[l.i + 1]))) {
            column = l.i++;
        } else if (c == '[' || c == '{' || c == ',' || c == ']' || c == '}' || (c == ':' && (l.i + 1 == s.size() || space(s[l.i + 1])))) {
            begins = c != ']' && c != '}';
            ++l.i;
        } else if (begins) { // up to what ends it: ": ", " #", and inside brackets a comma
            const bool inside = s.substr(0, l.i).find_first_of("[{") != std::string_view::npos;
            usize end = l.i;
            while (end < s.size() && !(s[end] == ':' && (end + 1 == s.size() || space(s[end + 1]))) && !(s[end] == '#' && space(s[end - (end > 0 ? 1 : 0)])) && !(inside && (s[end] == ',' || s[end] == ']' || s[end] == '}'))) ++end;
            const bool key = l.at(end) == ':';
            const usize from = l.i;
            const std::string_view word = trimmed(s.substr(l.i, end - l.i));
            std::string low(word);
            for (char& x : low) x = static_cast<char>(std::tolower(static_cast<unsigned char>(x)));
            const usize to = l.i + word.size();
            if (key) l.add(to, CodeToken::Type);
            else if (has(kYamlConstants, low)) l.add(to, CodeToken::Constant);
            else if (isNumber(word)) l.add(to, CodeToken::Number);
            if (key) column = from;
            l.i = end;
            begins = false;
        } else {
            ++l.i;
        }
    }
}

void xml(Line& l) {
    using Kind = CodeState::Kind;
    const std::string_view s = l.s;
    while (l.i < s.size()) {
        const std::string_view rest = s.substr(l.i);
        if (l.state.kind == Kind::Tag) { // its attributes
            if (rest[0] == '>' || rest.starts_with("/>")) {
                l.state = {};
                l.add(l.i + (rest[0] == '>' ? 1 : 2), CodeToken::Keyword);
            } else if (rest[0] == '"' || rest[0] == '\'') {
                const usize end = s.find(rest[0], l.i + 1);
                l.add(end == std::string_view::npos ? s.size() : end + 1, CodeToken::String);
            } else if (isWordByte(rest[0])) {
                usize end = l.i;
                while (end < s.size() && (isWordByte(s[end]) || s[end] == '-' || s[end] == ':' || s[end] == '.')) ++end;
                l.add(end, CodeToken::Type);
            } else {
                ++l.i;
            }
        } else if (rest.starts_with("<!--")) {
            l.until(Kind::Comment, "-->", l.i + 4, CodeToken::Comment);
        } else if (rest.starts_with("<![CDATA[")) {
            l.until(Kind::Raw, "]]>", l.i + 9, CodeToken::String);
        } else if (rest.starts_with("<?") || rest.starts_with("<!")) {
            const usize end = s.find('>', l.i);
            l.add(end == std::string_view::npos ? s.size() : end + 1, CodeToken::Directive);
        } else if (rest[0] == '<' && rest.size() > 1 && (rest[1] == '/' || isWordByte(rest[1]))) {
            usize end = l.i + 2;
            while (end < s.size() && (isWordByte(s[end]) || s[end] == '-' || s[end] == ':' || s[end] == '.')) ++end;
            l.add(end, CodeToken::Keyword);
            l.state = {Kind::Tag, ""};
        } else if (rest[0] == '&') {
            const usize end = s.find(';', l.i);
            if (end != std::string_view::npos && end - l.i < 12) l.add(end + 1, CodeToken::Constant);
            else ++l.i;
        } else {
            ++l.i;
        }
    }
}

void markdown(Line& l) {
    const std::string_view s = l.s;
    const usize in = s.find_first_not_of(" \t");
    if (in == std::string_view::npos) return;
    const std::string_view line = s.substr(in);
    for (const char c : {'`', '~'}) {
        const usize n = std::min(line.find_first_not_of(c), line.size());
        if (n < 3 || line.find('`', n) != std::string_view::npos) continue;
        l.state = {CodeState::Kind::Fence, std::string(n, c)};
        return l.add(s.size(), CodeToken::String);
    }
    const usize marks = std::min(line.find_first_not_of('#'), line.size());
    if (in < 4 && marks > 0 && marks < 7 && (marks == line.size() || space(line[marks]))) return l.add(s.size(), CodeToken::Keyword);
    if (line[0] == '>') {
        l.i = in;
        l.add(in + 1, CodeToken::Comment);
    } else if (std::string_view("-*+").find(line[0]) != std::string_view::npos && line.size() > 1 && space(line[1])) {
        l.i = in;
        l.add(in + 1, CodeToken::Directive);
        const std::string_view box = s.substr(l.i + 1);
        if (box.starts_with("[ ] ") || box.starts_with("[x] ")) {
            ++l.i;
            l.add(l.i + 3, CodeToken::Constant);
        }
    } else if (const usize n = line.find_first_not_of("0123456789"); n > 0 && n != std::string_view::npos && line.substr(n).starts_with(". ")) {
        l.i = in;
        l.add(in + n + 1, CodeToken::Directive);
    }
    while (l.i < s.size()) {
        const char c = s[l.i];
        if (c == '\\') {
            l.i += 2;
        } else if (c == '`') {
            const usize n = std::min(s.find_first_not_of('`', l.i), s.size()) - l.i;
            const usize end = s.find(std::string(n, '`'), l.i + n);
            if (end == std::string_view::npos) l.i += n;
            else l.add(end + n, CodeToken::String);
        } else if (s.substr(l.i).starts_with("<!--")) {
            l.until(CodeState::Kind::Comment, "-->", l.i + 4, CodeToken::Comment);
        } else if (s.substr(l.i).starts_with("**") && l.at(l.i + 2) != ' ' && s.find("**", l.i + 3) != std::string_view::npos) {
            l.add(s.find("**", l.i + 3) + 2, CodeToken::Type);
        } else if (c == '[') { // [text](where)
            const usize close = s.find("](", l.i);
            const usize end = close == std::string_view::npos ? close : s.find(')', close);
            if (end == std::string_view::npos || s.substr(l.i + 1, close - l.i - 1).find('[') != std::string_view::npos) {
                ++l.i;
                continue;
            }
            l.add(close + 1, CodeToken::Function);
            l.add(end + 1, CodeToken::String);
        } else {
            ++l.i;
        }
    }
}

} // namespace

bool isTextLanguage(CodeLanguage l) {
    return l == CodeLanguage::CMake || l == CodeLanguage::Python || l == CodeLanguage::Shell || l == CodeLanguage::Yaml || l == CodeLanguage::Xml || l == CodeLanguage::Markdown;
}

std::vector<CodeSpan> colorTextLine(CodeLanguage language, std::string_view s, CodeState& state) {
    Line l{s, state, {}};
    if (l.goOn()) return std::move(l.spans);
    switch (language) {
    case CodeLanguage::CMake: cmake(l); break;
    case CodeLanguage::Python: python(l); break;
    case CodeLanguage::Shell: shell(l); break;
    case CodeLanguage::Yaml: yaml(l); break;
    case CodeLanguage::Xml: xml(l); break;
    case CodeLanguage::Markdown: markdown(l); break;
    default: break;
    }
    return std::move(l.spans);
}

} // namespace ayana::editor
