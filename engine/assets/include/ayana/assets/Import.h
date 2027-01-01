#pragma once

// Importing (D-205): an asset's source file plus its import settings make what the engine uses. The result is kept in
// the project's Library/Cache, named by the hash of everything it was made from, so it's made once and never stale.
// These functions touch only the files they're given: any thread may call them.

#include "ayana/assets/Compress.h"
#include "ayana/assets/Image.h"
#include "ayana/assets/Model.h"
#include "ayana/assets/Sky.h"

#include <ayana/math/Math.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::assets {

// Import settings as the .meta file keeps them: `key value` lines after the guid, in file order. Settings at their
// default aren't written, and keys this version doesn't know are kept as they are.
using ImportSettings = std::vector<std::pair<std::string, std::string>>;

// A sprite in a texture (D-210): any rectangle, in the file's pixels from its top left corner.
struct SpriteFrame {
    i32 x = 0, y = 0, width = 1, height = 1;
    math::vec2 pivot{0.5f, 0.5f}; // the point placed at the object: 0, 0 is the bottom left, 1, 1 the top right
    std::string name;
    // Its collision shape (D-213): corners in order, in pixels from the frame's top left corner. Empty: none.
    std::vector<math::vec2> shape;
    bool operator==(const SpriteFrame& o) const {
        return x == o.x && y == o.y && width == o.width && height == o.height && pivot.x == o.pivot.x &&
               pivot.y == o.pivot.y && name == o.name && shape == o.shape;
    }
};

// Which of a tile's eight neighbors are the same terrain, as bits: right, then counter-clockwise (D-222).
enum TerrainNeighbor : u8 {
    kRight = 1, kUpRight = 2, kUp = 4, kUpLeft = 8, kLeft = 16, kDownLeft = 32, kDown = 64, kDownRight = 128
};
struct TerrainTile {
    i32 tile = 0;     // its number in the tileset, row by row from the top left
    u8 neighbors = 0; // the TerrainNeighbors it's drawn for
    bool operator==(const TerrainTile&) const = default;
};
struct TileTerrain {
    std::string name;
    std::vector<TerrainTile> tiles;
    bool operator==(const TileTerrain&) const = default;
};

// A kind of area painted on a tilemap (TODO 4.6, D-283), such as a forest: its rules, a line each (scene/PaintAreas.h says
// what they mean). Kept in the tileset's import settings, as terrains are.
struct TileArea {
    std::string name;
    std::vector<std::string> rules;
    bool operator==(const TileArea&) const = default;
};

struct TextureImport {
    bool smooth = false; // texture.filter smooth: sprites and tiles are sampled smoothly, not pixelated
    u32 maxSize = 0;     // texture.max_size: the longest side in memory, in pixels (0: as in the file)
    TextureQuality quality = TextureQuality::Normal; // texture.compression: how it's compressed for 3D materials; sprites never are
    bool normalMap = false; // texture.kind normal_map: directions for 2D light, not colors (D-278): read as they are, never packed with others
    // texture.frame x y width height pivotX pivotY [name], a line each: its sprites, in order. They don't change the
    // image. texture.shape i x y x y ...: the collision shape of frame i. None: the whole image is one sprite, or the grid a Sprite Renderer gives.
    std::vector<SpriteFrame> frames;
    // texture.terrain name, a line each, and texture.terrain_tile i tile neighbors: a tile of terrain i. For a texture
    // used as a tileset (D-222).
    std::vector<TileTerrain> terrains;
    // texture.area name, a line each, and texture.area_rule i rule: what painting an area does (D-283).
    std::vector<TileArea> areas;
    bool operator==(const TextureImport&) const = default;

    static TextureImport from(const ImportSettings& settings);
    void store(ImportSettings& settings) const;
};

struct ModelImport {
    float scale = 1.0f; // model.scale: e.g. 0.01 for a model made in centimeters
    bool levels = true; // model.detail_levels off: no simpler versions for a distance
    bool clusters = false; // model.virtual on: drawn as virtualized geometry (D-362), unless it's animated
    TextureQuality textures = TextureQuality::Normal; // model.texture_compression: of the images inside it
    bool operator==(const ModelImport&) const = default;

    static ModelImport from(const ImportSettings& settings);
    void store(ImportSettings& settings) const;
};

struct ImportedTexture {
    ImageData image;                        // at most maxSize on its longest side
    u32 sourceWidth = 0, sourceHeight = 0;  // the file's: what sizes in the world are worked out from
    std::vector<SpriteFrame> frames;        // an Aseprite file's own, with their pivots (D-282); else none
};

// The 128-bit hash (MurmurHash3) of some bytes, as 32 hex digits.
std::string contentHash(std::span<const u8> bytes, u32 seed = 0);

// A picture that a camera draws into (D-451) has nothing in its file: a game makes the texture, and anyone else gets a dark one in its place.
bool isCameraPicture(std::string_view path);
constexpr u32 kPictureWidth = 512, kPictureHeight = 288; // until its camera says

// `cache`: the folder for results; empty: none is kept. Nullopt, and why in `error`, when the source can't be used.
std::optional<ImportedTexture> importTexture(const std::filesystem::path& source, const TextureImport& settings,
                                             const std::filesystem::path& cache, std::string* error = nullptr);
std::optional<ModelData> importModel(const std::filesystem::path& source, const ModelImport& settings,
                                     const std::filesystem::path& cache, std::string* error = nullptr,
                                     ModelForm form = ModelForm::Whole, const ModelPick& pick = {});

// An image inside a model file (ModelMaterial's "#2"), as importTexture would give it.
std::optional<ImportedTexture> importModelImage(const std::filesystem::path& source, usize index, const std::filesystem::path& cache,
                                                std::string* error = nullptr);

// The same for a 3D material: with mip levels, and compressed as the settings say unless `blocks` is off, for a device that has none.
std::optional<PackedTexture> importMaterialTexture(const std::filesystem::path& source, const TextureImport& settings, TextureUse use, bool blocks,
                                                   const std::filesystem::path& cache, std::string* error = nullptr);
std::optional<PackedTexture> importMaterialImage(const std::filesystem::path& source, usize index, const ModelImport& settings, TextureUse use, bool blocks,
                                                 const std::filesystem::path& cache, std::string* error = nullptr);

// A sky from a .hdr file.
std::optional<ImportedSky> importSky(const std::filesystem::path& source, const std::filesystem::path& cache, std::string* error = nullptr);

// Fills ModelMesh::levels: each about half the triangles of the one before, until it would look too different or there's little to save.
void makeLevels(ModelMesh& mesh);

// Deletes the results used longest ago until the folder holds at most `maxBytes`. Returns how many it deleted.
usize pruneImportCache(const std::filesystem::path& cache, u64 maxBytes);

// Shrinks an image so its longest side is at most `maxSize` (0 or already smaller: unchanged). Averages in linear
// light, weighted by alpha, so edges don't darken.
ImageData shrinkImage(const ImageData& image, u32 maxSize);

} // namespace ayana::assets
