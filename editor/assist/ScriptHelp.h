#pragma once

// What the Code panel asks Assist about a script (TODO 8.4, D-424): "Fix with AI" and "Explain", the same in Lua, C# and C++. Nothing
// here talks to a provider or changes a file.

#include "../code/CodeSyntax.h"

#include <optional>
#include <string>

namespace ayana::editor::assist {

struct ScriptQuestion {
    enum class Ask { Fix, Explain };
    Ask ask = Ask::Explain;
    std::string file; // from the project's folder: "Assets/Scripts/door.lua"
    CodeLanguage language = CodeLanguage::Plain;
    int line = 1;         // the one it's about, from 1
    std::string error;    // what's wrong there; empty: nothing is
    std::string selected; // Explain: these lines, in place of an error
    std::string text;     // the whole script as it is in the panel, saved or not
};

std::string requestText(const ScriptQuestion& q);  // what the conversation shows
std::string attachedText(const ScriptQuestion& q); // and what goes with it: the script, or the part around the line when it's very long

// What a request and its attachment say, read again: for the mock provider. Nothing: it isn't one of these.
struct ScriptAsked {
    ScriptQuestion::Ask ask = ScriptQuestion::Ask::Explain;
    std::string file, error, line, text; // the line's, and the script's
    int number = 0;
    CodeLanguage language = CodeLanguage::Plain;
};
std::optional<ScriptAsked> readRequest(const std::string& request, const std::string& attached);

} // namespace ayana::editor::assist
