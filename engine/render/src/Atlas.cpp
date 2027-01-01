#include "ayana/render/Atlas.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Import.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <map>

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
#include <stb_image_write.h>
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

std::string writeBuiltAtlasIndex(const BuiltAtlas& atlas) {
    std::map<std::string, const BuiltAtlas::Entry*> sorted; // the same project gives the same file
    for (const auto& [path, e] : atlas.entries) sorted.emplace(path, &e);
    std::string out = "ayana-atlases 1\n";
    for (const auto& [path, e] : sorted)
        out += std::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", e->page, e->x, e->y, e->width, e->height, e->sourceWidth, e->sourceHeight, path);
    return out;
}

std::optional<BuiltAtlas> parseBuiltAtlasIndex(std::string_view text) {
    const auto line = [&] {
        const usize end = std::min(text.find('\n'), text.size());
        const std::string_view l = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        return l;
    };
    if (line() != "ayana-atlases 1") return std::nullopt;
    BuiltAtlas atlas;
    while (!text.empty()) {
        std::string_view l = line();
        if (l.empty()) continue;
        std::string_view fields[8];
        for (int i = 0; i < 7; ++i) {
            const usize tab = l.find('\t');
            if (tab == std::string_view::npos) return std::nullopt;
            fields[i] = l.substr(0, tab);
            l.remove_prefix(tab + 1);
        }
        fields[7] = l;
        BuiltAtlas::Entry e{.page = std::string(fields[0])};
        u32* numbers[] = {&e.x, &e.y, &e.width, &e.height, &e.sourceWidth, &e.sourceHeight};
        for (int i = 0; i < 6; ++i) {
            const std::string_view f = fields[i + 1];
            if (std::from_chars(f.data(), f.data() + f.size(), *numbers[i]).ec != std::errc{}) return std::nullopt;
        }
        if (e.page.empty() || fields[7].empty() || e.width == 0 || e.height == 0) return std::nullopt;
        atlas.entries.insert_or_assign(std::string(fields[7]), std::move(e));
    }
    return atlas;
}

bool buildAtlases(const assets::AssetDatabase& database, const std::filesystem::path& cache, const std::filesystem::path& out,
                  std::vector<std::string>& written, std::string& error) {
    constexpr u32 kSmallSide = 256, kPageSide = 1024; // as TextureCache packs while running (D-211)
    namespace fs = std::filesystem;
    struct Small {
        std::string path;
        assets::ImportedTexture texture;
    };
    std::map<std::string, std::vector<Small>> folders; // by folder, then name: the same project packs the same way
    for (const assets::AssetInfo* a : database.all()) {
        if (a->type != assets::AssetType::Texture) continue;
        const assets::TextureImport settings = assets::TextureImport::from(a->settings);
        if (settings.normalMap) continue; // directions, not colors: pages are sRGB (D-278)
        if (a->path.ends_with(".aseprite") || a->path.ends_with(".ase")) continue; // its frames are the file's (D-282)
        if (assets::isCameraPicture(a->path)) continue; // drawn into while the game runs (D-451)
        std::string ignored;
        auto t = assets::importTexture(database.absolutePath(a->path), settings, cache, &ignored);
        if (!t || t->image.width > kSmallSide || t->image.height > kSmallSide || t->image.width == 0) continue; // a game says so if it can't read one
        const usize slash = a->path.rfind('/');
        folders[slash == std::string::npos ? std::string() : a->path.substr(0, slash)].push_back({a->path, std::move(*t)});
    }
    std::error_code ec;
    fs::create_directories(out / fs::path(kBuiltAtlasIndex).parent_path(), ec);
    if (ec) {
        error = std::format("can't make {}: {}", out.string(), ec.message());
        return false;
    }
    BuiltAtlas atlas;
    u32 pages = 0;
    for (auto& [folder, list] : folders) {
        if (list.size() < 2) continue;
        std::ranges::sort(list, {}, &Small::path);
        std::vector<const Small*> left;
        for (const Small& s : list) left.push_back(&s);
        while (!left.empty()) {
            std::vector<const assets::ImageData*> images;
            for (const Small* s : left) images.push_back(&s->texture.image);
            const AtlasPage page = packAtlas(images, kPageSide);
            const std::string name = std::format("Atlases/{}.png", pages++);
            const fs::path file = out / name;
            if (!stbi_write_png(file.string().c_str(), static_cast<int>(page.image.width), static_cast<int>(page.image.height), 4,
                                page.image.rgba.data(), static_cast<int>(page.image.width * 4))) {
                error = "can't write " + file.string();
                return false;
            }
            written.push_back(name);
            std::vector<const Small*> next;
            for (usize i = 0; i < left.size(); ++i) {
                if (!page.places[i]) {
                    next.push_back(left[i]);
                    continue;
                }
                const assets::ImportedTexture& t = left[i]->texture;
                atlas.entries[left[i]->path] = {.page = name, .x = page.places[i]->x, .y = page.places[i]->y,
                                                .width = t.image.width, .height = t.image.height,
                                                .sourceWidth = t.sourceWidth, .sourceHeight = t.sourceHeight};
            }
            if (next.size() == left.size()) break; // can't happen: a small image always fits an empty page
            left = std::move(next);
        }
    }
    if (atlas.entries.empty()) return true; // nothing to pack: the game has no index and packs nothing
    const std::string index = writeBuiltAtlasIndex(atlas);
    if (!(std::ofstream(out / kBuiltAtlasIndex, std::ios::binary) << index)) {
        error = "can't write " + (out / kBuiltAtlasIndex).string();
        return false;
    }
    written.emplace_back(kBuiltAtlasIndex);
    return true;
}

} // namespace ayana::render
