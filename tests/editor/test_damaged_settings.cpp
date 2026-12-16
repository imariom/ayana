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

TEST_CASE("layouts keep undocked panels, and refuse damaged ones") {
    const std::string main = "ayana-layout 1\nclosed\nL* Scene Scene\n";
    const auto layout = parseLayout(main + "F -120 80 340 600\nL Inspector Inspector History\nF 10 20 300 200\nL Console Console\n");
    REQUIRE(layout.has_value());
    REQUIRE(layout->floating.size() == 2);
    CHECK(layout->floating[0].pos.x == -120.0f);
    CHECK(layout->floating[0].size.y == 600.0f);
    CHECK(layoutHasPanel(*layout, "History"));
    CHECK(serializeLayout(*layout) == main + "F -120 80 340 600\nL Inspector Inspector History\nF 10 20 300 200\nL Console Console\n");
    for (const char* bad : {"F nan 0 300 200\nL A A\n", "F 0 0 0 200\nL A A\n", "F 0 0 300\nL A A\n", "F 0 0 300 200\n", "F 0 0 300 200\nL* A A\n", "X\n"})
        CHECK_FALSE(parseLayout(main + bad).has_value());
}

TEST_CASE("layouts: undocked panels stay when another layout is applied over them") {
    const std::string head = "ayana-layout 1\nclosed";
    Layout from = *parseLayout(head + " Profiler\nL* Scene Scene\nF 1 2 300 200\nL Console Console\n");
    Layout to = *parseLayout(head + " Console\nL* Scene Scene Console\nF 5 5 300 200\nL Profiler Profiler\n");
    keepFloating(to, from);
    REQUIRE(to.floating.size() == 1);
    CHECK(to.floating[0].root.selected == "Console");
    CHECK(to.closed == std::vector<std::string>{"Profiler"}); // the Console is open; the Profiler was closed since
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
