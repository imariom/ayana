#pragma once

// Small images packed into one, so sprites that use them draw together (D-211).

#include <ayana/assets/Image.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::assets {
class AssetDatabase;
}

namespace ayana::render {

struct AtlasPage {
    struct Place {
        u32 x = 0, y = 0; // of the image's top left pixel
    };
    assets::ImageData image;
    std::vector<std::optional<Place>> places; // per image given; none: it didn't fit
};

// Packs as many of `images` as fit into a page of at most `maxSide` pixels a side, no larger than they need (its sides
// are powers of two). Each gets a border repeating its edge pixels, so smooth sampling never picks up a neighbor.
AtlasPage packAtlas(std::span<const assets::ImageData* const> images, u32 maxSide);

// Small textures packed when a game is built (D-274), as Unity, Unreal and Godot pack sprites ahead of time. The pages
// are PNGs next to an index, in the import folder (`Imported/` in a packaged game); a game's TextureCache uses them
// instead of packing while it runs.
struct BuiltAtlas {
    struct Entry {
        std::string page;                 // the page's file, relative to the import folder
        u32 x = 0, y = 0;                 // of the image's top left pixel in the page
        u32 width = 0, height = 0;        // of the image as imported (at most its max size)
        u32 sourceWidth = 0, sourceHeight = 0; // of the file: what sizes in the world are worked out from
    };
    std::unordered_map<std::string, Entry> entries; // by asset path
};
inline constexpr std::string_view kBuiltAtlasIndex = "Atlases/atlases.txt"; // in the import folder

std::string writeBuiltAtlasIndex(const BuiltAtlas& atlas);
std::optional<BuiltAtlas> parseBuiltAtlasIndex(std::string_view text); // nullopt: not an index

// Packs the project's small textures (at most 256 pixels a side once imported) into pages of at most 1024 a side, one
// set per folder, since a folder's sprites are usually used together. A folder with one small texture is left alone.
// Writes the pages and the index into `out` (relative paths as in the index; nothing if no folder has two) and returns
// the files written. `cache`
// is the project's import cache, for importing. False, and why in `error`, if a file can't be written.
bool buildAtlases(const assets::AssetDatabase& database, const std::filesystem::path& cache, const std::filesystem::path& out,
                  std::vector<std::string>& written, std::string& error);

} // namespace ayana::render
