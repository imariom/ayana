// Polish 6.1 (D-149): the editor's own files, damaged or hand-edited: layouts (View > Layout, and the layout kept
// for Fullscreen Panel).
#include "../Damage.h"

#include <Layouts.h>
#include <doctest/doctest.h>

#include <cmath>
#include <functional>
#include <random>
#include <string>

using namespace ayana;
using namespace ayana::editor;

namespace {

int depthOf(const LayoutNode& n) { return n.split ? 1 + std::max(depthOf(*n.first), depthOf(*n.second)) : 0; }

bool sane(const LayoutNode& n) {
    if (!n.split) return true;
    if (!std::isfinite(n.size) || n.size < 0.0f) return false;
    if (n.sizeOf == LayoutNode::Size::Ratio && n.size > 1.0f) return false;
    return sane(*n.first) && sane(*n.second);
}

} // namespace

TEST_CASE("damaged layouts are refused or come back with sizes that make sense") {
    int parsed = 0;
    for (const std::string& name : builtinLayoutNames()) {
        const std::string original = serializeLayout(builtinLayout(name));
        REQUIRE(parseLayout(original).has_value());
        std::mt19937 rng(21);
        for (int round = 0; round < 400; ++round) {
            const auto layout = parseLayout(testing::mutate(original, rng, round % 2 == 1));
            if (!layout) continue;
            ++parsed;
            CHECK(sane(layout->root));
            CHECK(depthOf(layout->root) <= 33);
            CHECK(layout->root.containsCentral());
        }
    }
    MESSAGE("parsed ", parsed);
}

TEST_CASE("layouts: sizes that aren't numbers, and nesting without end, are refused") {
    const std::string head = "ayana-layout 1\nclosed\n";
    CHECK(parseLayout(head + "S x first 200\nL* Scene Scene\nL Inspector Inspector\n").has_value());
    for (const char* size : {"nan", "inf", "-5", "1e30"})
        CHECK_FALSE(parseLayout(head + "S x first " + size + "\nL* Scene Scene\nL Inspector Inspector\n").has_value());
    CHECK_FALSE(parseLayout(head + "S x ratio 1.5\nL* Scene Scene\nL Inspector Inspector\n").has_value());
    std::string deep = head;
    for (int i = 0; i < 100000; ++i) deep += "S x first 10\n"; // a stack overflow before
    deep += "L* Scene Scene\n";
    CHECK_FALSE(parseLayout(deep).has_value());
}
