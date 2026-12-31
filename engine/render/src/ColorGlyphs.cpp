// Glyphs in the font's own colors: emoji (D-442). Fonts keep them as shapes with colors and gradients (COLR), which HarfBuzz paints at any size, or as PNG
// pictures of one size (CBDT, sbix), which are scaled.

#include "TextShaping.h"
#include "ayana/assets/Image.h"

#include <hb-ot.h>
#include <hb-raster.h>
#include <hb.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace ayana::render {

namespace {

struct Free {
    void operator()(hb_raster_paint_t* p) const { hb_raster_paint_destroy(p); }
    void operator()(hb_raster_image_t* i) const { hb_raster_image_destroy(i); }
    void operator()(hb_blob_t* b) const { hb_blob_destroy(b); }
};
template <typename T>
using Owned = std::unique_ptr<T, Free>;

u8 plain(float premultiplied, float alpha) { return static_cast<u8>(std::clamp(premultiplied * 255.0f / alpha + 0.5f, 0.0f, 255.0f)); }

// Pixels that aren't seen take their neighbours' color, so that filtering a turned or scaled emoji doesn't darken its edge.
void bleed(Font::Bitmap& b) {
    const std::vector<u8> from = b.rgba;
    const auto at = [&](int x, int y) { return (static_cast<usize>(y) * static_cast<usize>(b.width) + static_cast<usize>(x)) * 4; };
    for (int y = 0; y < b.height; ++y)
        for (int x = 0; x < b.width; ++x) {
            if (from[at(x, y) + 3] != 0) continue;
            u32 sum[3] = {}, n = 0;
            for (int j = std::max(0, y - 1); j <= std::min(b.height - 1, y + 1); ++j)
                for (int i = std::max(0, x - 1); i <= std::min(b.width - 1, x + 1); ++i)
                    if (from[at(i, j) + 3] != 0) {
                        for (usize c = 0; c < 3; ++c) sum[c] += from[at(i, j) + c];
                        ++n;
                    }
            for (usize c = 0; n && c < 3; ++c) b.rgba[at(x, y) + c] = static_cast<u8>(sum[c] / n);
        }
}

// An empty picture with a pixel of room on each side.
Font::Bitmap empty(int left, int top, int width, int height) {
    Font::Bitmap b;
    b.left = left - 1;
    b.top = top - 1;
    b.width = width + 2;
    b.height = height + 2;
    b.rgba.assign(static_cast<usize>(b.width) * static_cast<usize>(b.height) * 4, 0);
    return b;
}

Font::Bitmap painted(hb_font_t* font, u32 glyph, const hb_glyph_extents_t& box, float scale) {
    const Owned<hb_raster_paint_t> paint{hb_raster_paint_create_or_fail()};
    if (!paint) return {};
    hb_raster_paint_set_transform(paint.get(), scale, 0, 0, scale, 0, 0);
    hb_raster_paint_set_foreground(paint.get(), HB_COLOR(255, 255, 255, 255)); // the parts that take the text's color
    if (!hb_raster_paint_set_glyph_extents(paint.get(), &box)) return {};
    if (!hb_raster_paint_glyph_or_fail(paint.get(), font, glyph)) return {};
    const Owned<hb_raster_image_t> image{hb_raster_paint_render(paint.get())};
    if (!image || hb_raster_image_get_format(image.get()) != HB_RASTER_FORMAT_BGRA32) return {};
    hb_raster_extents_t e;
    hb_raster_image_get_extents(image.get(), &e);
    const u8* from = hb_raster_image_get_buffer(image.get());
    if (!from || e.width == 0 || e.height == 0) return {};
    const int w = static_cast<int>(e.width), h = static_cast<int>(e.height);
    Font::Bitmap b = empty(e.x_origin, -(e.y_origin + h), w, h);
    for (int y = 0; y < h; ++y) // its rows go from the bottom up
        for (int x = 0; x < w; ++x) {
            const u8* p = from + static_cast<usize>(h - 1 - y) * e.stride + static_cast<usize>(x) * 4;
            if (p[3] == 0) continue;
            u8* to = &b.rgba[(static_cast<usize>(y + 1) * static_cast<usize>(b.width) + static_cast<usize>(x + 1)) * 4];
            const float a = p[3];
            for (usize c = 0; c < 3; ++c) to[c] = plain(p[2 - c], a);
            to[3] = p[3];
        }
    return b;
}

Font::Bitmap pictured(hb_font_t* font, u32 glyph, const hb_glyph_extents_t& box, float scale) {
    const Owned<hb_blob_t> png{hb_ot_color_glyph_reference_png(font, glyph)};
    unsigned size = 0;
    const char* data = png ? hb_blob_get_data(png.get(), &size) : nullptr;
    if (!data || size == 0) return {};
    const std::optional<assets::ImageData> image = assets::decodeImage(std::span(reinterpret_cast<const u8*>(data), size));
    if (!image || image->width == 0 || image->height == 0) return {};
    const int w = std::max(1, static_cast<int>(std::lround(static_cast<float>(box.width) * scale))), h = std::max(1, static_cast<int>(std::lround(static_cast<float>(-box.height) * scale)));
    Font::Bitmap b = empty(static_cast<int>(std::lround(static_cast<float>(box.x_bearing) * scale)), -static_cast<int>(std::lround(static_cast<float>(box.y_bearing) * scale)), w, h);
    // Each pixel is the average of what it covers, and between pixels when it's drawn larger than it is.
    struct Reach {
        int from, to;
        float low, high;
    };
    const auto reach = [](int i, int to, u32 from) {
        const float step = static_cast<float>(from) / static_cast<float>(to), middle = (static_cast<float>(i) + 0.5f) * step, half = std::max(step, 1.0f) * 0.5f;
        const float low = std::max(0.0f, middle - half), high = std::min(static_cast<float>(from), middle + half);
        return Reach{static_cast<int>(low), std::min(static_cast<int>(from), static_cast<int>(std::ceil(high))), low, high};
    };
    const auto part = [](const Reach& r, int i) { return std::max(0.0f, std::min(r.high, static_cast<float>(i + 1)) - std::max(r.low, static_cast<float>(i))); };
    for (int y = 0; y < h; ++y) {
        const Reach down = reach(y, h, image->height);
        for (int x = 0; x < w; ++x) {
            const Reach along = reach(x, w, image->width);
            float sum[4] = {}, all = 0;
            for (int j = down.from; j < down.to; ++j)
                for (int i = along.from; i < along.to; ++i) {
                    const float share = part(down, j) * part(along, i);
                    const u8* p = &image->rgba[(static_cast<usize>(j) * image->width + static_cast<usize>(i)) * 4];
                    const float a = share * static_cast<float>(p[3]);
                    for (usize c = 0; c < 3; ++c) sum[c] += a * static_cast<float>(p[c]) / 255.0f;
                    sum[3] += a;
                    all += share;
                }
            if (all <= 0.0f || sum[3] / all < 0.5f) continue;
            u8* to = &b.rgba[(static_cast<usize>(y + 1) * static_cast<usize>(b.width) + static_cast<usize>(x + 1)) * 4];
            for (usize c = 0; c < 3; ++c) to[c] = plain(sum[c], sum[3]);
            to[3] = static_cast<u8>(std::min(255.0f, sum[3] / all + 0.5f));
        }
    }
    return b;
}

} // namespace

bool hasColorGlyphs(hb_font_t* font) {
    hb_face_t* face = hb_font_get_face(font);
    return hb_ot_color_has_paint(face) || hb_ot_color_has_layers(face) || hb_ot_color_has_png(face);
}

Font::Bitmap colorGlyph(hb_font_t* font, u32 glyph, float px) {
    int unitsX = 0, unitsY = 0;
    hb_font_get_scale(font, &unitsX, &unitsY);
    const float scale = px / static_cast<float>(std::max(1, unitsX));
    hb_glyph_extents_t box{};
    if (!hb_font_get_glyph_extents(font, glyph, &box) || box.width <= 0 || box.height >= 0) return {};
    // A damaged font can claim any size; no real emoji is more than a few ems.
    const float limit = std::max(64.0f, px * 8.0f), units = limit / scale;
    if (static_cast<float>(box.width) > units || static_cast<float>(-box.height) > units || std::abs(static_cast<float>(box.x_bearing)) > units || std::abs(static_cast<float>(box.y_bearing)) > units) return {};
    Font::Bitmap b = painted(font, glyph, box, scale);
    if (b.rgba.empty()) b = pictured(font, glyph, box, scale);
    if (!b.rgba.empty()) bleed(b);
    return b;
}

} // namespace ayana::render
