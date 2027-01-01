// Looks (TODO 9.5, D-449): .cube files as strips, and one look fading into another.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Import.h>
#include <ayana/assets/Look.h>
#include <ayana/scene/Components.h>

#include <doctest/doctest.h>

#include <array>
#include <filesystem>
#include <format>
#include <fstream>

using namespace ayana;

namespace {

// A table that writes each color as `grade` makes it.
template <typename Grade>
std::string cube(u32 size, Grade grade, const std::string& head = "") {
    std::string text = std::format("# made by a test\nTITLE \"Test\"\n{}LUT_3D_SIZE {}\n\n", head, size);
    const float last = static_cast<float>(size - 1);
    for (u32 b = 0; b < size; ++b)
        for (u32 g = 0; g < size; ++g)
            for (u32 r = 0; r < size; ++r) {
                const auto c = grade(static_cast<float>(r) / last, static_cast<float>(g) / last, static_cast<float>(b) / last);
                text += std::format("{:.6f} {:.6f} {:.6f}\n", c[0], c[1], c[2]);
            }
    return text;
}
using C = std::array<float, 3>;

std::array<int, 3> at(const assets::ImageData& image, u32 r, u32 g, u32 b) {
    const usize i = (usize{g} * image.width + b * image.height + r) * 4;
    return {image.rgba[i], image.rgba[i + 1], image.rgba[i + 2]};
}

} // namespace

TEST_CASE("looks: a .cube file becomes a strip, each color where it belongs") {
    const auto strip = assets::readCube(cube(17, [](float r, float g, float b) { return C{b, g, r}; }));
    REQUIRE(strip);
    CHECK(strip->width == 17 * 17);
    CHECK(strip->height == 17);
    CHECK(at(*strip, 16, 0, 0) == std::array{0, 0, 255});
    CHECK(at(*strip, 0, 16, 0) == std::array{0, 255, 0});
    CHECK(at(*strip, 0, 0, 16) == std::array{255, 0, 0});
    CHECK(at(*strip, 8, 4, 0) == std::array{0, 64, 128});
}

TEST_CASE("looks: a .cube file's ranges, curves and larger sizes") {
    const auto same = [](float r, float g, float b) { return C{r, g, b}; };
    // Its colors are for 0 to 2, so what's 0 to 1 only reaches half of it.
    for (const char* range : {"DOMAIN_MIN 0 0 0\nDOMAIN_MAX 2 2 2\n", "LUT_3D_INPUT_RANGE 0 2\n"}) {
        const auto strip = assets::readCube(cube(5, same, range));
        REQUIRE(strip);
        CHECK(strip->height == assets::kLargestLook);
        CHECK(at(*strip, 64, 64, 0) == std::array{128, 128, 0});
    }
    const auto large = assets::readCube(cube(70, same));
    REQUIRE(large);
    CHECK(large->height == assets::kLargestLook);
    CHECK(at(*large, 64, 32, 16) == std::array{255, 128, 64});
    // A curve alone, and a curve before a table. Windows' line ends.
    const auto curve = assets::readCube("LUT_1D_SIZE 3\r\n0 0 0\r\n1 0.5 0.25\r\n1 1 1\r\n");
    REQUIRE(curve);
    CHECK(at(*curve, 32, 32, 32) == std::array{255, 128, 64});
    std::string both = "LUT_1D_SIZE 2\nLUT_1D_INPUT_RANGE 0 1\nLUT_3D_SIZE 2\n1 1 1\n0 0 0\n"; // turns it over
    for (int i = 0; i < 8; ++i) both += std::format("{} {} {}\n", i & 1, i >> 1 & 1, i >> 2);
    const auto turned = assets::readCube(both);
    REQUIRE(turned);
    CHECK(at(*turned, 0, 32, 64) == std::array{255, 128, 0});
}

TEST_CASE("looks: a damaged .cube file says what's wrong") {
    const auto why = [](std::string_view text) {
        std::string error;
        CHECK_FALSE(assets::readCube(text, &error));
        return error;
    };
    CHECK(why("").find("LUT_3D_SIZE") != std::string::npos);
    CHECK(why("LUT_3D_SIZE 2\n0 0 0\n").find("1 colors, and its size says 8") != std::string::npos);
    CHECK(why("LUT_3D_SIZE 2\n0 0\n").find("line 2") != std::string::npos);
    CHECK(why("LUT_3D_SIZE 99999\n").find("line 1") != std::string::npos);
    CHECK(why("LUT_3D_SIZE nan\n").find("line 1") != std::string::npos);
    CHECK(why("LUT_1D_SIZE 2\nDOMAIN_MIN 1 1 1\nDOMAIN_MAX 0 0 0\n0 0 0\n1 1 1\n").find("range") != std::string::npos);
}

TEST_CASE("looks: a .cube file is a texture, whatever its import settings say, and is kept") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ayana_test_looks";
    fs::remove_all(folder);
    fs::create_directories(folder / "cache");
    std::ofstream(folder / "warm.CUBE", std::ios::binary) << cube(9, [](float r, float g, float b) { return C{r, g, b * 0.5f}; });
    CHECK((assets::typeFromExtension(".cube") == assets::AssetType::Texture));
    for (int again = 0; again < 2; ++again) {
        std::string error;
        const auto t = assets::importTexture(folder / "warm.CUBE", {.maxSize = 32}, folder / "cache", &error);
        REQUIRE_MESSAGE(t, error);
        CHECK(t->image.width == 81);
        CHECK(at(t->image, 8, 8, 8) == std::array{255, 255, 128});
    }
    fs::remove_all(folder);
}

TEST_CASE("looks: one fades into another while the game runs, and turns back without a jump") {
    scene::PostProcessing3D p{.look = "a.png", .lookFade = 2.0f};
    const auto of = [&](std::string_view look) {
        for (const auto& s : p.looks.shown)
            if (s.look == look) return s.now;
        return 0.0f;
    };
    scene::updateLooks(p, 0.5f, false); // in the editor it's as set
    CHECK_FALSE(p.looks.began);
    scene::updateLooks(p, 0.0f, true); // the first one is there at once
    CHECK(of("a.png") == 1.0f);
    p.look = "b.cube";
    scene::updateLooks(p, 0.5f, true);
    CHECK(of("a.png") == doctest::Approx(0.75f));
    CHECK(of("b.cube") == doctest::Approx(0.25f));
    // A third one, before the second is there: from what's to be seen, and never more than the whole picture.
    p.look = "c.cube";
    scene::updateLooks(p, 0.0f, true);
    CHECK(of("a.png") == doctest::Approx(0.75f));
    CHECK(of("b.cube") == doctest::Approx(0.25f));
    scene::updateLooks(p, 1.0f, true);
    CHECK(of("a.png") + of("b.cube") + of("c.cube") == doctest::Approx(1.0f));
    CHECK(of("c.cube") == doctest::Approx(0.5f));
    p.look = "a.png"; // and back
    scene::updateLooks(p, 0.0f, true);
    CHECK(of("a.png") == doctest::Approx(0.375f));
    scene::updateLooks(p, 2.0f, true);
    CHECK(p.looks.shown.size() == 1);
    CHECK(of("a.png") == 1.0f);
    // To none: it fades out. Without a fade it's at once.
    p.look.clear();
    scene::updateLooks(p, 1.0f, true);
    CHECK(of("a.png") == doctest::Approx(0.5f));
    scene::updateLooks(p, 1.0f, true);
    CHECK(p.looks.shown.empty());
    p.lookFade = 0.0f;
    p.look = "b.cube";
    scene::updateLooks(p, 0.01f, true);
    CHECK(of("b.cube") == 1.0f);
    for (const char* next : {"1", "2", "3", "4", "5", "6"}) { // many at once: the ones that show least are left out
        p.lookFade = 10.0f;
        p.look = next;
        scene::updateLooks(p, 1.0f, true);
        CHECK(p.looks.shown.size() <= 1 + render::PostProcess::kMostFadingLooks);
        CHECK(p.looks.shown.back().look == next);
    }
}
