#pragma once

// Sprite mesh deformation (TODO 4.24, D-299): a Sprite Skin's mesh, made from the outline of its picture; its weights;
// and its pose, from clips, scripts and inverse kinematics (TODO 6.5, D-378), for skins made here and in Spine.

#include "ayana/math/Math.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Components.h"
#include "ayana/render/Sprite.h"

#include <optional>
#include <span>
#include <vector>

namespace ayana::render {
class TextureCache;
}

namespace ayana::scene {

struct SpriteMeshShape {
    std::vector<math::vec2> points; // in the sprite's units, from its middle, +Y up
    std::vector<i32> triangles;     // three points each, counter-clockwise
};

// The mesh inside the outline of a picture's opaque pixels: points along the outline and on a grid inside it, `detail`
// pixels apart, joined into triangles that cover every pixel more opaque than `cutoff` (0 to 1). `alpha`: a byte a pixel,
// row by row from the top; `units`: how large the picture is in the sprite's units. Empty when nothing is opaque.
SpriteMeshShape spriteMeshFromAlpha(std::span<const u8> alpha, i32 width, i32 height, math::vec2 units, float detail, float cutoff);

// Each point follows the bones nearest to it, up to four, more the nearer. Fills `influences` and `weights`.
void autoWeights(SpriteSkin& skin);
// Where a bone ends, at rest.
math::vec2 boneEnd(const SpriteBone& bone);
// How much a point follows a bone: 0 to 1.
float pointWeight(const SpriteSkin& skin, usize point, i32 bone);
// Paints a bone's weight at points within `radius` of `at` (sprite units), by `amount` at the middle and less to the edge
// (below 0: takes it away). The rest of each point's weight is shared out as it was, among four bones at most. True when
// something changed.
bool paintWeight(SpriteSkin& skin, math::vec2 at, float radius, i32 bone, float amount);
// Takes a bone out, and those that hang from it with it; the rest are renumbered, and so are the points' weights.
void removeBone(SpriteSkin& skin, i32 bone);
// Whether the mesh and weights belong together (the same number of points; triangles that name them).
bool skinReady(const SpriteSkin& skin);

// A place in the plane: where its middle is, and where its right and its up go.
struct Place2D {
    math::vec2 x{1.0f, 0.0f}, y{0.0f, 1.0f}, at{};
    math::vec2 way(math::vec2 v) const { return x * v.x + y * v.y; }
    math::vec2 point(math::vec2 p) const { return at + way(p); }
    float area() const { return x.x * y.y - x.y * y.x; } // below 0: mirrored
    Place2D operator*(const Place2D& b) const { return {way(b.x), way(b.y), point(b.at)}; }
    Place2D inverse() const; // of one without any size, as if it had
    static Place2D of(const BonePlace2D& p);
    BonePlace2D parts() const;
};
// Where a bone is at rest on the sprite, and the same without its size and slant, which its points were placed by.
Place2D boneRest(const SpriteBone& bone);
Place2D boneHold(const SpriteBone& bone);
// A bone's end, on the bone.
math::vec2 boneTip(const SpriteBone& bone);

// Where an object's Sprite Skin lies in the world: its picture's middle, its scale, flip and turn. Without `textures` (or
// a picture that can be read), as if the picture's pivot is its middle.
struct SkinPlace {
    math::vec2 center{}, scale{1.0f, 1.0f};
    float cos = 1.0f, sin = 0.0f;
    bool flip = false;
    math::vec2 toWorld(math::vec2 p) const;
    math::vec2 toLocal(math::vec2 w) const;
};
SkinPlace skinPlace(const Scene& scene, EntityId id, render::TextureCache* textures);

// Inverse kinematics (D-378), in the sprite's units: a bone's end to `point`, turning `bones` of them, or with `look` only
// the bone itself towards it, by `limit` radians at most.
struct SkinAim {
    i32 bone = -1;
    math::vec2 point{};
    i32 toBone = -1; // its start, in place of `point`
    i32 bones = 2;
    SpriteBend bend = SpriteBend::AsPosed;
    std::optional<math::vec2> pole{}; // the side an elbow goes to, in place of `bend`
    float weight = 1.0f;
    bool look = false;
    float limit = math::kPi;
};
// Turns bones that are at `places` on the sprite, and those that hang from them.
void aimBones(const SpriteSkin& skin, std::span<Place2D> places, const SkinAim& aim);
// What a skin's `reaches` and `aims` ask for, in its own units. Those that name no bone or no target are left out.
std::vector<SkinAim> skinAims(const Scene& scene, EntityId id, const SpriteSkin& skin, render::TextureCache* textures);

// Where a bone starts and ends now, in the sprite's units: posed, or at rest.
void bonePlace(const SpriteSkin& skin, usize bone, math::vec2& start, math::vec2& end);

// Poses the bones: the clip at `seconds` (round and round when it loops), blended over `from` at `fromSeconds` by 1 -
// `part`; then the skin's turns, then `aims`. Writes skin.pose. Without a clip, at rest with those.
void poseSpriteSkin(SpriteSkin& skin, const AnimationClip2D* clip, float seconds, const AnimationClip2D* from = nullptr, float fromSeconds = 0.0f,
                    float part = 1.0f, std::span<const SkinAim> aims = {});
// Where its points are now, in the sprite's units: moved by the pose (at rest when there's none). `turns`: how far each
// point's part of the picture is turned, radians.
void skinnedPoints(const SpriteSkin& skin, std::vector<math::vec2>& out, std::vector<float>* turns = nullptr);
// The box around what it shows now, in the sprite's units: x0, y0, x1, y1. Nothing when it shows nothing.
std::optional<math::vec4> skinBounds(const SpriteSkin& skin);
// Whether it wears an outfit: the name is one of those in `outfit`, between its commas.
bool wears(const SpriteSkin& skin, std::string_view outfit);
// The outfits its parts have, in order.
std::vector<std::string> outfitsOf(const SpriteSkin& skin);
// The sprite's triangles in the world (D-299): `place` is where its middle is, `scale` and `flip` how it's sized and
// mirrored, `rotation` how it's turned; `uvRect` its frame in the texture (u0, v0, u1, v1, v down) and `frame` the
// frame's size in the sprite's units. One mesh, or from the back one for each run of slots that are drawn alike.
struct SkinMesh {
    render::SpriteMesh mesh;
    bool additive = false;
};
std::vector<SkinMesh> skinMeshes(const SpriteSkin& skin, math::vec2 place, math::vec2 scale, bool flip, float rotation, math::vec4 uvRect,
                                 math::vec2 frame);

} // namespace ayana::scene
