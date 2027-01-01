#include "ayana/assets/Import.h"
#include "ayana/assets/Look.h"

#include "ayana/assets/MapFile.h"
#include "ayana/assets/SpineFile.h"

#include "ayana/assets/Aseprite.h"
#include "ayana/assets/VirtualMesh.h"

#include "ayana/core/Files.h"
#include "ayana/core/LoadTime.h"
#include <algorithm>
#include <charconv>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <fstream>
#include <locale>
#include <sstream>
#include <type_traits>

namespace ayana::assets {

namespace fs = std::filesystem;

namespace {

// --- Settings ----------------------------------------------------------------------------------------------------

std::string_view valueOf(const ImportSettings& settings, std::string_view key) {
    for (const auto& [k, v] : settings)
        if (k == key) return v;
    return {};
}

// Sets `key`, or removes it when `value` is empty (the default).
void setValue(ImportSettings& settings, std::string_view key, std::string value) {
    const auto it = std::find_if(settings.begin(), settings.end(), [&](const auto& s) { return s.first == key; });
    if (value.empty()) {
        if (it != settings.end()) settings.erase(it);
    } else if (it != settings.end()) {
        it->second = std::move(value);
    } else {
        settings.emplace_back(std::string(key), std::move(value));
    }
}

constexpr std::string_view kFrameKey = "texture.frame", kShapeKey = "texture.shape";
constexpr std::string_view kTerrainKey = "texture.terrain", kTerrainTileKey = "texture.terrain_tile";
constexpr std::string_view kAreaKey = "texture.area", kAreaRuleKey = "texture.area_rule";

std::optional<SpriteFrame> parseFrame(const std::string& text) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    SpriteFrame f;
    if (!(in >> f.x >> f.y >> f.width >> f.height >> f.pivot.x >> f.pivot.y)) return std::nullopt;
    if (f.x < 0 || f.y < 0 || f.width < 1 || f.height < 1) return std::nullopt;
    std::getline(in >> std::ws, f.name);
    return f;
}

// "i x y x y ...": a collision shape for one of the frames, which come before it.
void parseShape(const std::string& text, std::vector<SpriteFrame>& frames) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    usize index = 0;
    if (!(in >> index) || index >= frames.size()) return;
    std::vector<math::vec2> shape;
    for (math::vec2 p; in >> p.x >> p.y;) shape.push_back(p);
    if (shape.size() >= 3 && in.eof()) frames[index].shape = std::move(shape);
}

// "i tile neighbors": a tile of one of the terrains.
void parseTerrainTile(const std::string& text, std::vector<TileTerrain>& terrains) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    usize index = 0;
    i32 tile = 0, neighbors = 0;
    if (!(in >> index >> tile >> neighbors) || index >= terrains.size() || tile < 0 || neighbors < 0 || neighbors > 255) return;
    terrains[index].tiles.push_back({tile, static_cast<u8>(neighbors)});
}

std::string oneLine(std::string text) {
    std::ranges::replace_if(text, [](char c) { return c == '\n' || c == '\r'; }, ' ');
    return text;
}

std::string frameText(const SpriteFrame& f) {
    std::string text = std::format("{} {} {} {} {} {}", f.x, f.y, f.width, f.height, f.pivot.x, f.pivot.y);
    if (!f.name.empty()) text += ' ' + f.name;
    std::ranges::replace_if(text, [](char c) { return c == '\n' || c == '\r'; }, ' '); // a setting is one line
    return text;
}

// Read in the "C" locale. (std::from_chars for floats needs macOS 26.)
template <typename T>
T number(std::string_view text, T fallback) {
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    T v{};
    return in >> v && in.eof() ? v : fallback;
}

// --- Hashing -----------------------------------------------------------------------------------------------------

u64 finish(u64 k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdull;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ull;
    return k ^ (k >> 33);
}

// --- Results on disk -----------------------------------------------------------------------------------------------
// A result file: kMagic, the hash of the rest, then the rest. A damaged or half-written file doesn't match its hash and
// is made again.

constexpr std::string_view kMagic = "AYIMPORT";
constexpr usize kHashLength = 32;
static_assert(std::endian::native == std::endian::little, "result files are little-endian");

class Writer {
public:
    template <typename T>
    void value(const T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* p = reinterpret_cast<const u8*>(&v);
        m_bytes.insert(m_bytes.end(), p, p + sizeof(T));
    }
    template <typename T>
    void array(std::span<const T> items) {
        static_assert(std::is_trivially_copyable_v<T>);
        value(static_cast<u64>(items.size()));
        const auto* p = reinterpret_cast<const u8*>(items.data());
        m_bytes.insert(m_bytes.end(), p, p + items.size_bytes());
    }
    void text(std::string_view s) { array(std::span<const char>(s.data(), s.size())); }
    const std::vector<u8>& bytes() const { return m_bytes; }

private:
    std::vector<u8> m_bytes;
};

class Reader {
public:
    explicit Reader(std::span<const u8> bytes) : m_bytes(bytes) {}
    bool ok() const { return m_ok; }
    template <typename T>
    T value() {
        T v{};
        if (take(sizeof(T))) std::memcpy(&v, m_bytes.data() + m_at - sizeof(T), sizeof(T));
        return v;
    }
    template <typename T>
    std::vector<T> array() {
        const u64 count = value<u64>();
        if (!m_ok || count > (m_bytes.size() - m_at) / sizeof(T)) {
            m_ok = false;
            return {};
        }
        std::vector<T> out(static_cast<usize>(count));
        const usize size = out.size() * sizeof(T);
        if (size && take(size)) std::memcpy(out.data(), m_bytes.data() + m_at - size, size);
        return out;
    }
    std::string text() {
        const std::vector<char> c = array<char>();
        return {c.begin(), c.end()};
    }

private:
    bool take(usize n) {
        if (!m_ok || n > m_bytes.size() - m_at) return m_ok = false;
        m_at += n;
        return true;
    }
    std::span<const u8> m_bytes;
    usize m_at = 0;
    bool m_ok = true;
};

fs::path resultFile(const fs::path& cache, const std::string& key) { return cache / key.substr(0, 2) / (key + ".bin"); }

std::optional<std::vector<u8>> readResult(const fs::path& cache, const std::string& key) {
    if (cache.empty()) return std::nullopt;
    const fs::path file = resultFile(cache, key);
    std::optional<std::vector<u8>> bytes = readFile(file);
    const usize head = kMagic.size() + kHashLength;
    if (!bytes || bytes->size() < head || std::memcmp(bytes->data(), kMagic.data(), kMagic.size()) != 0) return std::nullopt;
    const std::span<const u8> payload(bytes->data() + head, bytes->size() - head);
    if (std::memcmp(bytes->data() + kMagic.size(), contentHash(payload).data(), kHashLength) != 0) return std::nullopt;
    std::error_code ec;
    fs::last_write_time(file, fs::file_time_type::clock::now(), ec); // used now: pruneImportCache keeps it longer
    bytes->erase(bytes->begin(), bytes->begin() + static_cast<std::ptrdiff_t>(head));
    return bytes;
}

// Not being able to keep a result (a read-only project) only means making it again next time.
bool writeInto(const fs::path& cache, const std::string& key, const std::string& head, const std::vector<u8>& payload) {
    if (cache.empty()) return false;
    const fs::path file = resultFile(cache, key);
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (ec) return false;
    if (const fs::path ignore = cache.parent_path() / ".gitignore"; cache.parent_path().filename() == "Library" && !fs::exists(ignore, ec))
        std::ofstream(ignore) << "# Ayana editor cache (per machine)\n*\n";
    static std::atomic<u32> counter{0};
    // Renamed into place, so another thread or program never reads half a file. The name differs per thread here and,
    // by the clock, per program.
    const fs::path temp = fs::path(file) += std::format(
        ".{:x}-{}.tmp", fs::file_time_type::clock::now().time_since_epoch().count(), counter.fetch_add(1));
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << head;
        out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
        out.close();
        if (!out) {
            fs::remove(temp, ec);
            return false;
        }
    }
    fs::rename(temp, file, ec);
    if (!ec) return true;
    fs::remove(temp, ec);
    return false;
}
void writeResult(const fs::path& cache, const std::string& key, const std::vector<u8>& payload) {
    writeInto(cache, key, std::string(kMagic) + contentHash(payload), payload);
}

std::string keyOf(std::span<const u8> source, const std::string& recipe) {
    const std::string text = contentHash(source) + '\n' + recipe;
    return contentHash({reinterpret_cast<const u8*>(text.data()), text.size()});
}

void fail(std::string* error, std::string why) {
    if (error) *error = std::move(why);
}

// --- Models ------------------------------------------------------------------------------------------------------

void writeModel(Writer& w, const ModelData& model) {
    w.value(static_cast<u64>(model.materials.size()));
    for (const ModelMaterial& m : model.materials) {
        w.text(m.name);
        w.value(m.baseColor);
        w.value(m.metallic);
        w.value(m.roughness);
        w.value(m.emissive);
        w.value(m.normalStrength);
        w.value(m.occlusionStrength);
        w.value(m.tiling);
        w.value(static_cast<u32>(m.alpha));
        w.value(m.cutoff);
        w.value(static_cast<u32>(m.doubleSided));
        w.value(m.clearCoat);
        w.value(m.coatRoughness);
        w.value(m.sheen);
        w.value(m.sheenRoughness);
        w.value(m.lightThrough);
        w.value(m.throughColor);
        for (const std::string* t : {&m.baseColorTexture, &m.metallicRoughnessTexture, &m.normalTexture, &m.emissiveTexture, &m.occlusionTexture}) w.text(*t);
    }
    w.value(static_cast<u64>(model.meshes.size()));
    for (const ModelMesh& m : model.meshes) {
        w.value(m.material);
        w.array(std::span<const ModelVertex>(m.vertices));
        w.array(std::span<const u32>(m.indices));
        w.value(static_cast<u64>(m.levels.size()));
        for (const ModelLevel& l : m.levels) {
            w.array(std::span<const u32>(l.indices));
            w.value(l.error);
        }
        w.array(std::span<const math::vec4>(m.tangents));
        w.array(std::span<const SkinVertex>(m.skin));
        w.array(std::span<const std::array<u16, 4>>(m.colors));
        w.value(static_cast<u64>(m.changes.size()));
        for (const ShapeChange& c : m.changes) {
            w.value(c.shape);
            w.array(std::span<const ShapeChange::Moved>(c.moved));
        }
        w.value(m.skinIndex);
        w.value(m.node);
        w.value(static_cast<u32>(m.clusters && !m.clusters->file.empty()));
        if (!m.clusters || m.clusters->file.empty()) continue;
        const VirtualSource& c = *m.clusters; // its geometry has a file of its own
        w.array(std::span<const VirtualMesh::Cluster>(c.clusters));
        w.array(std::span<const VirtualMesh::Level>(c.levels));
        w.array(std::span<const VirtualSource::Piece>(c.pieces));
        w.value(c.boxMin);
        w.value(c.boxMax);
        w.value(c.sourceTriangles);
        w.value(c.vertexCount);
        w.value(c.indexCount);
    }
    w.value(static_cast<u64>(model.nodes.size()));
    for (const ModelNode& n : model.nodes) {
        w.text(n.name);
        w.value(n.parent);
        w.value(n.position);
        w.value(n.rotation);
        w.value(n.scale);
    }
    w.array(std::span<const ModelJoint>(model.joints));
    w.value(static_cast<u64>(model.shapes.size()));
    for (const ModelShape& s : model.shapes) {
        w.text(s.name);
        w.value(s.rest);
    }
    w.value(static_cast<u64>(model.clips.size()));
    for (const ModelClip& c : model.clips) {
        w.text(c.name);
        w.value(c.seconds);
        for (const auto* channels : {&c.channels, &c.shapes}) {
            w.value(static_cast<u64>(channels->size()));
            for (const ModelClip::Channel& ch : *channels) {
                w.value(ch.node);
                w.value(static_cast<u32>(ch.path));
                w.value(static_cast<u32>(ch.between));
                w.array(std::span<const float>(ch.times));
                w.array(std::span<const math::vec4>(ch.values));
            }
        }
    }
    w.value(model.boundsMin);
    w.value(model.boundsMax);
}

std::optional<ModelData> readModel(Reader& r, const fs::path& cache, const std::string& key) {
    ModelData model;
    for (u64 i = r.value<u64>(); i > 0 && r.ok(); --i) {
        ModelMaterial& m = model.materials.emplace_back();
        m.name = r.text();
        m.baseColor = r.value<math::vec4>();
        m.metallic = r.value<float>();
        m.roughness = r.value<float>();
        m.emissive = r.value<math::vec3>();
        m.normalStrength = r.value<float>();
        m.occlusionStrength = r.value<float>();
        m.tiling = r.value<math::vec2>();
        m.alpha = static_cast<ModelMaterial::Alpha>(std::min(r.value<u32>(), 2u));
        m.cutoff = r.value<float>();
        m.doubleSided = r.value<u32>() != 0;
        m.clearCoat = r.value<float>();
        m.coatRoughness = r.value<float>();
        m.sheen = r.value<math::vec3>();
        m.sheenRoughness = r.value<float>();
        m.lightThrough = r.value<float>();
        m.throughColor = r.value<math::vec3>();
        for (std::string* t : {&m.baseColorTexture, &m.metallicRoughnessTexture, &m.normalTexture, &m.emissiveTexture, &m.occlusionTexture}) *t = r.text();
    }
    for (u64 i = r.value<u64>(); i > 0 && r.ok(); --i) {
        ModelMesh& m = model.meshes.emplace_back();
        m.material = r.value<u32>();
        m.vertices = r.array<ModelVertex>();
        m.indices = r.array<u32>();
        for (u64 k = r.value<u64>(); k > 0 && r.ok(); --k) {
            ModelLevel& l = m.levels.emplace_back();
            l.indices = r.array<u32>();
            l.error = r.value<float>();
        }
        m.tangents = r.array<math::vec4>();
        m.skin = r.array<SkinVertex>();
        m.colors = r.array<std::array<u16, 4>>();
        for (u64 k = r.value<u64>(); k > 0 && r.ok(); --k) {
            ShapeChange& c = m.changes.emplace_back();
            c.shape = r.value<u32>();
            c.moved = r.array<ShapeChange::Moved>();
        }
        m.skinIndex = r.value<i32>();
        m.node = r.value<i32>();
        if (r.value<u32>() == 0) continue;
        auto c = std::make_shared<VirtualSource>();
        c->clusters = r.array<VirtualMesh::Cluster>();
        c->levels = r.array<VirtualMesh::Level>();
        c->pieces = r.array<VirtualSource::Piece>();
        c->boxMin = r.value<math::vec3>();
        c->boxMax = r.value<math::vec3>();
        c->sourceTriangles = r.value<u64>();
        c->vertexCount = r.value<u32>();
        c->indexCount = r.value<u32>();
        // Its file, whole and used now. A game's pack can't be marked, and needn't be.
        const std::string name = std::format("{}-{}", key, model.meshes.size() - 1);
        c->file = resultFile(cache, name);
        const std::optional<u64> size = fileSize(c->file);
        if (c->pieces.empty() || size != c->pieces.back().from + c->pieces.back().bytes) return std::nullopt;
        std::error_code ec;
        fs::last_write_time(c->file, fs::file_time_type::clock::now(), ec);
        model.kept.push_back(resultFile({}, name).generic_string());
        m.clusters = std::move(c);
    }
    for (u64 i = r.value<u64>(); i > 0 && r.ok(); --i) {
        ModelNode& n = model.nodes.emplace_back();
        n.name = r.text();
        n.parent = r.value<i32>();
        n.position = r.value<math::vec3>();
        n.rotation = r.value<math::quat>();
        n.scale = r.value<math::vec3>();
    }
    model.joints = r.array<ModelJoint>();
    for (u64 i = r.value<u64>(); i > 0 && r.ok(); --i) {
        ModelShape& s = model.shapes.emplace_back();
        s.name = r.text();
        s.rest = r.value<float>();
    }
    for (u64 i = r.value<u64>(); i > 0 && r.ok(); --i) {
        ModelClip& c = model.clips.emplace_back();
        c.name = r.text();
        c.seconds = r.value<float>();
        for (auto* channels : {&c.channels, &c.shapes})
            for (u64 k = r.value<u64>(); k > 0 && r.ok(); --k) {
                ModelClip::Channel& ch = channels->emplace_back();
                ch.node = r.value<u32>();
                ch.path = static_cast<ModelClip::Path>(std::min(r.value<u32>(), 2u));
                ch.between = static_cast<ModelClip::Between>(std::min(r.value<u32>(), 2u));
                ch.times = r.array<float>();
                ch.values = r.array<math::vec4>();
            }
    }
    model.boundsMin = r.value<math::vec3>();
    model.boundsMax = r.value<math::vec3>();
    if (!r.ok()) return std::nullopt;
    if (!model.kept.empty()) model.kept.push_back(resultFile({}, key).generic_string());
    return model;
}

} // namespace

// --- Settings --------------------------------------------------------------------------------------------------------

TextureImport TextureImport::from(const ImportSettings& settings) {
    TextureImport t;
    t.smooth = valueOf(settings, "texture.filter") == "smooth";
    t.maxSize = number<u32>(valueOf(settings, "texture.max_size"), 0);
    t.quality = textureQuality(valueOf(settings, "texture.compression"));
    t.normalMap = valueOf(settings, "texture.kind") == "normal_map";
    for (const auto& [key, value] : settings)
        if (key == kFrameKey)
            if (std::optional<SpriteFrame> f = parseFrame(value)) t.frames.push_back(std::move(*f));
    for (const auto& [key, value] : settings)
        if (key == kShapeKey) parseShape(value, t.frames);
    for (const auto& [key, value] : settings)
        if (key == kTerrainKey) t.terrains.push_back({value, {}});
    for (const auto& [key, value] : settings)
        if (key == kTerrainTileKey) parseTerrainTile(value, t.terrains);
    for (const auto& [key, value] : settings)
        if (key == kAreaKey) t.areas.push_back({value, {}});
    for (const auto& [key, value] : settings) {
        if (key != kAreaRuleKey) continue;
        const usize space = value.find(' ');
        usize index = 0;
        const auto [end, ec] = std::from_chars(value.data(), value.data() + std::min(space, value.size()), index);
        if (ec == std::errc{} && space != std::string::npos && index < t.areas.size()) t.areas[index].rules.push_back(value.substr(space + 1));
    }
    return t;
}

void TextureImport::store(ImportSettings& settings) const {
    setValue(settings, "texture.filter", smooth ? "smooth" : "");
    setValue(settings, "texture.max_size", maxSize ? std::to_string(maxSize) : "");
    setValue(settings, "texture.compression", quality == TextureQuality::Normal ? "" : toString(quality));
    setValue(settings, "texture.kind", normalMap ? "normal_map" : "");
    std::erase_if(settings, [](const auto& s) {
        return s.first == kFrameKey || s.first == kShapeKey || s.first == kTerrainKey || s.first == kTerrainTileKey || s.first == kAreaKey ||
               s.first == kAreaRuleKey;
    });
    for (const SpriteFrame& f : frames) settings.emplace_back(kFrameKey, frameText(f));
    for (usize i = 0; i < frames.size(); ++i) {
        if (frames[i].shape.size() < 3) continue;
        std::string text = std::to_string(i);
        for (const math::vec2 p : frames[i].shape) text += std::format(" {} {}", p.x, p.y);
        settings.emplace_back(kShapeKey, std::move(text));
    }
    for (const TileTerrain& t : terrains) settings.emplace_back(kTerrainKey, t.name.empty() ? "Terrain" : oneLine(t.name));
    for (usize i = 0; i < terrains.size(); ++i)
        for (const TerrainTile& t : terrains[i].tiles)
            settings.emplace_back(kTerrainTileKey, std::format("{} {} {}", i, t.tile, static_cast<int>(t.neighbors)));
    for (const TileArea& a : areas) settings.emplace_back(kAreaKey, a.name.empty() ? "Area" : oneLine(a.name));
    for (usize i = 0; i < areas.size(); ++i)
        for (const std::string& r : areas[i].rules)
            if (!oneLine(r).empty()) settings.emplace_back(kAreaRuleKey, std::format("{} {}", i, oneLine(r)));
}

ModelImport ModelImport::from(const ImportSettings& settings) {
    ModelImport m;
    m.scale = number<float>(valueOf(settings, "model.scale"), 1.0f);
    if (!std::isfinite(m.scale) || m.scale <= 0.0f) m.scale = 1.0f;
    m.levels = valueOf(settings, "model.detail_levels") != "off";
    m.clusters = valueOf(settings, "model.virtual") == "on";
    m.textures = textureQuality(valueOf(settings, "model.texture_compression"));
    return m;
}

void ModelImport::store(ImportSettings& settings) const {
    setValue(settings, "model.scale", scale == 1.0f ? std::string() : std::format("{}", scale));
    setValue(settings, "model.detail_levels", levels ? "" : "off");
    setValue(settings, "model.virtual", clusters ? "on" : "");
    setValue(settings, "model.texture_compression", textures == TextureQuality::Normal ? "" : toString(textures));
}

MapImport MapImport::from(const ImportSettings& settings) {
    MapImport m;
    if (const std::string_view names = valueOf(settings, "map.solid"); !names.empty()) m.solid = names;
    m.pixelsPerUnit = number<float>(valueOf(settings, "map.pixels_per_unit"), 0.0f);
    if (!std::isfinite(m.pixelsPerUnit) || m.pixelsPerUnit < 0.0f) m.pixelsPerUnit = 0.0f;
    return m;
}

void MapImport::store(ImportSettings& settings) const {
    setValue(settings, "map.solid", solid == kSolid || solid.empty() ? std::string() : solid);
    setValue(settings, "map.pixels_per_unit", pixelsPerUnit == 0.0f ? std::string() : std::format("{}", pixelsPerUnit));
}

SpineImport SpineImport::from(const ImportSettings& settings) {
    SpineImport s;
    const float pixels = number<float>(valueOf(settings, "spine.pixels_per_unit"), s.pixelsPerUnit);
    if (std::isfinite(pixels) && pixels > 0.0f) s.pixelsPerUnit = pixels;
    return s;
}

void SpineImport::store(ImportSettings& settings) const {
    setValue(settings, "spine.pixels_per_unit", pixelsPerUnit == SpineImport{}.pixelsPerUnit ? std::string() : std::format("{}", pixelsPerUnit));
}

// --- Hashing ----------------------------------------------------------------------------------------------------------

// MurmurHash3_x64_128 (Austin Appleby, public domain).
std::string contentHash(std::span<const u8> bytes, u32 seed) {
    constexpr u64 c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    u64 h1 = seed, h2 = seed;
    const usize blocks = bytes.size() / 16;
    for (usize i = 0; i < blocks; ++i) {
        u64 k[2];
        std::memcpy(k, bytes.data() + i * 16, 16);
        h1 ^= std::rotl(k[0] * c1, 31) * c2;
        h1 = (std::rotl(h1, 27) + h2) * 5 + 0x52dce729;
        h2 ^= std::rotl(k[1] * c2, 33) * c1;
        h2 = (std::rotl(h2, 31) + h1) * 5 + 0x38495ab5;
    }
    u64 k[2] = {0, 0};
    if (const usize rest = bytes.size() % 16) std::memcpy(k, bytes.data() + blocks * 16, rest);
    h2 ^= std::rotl(k[1] * c2, 33) * c1;
    h1 ^= std::rotl(k[0] * c1, 31) * c2;
    h1 ^= bytes.size();
    h2 ^= bytes.size();
    h1 += h2;
    h2 += h1;
    h1 = finish(h1);
    h2 = finish(h2);
    h1 += h2;
    h2 += h1;
    return std::format("{:016x}{:016x}", h1, h2);
}

// --- Importing ----------------------------------------------------------------------------------------------------------

ImageData shrinkImage(const ImageData& image, u32 maxSize) {
    const u32 longest = std::max(image.width, image.height);
    if (maxSize == 0 || longest <= maxSize) return image;
    static const std::array<float, 256> toLinear = [] {
        std::array<float, 256> t{};
        for (usize i = 0; i < 256; ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            t[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    const auto toByte = [](float c) { return static_cast<u8>(std::lround(std::clamp(c, 0.0f, 1.0f) * 255.0f)); };
    const auto toSrgb = [](float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; };
    ImageData out;
    const double ratio = static_cast<double>(maxSize) / longest;
    out.width = std::max(1u, static_cast<u32>(std::lround(image.width * ratio)));
    out.height = std::max(1u, static_cast<u32>(std::lround(image.height * ratio)));
    out.rgba.resize(static_cast<usize>(out.width) * out.height * 4);
    const double stepX = static_cast<double>(image.width) / out.width, stepY = static_cast<double>(image.height) / out.height;
    for (u32 y = 0; y < out.height; ++y) {
        const double top = y * stepY, bottom = std::min<double>((y + 1) * stepY, image.height);
        for (u32 x = 0; x < out.width; ++x) {
            const double left = x * stepX, right = std::min<double>((x + 1) * stepX, image.width);
            float rgb[3] = {0, 0, 0}, plain[3] = {0, 0, 0}, alpha = 0.0f, area = 0.0f;
            for (u32 sy = static_cast<u32>(top); sy < image.height && sy < bottom; ++sy)
                for (u32 sx = static_cast<u32>(left); sx < image.width && sx < right; ++sx) {
                    // How much of this source pixel the new one covers.
                    const float w = static_cast<float>((std::min<double>(right, sx + 1) - std::max<double>(left, sx)) *
                                                       (std::min<double>(bottom, sy + 1) - std::max<double>(top, sy)));
                    const u8* p = &image.rgba[(static_cast<usize>(sy) * image.width + sx) * 4];
                    const float a = static_cast<float>(p[3]) / 255.0f * w;
                    for (usize c = 0; c < 3; ++c) {
                        rgb[c] += toLinear[p[c]] * a;
                        plain[c] += toLinear[p[c]] * w;
                    }
                    alpha += a;
                    area += w;
                }
            u8* q = &out.rgba[(static_cast<usize>(y) * out.width + x) * 4];
            for (usize c = 0; c < 3; ++c) q[c] = toByte(toSrgb(alpha > 0.0f ? rgb[c] / alpha : plain[c] / area));
            q[3] = toByte(alpha / area);
        }
    }
    return out;
}

namespace {

// `encoded`: gives the image's file, asked for only when no result is kept.
std::optional<ImportedTexture> importImage(const std::string& key, u32 maxSize, const fs::path& cache, std::string* error,
                                           const std::function<std::optional<std::vector<u8>>()>& encoded) {
    if (const auto kept = readResult(cache, key)) {
        Reader r(*kept);
        ImportedTexture t;
        t.sourceWidth = r.value<u32>();
        t.sourceHeight = r.value<u32>();
        t.image.width = r.value<u32>();
        t.image.height = r.value<u32>();
        t.image.rgba = r.array<u8>();
        if (r.ok() && t.image.rgba.size() == static_cast<usize>(t.image.width) * t.image.height * 4) return t;
    }
    const std::optional<std::vector<u8>> bytes = encoded();
    if (!bytes) return std::nullopt; // it said why
    std::optional<ImageData> image = decodeImage(*bytes);
    if (!image) {
        fail(error, "it isn't an image Ayana can read (PNG, JPEG, TGA or BMP), or it's damaged");
        return std::nullopt;
    }
    ImportedTexture t;
    t.sourceWidth = image->width;
    t.sourceHeight = image->height;
    t.image = shrinkImage(*image, maxSize);
    Writer w;
    w.value(t.sourceWidth);
    w.value(t.sourceHeight);
    w.value(t.image.width);
    w.value(t.image.height);
    w.array(std::span<const u8>(t.image.rgba));
    writeResult(cache, key, w.bytes());
    return t;
}

} // namespace

namespace {
// An Aseprite file (D-282): its frames as a sheet, with where each is. Not made smaller: its frames are in its pixels.
std::optional<ImportedTexture> importAseprite(std::span<const u8> bytes, const fs::path& cache, std::string* error) {
    // Raise the number when importing changes what it makes.
    const std::string key = keyOf(bytes, "aseprite 1");
    if (const auto kept = readResult(cache, key)) {
        Reader r(*kept);
        ImportedTexture t;
        t.image.width = t.sourceWidth = r.value<u32>();
        t.image.height = t.sourceHeight = r.value<u32>();
        t.image.rgba = r.array<u8>();
        const std::vector<i32> places = r.array<i32>();
        const std::vector<float> pivots = r.array<float>();
        if (r.ok() && t.image.rgba.size() == usize{t.image.width} * t.image.height * 4 && places.size() == pivots.size() * 2) {
            for (usize i = 0; i < pivots.size() / 2; ++i)
                t.frames.push_back({places[i * 4], places[i * 4 + 1], places[i * 4 + 2], places[i * 4 + 3], {pivots[i * 2], pivots[i * 2 + 1]}, std::to_string(i), {}});
            return t;
        }
    }
    const std::optional<AsepriteFile> file = readAseprite(bytes, error);
    if (!file) return std::nullopt;
    AsepriteSheet sheet = asepriteSheet(*file);
    ImportedTexture t;
    t.sourceWidth = sheet.image.width;
    t.sourceHeight = sheet.image.height;
    t.image = std::move(sheet.image);
    t.frames = std::move(sheet.frames);
    std::vector<i32> places;
    std::vector<float> pivots;
    for (const SpriteFrame& f : t.frames) {
        places.insert(places.end(), {f.x, f.y, f.width, f.height});
        pivots.insert(pivots.end(), {f.pivot.x, f.pivot.y});
    }
    Writer w;
    w.value(t.image.width);
    w.value(t.image.height);
    w.array(std::span<const u8>(t.image.rgba));
    w.array(std::span<const i32>(places));
    w.array(std::span<const float>(pivots));
    writeResult(cache, key, w.bytes());
    return t;
}

bool isCube(const fs::path& source) {
    const std::string ext = source.extension().string();
    return ext.size() == 5 && std::ranges::equal(ext, std::string_view(".cube"), [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
}

// A look from a .cube file (D-449), as the strip it's read from. Never made smaller: each of its pixels is a color.
std::optional<ImportedTexture> importLook(std::span<const u8> bytes, const fs::path& cache, std::string* error) {
    // Raise the number when importing changes what it makes.
    const std::string key = keyOf(bytes, "cube 1");
    const auto strip = [](ImageData image) {
        ImportedTexture t;
        t.sourceWidth = image.width;
        t.sourceHeight = image.height;
        t.image = std::move(image);
        return t;
    };
    if (const auto kept = readResult(cache, key)) {
        Reader r(*kept);
        const u32 size = r.value<u32>();
        ImageData image{size * size, size, r.array<u8>()};
        if (r.ok() && size > 1 && size <= kLargestLook && image.rgba.size() == usize{size} * size * size * 4) return strip(std::move(image));
    }
    std::optional<ImageData> image = readCube({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, error);
    if (!image) return std::nullopt;
    Writer w;
    w.value(image->height);
    w.array(std::span<const u8>(image->rgba));
    writeResult(cache, key, w.bytes());
    return strip(std::move(*image));
}
} // namespace

bool isCameraPicture(std::string_view path) { return path.ends_with(".picture"); }

std::optional<ImportedTexture> importTexture(const fs::path& source, const TextureImport& settings, const fs::path& cache,
                                             std::string* error) {
    const LoadTime counted;
    if (isCameraPicture(source.generic_string())) {
        ImportedTexture t{.image = {kPictureWidth, kPictureHeight, std::vector<u8>(usize{kPictureWidth} * kPictureHeight * 4, 24)}};
        for (usize i = 3; i < t.image.rgba.size(); i += 4) t.image.rgba[i] = 255;
        t.sourceWidth = kPictureWidth;
        t.sourceHeight = kPictureHeight;
        return t;
    }
    std::optional<std::vector<u8>> bytes = readFile(source);
    if (!bytes) {
        fail(error, "the file can't be read");
        return std::nullopt;
    }
    if (isAseprite(*bytes)) return importAseprite(*bytes, cache, error);
    if (isCube(source)) return importLook(*bytes, cache, error);
    // Raise the number when importing changes what it makes.
    const std::string key = keyOf(*bytes, std::format("texture 1 max {}", settings.maxSize));
    return importImage(key, settings.maxSize, cache, error, [&] { return std::move(bytes); });
}

std::optional<ImportedTexture> importModelImage(const fs::path& source, usize index, const fs::path& cache, std::string* error) {
    const LoadTime counted;
    const std::optional<std::vector<u8>> bytes = readFile(source);
    if (!bytes) {
        fail(error, "the file can't be read");
        return std::nullopt;
    }
    return importImage(keyOf(*bytes, std::format("model image 1 number {}", index)), 0, cache, error,
                       [&] { return loadModelImage(source, index, error); });
}

namespace {

// `image`: the picture, asked for only when no result is kept.
std::optional<PackedTexture> importPacked(const std::span<const u8> source, const std::string& recipe, TextureUse use, TextureQuality quality, bool blocks,
                                          const fs::path& cache, const std::function<std::optional<ImportedTexture>(const fs::path& cache)>& image) {
    if (!blocks || quality == TextureQuality::Uncompressed) { // quick to make from the picture, which is kept
        const std::optional<ImportedTexture> t = image(cache);
        if (!t) return std::nullopt;
        return PackedTexture{.width = t->image.width, .height = t->image.height, .bytes = mipChain(t->image, use == TextureUse::Color)};
    }
    // Raise the number when compressing changes what it makes.
    const std::string key = keyOf(source, std::format("packed 1 {} use {} quality {}", recipe, static_cast<int>(use), toString(quality)));
    if (const auto kept = readResult(cache, key)) {
        Reader r(*kept);
        PackedTexture t;
        t.width = r.value<u32>();
        t.height = r.value<u32>();
        t.packing = static_cast<TexturePacking>(std::min(r.value<u32>(), 2u));
        t.bytes = r.array<u8>();
        t.kept = resultFile({}, key).generic_string();
        if (r.ok() && !t.bytes.empty()) return t;
    }
    const std::optional<ImportedTexture> from = image({}); // the compressed one is kept, so this needn't be
    if (!from) return std::nullopt;
    // A small one saves nothing worth having, and its colors are often the closest to each other: a palette's, say.
    constexpr usize kSmall = 64 * 64;
    if (usize{from->image.width} * from->image.height <= kSmall) quality = TextureQuality::Uncompressed;
    PackedTexture t = compressTexture(mipChain(from->image, use == TextureUse::Color), from->image.width, from->image.height, use, quality);
    Writer w;
    w.value(t.width);
    w.value(t.height);
    w.value(static_cast<u32>(t.packing));
    w.array(std::span<const u8>(t.bytes));
    writeResult(cache, key, w.bytes());
    if (!cache.empty()) t.kept = resultFile({}, key).generic_string();
    return t;
}

} // namespace

std::optional<PackedTexture> importMaterialTexture(const fs::path& source, const TextureImport& settings, TextureUse use, bool blocks, const fs::path& cache,
                                                   std::string* error) {
    const LoadTime counted;
    const std::optional<std::vector<u8>> bytes = readFile(source);
    if (!bytes) {
        fail(error, "the file can't be read");
        return std::nullopt;
    }
    return importPacked(*bytes, std::format("max {}", settings.maxSize), use, settings.quality, blocks, cache, [&](const fs::path& keep) { return importTexture(source, settings, keep, error); });
}

std::optional<PackedTexture> importMaterialImage(const fs::path& source, usize index, const ModelImport& settings, TextureUse use, bool blocks, const fs::path& cache,
                                                 std::string* error) {
    const LoadTime counted;
    const std::optional<std::vector<u8>> bytes = readFile(source);
    if (!bytes) {
        fail(error, "the file can't be read");
        return std::nullopt;
    }
    return importPacked(*bytes, std::format("image {}", index), use, settings.textures, blocks, cache, [&](const fs::path& keep) { return importModelImage(source, index, keep, error); });
}

std::optional<ModelData> importModel(const fs::path& source, const ModelImport& settings, const fs::path& cache,
                                     std::string* error, ModelForm form, const ModelPick& pick) {
    const LoadTime counted;
    const std::optional<std::vector<u8>> bytes = readFile(source);
    if (!bytes) {
        fail(error, "the file can't be read");
        return std::nullopt;
    }
    const bool clusters = settings.clusters && form != ModelForm::Animated;
    // A .gltf can keep its geometry in other files: the result lists them with their hashes, checked before it's used.
    std::string picked;
    for (const std::string& name : pick.names) picked += std::format(" {} {}:{}", pick.without ? "without" : "only", name.size(), name);
    const std::string key = keyOf(*bytes, std::format("model 12 scale {}{}{}{}{}", settings.scale, settings.levels ? "" : " no levels", clusters ? " virtual 1" : "", form == ModelForm::Parts ? " parts" : form == ModelForm::Animated ? " animated" : "", picked));
    if (const auto kept = readResult(cache, key)) {
        Reader r(*kept);
        bool current = true;
        for (u64 i = r.value<u64>(); i > 0 && r.ok() && current; --i) {
            const std::string file = r.text(), hash = r.text();
            const auto now = readFile(source.parent_path() / file);
            current = now && contentHash(*now) == hash;
        }
        if (current && r.ok())
            if (std::optional<ModelData> model = readModel(r, cache, key)) return model;
    }
    std::optional<ModelData> model = loadModel(source, error, form, pick);
    if (!model) return std::nullopt;
    if (settings.scale != 1.0f) {
        for (ModelMesh& mesh : model->meshes) {
            for (ModelVertex& v : mesh.vertices) v.position = v.position * settings.scale;
            for (ShapeChange& c : mesh.changes)
                for (ShapeChange::Moved& moved : c.moved) moved.position = moved.position * settings.scale;
        }
        for (ModelNode& n : model->nodes) n.position = n.position * settings.scale;
        for (ModelJoint& j : model->joints) {
            j.toJoint.cols[3] = math::vec4(j.toJoint.cols[3].xyz() * settings.scale, 1.0f);
            j.boxMin = j.boxMin * settings.scale;
            j.boxMax = j.boxMax * settings.scale;
        }
        for (ModelClip& c : model->clips)
            for (ModelClip::Channel& ch : c.channels)
                if (ch.path == ModelClip::Path::Position)
                    for (math::vec4& v : ch.values) v = v * settings.scale;
        model->boundsMin = model->boundsMin * settings.scale;
        model->boundsMax = model->boundsMax * settings.scale;
    }
    for (usize i = 0; i < model->meshes.size(); ++i) {
        ModelMesh& mesh = model->meshes[i];
        if (clusters && mesh.skin.empty() && mesh.changes.empty() && mesh.indices.size() / 3 >= kFewestVirtualTriangles) { // D-362
            VirtualMesh made = buildVirtualMesh(mesh);
            makeOrdinary(mesh, made);
            VirtualSource split = sourceOf(std::move(made));
            const std::string name = std::format("{}-{}", key, i);
            if (writeInto(cache, name, {}, split.bytes)) { // read from there, part by part
                split.file = resultFile(cache, name);
                split.bytes = {};
                model->kept.push_back(resultFile({}, name).generic_string());
            }
            mesh.clusters = std::make_shared<const VirtualSource>(std::move(split));
        } else if (settings.levels) {
            makeLevels(mesh);
        }
    }
    Writer w;
    w.value(static_cast<u64>(model->bufferFiles.size()));
    for (const std::string& file : model->bufferFiles) {
        const auto data = readFile(source.parent_path() / file);
        w.text(file);
        w.text(data ? contentHash(*data) : std::string());
    }
    writeModel(w, *model);
    writeResult(cache, key, w.bytes());
    if (!model->kept.empty()) model->kept.push_back(resultFile({}, key).generic_string());
    return model;
}

std::optional<ImportedSky> importSky(const fs::path& source, const fs::path& cache, std::string* error) {
    const LoadTime counted;
    const std::optional<std::vector<u8>> bytes = readFile(source);
    if (!bytes) {
        fail(error, "the file can't be read");
        return std::nullopt;
    }
    const std::string key = keyOf(*bytes, "sky 1");
    if (const auto kept = readResult(cache, key)) {
        Reader r(*kept);
        ImportedSky s;
        s.size = r.value<u32>();
        s.mips = r.value<u32>();
        s.around = r.value<std::array<math::vec3, 9>>();
        s.cube = r.array<u16>();
        if (r.ok() && !s.cube.empty()) return s;
    }
    const std::optional<HdrImage> picture = decodeHdr(*bytes);
    if (!picture) {
        fail(error, "it isn't a Radiance .hdr picture, or it's damaged");
        return std::nullopt;
    }
    if (picture->width != picture->height * 2) {
        fail(error, std::format("a sky is twice as wide as high, with all that's around in it; this one is {} x {}", picture->width, picture->height));
        return std::nullopt;
    }
    ImportedSky s = makeSky(*picture);
    Writer w;
    w.value(s.size);
    w.value(s.mips);
    w.value(s.around);
    w.array(std::span<const u16>(s.cube));
    writeResult(cache, key, w.bytes());
    return s;
}

usize pruneImportCache(const fs::path& cache, u64 maxBytes) {
    struct File {
        fs::file_time_type used;
        u64 size;
        fs::path path;
    };
    std::vector<File> files;
    u64 total = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(cache, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fec;
        if (!it->is_regular_file(fec)) continue;
        files.push_back({it->last_write_time(fec), static_cast<u64>(it->file_size(fec)), it->path()});
        total += files.back().size;
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.used < b.used; });
    usize removed = 0;
    for (const File& f : files) {
        if (total <= maxBytes) break;
        if (std::error_code rec; fs::remove(f.path, rec)) {
            total -= f.size;
            ++removed;
        }
    }
    return removed;
}

} // namespace ayana::assets
