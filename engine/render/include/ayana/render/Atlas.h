#pragma once

// Small images packed into one, so sprites that use them draw together (D-211).

#include <ayana/assets/Image.h>

#include <optional>
#include <span>
#include <vector>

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

} // namespace ayana::render
