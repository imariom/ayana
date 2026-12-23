#include "ayana/assets/Image.h"

#include "ayana/assets/Aseprite.h"
#include "ayana/assets/Sky.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <array>
#include <cmath>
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
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace ayana::assets {

std::optional<ImageData> decodeImage(std::span<const u8> encoded) {
    if (isAseprite(encoded)) { // its frames as a sheet (D-282)
        std::optional<AsepriteFile> file = readAseprite(encoded);
        if (!file) return std::nullopt;
        return asepriteSheet(*file).image;
    }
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

std::optional<HdrImage> decodeHdr(std::span<const u8> encoded) {
    int w = 0, h = 0, comp = 0;
    const int size = static_cast<int>(encoded.size());
    if (!stbi_is_hdr_from_memory(encoded.data(), size)) return std::nullopt;
    float* pixels = stbi_loadf_from_memory(encoded.data(), size, &w, &h, &comp, 3);
    if (!pixels) return std::nullopt;
    HdrImage img{static_cast<u32>(w), static_cast<u32>(h), {}};
    img.pixels.resize(static_cast<usize>(w) * static_cast<usize>(h));
    for (usize i = 0; i < img.pixels.size(); ++i) img.pixels[i] = {pixels[i * 3], pixels[i * 3 + 1], pixels[i * 3 + 2]};
    stbi_image_free(pixels);
    return img;
}

std::optional<ImageData> loadImage(const std::filesystem::path& file) {
    const std::optional<std::vector<u8>> bytes = readFile(file);
    if (!bytes) {
        log::error("Can't open image {}", file.string());
        return std::nullopt;
    }
    auto img = decodeImage(*bytes);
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

std::vector<u8> mipChain(const ImageData& image, bool color) {
    static const std::array<float, 256> toLinear = [] {
        std::array<float, 256> t{};
        for (usize i = 0; i < 256; ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            t[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    const auto toSrgb = [](float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; };
    std::vector<u8> out = image.rgba;
    u32 w = image.width, h = image.height;
    usize from = 0; // where the level before starts
    while (w > 1 || h > 1) {
        const u32 nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
        const usize to = out.size();
        out.resize(to + usize{nw} * nh * 4);
        for (u32 y = 0; y < nh; ++y)
            for (u32 x = 0; x < nw; ++x) {
                // The 2 x 2 pixels it stands for; the last column or row twice when there's only one.
                const u32 xs[2] = {std::min(x * 2, w - 1), std::min(x * 2 + 1, w - 1)}, ys[2] = {std::min(y * 2, h - 1), std::min(y * 2 + 1, h - 1)};
                for (usize c = 0; c < 4; ++c) {
                    float sum = 0.0f;
                    for (const u32 sy : ys)
                        for (const u32 sx : xs) {
                            const u8 v = out[from + (usize{sy} * w + sx) * 4 + c];
                            sum += color && c < 3 ? toLinear[v] : static_cast<float>(v) / 255.0f;
                        }
                    const float mean = color && c < 3 ? toSrgb(sum * 0.25f) : sum * 0.25f;
                    out[to + (usize{y} * nw + x) * 4 + c] = static_cast<u8>(std::lround(std::clamp(mean, 0.0f, 1.0f) * 255.0f));
                }
            }
        from = to;
        w = nw;
        h = nh;
    }
    return out;
}

} // namespace ayana::assets
