// Sky pictures at import (TODO 3.1, D-259). No GPU.
#include "SkyFile.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Import.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

using namespace ayana;
using math::vec3;

namespace {
assets::ImportedSky skyOf(u32 width, auto&& look) {
    const std::string file = hdrFile(width, look);
    const auto picture = assets::decodeHdr({reinterpret_cast<const u8*>(file.data()), file.size()});
    REQUIRE(picture);
    return assets::makeSky(*picture);
}
// A pixel of a level, as it was kept.
vec3 pixel(const assets::ImportedSky& s, u32 face, u32 level, u32 x, u32 y) {
    usize whole = 0, before = 0;
    for (u32 m = 0; m < s.mips; ++m) {
        if (m == level) before = whole;
        whole += usize{s.size >> m} * (s.size >> m);
    }
    const usize at = (face * whole + before + usize{y} * (s.size >> level) + x) * 4;
    return {assets::fromHalf(s.cube[at]), assets::fromHalf(s.cube[at + 1]), assets::fromHalf(s.cube[at + 2])};
}
float apart(vec3 a, vec3 b) { return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)}); }
} // namespace

TEST_CASE("sky: 16-bit floats keep their numbers") {
    for (const float v : {0.0f, 1.0f, -2.5f, 0.1f, 1000.0f, 65504.0f, 6.2e-5f, 3.0e-6f, 0.33333f}) CHECK(assets::fromHalf(assets::toHalf(v)) == doctest::Approx(v).epsilon(0.001));
    CHECK(assets::toHalf(1.0f) == 0x3C00);
    CHECK(assets::fromHalf(assets::toHalf(1e9f)) == 65504.0f);
    CHECK(assets::toHalf(std::nanf("")) == 0);
}

TEST_CASE("sky: an even one is even at every roughness, and lights every side the same") {
    const assets::ImportedSky s = skyOf(64, [](vec3) { return vec3{0.5f, 1.0f, 2.0f}; });
    CHECK(s.size == 16);
    CHECK(s.mips == 3);
    for (u32 f = 0; f < 6; ++f)
        for (u32 m = 0; m < s.mips; ++m) CHECK(apart(pixel(s, f, m, (s.size >> m) / 3, (s.size >> m) / 2), {0.5f, 1.0f, 2.0f}) < 0.03f);
    for (const vec3 n : {vec3{0, 1, 0}, vec3{0, -1, 0}, math::normalize({1, 2, -3})}) CHECK(apart(s.lightOn(n), {0.5f, 1.0f, 2.0f}) < 0.03f);
}

TEST_CASE("sky: each way keeps its color, and the light on a surface is what its half of the sky gives") {
    // Smooth, and different everywhere.
    const auto look = [](vec3 d) { return vec3{1.0f + d.x, 1.0f + 0.8f * d.y, 1.2f + d.z * 0.9f + 0.4f * d.x * d.y}; };
    const assets::ImportedSky s = skyOf(256, look);
    CHECK(s.size == 64);
    for (u32 f = 0; f < 6; ++f)
        for (const u32 x : {3u, 31u, 60u})
            for (const u32 y : {5u, 40u}) CHECK(apart(pixel(s, f, 0, x, y), look(assets::cubeDirection(f, (static_cast<float>(x) + 0.5f) / 64.0f, (static_cast<float>(y) + 0.5f) / 64.0f))) < 0.03f);
    for (const vec3 n : {vec3{1, 0, 0}, vec3{0, 1, 0}, vec3{0, 0, -1}, math::normalize({-1, 0.5f, 2})}) {
        vec3 sum;
        float whole = 0.0f;
        for (int i = 0; i < 40000; ++i) { // spread evenly over the sphere
            const float y = 1.0f - (static_cast<float>(i) + 0.5f) / 20000.0f, r = std::sqrt(1.0f - y * y), a = static_cast<float>(i) * 2.39996323f;
            const vec3 d{r * std::cos(a), y, r * std::sin(a)};
            const float facing = std::max(0.0f, math::dot(d, n));
            sum += look(d) * facing;
            whole += facing;
        }
        CHECK(apart(s.lightOn(n), sum / whole) < 0.02f);
    }
}

TEST_CASE("sky: rougher levels are blurrier, and a bright spot spreads without losing its light") {
    const vec3 spot = math::normalize({0.2f, 0.3f, -1.0f});
    const assets::ImportedSky s = skyOf(256, [&](vec3 d) { return math::dot(d, spot) > 0.97f ? vec3{50, 50, 50} : vec3{0.1f, 0.1f, 0.1f}; });
    float last = 1e9f;
    for (u32 m = 0; m < s.mips; ++m) {
        float most = 0.0f;
        for (u32 f = 0; f < 6; ++f)
            for (u32 y = 0; y < s.size >> m; ++y)
                for (u32 x = 0; x < s.size >> m; ++x) most = std::max(most, pixel(s, f, m, x, y).x);
        INFO("level " << m << ": at most " << most);
        CHECK(most <= last * 1.02f);
        last = most;
    }
    CHECK(last < 5.0f); // fully rough: 1.5 percent of the sphere at 50, seen by half of it
    CHECK(last > 0.5f);
}

TEST_CASE("sky: imported files are kept, and the wrong shape is explained") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "ayana_sky_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "even.hdr", std::ios::binary) << hdrFile(32, [](vec3) { return vec3{1, 1, 1}; });
    CHECK((assets::typeFromExtension("HDR") == assets::AssetType::Sky));
    const auto first = assets::importSky(dir / "even.hdr", dir / "Cache"), again = assets::importSky(dir / "even.hdr", dir / "Cache");
    REQUIRE((first && again));
    CHECK(first->cube == again->cube);
    CHECK(first->around[0].x == again->around[0].x);
    std::string why;
    std::ofstream(dir / "square.hdr", std::ios::binary) << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 2\n" + std::string(16, '\x40');
    CHECK_FALSE(assets::importSky(dir / "square.hdr", {}, &why).has_value());
    CHECK(why.find("twice as wide") != std::string::npos);
    std::ofstream(dir / "broken.hdr", std::ios::binary) << "not a picture";
    CHECK_FALSE(assets::importSky(dir / "broken.hdr", {}, &why).has_value());
    CHECK(why.find(".hdr") != std::string::npos);
    fs::remove_all(dir);
}
