#pragma once

#include <ayana/core/Types.h>

#include <string>
#include <string_view>
#include <vector>

// What the code editor knows of a language without understanding a program (TODO 8.1, D-418): which parts of a line are words, texts and
// notes, and where a block begins and ends. It doesn't draw, and knows nothing of the editor.
namespace ayana::editor {

enum class CodeLanguage : u8 { Plain, Lua, CSharp, Cpp, Slang, Json };
CodeLanguage codeLanguageOf(std::string_view fileName); // by its extension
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
    enum class Kind : u8 { None, Comment, Verbatim, Raw } kind = Kind::None;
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

bool isWordByte(char c); // letters, digits, "_", and every byte of a letter that isn't ASCII

} // namespace ayana::editor
