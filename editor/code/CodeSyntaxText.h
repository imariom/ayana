#pragma once

#include "CodeSyntax.h"

// The colors of files beside the scripts: CMake, Python, shell, YAML, XML and Markdown. colorLine() leads here for them.
namespace ayana::editor {

bool isTextLanguage(CodeLanguage language);
std::vector<CodeSpan> colorTextLine(CodeLanguage language, std::string_view line, CodeState& state);

} // namespace ayana::editor
