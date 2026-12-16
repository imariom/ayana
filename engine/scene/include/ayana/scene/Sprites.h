#pragma once

// Where a Sprite Renderer's frame is drawn (D-210): one answer for drawing, picking, outlines and fitted shapes.

#include "ayana/scene/Components.h"

#include <ayana/math/Math.h>
#include <ayana/render/TextureCache.h>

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

// False when a rotated rectangle is surely outside `view` (left, bottom, right, top), with a world unit to spare.
bool rectInView(math::vec2 center, math::vec2 size, float rotation, const math::vec4& view);

} // namespace ayana::scene
