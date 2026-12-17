#pragma once

// A picture of everything around (TODO 3.1, D-259): a Radiance .hdr file, twice as wide as high. Its middle is ahead (-Z), its left and
// right edges meet behind, and its rows go from straight up to straight down.

#include "ayana/core/Types.h"

#include <ayana/math/Math.h>

#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ayana::assets {

struct HdrImage {
    u32 width = 0, height = 0;
    std::vector<math::vec3> pixels; // linear, rows from the top
};
std::optional<HdrImage> decodeHdr(std::span<const u8> encoded);

// What the renderer needs of it.
struct ImportedSky {
    u32 size = 0; // of a cube's face
    u32 mips = 0; // level i is the sky as a surface of roughness i / (mips - 1) reflects it: blurrier and blurrier
    std::vector<u16> cube; // RGBA, 16-bit floats, as rhi::TextureDesc::initialData takes a cube: face by face, each with its levels
    // How much light arrives from all around, for any way a surface faces: nine numbers for each color (spherical harmonics), weighted so
    // that their sum is what a white matte surface gives off.
    std::array<math::vec3, 9> around{};
    // That sum, for a surface facing along `normal`.
    math::vec3 lightOn(math::vec3 normal) const;
};

// Works all that out. `largest`: of a face. A second or so for a large picture: importSky (Import.h) keeps the result.
ImportedSky makeSky(const HdrImage& picture, u32 largest = 512);

// The way that a place on a cube's face is from its middle: u and v from 0 to 1, v down.
math::vec3 cubeDirection(u32 face, float u, float v);

u16 toHalf(float v);
float fromHalf(u16 h);

} // namespace ayana::assets
