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
