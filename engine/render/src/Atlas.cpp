#include "ayana/render/Atlas.h"

#include <algorithm>
#include <cstring>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_RECT_PACK_IMPLEMENTATION
#define STBRP_STATIC
#include <stb_rect_pack.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace ayana::render {

namespace {

constexpr u32 kBorder = 2;

// Returns how many fit.
usize place(std::vector<stbrp_rect>& rects, u32 width, u32 height) {
    std::vector<stbrp_node> nodes(width);
    stbrp_context context;
    stbrp_init_target(&context, static_cast<int>(width), static_cast<int>(height), nodes.data(), static_cast<int>(width));
    stbrp_pack_rects(&context, rects.data(), static_cast<int>(rects.size()));
    return static_cast<usize>(std::ranges::count_if(rects, [](const stbrp_rect& r) { return r.was_packed != 0; }));
}

} // namespace

AtlasPage packAtlas(std::span<const assets::ImageData* const> images, u32 maxSide) {
    AtlasPage page;
    page.places.resize(images.size());
    if (images.empty() || maxSide == 0) return page;
    std::vector<stbrp_rect> rects(images.size());
    for (usize i = 0; i < images.size(); ++i) {
        rects[i].id = static_cast<int>(i);
        rects[i].w = static_cast<stbrp_coord>(images[i]->width + 2 * kBorder);
        rects[i].h = static_cast<stbrp_coord>(images[i]->height + 2 * kBorder);
    }
    // Doubled, the width first, until everything fits or it can't grow.
    u32 width = std::min(64u, maxSide), height = width;
    while (place(rects, width, height) < rects.size() && (width < maxSide || height < maxSide))
        (width <= height && width < maxSide ? width : height) *= 2;
    page.image.width = width;
    page.image.height = height;
    page.image.rgba.assign(usize{width} * height * 4, 0);
    for (const stbrp_rect& r : rects) {
        if (!r.was_packed) continue;
        const assets::ImageData& from = *images[static_cast<usize>(r.id)];
        for (u32 y = 0; y < from.height + 2 * kBorder; ++y) {
            const u32 row = std::min(y < kBorder ? 0 : y - kBorder, from.height - 1);
            const u8* src = from.rgba.data() + usize{row} * from.width * 4;
            u8* dst = page.image.rgba.data() + (usize{static_cast<u32>(r.y) + y} * width + static_cast<u32>(r.x)) * 4;
            for (u32 x = 0; x < kBorder; ++x) {
                std::memcpy(dst + usize{x} * 4, src, 4);
                std::memcpy(dst + usize{kBorder + from.width + x} * 4, src + usize{from.width - 1} * 4, 4);
            }
            std::memcpy(dst + usize{kBorder} * 4, src, usize{from.width} * 4);
        }
        page.places[static_cast<usize>(r.id)] = {static_cast<u32>(r.x) + kBorder, static_cast<u32>(r.y) + kBorder};
    }
    return page;
}

} // namespace ayana::render
