#include "ayana/assets/Aseprite.h"

#include <stb_image.h> // its zlib decoder: the cels' pixels are deflated

#include <algorithm>
#include <array>
#include <iterator>
#include <cmath>
#include <cstdlib>
#include <format>
#include <map>
#include <numeric>

namespace ayana::assets {

namespace {

// Little-endian reads that never run past the end: a damaged file gives zeros and `bad`.
struct Bytes {
    std::span<const u8> data;
    usize at = 0;
    bool bad = false;
    bool has(usize n) {
        if (at + n <= data.size()) return true;
        bad = true;
        at = data.size();
        return false;
    }
    u8 byte() { return has(1) ? data[at++] : 0; }
    u16 word() {
        if (!has(2)) return 0;
        const u16 v = static_cast<u16>(data[at] | (data[at + 1] << 8));
        at += 2;
        return v;
    }
    i16 shortValue() { return static_cast<i16>(word()); }
    u32 dword() {
        if (!has(4)) return 0;
        const u32 v = u32{data[at]} | (u32{data[at + 1]} << 8) | (u32{data[at + 2]} << 16) | (u32{data[at + 3]} << 24);
        at += 4;
        return v;
    }
    i32 longValue() { return static_cast<i32>(dword()); }
    std::string string() {
        const u16 n = word();
        if (!has(n)) return {};
        std::string s(reinterpret_cast<const char*>(data.data() + at), n);
        at += n;
        return s;
    }
    void skip(usize n) {
        if (has(n)) at += n;
    }
};

struct Layer {
    bool visible = true;
    u16 type = 0; // 0 pixels, 1 group, 2 tilemap
    u16 level = 0;
    u8 opacity = 255;
};

struct Cel {
    i32 x = 0, y = 0;
    u32 width = 0, height = 0;
    u8 opacity = 255;
    i32 z = 0;
    std::vector<u8> pixels; // in the file's color depth
    i32 linkedFrame = -1;   // its pixels are another frame's cel of the same layer
};

struct Slice {
    std::string name;
    // From its frame on: where the pivot is on the canvas.
    std::map<u32, math::vec2> pivots;
};

std::array<u8, 4> colorOf(const u8* p, u16 depth, const std::vector<std::array<u8, 4>>& palette, u8 transparent) {
    if (depth == 32) return {p[0], p[1], p[2], p[3]};
    if (depth == 16) return {p[0], p[0], p[0], p[1]};
    const u8 i = p[0];
    if (i == transparent || i >= palette.size()) return {0, 0, 0, 0};
    return palette[i];
}

} // namespace

bool isAseprite(std::span<const u8> bytes) { return bytes.size() >= 128 && bytes[4] == 0xE0 && bytes[5] == 0xA5; }

std::optional<AsepriteFile> readAseprite(std::span<const u8> bytes, std::string* error) {
    const auto fail = [&](std::string why) -> std::optional<AsepriteFile> {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    if (!isAseprite(bytes)) return fail("it isn't an Aseprite file");
    Bytes b{bytes};
    b.dword(); // the file's size
    b.word();  // the magic number
    const u16 frameCount = b.word();
    AsepriteFile file;
    file.width = b.word();
    file.height = b.word();
    const u16 depth = b.word();
    const u32 flags = b.dword();
    b.word(); // the old speed
    b.skip(8);
    const u8 transparent = b.byte();
    b.skip(3);
    b.word(); // the number of colors
    b.skip(128 - b.at);
    if (depth != 32 && depth != 16 && depth != 8) return fail(std::format("its color depth, {} bits, isn't one Aseprite writes", depth));
    if (file.width == 0 || file.height == 0 || file.width > 16384 || file.height > 16384) return fail("its canvas size can't be right");
    const bool layerOpacity = (flags & 1) != 0;
    const usize pixelBytes = depth / 8;

    std::vector<Layer> layers;
    std::vector<std::array<u8, 4>> palette;
    std::vector<std::map<usize, Cel>> cels(frameCount); // by frame, then layer
    std::vector<Slice> slices;
    for (u16 f = 0; f < frameCount && !b.bad; ++f) {
        const usize frameStart = b.at;
        const u32 frameBytes = b.dword();
        if (b.word() != 0xF1FA) return fail(std::format("frame {} is damaged", f));
        const u16 oldChunks = b.word();
        AsepriteFile::Frame frame;
        frame.milliseconds = std::max<u32>(1, b.word());
        b.skip(2);
        const u32 newChunks = b.dword();
        const u32 chunks = newChunks ? newChunks : oldChunks;
        for (u32 c = 0; c < chunks && !b.bad; ++c) {
            const usize chunkStart = b.at;
            const u32 size = b.dword();
            const u16 type = b.word();
            if (size < 6 || chunkStart + size > bytes.size()) return fail(std::format("a part of frame {} is damaged", f));
            Bytes in{bytes.subspan(chunkStart + 6, size - 6)};
            switch (type) {
            case 0x2004: { // a layer
                Layer l;
                const u16 layerFlags = in.word();
                l.visible = (layerFlags & 1) != 0;
                l.type = in.word();
                l.level = in.word();
                in.skip(4); // default size
                in.word();  // the blend mode: drawn as Normal
                l.opacity = layerOpacity ? in.byte() : 255;
                layers.push_back(l);
                break;
            }
            case 0x2005: { // a cel
                const u16 layer = in.word();
                Cel cel;
                cel.x = in.shortValue();
                cel.y = in.shortValue();
                cel.opacity = in.byte();
                const u16 kind = in.word();
                cel.z = in.shortValue();
                in.skip(5);
                if (kind == 1) {
                    cel.linkedFrame = in.word();
                } else if (kind == 0 || kind == 2) {
                    cel.width = in.word();
                    cel.height = in.word();
                    const usize want = usize{cel.width} * cel.height * pixelBytes;
                    if (kind == 0) {
                        if (!in.has(want)) return fail(std::format("a cel in frame {} is damaged", f));
                        cel.pixels.assign(in.data.begin() + static_cast<std::ptrdiff_t>(in.at), in.data.begin() + static_cast<std::ptrdiff_t>(in.at + want));
                    } else {
                        int got = 0;
                        char* out = stbi_zlib_decode_malloc_guesssize_headerflag(reinterpret_cast<const char*>(in.data.data() + in.at),
                                                                                 static_cast<int>(in.data.size() - in.at), static_cast<int>(want), &got, 1);
                        if (!out || static_cast<usize>(got) < want) {
                            std::free(out);
                            return fail(std::format("a cel in frame {} can't be uncompressed", f));
                        }
                        cel.pixels.assign(reinterpret_cast<u8*>(out), reinterpret_cast<u8*>(out) + want);
                        std::free(out);
                    }
                } else {
                    break; // a tilemap's cel: not drawn
                }
                cels[f][layer] = std::move(cel);
                break;
            }
            case 0x2018: { // tags
                const u16 count = in.word();
                in.skip(8);
                for (u16 t = 0; t < count && !in.bad; ++t) {
                    AsepriteFile::Tag tag;
                    tag.from = in.word();
                    tag.to = in.word();
                    tag.direction = static_cast<AsepriteFile::Tag::Direction>(std::min<u8>(in.byte(), 3));
                    tag.repeat = in.word();
                    in.skip(10); // reserved, and its color
                    tag.name = in.string();
                    if (tag.from <= tag.to && tag.to < frameCount) file.tags.push_back(std::move(tag));
                }
                break;
            }
            case 0x2019: { // the palette
                in.dword(); // its new size
                const u32 first = in.dword(), last = in.dword();
                in.skip(8);
                if (last >= 4096 || first > last) break;
                if (palette.size() <= last) palette.resize(last + 1, {0, 0, 0, 255});
                for (u32 i = first; i <= last && !in.bad; ++i) {
                    const u16 entryFlags = in.word();
                    palette[i] = {in.byte(), in.byte(), in.byte(), in.byte()};
                    if (entryFlags & 1) in.string();
                }
                break;
            }
            case 0x0004:
            case 0x0011: { // an old palette, used when there's no new one
                if (!palette.empty()) break;
                const u16 packets = in.word();
                usize index = 0;
                for (u16 p = 0; p < packets && !in.bad; ++p) {
                    index += in.byte();
                    usize n = in.byte();
                    if (n == 0) n = 256;
                    for (usize i = 0; i < n && !in.bad; ++i, ++index) {
                        u8 r = in.byte(), g = in.byte(), bl = in.byte();
                        if (type == 0x0011) { // 0 to 63
                            r = static_cast<u8>(r * 255 / 63);
                            g = static_cast<u8>(g * 255 / 63);
                            bl = static_cast<u8>(bl * 255 / 63);
                        }
                        if (palette.size() <= index) palette.resize(index + 1, {0, 0, 0, 255});
                        palette[index] = {r, g, bl, 255};
                    }
                }
                break;
            }
            case 0x2022: { // a slice: its pivot, if it has one
                const u32 keys = in.dword();
                const u32 sliceFlags = in.dword();
                in.dword();
                Slice s{in.string(), {}};
                for (u32 k = 0; k < keys && !in.bad; ++k) {
                    const u32 from = in.dword();
                    const i32 x = in.longValue(), y = in.longValue();
                    in.dword();
                    in.dword();
                    if (sliceFlags & 1) in.skip(16); // nine-slice
                    if (sliceFlags & 2) {
                        const i32 px = in.longValue(), py = in.longValue();
                        s.pivots[from] = {static_cast<float>(x + px), static_cast<float>(y + py)};
                    }
                }
                slices.push_back(std::move(s));
                break;
            }
            default: break; // user data, color profiles, tilesets, ...: not needed for a sheet
            }
            b.at = chunkStart + size;
        }
        b.at = frameStart + frameBytes;
        file.frames.push_back(std::move(frame));
    }
    if (b.bad || file.frames.size() != frameCount) return fail("it ends too soon");

    // Which layers show: their own flag and every group above them.
    std::vector<bool> shows(layers.size(), false);
    std::vector<bool> parents; // visible, by level
    for (usize i = 0; i < layers.size(); ++i) {
        parents.resize(layers[i].level);
        const bool above = std::ranges::all_of(parents, [](bool v) { return v; });
        shows[i] = above && layers[i].visible && layers[i].type == 0;
        parents.push_back(layers[i].visible);
    }
    // The pivot: a slice named "pivot", else the first with one.
    const Slice* pivot = nullptr;
    for (const Slice& s : slices)
        if (!s.pivots.empty() && (!pivot || s.name == "pivot")) pivot = &s;

    for (u16 f = 0; f < frameCount; ++f) {
        AsepriteFile::Frame& frame = file.frames[f];
        frame.image.width = file.width;
        frame.image.height = file.height;
        frame.image.rgba.assign(usize{file.width} * file.height * 4, 0);
        std::vector<std::pair<usize, const Cel*>> order;
        for (const auto& [layer, cel] : cels[f]) {
            if (layer >= layers.size() || !shows[layer]) continue;
            const Cel* c = &cel;
            if (c->linkedFrame >= 0) {
                const auto& from = cels[static_cast<usize>(std::min<i32>(c->linkedFrame, frameCount - 1))];
                const auto it = from.find(layer);
                if (it == from.end() || it->second.linkedFrame >= 0) continue;
                c = &it->second;
            }
            order.emplace_back(layer, c);
        }
        // Drawn from the bottom layer up; a cel's z moves it among them (Aseprite 1.3).
        std::ranges::stable_sort(order, [&](const auto& a, const auto& b2) {
            return static_cast<i64>(a.first) + cels[f].at(a.first).z < static_cast<i64>(b2.first) + cels[f].at(b2.first).z;
        });
        for (const auto& [layer, cel] : order) {
            const u32 opacity = u32{layers[layer].opacity} * cels[f].at(layer).opacity / 255;
            for (u32 y = 0; y < cel->height; ++y) {
                const i32 ty = cel->y + static_cast<i32>(y);
                if (ty < 0 || ty >= static_cast<i32>(file.height)) continue;
                for (u32 x = 0; x < cel->width; ++x) {
                    const i32 tx = cel->x + static_cast<i32>(x);
                    if (tx < 0 || tx >= static_cast<i32>(file.width)) continue;
                    const std::array<u8, 4> src = colorOf(&cel->pixels[(usize{y} * cel->width + x) * pixelBytes], depth, palette, transparent);
                    const u32 a = u32{src[3]} * opacity / 255;
                    if (a == 0) continue;
                    u8* dst = &frame.image.rgba[(static_cast<usize>(ty) * file.width + static_cast<usize>(tx)) * 4];
                    // Normal blending, straight alpha.
                    const u32 da = dst[3], outA = a + da * (255 - a) / 255;
                    for (usize k = 0; k < 3; ++k)
                        dst[k] = static_cast<u8>(outA ? (src[k] * a + dst[k] * da * (255 - a) / 255) / outA : 0);
                    dst[3] = static_cast<u8>(outA);
                }
            }
        }
        if (pivot) {
            auto it = pivot->pivots.upper_bound(f);
            if (it != pivot->pivots.begin()) {
                const math::vec2 p = std::prev(it)->second;
                frame.pivot = {p.x / static_cast<float>(file.width), 1.0f - p.y / static_cast<float>(file.height)};
            }
        }
    }
    return file;
}

AsepriteSheet asepriteSheet(const AsepriteFile& file) {
    AsepriteSheet sheet;
    const auto n = static_cast<u32>(file.frames.size());
    if (n == 0) return sheet;
    const auto columns = static_cast<u32>(std::ceil(std::sqrt(static_cast<double>(n))));
    const u32 rows = (n + columns - 1) / columns;
    sheet.image.width = columns * file.width;
    sheet.image.height = rows * file.height;
    sheet.image.rgba.assign(usize{sheet.image.width} * sheet.image.height * 4, 0);
    for (u32 i = 0; i < n; ++i) {
        const u32 ox = (i % columns) * file.width, oy = (i / columns) * file.height;
        const ImageData& img = file.frames[i].image;
        for (u32 y = 0; y < file.height; ++y)
            std::copy_n(&img.rgba[usize{y} * file.width * 4], usize{file.width} * 4, &sheet.image.rgba[((usize{oy} + y) * sheet.image.width + ox) * 4]);
        SpriteFrame frame;
        frame.x = static_cast<i32>(ox);
        frame.y = static_cast<i32>(oy);
        frame.width = static_cast<i32>(file.width);
        frame.height = static_cast<i32>(file.height);
        frame.pivot = file.frames[i].pivot;
        frame.name = std::to_string(i);
        sheet.frames.push_back(std::move(frame));
    }
    return sheet;
}

std::optional<AsepriteClip> asepriteClip(const AsepriteFile& file, std::string_view name) {
    const auto tag = std::ranges::find(file.tags, name, &AsepriteFile::Tag::name);
    if (tag == file.tags.end()) return std::nullopt;
    std::vector<i32> once;
    using Direction = AsepriteFile::Tag::Direction;
    const auto from = static_cast<i32>(tag->from), to = static_cast<i32>(tag->to);
    if (tag->direction == Direction::Reverse || tag->direction == Direction::PingPongReverse)
        for (i32 i = to; i >= from; --i) once.push_back(i);
    else
        for (i32 i = from; i <= to; ++i) once.push_back(i);
    if (tag->direction == Direction::PingPong || tag->direction == Direction::PingPongReverse) // back, without the ends twice
        for (usize i = once.size() >= 2 ? once.size() - 2 : 0; i >= 1 && once.size() >= 3; --i) once.push_back(once[i]);
    // The common step of their times, at least 10 ms: each frame is repeated for as long as it shows.
    u32 step = 0;
    for (const i32 f : once) step = std::gcd(step, file.frames[static_cast<usize>(f)].milliseconds);
    step = std::max<u32>(step, 10);
    AsepriteClip clip;
    clip.fps = 1000.0f / static_cast<float>(step);
    const u32 plays = tag->repeat == 0 ? 1 : tag->repeat;
    for (u32 p = 0; p < plays; ++p)
        for (const i32 f : once) {
            const u32 times = std::max<u32>(1, (file.frames[static_cast<usize>(f)].milliseconds + step / 2) / step);
            clip.frames.insert(clip.frames.end(), times, f);
        }
    clip.loop = tag->repeat == 0;
    return clip;
}

} // namespace ayana::assets
