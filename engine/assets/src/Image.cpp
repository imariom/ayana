#include "ayana/assets/Image.h"

#include "ayana/core/Log.h"

#include <fstream>
#include <iterator>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#include <stb_image.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace ayana::assets {

std::optional<ImageData> decodeImage(std::span<const u8> encoded) {
    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &w, &h, &comp, 4);
    if (!pixels) return std::nullopt;
    ImageData img;
    img.width = static_cast<u32>(w);
    img.height = static_cast<u32>(h);
    img.rgba.assign(pixels, pixels + static_cast<usize>(w) * static_cast<usize>(h) * 4);
    stbi_image_free(pixels);
    return img;
}

std::optional<ImageData> loadImage(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        log::error("Can't open image {}", file.string());
        return std::nullopt;
    }
    const std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto img = decodeImage(bytes);
    if (!img) log::error("Can't decode image {}: {}", file.string(), stbi_failure_reason());
    return img;
}

ImageData upscaleNearest(const ImageData& image, u32 factor) {
    if (factor <= 1) return image;
    ImageData out;
    out.width = image.width * factor;
    out.height = image.height * factor;
    out.rgba.resize(static_cast<usize>(out.width) * out.height * 4);
    for (u32 y = 0; y < out.height; ++y)
        for (u32 x = 0; x < out.width; ++x) {
            const usize src = (static_cast<usize>(y / factor) * image.width + x / factor) * 4;
            const usize dst = (static_cast<usize>(y) * out.width + x) * 4;
            for (usize c = 0; c < 4; ++c) out.rgba[dst + c] = image.rgba[src + c];
        }
    return out;
}

} // namespace ayana::assets
