#pragma once

#include "ayana/assets/Image.h"
#include "ayana/core/Types.h"

#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace ayana::render {

// A picture that a script draws while the game runs (texture.*, D-375). Sprites, UI and particles name it as they name a file.
struct MadePicture {
    assets::ImageData image; // RGBA8, sRGB, from the top
    bool smooth = false;
    u64 version = 0;         // another with each change, and never one that was used before
};
inline constexpr std::string_view kMadePrefix = "made:"; // no file's path starts so
using MadePictures = std::map<std::string, MadePicture, std::less<>>; // by name, with the prefix

} // namespace ayana::render
