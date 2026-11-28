#pragma once

#include "ayana/scene/Scene.h"

// Builders for the Sandbox sample scenes. The editor writes them to
// samples/Sandbox/Assets/Scenes with --write-sample-scenes; the .scene files
// in the repository are the source of truth after that (edit them in the editor).

namespace ayana::scene {

// The 3D showcase: camera, sun, a spinning cube, a metal sphere, glTF trees and a rock.
Scene makeShowcase3D();
// The 2D platformer level (step 10). Until then: the built-in 2D demo.
Scene makePlatformer();

} // namespace ayana::scene
