#pragma once

// Simulated pixel worlds (TODO 4.23, D-298): a grid of cells, each empty or of a material that behaves as it should,
// stepped 60 times a second in chunks of 64 x 64, only those where something moves, on worker threads.
//   Sand falls and piles; water falls and spreads; fire burns wood, dies down into smoke, and goes out in water; smoke
//   rises and thins; stone and wood stay put.
// The Pixel World component (Components.h) has the settings; its runtime fields hold the cells, their colors for drawing,
// and which chunks changed. 2D physics makes colliders of its solid cells, and a body that hits them hard enough
// breaks them into sand (PhysicsSystem2D).

#include "ayana/scene/Scene.h"

#include <string_view>

namespace ayana::scene {

inline constexpr u32 kPixelChunk = 64;

// Its cells made afresh from its settings (Terrain, Seed), when they aren't, or the settings changed.
void preparePixelWorld(PixelWorld& w);
// One step of 1/60 s.
void stepPixelWorld(PixelWorld& w);

// The cell at a point in the world (the object's bottom-left corner is cell 0, 0), or -1 outside.
i64 pixelCellAt(const PixelWorld& w, const math::mat4& world, math::vec2 point);
// Every cell within `radius` of a point becomes `material` (Empty clears). Returns how many changed.
u32 paintPixels(PixelWorld& w, const math::mat4& world, math::vec2 point, float radius, PixelMaterial material);
// Stone and wood within `radius` of a point break into sand. Returns how many did.
u32 crumblePixels(PixelWorld& w, const math::mat4& world, math::vec2 point, float radius);

// What 2D physics treats as solid: stone, wood and sand.
bool pixelSolid(PixelMaterial m);
std::string_view pixelMaterialName(PixelMaterial m);
bool pixelMaterialNamed(std::string_view name, PixelMaterial& m);

} // namespace ayana::scene
