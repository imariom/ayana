#pragma once

#include "ayana/physics/World2D.h"

// A character moved by the game instead of by forces (TODO 1.5, D-215): it goes where it's told, slides along what it
// meets, climbs slopes and steps, stays on the ground going down, and rides what it stands on.

namespace ayana::physics {

struct CharacterDef {
    RoundShape shape;         // around its position; doesn't turn
    float maxSlope = 50.0f;   // degrees from level: steeper ground is a wall
    float stepHeight = 0.25f; // climbs ledges up to this, and stays on the ground going down them
    float gravityScale = 1.0f; // times the world's; 0 has no ground at all (a top-down game)
    float pushForce = 20.0f;  // at most this hard against dynamic bodies
    bool fallThrough = false; // one-way platforms don't hold it
    QueryFilter filter;       // what it collides with
};

struct CharacterState {
    math::vec2 position{};
    // World units a second, relative to what it stands on. Set it before each move: the sideways speed is kept along
    // the slope, and going up leaves the ground. A move takes away what a wall, the ground or a ceiling stopped.
    math::vec2 velocity{};
    bool onGround = false;
    bool onCeiling = false;
    int onWall = 0; // the side with the wall: -1 left, 1 right
    math::vec2 groundNormal{0.0f, 1.0f};
    BodyId ground;
};

// One step of `dt` seconds. Changes `state` only; the caller moves the body there.
void moveCharacter(World2D& world, const CharacterDef& def, CharacterState& state, float dt);

// The shapes a character can have. A box has slightly rounded corners, so it doesn't catch on edges.
RoundShape roundBox(math::vec2 halfExtents, math::vec2 offset);
RoundShape roundCircle(float radius, math::vec2 offset);
RoundShape roundCapsule(math::vec2 a, math::vec2 b, float radius);

} // namespace ayana::physics
