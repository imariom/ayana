#pragma once

#include <ayana/assets/Image.h>

#include <filesystem>
#include <string>
#include <vector>

// A game's icon (D-333), from any picture of the project.

namespace ayana::packaging {

assets::ImageData squareIcon(const assets::ImageData& from); // square, and at least 256 pixels a side
std::vector<u8> icnsFile(const assets::ImageData& icon);     // macOS
// Windows: into the program itself, for Explorer. Elsewhere nothing is done. What went wrong, or "".
std::string setProgramIcon(const std::filesystem::path& exe, const assets::ImageData& icon);

} // namespace ayana::packaging
