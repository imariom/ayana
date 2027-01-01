#include "ayana/render/TextureCache.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"
#include "ayana/render/Atlas.h"

#include <algorithm>

namespace ayana::render {

namespace {

constexpr u32 kSmallSide = 256;  // images at most this large share a texture
constexpr u32 kPageSide = 1024;  // 4 MB: made in one frame without a hitch
constexpr u32 kQuietFrames = 30; // loading is over: what a scene needs arrives within a few frames
constexpr std::string_view kPageKey = "#atlas:"; // a page loading in the background, among the textures

std::optional<assets::ImportedTexture> readPage(const std::filesystem::path& file, std::string& error) {
    const auto bytes = readFile(file);
    std::optional<assets::ImageData> image = bytes ? assets::decodeImage(*bytes) : std::nullopt;
    if (!image) {
        error = "can't read " + file.string();
        return std::nullopt;
    }
    assets::ImportedTexture t{.image = std::move(*image)};
    t.sourceWidth = t.image.width;
    t.sourceHeight = t.image.height;
    return t;
}

} // namespace

i32 frameCount(const CachedTexture& texture, i32 columns, i32 rows) {
    const i32 cells = std::max(1, columns) * std::max(1, rows);
    return cells > 1 || texture.frames.empty() ? cells : static_cast<i32>(texture.frames.size());
}

FrameView frameView(const CachedTexture& texture, i32 columns, i32 rows, i32 frame) {
    const i32 cols = std::max(1, columns), lines = std::max(1, rows);
    frame = std::clamp(frame, 0, frameCount(texture, cols, lines) - 1);
    const float width = static_cast<float>(texture.width), height = static_cast<float>(texture.height);
    FrameView v;
    if (cols * lines == 1 && !texture.frames.empty()) {
        const assets::SpriteFrame& f = texture.frames[static_cast<usize>(frame)];
        v.uv = {static_cast<float>(f.x) / width, static_cast<float>(f.y) / height,
                static_cast<float>(f.x + f.width) / width, static_cast<float>(f.y + f.height) / height};
        v.size = {static_cast<float>(f.width), static_cast<float>(f.height)};
        v.pivot = f.pivot;
        v.frame = &f;
        return v;
    }
    const float w = 1.0f / static_cast<float>(cols), h = 1.0f / static_cast<float>(lines);
    const float u = static_cast<float>(frame % cols) / static_cast<float>(cols);
    const float t = static_cast<float>(frame / cols) / static_cast<float>(lines);
    v.uv = {u, t, u + w, t + h};
    v.size = {width / static_cast<float>(cols), height / static_cast<float>(lines)};
    return v;
}

void TextureCache::init(rhi::Device& device, const assets::AssetDatabase& database, bool previews) {
    m_previews = previews;
    m_device = &device;
    m_database = &database;
    m_built = {};
    if (!previews) // a game: the editor packs while it runs, so changed files show at once (D-274)
        if (const auto text = readTextFile(database.cacheFolder() / kBuiltAtlasIndex)) {
            if (auto atlas = parseBuiltAtlasIndex(*text)) m_built = std::move(*atlas);
            else log::warn("{} is damaged: small textures are packed while the game runs", kBuiltAtlasIndex);
        }
}

const BuiltAtlas::Entry* TextureCache::builtEntry(std::string_view path) const {
    const auto it = m_built.entries.find(std::string(path));
    if (m_database && m_database->replaced(path)) return nullptr; // the page has the game's own (D-408)
    return it == m_built.entries.end() ? nullptr : &it->second;
}

void TextureCache::makeBuiltPage(const std::string& page, Imports::Result result) {
    if (m_builtPages.contains(page)) return;
    if (!result.value) {
        log::error("Texture page {}: {}", page, result.error);
        m_builtPages[page] = {};
        return;
    }
    const assets::ImageData& image = result.value->image;
    m_builtPages[page] = {m_device->createTexture({.width = image.width,
                                                  .height = image.height,
                                                  .format = rhi::Format::RGBA8UnormSrgb,
                                                  .usage = rhi::TextureUsage::Sampled,
                                                  .initialData = image.rgba.data(),
                                                  .debugName = page}),
                          image.width, image.height};
}

bool TextureCache::loading(const std::string& path) const {
    if (const BuiltAtlas::Entry* e = builtEntry(path)) return m_imports.pending(std::string(kPageKey) + e->page);
    return m_imports.pending(path);
}

void TextureCache::useBuiltPage(const BuiltAtlas::Entry& e, const std::string& path, CachedTexture& out) {
    release(out);
    const std::string key = std::string(kPageKey) + e.page;
    if (!m_builtPages.contains(e.page)) {
        Imports::Result r;
        if (m_imports.pending(key)) r = m_imports.take(key); // preloaded: wait for it
        else r.value = readPage(m_database->cacheFolder() / e.page, r.error);
        makeBuiltPage(e.page, std::move(r));
    }
    const BuiltPage built = m_builtPages.at(e.page);
    const rhi::TextureHandle page = built.texture;
    assets::TextureImport settings = settingsOf(path);
    out.width = e.sourceWidth;
    out.height = e.sourceHeight;
    out.frames = std::move(settings.frames);
    out.filter = settings.smooth ? SpriteFilter::Linear : SpriteFilter::Nearest;
    ++out.revision;
    out.failed = !page;
    if (out.failed) return;
    const float w = static_cast<float>(built.width), h = static_cast<float>(built.height);
    out.texture = page;
    out.region = {static_cast<float>(e.x) / w, static_cast<float>(e.y) / h, static_cast<float>(e.x + e.width) / w,
                  static_cast<float>(e.y + e.height) / h};
    const auto counted = std::ranges::find_if(m_pages, [&](const auto& p) { return p.first == page; });
    if (counted != m_pages.end()) ++counted->second;
    else m_pages.emplace_back(page, 1u);
}

void TextureCache::shutdown() {
    m_imports.clear();
    for (auto& [path, t] : m_textures) release(t);
    m_textures.clear();
    m_small.clear();
    m_pages.clear();
    for (auto& [file, page] : m_builtPages) // pages no image used: the others went with their images
        if (page.texture) m_device->destroy(page.texture);
    m_builtPages.clear();
    for (auto& [name, made] : m_made) release(made.second);
    m_made.clear();
    if (m_device) release(m_white);
    m_white = {};
    m_device = nullptr;
}

void TextureCache::release(CachedTexture& t) {
    if (t.texture) releaseTexture(t.texture);
    if (t.preview) m_device->destroy(t.preview);
    t.texture = t.preview = {};
    t.region = {0, 0, 1, 1};
}

void TextureCache::releaseTexture(rhi::TextureHandle texture) {
    const auto page = std::ranges::find_if(m_pages, [&](const auto& p) { return p.first == texture; });
    if (page != m_pages.end()) {
        if (--page->second > 0) return;
        m_pages.erase(page);
        std::erase_if(m_builtPages, [&](const auto& p) { return p.second.texture == texture; });
    }
    m_device->destroy(texture);
}

void TextureCache::packSmall() {
    // By name, so the same images make the same page every time.
    std::vector<std::string> paths;
    for (const auto& [path, image] : m_small) paths.push_back(path);
    std::ranges::sort(paths);
    std::vector<const assets::ImageData*> images;
    for (const std::string& path : paths) images.push_back(&m_small.at(path));
    const AtlasPage page = packAtlas(images, kPageSide);
    const rhi::TextureHandle texture = m_device->createTexture({.width = page.image.width,
                                                                .height = page.image.height,
                                                                .format = rhi::Format::RGBA8UnormSrgb,
                                                                .usage = rhi::TextureUsage::Sampled,
                                                                .initialData = page.image.rgba.data(),
                                                                .debugName = "Atlas"});
    if (!texture) { // they keep the textures they have
        m_small.clear();
        return;
    }
    const float w = static_cast<float>(page.image.width), h = static_cast<float>(page.image.height);
    u32 count = 0;
    for (usize i = 0; i < paths.size(); ++i) {
        if (!page.places[i]) continue; // the next page
        CachedTexture& t = m_textures.at(paths[i]);
        const float x = static_cast<float>(page.places[i]->x), y = static_cast<float>(page.places[i]->y);
        releaseTexture(t.texture);
        t.texture = texture;
        t.region = {x / w, y / h, (x + static_cast<float>(images[i]->width)) / w, (y + static_cast<float>(images[i]->height)) / h};
        m_small.erase(paths[i]);
        ++count;
    }
    m_pages.emplace_back(texture, count);
    log::debug("Packed {} textures into one of {} x {}", count, page.image.width, page.image.height);
}

assets::TextureImport TextureCache::settingsOf(std::string_view path) const {
    const assets::AssetInfo* info = m_database->find(path);
    return info ? assets::TextureImport::from(info->settings) : assets::TextureImport{};
}

bool TextureCache::sizePicture(const std::string& path, u32 width, u32 height) {
    if (!assets::isCameraPicture(path) || !get(path)) return false;
    CachedTexture& t = m_textures.at(path);
    if (t.texture && t.width == width && t.height == height) return false;
    if (t.texture) releaseTexture(t.texture);
    std::vector<u8> dark(usize{width} * height * 4, 0);
    for (usize i = 3; i < dark.size(); i += 4) dark[i] = 255;
    t.width = width;
    t.height = height;
    t.filter = SpriteFilter::Linear;
    t.texture = m_device->createTexture({.width = width, .height = height, .format = rhi::Format::RGBA8UnormSrgb,
                                         .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .initialData = dark.data(), .debugName = path});
    t.failed = !t.texture;
    ++t.revision;
    return true;
}

void TextureCache::load(const std::string& path, CachedTexture& out) {
    if (assets::isCameraPicture(path)) {
        if (!out.texture) sizePicture(path, assets::kPictureWidth, assets::kPictureHeight);
        if (m_previews && !out.preview)
            if (const auto t = assets::importTexture(m_database->absolutePath(path), {}, {})) makePreview(path, out, t->image);
        return;
    }
    if (const BuiltAtlas::Entry* e = builtEntry(path)) return useBuiltPage(*e, path, out);
    Imports::Result r;
    r.value = assets::importTexture(m_database->absolutePath(path), settingsOf(path), m_database->cacheFolder(), &r.error);
    finish(path, out, std::move(r));
}

void TextureCache::preload(const std::string& path, JobSystem& jobs) {
    if (!m_device || !m_database || m_textures.contains(path) || assets::isCameraPicture(path)) return;
    if (const BuiltAtlas::Entry* e = builtEntry(path)) { // its page, once for all the images in it
        if (!m_builtPages.contains(e->page))
            m_imports.start(std::string(kPageKey) + e->page, jobs,
                            [file = m_database->cacheFolder() / e->page](std::string& error) { return readPage(file, error); });
        return;
    }
    m_imports.start(path, jobs,
                    [source = m_database->absolutePath(path), settings = settingsOf(path),
                     cache = m_database->cacheFolder()](std::string& error) {
                        return assets::importTexture(source, settings, cache, &error);
                    });
}

void TextureCache::update() {
    usize uploaded = 0;
    for (const std::string& path : m_imports.finished()) {
        if (uploaded >= usize{8} * 1024 * 1024) return; // the rest next frame
        Imports::Result r = m_imports.take(path);
        if (r.value) uploaded += r.value->image.rgba.size();
        if (path.starts_with(kPageKey)) makeBuiltPage(path.substr(kPageKey.size()), std::move(r));
        else finish(path, m_textures[path], std::move(r));
    }
    if (m_small.size() > 1 && ++m_quietFrames > kQuietFrames) packSmall();
}

void TextureCache::finish(const std::string& path, CachedTexture& out, Imports::Result result) {
    release(out);
    m_small.erase(path);
    out.failed = true;
    std::optional<assets::ImportedTexture>& imported = result.value;
    if (!imported) {
        log::error("Texture {}: {}", path, result.error);
        return;
    }
    const assets::ImageData* image = &imported->image;
    out.width = imported->sourceWidth;
    out.height = imported->sourceHeight;
    assets::TextureImport settings = settingsOf(path);
    // Frames set up in its import settings, else the file's own (an Aseprite file's, D-282).
    out.frames = settings.frames.empty() ? std::move(imported->frames) : std::move(settings.frames);
    for (assets::SpriteFrame& f : out.frames) { // the image may have become smaller since they were made
        f.x = std::min(f.x, static_cast<i32>(out.width) - 1);
        f.y = std::min(f.y, static_cast<i32>(out.height) - 1);
        f.width = std::min(f.width, static_cast<i32>(out.width) - f.x);
        f.height = std::min(f.height, static_cast<i32>(out.height) - f.y);
    }
    out.filter = settings.smooth ? SpriteFilter::Linear : SpriteFilter::Nearest;
    // A normal map's values are directions, not colors, so they're read as they are (D-278).
    out.texture = m_device->createTexture({.width = image->width,
                                           .height = image->height,
                                           .format = settings.normalMap ? rhi::Format::RGBA8Unorm : rhi::Format::RGBA8UnormSrgb,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = image->rgba.data(),
                                           .debugName = path});
    out.failed = !out.texture;
    ++out.revision;
    if (m_previews) makePreview(path, out, *image);
    if (!out.failed && !settings.normalMap && image->width <= kSmallSide && image->height <= kSmallSide) { // pages are colors
        m_small.insert_or_assign(path, std::move(imported->image));
        m_quietFrames = 0;
    }
}

void TextureCache::makePreview(const std::string& path, CachedTexture& out, const assets::ImageData& image) {
    // Previews: small images are scaled up with nearest sampling so pixel art
    // stays crisp in UI thumbnails and the tile palette (Dear ImGui samples linearly).
    const u32 longest = std::max(image.width, image.height);
    const u32 factor = longest >= 512 ? 1u : std::clamp(512u / longest, 1u, 16u);
    const assets::ImageData big = assets::upscaleNearest(image, factor);
    out.preview = m_device->createTexture({.width = big.width,
                                           .height = big.height,
                                           .format = rhi::Format::RGBA8Unorm,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = big.rgba.data(),
                                           .debugName = path});
    out.failed |= !out.preview;
}

const CachedTexture* TextureCache::get(std::string_view path) {
    if (path.starts_with(kMadePrefix)) {
        const auto made = m_made.find(path);
        return made == m_made.end() ? nullptr : &made->second.second;
    }
    if (!m_device || !m_database) return nullptr;
    const assets::AssetInfo* info = m_database->find(path);
    if (!info || info->type != assets::AssetType::Texture) return nullptr;
    auto it = m_textures.find(std::string(path));
    if (it == m_textures.end()) {
        it = m_textures.emplace(std::string(path), CachedTexture{}).first;
        if (m_imports.pending(it->first)) finish(it->first, it->second, m_imports.take(it->first));
        else load(it->first, it->second); // a built page too, waiting for it if it's still loading
    }
    return &it->second;
}

void TextureCache::setMade(const MadePictures& pictures) {
    if (!m_device) return;
    std::erase_if(m_made, [&](auto& m) {
        if (pictures.contains(m.first)) return false;
        release(m.second.second);
        return true;
    });
    for (const auto& [name, picture] : pictures) {
        auto& [version, t] = m_made[name];
        if (version == picture.version) continue;
        version = picture.version;
        release(t); // the GPU may still draw it: it goes when that's done
        t.width = picture.image.width;
        t.height = picture.image.height;
        t.filter = picture.smooth ? SpriteFilter::Linear : SpriteFilter::Nearest;
        t.texture = m_device->createTexture({.width = t.width,
                                             .height = t.height,
                                             .format = rhi::Format::RGBA8UnormSrgb,
                                             .usage = rhi::TextureUsage::Sampled,
                                             .initialData = picture.image.rgba.data(),
                                             .debugName = name});
        t.failed = !t.texture;
        ++t.revision;
    }
}

const CachedTexture* TextureCache::white() {
    if (!m_device) return nullptr;
    if (!m_white.texture) {
        const u8 pixel[4] = {255, 255, 255, 255};
        m_white.texture = m_device->createTexture({.width = 1,
                                                   .height = 1,
                                                   .format = rhi::Format::RGBA8UnormSrgb,
                                                   .usage = rhi::TextureUsage::Sampled,
                                                   .initialData = pixel,
                                                   .debugName = "ParticleWhite"});
        m_white.width = m_white.height = 1;
        m_white.failed = !m_white.texture;
    }
    return &m_white;
}

void TextureCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        if (m_imports.pending(c.path)) (void)m_imports.take(c.path); // it read the old file: get() loads it again
        auto it = m_textures.find(c.path);
        if (it == m_textures.end()) continue;
        if (c.kind == assets::AssetChange::Kind::Removed) {
            release(it->second);
            m_small.erase(c.path);
            m_textures.erase(it);
        } else if (c.kind == assets::AssetChange::Kind::Modified) {
            load(it->first, it->second);
            log::info("Reloaded texture {}", c.path);
        }
    }
}

} // namespace ayana::render
