#pragma once

#include "ayana/math/Math.h"
#include "ayana/rhi/Types.h"

#include <span>
#include <vector>

namespace ayana::render {

enum class SpriteFilter : u8 { Nearest, Linear };

// One textured quad. Sizes and positions in world units (2D: 1 unit = 1 tile).
struct SpriteDraw {
    rhi::TextureHandle texture;
    math::vec2 center{};
    math::vec2 size{1.0f, 1.0f};       // negative x flips horizontally
    float rotation = 0.0f;             // radians, counter-clockwise
    float depth = 0.0f;                // world z (3D view only)
    math::vec4 uvRect{0, 0, 1, 1};     // u0, v0, u1, v1 (v down)
    math::vec4 color{1, 1, 1, 1};      // linear tint, straight alpha
    i32 order = 0;                     // draw order: lower first
    SpriteFilter filter = SpriteFilter::Nearest;
};

// A run of consecutive sprites (after sorting) that share texture and filter.
struct SpriteBatch {
    rhi::TextureHandle texture;
    SpriteFilter filter = SpriteFilter::Nearest;
    u32 first = 0; // index into the sorted order
    u32 count = 0;
};

// Sorts sprites by (order, depth, texture) - stable, so equal sprites keep
// their submission order - and groups them into batches. `sorted` receives
// sprite indices in draw order. Sprites without a texture are skipped.
std::vector<SpriteBatch> buildSpriteBatches(std::span<const SpriteDraw> sprites, std::vector<u32>& sorted);

} // namespace ayana::render
