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
