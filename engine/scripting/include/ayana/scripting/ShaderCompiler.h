#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "ayana/core/Types.h"

namespace ayana::scripting {

// Slang's compiler, slangc, for the projects' own shaders (D-354): the editor, the player on a project's folder, and packaging have it. In an
// installed copy it's in share/ayana/slang, and the engine's shaders in share/ayana/shaders. A shipped game needs neither.
std::filesystem::path shaderCompiler(); // empty: it isn't here
bool compileShader(const std::string& source, const std::string& target, std::vector<u8>& code, std::string& errors);
// Gives it to render::setShaderCompiler. False when it isn't here.
bool useShaderCompiler();

} // namespace ayana::scripting
