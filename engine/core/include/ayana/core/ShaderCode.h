#pragma once

#include "ayana/core/Types.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

// Shader code that replaces what the build embedded (TODO 4.4, D-277). ayana_add_shaders' headers ask code() for each
// module's code, so a development editor that recompiles a module live can hand pipelines the new code. Nothing replaces
// anything in a game, and then code() is the embedded code.
namespace ayana::shaders {

// A module's code for each graphics API: ayana::shaders::<name>::codes(). A target the build doesn't make is empty.
struct ShaderCodes {
    std::span<const u8> metal; // a library or source
    std::span<const u8> spirv; // Vulkan
    std::span<const u8> dxil;  // Direct3D 12, on Windows: a pack with a container for each entry point
};

// The code for a module ("sprite") and target ("metal", "spirv", "dxil"): the replacement if there is one, else `embedded`.
// The span stays valid for the program's life.
std::span<const u8> code(std::string_view module, std::string_view target, std::span<const u8> embedded);

// Replaces a module's code for a target. Empty bytes go back to the embedded code.
void replace(std::string_view module, std::string_view target, std::vector<u8> bytes);

// Whether a module's code for a target is replaced, and with what (empty if not).
std::vector<u8> replacement(std::string_view module, std::string_view target);

} // namespace ayana::shaders
