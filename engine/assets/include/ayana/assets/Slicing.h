#pragma once

// Finding the sprites in a sheet (D-213). Everything is in the image's pixels, from its top left corner.

#include "ayana/assets/Image.h"
#include "ayana/assets/Import.h"

#include <vector>

namespace ayana::assets {

struct GridSlice {
    i32 cellWidth = 16, cellHeight = 16;
    i32 margin = 0;         // around the whole sheet
    i32 spacing = 0;        // between cells
    bool keepEmpty = false; // also cells with nothing in them
    math::vec2 pivot{0.5f, 0.5f};
};
// The whole cells that fit, row by row.
std::vector<SpriteFrame> sliceGrid(const ImageData& image, const GridSlice& grid);

// What transparent gaps keep apart, each in the smallest rectangle around it, in reading order. Parts whose rectangles
// overlap stay together; anything smaller than `smallest` on both sides is left out. An image without gaps is one frame.
std::vector<SpriteFrame> sliceGaps(const ImageData& image, i32 smallest = 2, math::vec2 pivot = {0.5f, 0.5f});

// A convex outline around what can be seen of a frame, from the frame's top left corner: a collision shape to start
// from. It has at most `maxCorners`, or a few more if fewer would leave the frame. Empty when nothing can be seen.
std::vector<math::vec2> fitShape(const ImageData& image, const SpriteFrame& frame, usize maxCorners = 8);

} // namespace ayana::assets
