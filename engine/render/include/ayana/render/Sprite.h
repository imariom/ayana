#pragma once

#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/rhi/Types.h"

#include <memory>
#include <span>
#include <vector>

namespace ayana::render {

struct GpuMaterial;     // MaterialCache.h
struct MaterialSetting; // MaterialAsset.h

enum class SpriteFilter : u8 { Nearest, Linear };

// How a sprite combines with what's already drawn (D-088).
AYANA_ENUM()
enum class SpriteBlend : u8 {
    Alpha,    // covers what's underneath, by its alpha
    Additive, // adds its light to what's underneath: glows, flames, sparks
};

// A sprite bent by its bones (TODO 4.24, D-299): its triangles' corners in the world, three to a triangle, and where
// each is in the texture.
struct SpriteMesh {
    std::vector<math::vec2> corners;
    std::vector<math::vec2> uvs;
    std::vector<float> turns; // radians: how far each corner's part of the picture is turned, for its normal map
    std::vector<math::vec4> colors; // linear, times the sprite's; empty: white
    bool flipped = false;      // flipX: normals across are the other way
};

// A shape in place of a quad (TODO 6.6, D-379): its edge is worked out for each pixel, so it's sharp at any size. The sprite's texture
// repeats over it, `tiles` times a unit; its color is the inside's.
struct SpriteShape {
    enum class Kind : u8 {
        Rectangle, Ellipse, Star, // the sprite's size, from a formula
        Inside,                   // `corners`: a path's inside, or a strip along it
        Line,                     // `corners`: a line along a path
    } kind = Kind::Rectangle;
    math::vec2 origin{}, scale{1.0f, 1.0f}; // where its middle, or a path's own zero, is in the world, and its scale; the sprite turns it
    math::vec4 outlineColor{0, 0, 0, 1}; // linear, straight alpha
    float outline = 0.0f;                // how wide the line along its edge is, half of it outside. In the shape's units, as all of these
    float glow = 0.0f;                   // how far it fades out past that
    float rounding = 0.0f;
    float tips = 5.0f, inner = 0.5f;     // of a star; 1: a polygon
    math::vec2 units{1.0f, 1.0f};        // a formula's shape: how large it is before the object's scale
    math::vec2 tiles{1.0f, 1.0f};
    bool noInnerGlow = false;            // Line: around an inside that's drawn
    // The inside's color changes into `second` (D-461), from `gradientMid`: along `gradientPer`, by its length for each unit, half of it there
    // already; or with it the same way out in all directions, that much for each unit of x and y.
    enum class Gradient : u8 { None, Linear, Radial } gradient = Gradient::None;
    math::vec4 second{}; // linear, straight alpha
    math::vec2 gradientMid{}, gradientPer{};
    struct Corner {
        math::vec2 at;     // in the shape's units
        math::vec2 across; // how far it is out from the edge, or from the line's middle; and how far past its end
        math::vec2 uv;     // in the repeating texture. Line: half its width here, and 1 if that changes along it
    };
    std::shared_ptr<const std::vector<Corner>> corners; // three to a triangle
};

// One textured quad. Sizes and positions in world units (2D: 1 unit = 1 tile).
struct SpriteDraw {
    rhi::TextureHandle texture;
    math::vec2 center{};
    math::vec2 size{1.0f, 1.0f};       // negative x flips horizontally
    float rotation = 0.0f;             // radians, counter-clockwise
    float depth = 0.0f;                // world z (3D view only)
    math::vec4 uvRect{0, 0, 1, 1};     // u0, v0, u1, v1 (v down)
    math::vec4 color{1, 1, 1, 1};      // linear tint, straight alpha
    i64 order = 0;                     // draw order: lower first (with the sorting layer: scene::drawOrder)
    float sortY = 0.0f;                // then this, lower first: in a layer sorted by Y, minus its Y (D-214)
    SpriteFilter filter = SpriteFilter::Nearest;
    SpriteBlend blend = SpriteBlend::Alpha;
    float emissive = 0.0f; // 2D lighting: 0 takes the scene's light, 1 ignores it
    // 2D lighting (TODO 4.7, D-278): which way each pixel faces, laid out as `texture` is (OpenGL's convention: green
    // is up). Without one the sprite is lit as before.
    rhi::TextureHandle normalMap;
    math::vec4 normalRegion{0, 0, 1, 1}; // where the picture that it belongs to is in `texture`, which small ones share (D-458)
    bool only2D = false; // a lit sprite, drawn as a mesh in 3D (D-280)
    // Not a quad but a part of RenderWorld::chunks[chunk] (D-217): `count` of its sprites from `first` on, scaled by
    // `size` and moved to `center`. Texture, filter, blend, order and depth are this one's; color, uvRect and the rest
    // aren't used.
    i32 chunk = -1;
    u32 first = 0, count = 0;
    // Not a quad but these triangles (D-299). Texture, filter, blend, order, depth, color, emissive and normal map are
    // this one's; center, size and rotation stand for where it is, for whoever culls.
    std::shared_ptr<const SpriteMesh> mesh;
    std::shared_ptr<const SpriteShape> shape; // not a picture but a shape (D-379); center and size are the box it's in
    // A material whose shader draws it (D-354), and this object's own values for the shader's settings.
    const GpuMaterial* material = nullptr;
    std::shared_ptr<const std::vector<MaterialSetting>> values;
};

// Sprites that stay the same from frame to frame, such as a block of tiles: the renderer keeps them on the GPU, by id,
// instead of writing them every frame (D-217).
struct SpriteChunk {
    static constexpr usize kMaxSprites = 1024;
    struct Quad {
        math::vec2 center, size;
        math::vec4 uvRect;
        float rotation = 0.0f; // radians
        float alpha = 1.0f;
    };
    u64 id = 0; // from newSpriteChunkId(); other sprites need another id
    std::vector<Quad> quads;
};
u64 newSpriteChunkId();

// A run of consecutive sprites (after sorting) that share texture, filter and blend.
struct SpriteBatch {
    rhi::TextureHandle texture;
    SpriteFilter filter = SpriteFilter::Nearest;
    SpriteBlend blend = SpriteBlend::Alpha;
    rhi::TextureHandle normalMap;
    u32 first = 0; // index into the sorted order
    u32 count = 0;
    bool chunk = false; // one sprite, which stands for part of a chunk
    bool mesh = false;  // one sprite, with a mesh of its own
    bool shape = false; // shapes, two records each; or one path
    const GpuMaterial* material = nullptr;
    const std::vector<MaterialSetting>* values = nullptr;
};

// Sorts sprites by (order, sortY, depth) - stable, so equal sprites keep
// their submission order - and groups them into batches. `sorted` receives
// sprite indices in draw order. Sprites without a texture are skipped.
// With `asGiven` they're drawn in the order they come in.
std::vector<SpriteBatch> buildSpriteBatches(std::span<const SpriteDraw> sprites, std::vector<u32>& sorted, bool asGiven = false);

struct Camera;
// Sprites lie in planes, upright and facing along Z, so in a 3D view they have an exact order with see-through meshes: what's behind a
// plane is drawn before it, and what's in front after (TODO 3.3, D-258).
struct SpritePlanes {
    explicit SpritePlanes(const Camera& camera);
    float away(float depth) const;                 // of the plane at this z from the camera: the larger, the sooner it's drawn
    bool behind(math::vec3 point, float depth) const; // whether a point is on the plane's far side

private:
    float m_eye = 0.0f, m_ahead = 0.0f; // the camera's z; which way along it an orthographic camera looks, else 0
};

} // namespace ayana::render
