#pragma once

#include <ayana/core/Types.h>

#include <string>
#include <string_view>
#include <vector>

// What the code editor knows of a language without understanding a program (TODO 8.1, D-418): which parts of a line are words, texts and
// notes, and where a block begins and ends. It doesn't draw, and knows nothing of the editor.
namespace ayana::editor {

enum class CodeLanguage : u8 { Plain, Lua, CSharp, Cpp, Slang, Json, CMake, Python, Shell, Yaml, Xml, Markdown };
// Each of them, as a list of them shows them: the scripts first, then by name, and what has no colors last.
inline constexpr CodeLanguage kCodeLanguages[] = {CodeLanguage::Lua, CodeLanguage::CSharp, CodeLanguage::Cpp, CodeLanguage::CMake, CodeLanguage::Json, CodeLanguage::Markdown,
                                                  CodeLanguage::Python, CodeLanguage::Slang, CodeLanguage::Shell, CodeLanguage::Xml, CodeLanguage::Yaml, CodeLanguage::Plain};
CodeLanguage codeLanguageOf(std::string_view fileName); // by its name: its extension, or all of it ("CMakeLists.txt")
const char* codeLanguageName(CodeLanguage language);    // "C#"; Lua is what the manual calls it
const char* lineComment(CodeLanguage language);         // "//"; "" when it has none

enum class CodeToken : u8 { Plain, Keyword, Constant, Type, Function, String, Number, Comment, Directive };

struct CodeSpan {
    int from = 0, to = 0; // bytes in the line
    CodeToken token = CodeToken::Plain;
    bool operator==(const CodeSpan&) const = default;
};

// What a line leaves open for the next one.
struct CodeState {
    // Text: ends at a quote that has no "\\" before it. Here: a line that's `close` alone. Fence: the same, of "`" or "~" at least as long.
    // Indented: a line no further in than `close` is long. Tag: XML's, between its name and ">".
    enum class Kind : u8 { None, Comment, Verbatim, Raw, Text, Here, Fence, Indented, Tag } kind = Kind::None;
    std::string close; // what ends it
    bool operator==(const CodeState&) const = default;
};

// The parts of a line that aren't plain, in order. `state` is what the line before left open, and then what this one does.
std::vector<CodeSpan> colorLine(CodeLanguage language, std::string_view line, CodeState& state);

// Every line's parts, worked out as far down as they're asked for.
class CodeColors {
public:
    void reset(CodeLanguage language);
    void changed(int line); // this line and all below may be different
    const std::vector<CodeSpan>& of(const std::vector<std::string>& lines, int line);

private:
    CodeLanguage m_language = CodeLanguage::Plain;
    std::vector<std::vector<CodeSpan>> m_spans;
    std::vector<CodeState> m_after;
};

// Whether what follows this line belongs further in: it ends with "{", or with Lua's "then".
bool opensBlock(CodeLanguage language, std::string_view line);
// Whether this line belongs further out than what's before it: "}", or Lua's "end".
bool closesBlock(CodeLanguage language, std::string_view line);
// Whether a line that's this alone has just closed one: "}", "end", "endif".
bool closesAlone(CodeLanguage language, std::string_view word);

bool isWordByte(char c); // letters, digits, "_", and every byte of a letter that isn't ASCII

} // namespace ayana::editor
