#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

// The fonts of this computer whose letters are all as wide, for the Code panel (D-433).
struct FontFile {
    std::string family;
    std::filesystem::path file;
    int index = 0; // in a collection (.ttc)
    bool operator==(const FontFile&) const = default;
};

// What a font file says about itself. Only upright fonts of the usual weight, with Latin letters all as wide; none from a damaged file.
std::vector<FontFile> readFontFile(const std::filesystem::path& file);
std::vector<std::filesystem::path> systemFontFolders();
// By name, each family once. Looks through folders in folders: call it from another thread.
std::vector<FontFile> fixedWidthFonts(const std::vector<std::filesystem::path>& folders);

} // namespace ayana::editor
