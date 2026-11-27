#pragma once

#include "ayana/core/Types.h"

#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace ayana::assets {

// Decoded image, always 8-bit RGBA, rows top to bottom, tightly packed.
struct ImageData {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> rgba;
};

// Decodes PNG, JPEG, TGA or BMP (stb_image). Returns nullopt on failure.
std::optional<ImageData> decodeImage(std::span<const u8> encoded);
std::optional<ImageData> loadImage(const std::filesystem::path& file);

// Nearest-neighbor upscale by an integer factor (crisp pixel-art previews).
ImageData upscaleNearest(const ImageData& image, u32 factor);

} // namespace ayana::assets
