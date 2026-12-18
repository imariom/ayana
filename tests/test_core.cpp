#include <ayana/core/Types.h>
#include <doctest/doctest.h>

#include <string_view>

TEST_CASE("version string matches project version") {
    CHECK(std::string_view(ayana::versionString()) == "0.1.0");
}

TEST_CASE("fixed-width types have expected sizes") {
    CHECK(sizeof(ayana::u8) == 1);
    CHECK(sizeof(ayana::u32) == 4);
    CHECK(sizeof(ayana::u64) == 8);
    CHECK(sizeof(ayana::f32) == 4);
}

#include <ayana/core/FuzzyMatch.h>

TEST_CASE("fuzzy matching: subsequences, positions, ranking") {
    std::vector<ayana::usize> pos;
    CHECK(ayana::fuzzyMatch("play", "Play scene", &pos));
    CHECK(pos == std::vector<ayana::usize>{0, 1, 2, 3});
    CHECK_FALSE(ayana::fuzzyMatch("xyz", "Play scene"));
    CHECK_FALSE(ayana::fuzzyMatch("ap", "pa")); // order matters
    CHECK(ayana::fuzzyMatch("", "anything") == 0);
    // Word starts: "pcr" -> PlayerCameraRig picks P, C, R.
    REQUIRE(ayana::fuzzyMatch("pcr", "PlayerCameraRig", &pos));
    CHECK(pos == std::vector<ayana::usize>{0, 6, 12});
    // Ranking: a prefix beats a match in the middle; a short name beats a long one.
    CHECK(*ayana::fuzzyMatch("play", "Play scene") > *ayana::fuzzyMatch("play", "Display playlist"));
    CHECK(*ayana::fuzzyMatch("save", "Save") > *ayana::fuzzyMatch("save", "Save As..."));
    CHECK(*ayana::fuzzyMatch("sa", "Save As") > *ayana::fuzzyMatch("sa", "Show Assets"));
    // Case-insensitive; spaces in the pattern don't matter.
    CHECK(ayana::fuzzyMatch("NEW SCENE", "New Scene"));
}

#include <ayana/core/ShaderCode.h>

TEST_CASE("shader code: a replacement is used until it's taken away (TODO 4.4, D-277)") {
    namespace sh = ayana::shaders;
    const std::vector<ayana::u8> embedded{1, 2, 3};
    CHECK(sh::code("test_module", "metal", embedded).data() == embedded.data()); // nothing replaced: as in a game
    sh::replace("test_module", "metal", {9, 8});
    const auto replaced = sh::code("test_module", "metal", embedded);
    CHECK(std::vector<ayana::u8>(replaced.begin(), replaced.end()) == std::vector<ayana::u8>{9, 8});
    CHECK(sh::code("test_module", "spirv", embedded).data() == embedded.data()); // per target
    CHECK(sh::code("other_module", "metal", embedded).data() == embedded.data());
    CHECK(sh::replacement("test_module", "metal") == std::vector<ayana::u8>{9, 8});
    sh::replace("test_module", "metal", {7});
    CHECK(replaced[0] == 9); // what was handed out stays valid
    sh::replace("test_module", "metal", {});
    CHECK(sh::code("test_module", "metal", embedded).data() == embedded.data());
    CHECK(sh::replacement("test_module", "metal").empty());
}
