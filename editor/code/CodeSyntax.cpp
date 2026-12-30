#include "CodeSyntax.h"

#include "CodeSyntaxText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <span>

namespace ayana::editor {

namespace {

using Words = std::span<const std::string_view>;

constexpr std::string_view kLuaKeywords[] = {"and", "break", "continue", "do", "else", "elseif", "end", "export", "for", "function", "if", "in",
                                             "local", "not", "or", "repeat", "return", "then", "type", "until", "while"};
constexpr std::string_view kLuaConstants[] = {"false", "nil", "self", "true"};
constexpr std::string_view kLuaTypes[] = {"any", "boolean", "never", "number", "string", "thread", "unknown", "vector"};

constexpr std::string_view kCSharpKeywords[] = {
    "abstract", "as", "async", "await", "base", "break", "case", "catch", "checked", "class", "const", "continue", "default", "delegate", "do",
    "else", "enum", "event", "explicit", "extern", "finally", "fixed", "for", "foreach", "get", "goto", "if", "implicit", "in", "init",
    "interface", "internal", "is", "lock", "namespace", "new", "operator", "out", "override", "params", "partial", "private", "protected",
    "public", "readonly", "record", "ref", "required", "return", "sealed", "set", "sizeof", "stackalloc", "static", "struct", "switch",
    "throw", "try", "typeof", "unchecked", "unsafe", "using", "var", "virtual", "volatile", "when", "where", "while", "with", "yield"};
constexpr std::string_view kCSharpConstants[] = {"false", "null", "this", "true"};
constexpr std::string_view kCSharpTypes[] = {"bool", "byte", "char", "decimal", "double", "dynamic", "float", "int", "long", "nint", "nuint",
                                             "object", "sbyte", "short", "string", "uint", "ulong", "ushort", "void"};

constexpr std::string_view kCppKeywords[] = {
    "alignas", "alignof", "asm", "auto", "break", "case", "catch", "class", "co_await", "co_return", "co_yield", "concept", "const",
    "const_cast", "consteval", "constexpr", "constinit", "continue", "decltype", "default", "delete", "do", "dynamic_cast", "else", "enum",
    "explicit", "export", "extern", "final", "for", "friend", "goto", "if", "inline", "mutable", "namespace", "new", "noexcept", "operator",
    "override", "private", "protected", "public", "register", "reinterpret_cast", "requires", "return", "sizeof", "static", "static_assert",
    "static_cast", "struct", "switch", "template", "thread_local", "throw", "try", "typedef", "typeid", "typename", "union", "using",
    "virtual", "volatile", "while"};
constexpr std::string_view kCppConstants[] = {"NULL", "false", "nullptr", "this", "true"};
constexpr std::string_view kCppTypes[] = {"bool", "char", "char16_t", "char32_t", "char8_t", "double", "float", "int", "long", "short",
                                          "signed", "unsigned", "void", "wchar_t"};

constexpr std::string_view kSlangKeywords[] = {
    "associatedtype", "break", "case", "cbuffer", "class", "const", "continue", "default", "discard", "do", "else", "enum", "extension",
    "for", "func", "groupshared", "if", "import", "in", "inout", "interface", "let", "namespace", "out", "property", "public", "register",
    "return", "static", "struct", "switch", "typealias", "typedef", "uniform", "var", "while"};
constexpr std::string_view kSlangConstants[] = {"false", "none", "this", "true"};
constexpr std::string_view kSlangTypes[] = {
    "ConstantBuffer", "RWStructuredBuffer", "RWTexture2D", "RWTexture3D", "RaytracingAccelerationStructure", "SamplerComparisonState",
    "SamplerState", "StructuredBuffer", "Texture2D", "Texture2DArray", "Texture3D", "TextureCube", "bool", "double", "float", "float2",
    "float2x2", "float3", "float3x3", "float4", "float4x4", "half", "half2", "half3", "half4", "int", "int2", "int3", "int4", "uint",
    "uint2", "uint3", "uint4", "void"};
constexpr std::string_view kJsonConstants[] = {"false", "null", "true"};

struct Rules {
    Words keywords, constants, types;
};
Rules rulesOf(CodeLanguage l) {
    switch (l) {
    case CodeLanguage::Lua: return {kLuaKeywords, kLuaConstants, kLuaTypes};
    case CodeLanguage::CSharp: return {kCSharpKeywords, kCSharpConstants, kCSharpTypes};
    case CodeLanguage::Cpp: return {kCppKeywords, kCppConstants, kCppTypes};
    case CodeLanguage::Slang: return {kSlangKeywords, kSlangConstants, kSlangTypes};
    case CodeLanguage::Json: return {{}, kJsonConstants, {}};
    default: break;
    }
    return {};
}
bool has(Words words, std::string_view word) { return std::ranges::binary_search(words, word); }

bool digit(char c) { return c >= '0' && c <= '9'; }
bool space(char c) { return c == ' ' || c == '\t'; }

usize count(std::string_view s, usize at, char c) {
    usize n = 0;
    while (at + n < s.size() && s[at + n] == c) ++n;
    return n;
}

// Lua's "[[" and "[==[" at `at`: how many "=", or -1.
int longBracket(std::string_view s, usize at) {
    if (at >= s.size() || s[at] != '[') return -1;
    const usize n = count(s, at + 1, '=');
    return at + 1 + n < s.size() && s[at + 1 + n] == '[' ? static_cast<int>(n) : -1;
}

// The end of a text that began at `at` with `quote`, on this line. `holes`: C#'s $"{...}", whose own texts don't end it.
usize endOfText(std::string_view s, usize at, char quote, bool holes) {
    int depth = 0;
    for (usize i = at + 1; i < s.size(); ++i) {
        if (s[i] == '\\') {
            ++i;
            continue;
        }
        if (holes && s[i] == '{') {
            if (depth == 0 && i + 1 < s.size() && s[i + 1] == '{') ++i;
            else ++depth;
        } else if (holes && s[i] == '}' && depth > 0) {
            --depth;
        } else if (depth > 0 && s[i] == '"') {
            i = endOfText(s, i, '"', false) - 1;
        } else if (s[i] == quote) {
            return i + 1;
        }
    }
    return s.size();
}

// Where a text that's open since an earlier line ends, or npos. C#'s @"..." has "" for a quote.
usize closeOf(std::string_view s, usize at, const CodeState& state) {
    if (state.kind == CodeState::Kind::Verbatim) {
        for (usize i = at; i < s.size(); ++i) {
            if (s[i] != '"') continue;
            if (i + 1 < s.size() && s[i + 1] == '"') ++i;
            else return i + 1;
        }
        return std::string_view::npos;
    }
    const usize found = s.find(state.close, at);
    return found == std::string_view::npos ? found : found + state.close.size();
}

// What closes a block, as a word; in order.
constexpr std::string_view kLuaClosing[] = {"else", "elseif", "end", "until"};
constexpr std::string_view kCMakeClosing[] = {"else", "elseif", "endblock", "endforeach", "endfunction", "endif", "endmacro", "endwhile"};
constexpr std::string_view kShellClosing[] = {"done", "elif", "else", "esac", "fi"};
Words closingOf(CodeLanguage l) {
    if (l == CodeLanguage::Lua) return kLuaClosing;
    if (l == CodeLanguage::CMake) return kCMakeClosing;
    if (l == CodeLanguage::Shell) return kShellClosing;
    return {};
}

// The line without what's a note at its end, and without spaces around.
std::string_view codeOf(CodeLanguage language, std::string_view line, std::string& kept) {
    CodeState state;
    const std::vector<CodeSpan> spans = colorLine(language, line, state);
    kept.assign(line);
    for (const CodeSpan& s : spans)
        if (s.token == CodeToken::Comment || s.token == CodeToken::String)
            std::fill(kept.begin() + s.from, kept.begin() + s.to, s.token == CodeToken::Comment ? ' ' : '"');
    std::string_view code = kept;
    while (!code.empty() && space(code.back())) code.remove_suffix(1);
    while (!code.empty() && space(code.front())) code.remove_prefix(1);
    return code;
}
bool startsWithWord(std::string_view s, std::string_view word) {
    return s.starts_with(word) && (s.size() == word.size() || !isWordByte(s[word.size()]));
}
bool endsWithWord(std::string_view s, std::string_view word) {
    return s.ends_with(word) && (s.size() == word.size() || !isWordByte(s[s.size() - word.size() - 1]));
}

} // namespace

bool isWordByte(char c) {
    const auto u = static_cast<unsigned char>(c);
    return u >= 0x80 || std::isalnum(u) || c == '_';
}

CodeLanguage codeLanguageOf(std::string_view name) {
    if (const usize slash = name.find_last_of("/\\"); slash != std::string_view::npos) name.remove_prefix(slash + 1);
    if (name == "CMakeLists.txt") return CodeLanguage::CMake;
    if (name == ".clang-format" || name == ".clang-tidy" || name == ".clangd") return CodeLanguage::Yaml;
    const usize dot = name.rfind('.');
    if (dot == std::string_view::npos) return CodeLanguage::Plain;
    std::string ext(name.substr(dot + 1));
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "lua" || ext == "luau") return CodeLanguage::Lua;
    if (ext == "cs") return CodeLanguage::CSharp;
    if (ext == "cpp" || ext == "h" || ext == "hpp" || ext == "cc" || ext == "c" || ext == "inl") return CodeLanguage::Cpp;
    if (ext == "slang" || ext == "shader") return CodeLanguage::Slang;
    if (ext == "json") return CodeLanguage::Json;
    if (ext == "cmake") return CodeLanguage::CMake;
    if (ext == "py") return CodeLanguage::Python;
    if (ext == "sh" || ext == "bash" || ext == "zsh") return CodeLanguage::Shell;
    if (ext == "yml" || ext == "yaml") return CodeLanguage::Yaml;
    if (ext == "xml" || ext == "html" || ext == "svg" || ext == "csproj" || ext == "props" || ext == "targets" || ext == "slnx" || ext == "plist") return CodeLanguage::Xml;
    if (ext == "md" || ext == "markdown") return CodeLanguage::Markdown;
    return CodeLanguage::Plain;
}

const char* codeLanguageName(CodeLanguage l) {
    switch (l) {
    case CodeLanguage::Lua: return "Lua";
    case CodeLanguage::CSharp: return "C#";
    case CodeLanguage::Cpp: return "C++";
    case CodeLanguage::Slang: return "Shader";
    case CodeLanguage::Json: return "JSON";
    case CodeLanguage::CMake: return "CMake";
    case CodeLanguage::Python: return "Python";
    case CodeLanguage::Shell: return "Shell Script";
    case CodeLanguage::Yaml: return "YAML";
    case CodeLanguage::Xml: return "XML";
    case CodeLanguage::Markdown: return "Markdown";
    case CodeLanguage::Plain: break;
    }
    return "Text";
}

const char* lineComment(CodeLanguage l) {
    switch (l) {
    case CodeLanguage::Lua: return "--";
    case CodeLanguage::CSharp:
    case CodeLanguage::Cpp:
    case CodeLanguage::Slang: return "//";
    case CodeLanguage::CMake:
    case CodeLanguage::Python:
    case CodeLanguage::Shell:
    case CodeLanguage::Yaml: return "#";
    default: break;
    }
    return "";
}

std::vector<CodeSpan> colorLine(CodeLanguage language, std::string_view s, CodeState& state) {
    if (isTextLanguage(language)) return colorTextLine(language, s, state);
    std::vector<CodeSpan> spans;
    if (language == CodeLanguage::Plain) return spans;
    const auto add = [&](usize from, usize to, CodeToken token) {
        if (to > from) spans.push_back({static_cast<int>(from), static_cast<int>(to), token});
    };
    const bool lua = language == CodeLanguage::Lua, sharp = language == CodeLanguage::CSharp, cpp = language == CodeLanguage::Cpp;
    const bool json = language == CodeLanguage::Json;
    const Rules rules = rulesOf(language);
    usize i = 0;
    // From `from`, what `state` says is open, to its end or the line's.
    const auto goOn = [&](usize from, usize search) {
        const usize end = closeOf(s, search, state);
        const CodeToken token = state.kind == CodeState::Kind::Comment ? CodeToken::Comment : CodeToken::String;
        add(from, end == std::string_view::npos ? s.size() : end, token);
        if (end == std::string_view::npos) return s.size();
        state = {};
        return end;
    };
    // Whether the word at `from` is a value's name and not a type: "float Speed", "Speed = 2", "row = Down;".
    const auto named = [&](usize from, char follows) {
        usize before = from;
        while (before > 0 && space(s[before - 1])) --before;
        const CodeSpan* last = spans.empty() ? nullptr : &spans.back();
        const bool beside = last && static_cast<usize>(last->to) == before && before < from;
        if (beside && last->token == CodeToken::Type) return true;
        const bool import = s.substr(s.find_first_not_of(" \t")).starts_with("using");
        return !import && (follows == '=' || follows == ';' || follows == ')');
    };
    if (state.kind != CodeState::Kind::None) i = goOn(0, 0);

    while (i < s.size()) {
        const char c = s[i];
        const char next = i + 1 < s.size() ? s[i + 1] : '\0';
        if (space(c)) {
            ++i;
            continue;
        }
        // Notes.
        if (lua && c == '-' && next == '-') {
            if (const int level = longBracket(s, i + 2); level >= 0) {
                state = {CodeState::Kind::Comment, "]" + std::string(static_cast<usize>(level), '=') + "]"};
                i = goOn(i, i + 4 + static_cast<usize>(level));
                continue;
            }
            add(i, s.size(), CodeToken::Comment);
            break;
        }
        if (!lua && c == '/' && next == '/') {
            add(i, s.size(), CodeToken::Comment);
            break;
        }
        if (!lua && c == '/' && next == '*') {
            state = {CodeState::Kind::Comment, "*/"};
            i = goOn(i, i + 2);
            continue;
        }
        // "#include", "#if", "#region".
        if (c == '#' && !lua && !json && s.substr(0, i).find_first_not_of(" \t") == std::string_view::npos) {
            usize end = i + 1;
            while (end < s.size() && space(s[end])) ++end;
            while (end < s.size() && isWordByte(s[end])) ++end;
            add(i, end, CodeToken::Directive);
            const bool include = s.substr(i, end - i).ends_with("include");
            i = end;
            while (i < s.size() && space(s[i])) ++i;
            if (include && i < s.size() && s[i] == '<') {
                const usize close = s.find('>', i);
                end = close == std::string_view::npos ? s.size() : close + 1;
                add(i, end, CodeToken::String);
                i = end;
            }
            continue;
        }
        // Texts.
        if (lua && c == '[') {
            if (const int level = longBracket(s, i); level >= 0) {
                state = {CodeState::Kind::Raw, "]" + std::string(static_cast<usize>(level), '=') + "]"};
                i = goOn(i, i + 2 + static_cast<usize>(level));
                continue;
            }
        }
        if (sharp && (c == '"' || c == '$' || c == '@')) {
            usize q = i;
            bool verbatim = false, holes = false;
            while (q < s.size() && (s[q] == '$' || s[q] == '@')) {
                (s[q] == '@' ? verbatim : holes) = true;
                ++q;
            }
            if (q < s.size() && s[q] == '"') {
                const usize quotes = count(s, q, '"');
                if (quotes >= 3) {
                    state = {CodeState::Kind::Raw, std::string(quotes, '"')};
                    i = goOn(i, q + quotes);
                } else if (verbatim) {
                    state = {CodeState::Kind::Verbatim, "\""};
                    i = goOn(i, q + 1);
                } else {
                    const usize end = endOfText(s, q, '"', holes);
                    add(i, end, CodeToken::String);
                    i = end;
                }
                continue;
            }
            ++i; // "@name", or a "$" alone
            continue;
        }
        if (cpp && (c == 'R' || ((c == 'L' || c == 'u' || c == 'U') && next == 'R'))) {
            const usize q = c == 'R' ? i + 1 : i + 2;
            const usize open = q < s.size() && s[q] == '"' ? s.find('(', q) : std::string_view::npos;
            if (open != std::string_view::npos && open - q <= 17) {
                state = {CodeState::Kind::Raw, ")" + std::string(s.substr(q + 1, open - q - 1)) + "\""};
                i = goOn(i, open + 1);
                continue;
            }
        }
        if (c == '"' || (c == '\'' && !json) || (lua && c == '`')) {
            const usize end = endOfText(s, i, c, lua && c == '`');
            bool key = false; // of a JSON object
            if (json) {
                usize after = end;
                while (after < s.size() && space(s[after])) ++after;
                key = after < s.size() && s[after] == ':';
            }
            add(i, end, key ? CodeToken::Type : CodeToken::String);
            i = end;
            continue;
        }
        // Numbers: 12, .5, 0xFF, 1e-3, 1_000, 2.0f, and C++'s 1'000. Not the ".." of Lua's 1..n.
        if (digit(c) || (c == '.' && digit(next))) {
            const bool hex = c == '0' && (next == 'x' || next == 'X');
            usize end = i + 1;
            while (end < s.size()) {
                const char n = s[end], before = s[end - 1];
                if (isWordByte(n) || (n == '.' && !(end + 1 < s.size() && s[end + 1] == '.'))) ++end;
                else if ((n == '+' || n == '-') && !hex && (before == 'e' || before == 'E')) ++end;
                else if (n == '\'' && cpp && end + 1 < s.size() && isWordByte(s[end + 1])) ++end;
                else break;
            }
            add(i, end, CodeToken::Number);
            i = end;
            continue;
        }
        if (isWordByte(c)) {
            usize end = i + 1;
            while (end < s.size() && isWordByte(s[end])) ++end;
            const std::string_view word = s.substr(i, end - i);
            usize after = end;
            while (after < s.size() && space(s[after])) ++after;
            const char follows = after < s.size() ? s[after] : '\0';
            const char before = i > 0 ? s[i - 1] : '\0';
            const bool member = before == '.' || (before == ':' && lua) || (before == '>' && i > 1 && s[i - 2] == '-');
            // Lua's "type" is a word like any other but in "type Name = ...".
            const bool word2 = lua && word == "type" && !(follows != '\0' && isWordByte(follows));
            if (!member && !word2 && has(rules.keywords, word)) add(i, end, CodeToken::Keyword);
            else if (!member && has(rules.constants, word)) add(i, end, CodeToken::Constant);
            else if (!member && has(rules.types, word) && !(lua && (follows == '.' || follows == '('))) add(i, end, CodeToken::Type);
            else if (!json && follows == '(') add(i, end, CodeToken::Function);
            else if ((sharp || cpp) && !member && !named(i, follows) && std::isupper(static_cast<unsigned char>(c)) && std::ranges::any_of(word, [](char x) { return x >= 'a' && x <= 'z'; })) add(i, end, CodeToken::Type);
            i = end;
            continue;
        }
        ++i;
    }
    return spans;
}

void CodeColors::reset(CodeLanguage language) {
    m_language = language;
    changed(0);
}

void CodeColors::changed(int line) {
    const usize keep = static_cast<usize>(std::max(line, 0));
    if (keep >= m_spans.size()) return;
    m_spans.resize(keep);
    m_after.resize(keep);
}

const std::vector<CodeSpan>& CodeColors::of(const std::vector<std::string>& lines, int line) {
    static const std::vector<CodeSpan> none;
    if (line < 0 || static_cast<usize>(line) >= lines.size()) return none;
    while (m_spans.size() <= static_cast<usize>(line)) {
        CodeState state = m_after.empty() ? CodeState{} : m_after.back();
        m_spans.push_back(colorLine(m_language, lines[m_spans.size()], state));
        m_after.push_back(std::move(state));
    }
    return m_spans[static_cast<usize>(line)];
}

bool opensBlock(CodeLanguage language, std::string_view line) {
    std::string kept;
    const std::string_view code = codeOf(language, line, kept);
    if (code.empty() || language == CodeLanguage::Plain) return false;
    if (code.back() == '{' || code.back() == '(' || code.back() == '[') return true;
    if (language == CodeLanguage::Json || language == CodeLanguage::Markdown) return false;
    if (language == CodeLanguage::Python || language == CodeLanguage::Yaml) return code.back() == ':';
    if (language == CodeLanguage::Shell) return endsWithWord(code, "then") || endsWithWord(code, "do") || endsWithWord(code, "else") || (startsWithWord(code, "case") && endsWithWord(code, "in"));
    if (language == CodeLanguage::Xml) return code.size() > 2 && code[0] == '<' && isWordByte(code[1]) && code.ends_with('>') && !code.ends_with("/>") && code.find("</") == std::string_view::npos;
    if (language == CodeLanguage::CMake) {
        for (const std::string_view word : {"if", "else", "elseif", "foreach", "while", "function", "macro", "block"})
            if (startsWithWord(code, word) && code.back() == ')') return true;
        return false;
    }
    if (language == CodeLanguage::Lua) {
        for (const std::string_view word : {"then", "do", "else", "repeat"})
            if (endsWithWord(code, word)) return true;
        // "function name(a, b)", "on(function()", with or without the type it returns; not one that ends on the same line.
        const usize at = code.rfind("function");
        if (at == std::string_view::npos || (at > 0 && isWordByte(code[at - 1])) || endsWithWord(code, "end")) return false;
        const usize open = code.find('(', at);
        if (open == std::string_view::npos) return false;
        int depth = 0;
        for (usize i = open; i < code.size(); ++i) {
            if (code[i] == '(') ++depth;
            if (code[i] != ')' || --depth != 0) continue;
            std::string_view rest = code.substr(i + 1);
            while (!rest.empty() && space(rest.front())) rest.remove_prefix(1);
            return rest.empty() || rest.front() == ':';
        }
        return false;
    }
    return code.back() == ':' && (startsWithWord(code, "case") || startsWithWord(code, "default"));
}

bool closesBlock(CodeLanguage language, std::string_view line) {
    std::string kept;
    const std::string_view code = codeOf(language, line, kept);
    if (code.empty() || language == CodeLanguage::Plain) return false;
    if (code.front() == '}' || code.front() == ')' || code.front() == ']') return true;
    if (language == CodeLanguage::Xml) return code.starts_with("</");
    return std::ranges::any_of(closingOf(language), [&](std::string_view word) { return startsWithWord(code, word); });
}

bool closesAlone(CodeLanguage language, std::string_view word) {
    if (word == "}" || word == ")" || word == "]") return true;
    return language == CodeLanguage::Xml ? word == "</" : has(closingOf(language), word);
}

} // namespace ayana::editor
