#pragma once

// Where a Sprite Renderer's frame is drawn (D-210): one answer for drawing, picking, outlines and fitted shapes.

#include "ayana/scene/Components.h"

#include <ayana/assets/Project.h>
#include <ayana/math/Math.h>
#include <ayana/render/TextureCache.h>

#include <compare>
#include <span>
#include <string_view>
#include <vector>

namespace ayana::scene {

// The frame's rectangle in the object's own units, before its position, rotation and scale.
struct SpriteRect {
    math::vec2 size;
    math::vec2 offset; // of its center from the object's origin, which is the frame's pivot
};
SpriteRect spriteRect(const SpriteRenderer& sprite, const render::CachedTexture& texture);

// The collision shape set up for the sprite's frame, in the object's own units (D-213). Empty when it has none.
std::vector<math::vec2> spriteShape(const SpriteRenderer& sprite, const render::CachedTexture& texture);

// A frame's rectangle in the world.
struct SpritePlacement {
    math::vec2 center;
    math::vec2 size;       // never negative: `flipX` is applied when drawing
    float rotation = 0.0f; // radians, counter-clockwise
    math::vec4 uv; // of the image (CachedTexture::inTexture gives the texture's)
};
SpritePlacement placeSprite(const SpriteRenderer& sprite, const render::CachedTexture& texture, const math::mat4& world);
// The box around what an object shows: its picture, or the parts of a character that's made of them (D-378), which `skin` is then.
SpritePlacement placeShown(const SpriteRenderer& sprite, const SpriteSkin* skin, const render::CachedTexture& texture, const math::mat4& world);
// A lit sprite's quad in 3D (D-280): the object's matrix, moved to the sprite's middle and sized as it, flipped with flipX.
// `upright`: without the object's turn (the renderer turns it to the camera).
math::mat4 spriteModel3D(const SpriteRenderer& sprite, const render::CachedTexture& texture, const math::mat4& world, bool upright);

// Where something is drawn among the rest (D-214): by its sorting layer, then its order, then, in a layer sorted by Y, by
// how low it is. Default's layer is 0, so without other layers the order alone decides. A layer the project doesn't
// have counts as Default.
struct DrawOrder {
    i64 order = 0;
    float sortY = 0.0f;
    auto operator<=>(const DrawOrder&) const = default;
};
DrawOrder drawOrder(std::span<const assets::SortingLayer> layers, std::string_view layer, i32 order, float y);

// False when a rotated rectangle is surely outside `view` (left, bottom, right, top), with a world unit to spare.
bool rectInView(math::vec2 center, math::vec2 size, float rotation, const math::vec4& view);

} // namespace ayana::scene
