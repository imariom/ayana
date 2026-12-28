#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "ayana/core/Types.h"

namespace ayana::scripting {

// Slang's compiler, slangc, for the projects' own shaders (D-354): the editor, the player on a project's folder, and packaging have it. In an
// installed copy it's in share/ayana/slang, and the engine's shaders in share/ayana/shaders. A shipped game needs neither.
std::filesystem::path shaderCompiler(); // empty: it isn't here
// A Slang module with all its entry points, for a target: "metal" (source), "spirv" or "dxil" (a pack, engine/rhi/d3d12/Dxil.h). `includes`: where
// what it includes is.
bool compileShaderFile(const std::filesystem::path& slangc, const std::filesystem::path& file, const std::filesystem::path& includes, const std::string& target,
                       std::vector<u8>& code, std::string& errors);
// The folder of Microsoft's shader compiler (dxcompiler.dll), which makes "dxil". In an installed copy it's beside slangc (D-387). Empty: it isn't here.
std::filesystem::path dxcFolder(const std::filesystem::path& slangc);
// Puts containers after each other into such a pack: each with its entry point's name. Empty when a name is too long.
std::vector<u8> packDxil(const std::vector<std::pair<std::string, std::vector<u8>>>& entries);
bool compileShader(const std::string& source, const std::string& target, std::vector<u8>& code, std::string& errors);
// Gives it to render::setShaderCompiler. False when it isn't here.
bool useShaderCompiler();

} // namespace ayana::scripting
