#pragma once

#include "ayana/render/Mesh.h"

#include <vector>

namespace ayana::render {

// What a kind of plant without a model of its own looks like (D-368). One unit high, standing on the ground, with simpler versions.
enum class PlantShape : u32 { Grass, Flower };

// Its parts: a tuft of blades; or a flower's stem with its leaves, and its head, which has the second color all over.
std::vector<MeshData> plantShape(PlantShape shape);

} // namespace ayana::render
