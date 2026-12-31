#pragma once

#include "Theme.h"

#include <span>
#include <string_view>

namespace ayana::editor {

// The colors of a script in the Code panel and in Flow's Code (D-433). They're chosen apart from the interface's theme; what's around the
// text (lists, cards, the foot) keeps the interface's.
struct CodePalette {
    Color background, text;
    Color keyword, constant, type, function, string, number, comment, directive;
    Color selection, found, line, indent; // line: the one with the cursor
    Color lineNumber, lineNumberHere, cursor, bracket, muted;
    Color error, warning;
    // The strip of open files. The one that's shown has Ayana's violet in every theme
    Color tabStrip, tabText, tabHover, tabLine, tabActive, tabActiveText;
};

struct CodeThemeInfo {
    const char* id;   // as it's kept in the settings
    const char* name; // as it's shown
};
std::span<const CodeThemeInfo> codeThemes(); // the first one follows the interface's theme, and is the usual one
bool isCodeTheme(std::string_view id);

CodePalette codeColorsOf(std::string_view id, const Theme& interfaceTheme); // an unknown one: the first
void setCodeTheme(std::string_view id);
const CodePalette& codeColors(); // the chosen one's, with the interface's theme as it is now

float contrast(Color a, Color b); // WCAG's: 1 to 21

} // namespace ayana::editor
