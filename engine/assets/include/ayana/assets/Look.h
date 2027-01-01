#pragma once

// Looks as `.cube` files (TODO 9.5, D-449): the lookup tables that color grading tools write, after Adobe's Cube LUT Specification 1.0,
// with the input ranges and the curve before the table that DaVinci Resolve adds.

#include "ayana/assets/Image.h"
#include "ayana/core/Types.h"

#include <optional>
#include <string>
#include <string_view>

namespace ayana::assets {

constexpr u32 kLargestLook = 65; // squares in a strip, and the colors along each side of one

// The table as the strip that a Look is (D-353): `size` squares side by side, red across, green down, blue from square to square.
std::optional<ImageData> readCube(std::string_view text, std::string* error = nullptr);

} // namespace ayana::assets
