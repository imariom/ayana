#pragma once

#include "ayana/scene/Scene.h"

// Builders for the Sandbox sample scenes. The editor writes them to
// samples/Sandbox/Assets/Scenes with --write-sample-scenes; the .scene files
// in the repository are the source of truth after that (edit them in the editor).

namespace ayana::scene {

// The 3D showcase: camera, sun, a spinning cube, a metal sphere, glTF trees and a rock.
Scene makeShowcase3D();
// The 2D platformer: a 64-tile level with pits, platforms, coins, slimes, a
// goal door, a following game camera with a score HUD, and music.
Scene makePlatformer();
// The physics demonstration (polish 4.7): coins on the ground that the ground check ignores, a one-way platform,
// a moving platform over a pit, a low-gravity zone, and a fast ball against a thin moving wall.
Scene makePhysicsDemo();
// The effects demonstration (polish 5.7, D-144): particle presets, 2D shadows, a key-triggered explosion and a
// reflecting pond, at night.
Scene makeEffectsDemo();

} // namespace ayana::scene
