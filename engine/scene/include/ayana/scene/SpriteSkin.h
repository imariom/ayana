#pragma once

// Sprite mesh deformation (TODO 4.24, D-299): a Sprite Skin's mesh, made from the outline of its picture; its weights;
// and its bones as a 3D skeleton (Animation3D's Rig), so that clips pose it with the same code as models.

#include "ayana/math/Math.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Animation3D.h"
#include "ayana/scene/Components.h"
#include "ayana/render/Sprite.h"

#include <span>
#include <vector>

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

// The bones as a skeleton: a node and a joint each, in the order of `bones` (a parent listed after its child counts as
// none). The joints' rest is where the bones lie.
struct SpriteRig {
    Rig rig;
    u64 madeFor = 0; // boneHash
};
u64 boneHash(const SpriteSkin& skin);
// The skin's rig, made again when its bones changed.
const SpriteRig& spriteRig(SpriteSkin& skin);
// A clip's bone tracks as a model clip over `rig`: the keys added to where each bone rests. Tracks of bones it doesn't
// have are left out.
assets::ModelClip boneClip(const AnimationClip2D& clip, const SpriteSkin& skin, const Rig& rig);
// Poses the bones: the clip at `seconds` (round and round when it loops), blended over `from` at `fromSeconds` by 1 -
// `part`; then the skin's turns. Writes skin.pose. Without a clip, at rest with its turns.
void poseSpriteSkin(SpriteSkin& skin, const AnimationClip2D* clip, float seconds, const AnimationClip2D* from = nullptr, float fromSeconds = 0.0f,
                    float part = 1.0f);
// Where its points are now, in the sprite's units: moved by the pose (at rest when there's none). `turns`: how far each
// point's part of the picture is turned, radians.
void skinnedPoints(const SpriteSkin& skin, std::vector<math::vec2>& out, std::vector<float>* turns = nullptr);
// The sprite's triangles in the world (D-299): `place` is where its middle is, `scale` and `flip` how it's sized and
// mirrored, `rotation` how it's turned; `uvRect` its frame in the texture (u0, v0, u1, v1, v down) and `frame` the
// frame's size in the sprite's units.
render::SpriteMesh spriteMeshDraw(const SpriteSkin& skin, math::vec2 place, math::vec2 scale, bool flip, float rotation, math::vec4 uvRect,
                                  math::vec2 frame);

} // namespace ayana::scene
