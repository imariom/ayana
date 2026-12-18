// Aseprite files read directly (TODO 4.3, D-282): files made here byte by byte, as the format's documentation says.
#include <ayana/assets/Aseprite.h>
#include <ayana/scene/Animation2D.h>
#include <doctest/doctest.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::assets;

namespace {

struct Out {
    std::vector<u8> b;
    void byte(u32 v) { b.push_back(static_cast<u8>(v)); }
    void word(u32 v) { byte(v & 255), byte(v >> 8); }
    void dword(u32 v) { word(v & 0xFFFF), word(v >> 16); }
    void zeros(usize n) { b.insert(b.end(), n, 0); }
    void string(const std::string& s) {
        word(static_cast<u32>(s.size()));
        b.insert(b.end(), s.begin(), s.end());
    }
    void bytes(const std::vector<u8>& v) { b.insert(b.end(), v.begin(), v.end()); }
};

// A zlib stream of one block stored as it is: what a cel's compressed pixels are, without compressing.
std::vector<u8> stored(const std::vector<u8>& data) {
    Out o;
    o.byte(0x78), o.byte(0x01);
    o.byte(0x01); // the last block, stored
    o.word(static_cast<u32>(data.size()));
    o.word(~static_cast<u32>(data.size()) & 0xFFFF);
    o.bytes(data);
    u32 a = 1, b = 0;
    for (const u8 v : data) a = (a + v) % 65521, b = (b + a) % 65521;
    const u32 adler = (b << 16) | a;
    o.byte(adler >> 24), o.byte((adler >> 16) & 255), o.byte((adler >> 8) & 255), o.byte(adler & 255);
    return o.b;
}

std::vector<u8> chunk(u32 type, const std::vector<u8>& body) {
    Out o;
    o.dword(static_cast<u32>(body.size() + 6));
    o.word(type);
    o.bytes(body);
    return o.b;
}

std::vector<u8> layer(const std::string& name, bool visible, u32 level = 0, u32 type = 0, u32 opacity = 255) {
    Out o;
    o.word(visible ? 1 : 0), o.word(type), o.word(level), o.word(0), o.word(0), o.word(0), o.byte(opacity), o.zeros(3), o.string(name);
    return chunk(0x2004, o.b);
}

std::vector<u8> cel(u32 layerIndex, i32 x, i32 y, u32 w, u32 h, const std::vector<u8>& pixels, bool compressed) {
    Out o;
    o.word(layerIndex), o.word(static_cast<u32>(x)), o.word(static_cast<u32>(y)), o.byte(255), o.word(compressed ? 2 : 0), o.word(0), o.zeros(5);
    o.word(w), o.word(h);
    o.bytes(compressed ? stored(pixels) : pixels);
    return chunk(0x2005, o.b);
}

std::vector<u8> linked(u32 layerIndex, u32 frame) {
    Out o;
    o.word(layerIndex), o.word(0), o.word(0), o.byte(255), o.word(1), o.word(0), o.zeros(5), o.word(frame);
    return chunk(0x2005, o.b);
}

struct TagSpec {
    std::string name;
    u32 from, to, direction, repeat;
};
std::vector<u8> tags(const std::vector<TagSpec>& list) {
    Out o;
    o.word(static_cast<u32>(list.size())), o.zeros(8);
    for (const TagSpec& t : list) o.word(t.from), o.word(t.to), o.byte(t.direction), o.word(t.repeat), o.zeros(10), o.string(t.name);
    return chunk(0x2018, o.b);
}

std::vector<u8> pivotSlice(i32 px, i32 py) {
    Out o;
    o.dword(1), o.dword(2), o.dword(0), o.string("pivot");
    o.dword(0), o.dword(0), o.dword(0), o.dword(4), o.dword(4), o.dword(static_cast<u32>(px)), o.dword(static_cast<u32>(py));
    return chunk(0x2022, o.b);
}

std::vector<u8> file(u32 w, u32 h, u32 depth, const std::vector<std::pair<u32, std::vector<std::vector<u8>>>>& frames, u32 transparent = 0) {
    Out body;
    for (const auto& [ms, chunks] : frames) {
        Out f;
        for (const auto& c : chunks) f.bytes(c);
        body.dword(static_cast<u32>(f.b.size() + 16)), body.word(0xF1FA), body.word(static_cast<u32>(chunks.size())), body.word(ms), body.zeros(2),
            body.dword(static_cast<u32>(chunks.size()));
        body.bytes(f.b);
    }
    Out o;
    o.dword(static_cast<u32>(128 + body.b.size())), o.word(0xA5E0), o.word(static_cast<u32>(frames.size())), o.word(w), o.word(h), o.word(depth),
        o.dword(1), o.word(100), o.dword(0), o.dword(0), o.byte(transparent), o.zeros(3), o.word(0), o.byte(1), o.byte(1), o.zeros(128 - 36);
    o.bytes(body.b);
    return o.b;
}

std::vector<u8> solid(u32 n, std::array<u8, 4> c) {
    std::vector<u8> v;
    for (u32 i = 0; i < n; ++i) v.insert(v.end(), c.begin(), c.end());
    return v;
}

std::array<u8, 4> at(const ImageData& img, u32 x, u32 y) {
    const u8* p = &img.rgba[(usize{y} * img.width + x) * 4];
    return {p[0], p[1], p[2], p[3]};
}

// 4 x 4: a red background, a blue dot at (1, 1) in frames 0 and 1 (linked), a hidden green layer; 100, 200, 100 ms.
std::vector<u8> sample() {
    const auto red = solid(16, {255, 0, 0, 255}), green = solid(16, {0, 255, 0, 255});
    return file(4, 4, 32,
                {{100, {layer("Back", true), layer("Dot", true), layer("Hidden", false), cel(0, 0, 0, 4, 4, red, false), cel(1, 1, 1, 1, 1, solid(1, {0, 0, 255, 255}), true), cel(2, 0, 0, 4, 4, green, false),
                        tags({{"run", 0, 2, 2, 0}, {"hit", 2, 2, 0, 1}}), pivotSlice(2, 4)}},
                 {200, {cel(0, 0, 0, 4, 4, red, false), linked(1, 0)}},
                 {100, {cel(0, 0, 0, 4, 4, red, false)}}});
}

} // namespace

TEST_CASE("aseprite: layers are flattened per frame, linked cels and pivots are followed, hidden layers left out") {
    const std::vector<u8> bytes = sample();
    REQUIRE(isAseprite(bytes));
    std::string error;
    const std::optional<AsepriteFile> f = readAseprite(bytes, &error);
    REQUIRE_MESSAGE(f, error);
    CHECK(f->width == 4);
    REQUIRE(f->frames.size() == 3);
    CHECK(f->frames[1].milliseconds == 200);
    CHECK(at(f->frames[0].image, 1, 1) == std::array<u8, 4>{0, 0, 255, 255}); // the dot, compressed
    CHECK(at(f->frames[0].image, 2, 2) == std::array<u8, 4>{255, 0, 0, 255}); // not the hidden green
    CHECK(at(f->frames[1].image, 1, 1) == std::array<u8, 4>{0, 0, 255, 255}); // the linked cel
    CHECK(at(f->frames[2].image, 1, 1) == std::array<u8, 4>{255, 0, 0, 255});
    CHECK(f->frames[2].pivot.x == doctest::Approx(0.5f)); // at (2, 4) of 4 x 4: the middle of the bottom edge
    CHECK(f->frames[2].pivot.y == doctest::Approx(0.0f));
    REQUIRE(f->tags.size() == 2);
    CHECK(f->tags[0].name == "run");

    // The sheet: 2 x 2 frames, each where its frame says.
    const AsepriteSheet sheet = asepriteSheet(*f);
    CHECK(sheet.image.width == 8);
    CHECK(sheet.image.height == 8);
    REQUIRE(sheet.frames.size() == 3);
    CHECK(sheet.frames[1].x == 4);
    CHECK(sheet.frames[2].y == 4);
    CHECK(at(sheet.image, 5, 1) == std::array<u8, 4>{0, 0, 255, 255});
    CHECK(sheet.frames[0].pivot.y == doctest::Approx(0.0f));

    // A damaged file is an error, not a crash.
    std::vector<u8> cut(bytes.begin(), bytes.begin() + 200);
    CHECK_FALSE(readAseprite(cut, &error));
}

TEST_CASE("aseprite: tags are clips with their times and directions") {
    const std::optional<AsepriteFile> f = readAseprite(sample());
    REQUIRE(f);
    // Ping-pong over 100, 200, 100 ms: there and back without the ends twice, at 10 frames a second.
    const std::optional<AsepriteClip> run = asepriteClip(*f, "run");
    REQUIRE(run);
    CHECK(run->fps == doctest::Approx(10.0f));
    CHECK(run->frames == std::vector<i32>{0, 1, 1, 2, 1, 1});
    CHECK(run->loop);
    const std::optional<AsepriteClip> hit = asepriteClip(*f, "hit"); // plays once
    REQUIRE(hit);
    CHECK(hit->frames == std::vector<i32>{2});
    CHECK_FALSE(hit->loop);
    CHECK_FALSE(asepriteClip(*f, "missing"));

    // Through the animator: "file#tag", read again when the file changes.
    std::string current(reinterpret_cast<const char*>(sample().data()), sample().size());
    scene::AnimatorSystem2D animators([&](const std::string& path) -> std::optional<std::string> {
        if (path == "Art/hero.aseprite") return current;
        return std::nullopt;
    });
    const scene::AnimationClip2D* clip = animators.clip("Art/hero.aseprite#run");
    REQUIRE(clip);
    CHECK(clip->texture == "Art/hero.aseprite");
    CHECK(clip->columns == 1);
    CHECK(clip->frames.size() == 6);
    current.clear(); // the file changed (and can't be read now)
    animators.invalidate("Art/hero.aseprite");
    CHECK(animators.clip("Art/hero.aseprite#run") == nullptr);
}

TEST_CASE("aseprite: indexed colors go through the palette, the transparent index is see-through") {
    Out palette;
    palette.dword(2), palette.dword(0), palette.dword(1), palette.zeros(8);
    palette.word(0), palette.byte(9), palette.byte(9), palette.byte(9), palette.byte(255);
    palette.word(0), palette.byte(10), palette.byte(200), palette.byte(30), palette.byte(255);
    const std::vector<u8> bytes = file(2, 1, 8, {{100, {layer("L", true), chunk(0x2019, palette.b), cel(0, 0, 0, 2, 1, {0, 1}, false)}}}, 0);
    const std::optional<AsepriteFile> f = readAseprite(bytes);
    REQUIRE(f);
    CHECK(at(f->frames[0].image, 0, 0)[3] == 0);
    CHECK(at(f->frames[0].image, 1, 0) == std::array<u8, 4>{10, 200, 30, 255});
}

#include <ayana/assets/AssetDatabase.h>

#include <filesystem>
#include <fstream>
#include <random>

TEST_CASE("aseprite: imported as a texture with its frames, and from the cache the same") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("ayana_aseprite_test-" + std::to_string(std::random_device{}()));
    fs::create_directories(dir / "cache");
    const std::vector<u8> bytes = sample();
    std::ofstream(dir / "hero.aseprite", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    CHECK((typeFromExtension(".aseprite") == AssetType::Texture));
    CHECK((typeFromExtension(".ase") == AssetType::Texture));
    for (int pass = 0; pass < 2; ++pass) { // made, then kept
        std::string error;
        const std::optional<ImportedTexture> t = importTexture(dir / "hero.aseprite", {}, dir / "cache", &error);
        REQUIRE_MESSAGE(t, error);
        CHECK(t->image.width == 8);
        REQUIRE(t->frames.size() == 3);
        CHECK(t->frames[1].x == 4);
        CHECK(t->frames[0].pivot.y == doctest::Approx(0.0f));
        CHECK(at(t->image, 5, 1) == std::array<u8, 4>{0, 0, 255, 255});
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}
