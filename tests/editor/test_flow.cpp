// Flow graphs (TODO 8.5, D-426): the text they're kept as, the scripts they write, and what's wrong with one. That a graph does the same in each
// language is tested by playing it: tests/gameplay/flow_*.
#include <doctest/doctest.h>

#include "FlowEdit.h"
#include "FlowGraph.h"
#include "FlowNodes.h"
#include "FlowScript.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>

using namespace ayana;
using namespace ayana::flow;

namespace {
std::string file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(in), {});
    std::erase(text, '\r');
    return text;
}
const Catalog& catalog() {
    static Catalog c;
    static const bool read = c.addManifest(file(AYANA_TEST_MANIFEST));
    REQUIRE(read);
    return c;
}
Script script(std::string_view graph, Language language = Language::Lua) {
    const ReadGraph g = readGraph(graph);
    for (const Problem& p : g.problems) MESSAGE("line " << p.line << ": " << p.text);
    REQUIRE(g.problems.empty());
    return writeScript(g.graph, catalog(), "Test", language);
}
bool says(const std::vector<Problem>& problems, int node, std::string_view what) {
    return std::any_of(problems.begin(), problems.end(), [&](const Problem& p) { return p.node == node && p.text.find(what) != std::string::npos; });
}
} // namespace

TEST_CASE("a Flow graph is text that reads back the same") {
    Graph g;
    g.language = Language::CSharp;
    Variable speed;
    speed.name = "speed", speed.value = Value::of(0.1), speed.hint = "How \"fast\"\nit goes", speed.shown = true, speed.max = 5.0, speed.step = 0.5;
    g.variables.push_back(speed);
    const int start = g.add("start", {0.0f, 0.0f}), print = g.add("print", {240.5f, -20.0f});
    g.find(start)->then["then"] = print;
    g.find(print)->values["message"] = Value::of(std::string("a \\ \"b\"\nc"));
    g.find(print)->note = "Says it";
    const int place = g.add("object.position.set", {480.0f, 0.0f});
    g.find(print)->then["then"] = place;
    g.find(place)->values["position"] = Value::of(math::vec3{1.0f, -2.5f, 0.1f});
    g.find(place)->from["object"] = {start, "nothing"};
    const std::string text = write(g);
    const ReadGraph back = readGraph(text);
    CHECK(back.problems.empty());
    CHECK(back.graph == g);
    CHECK(write(back.graph) == text);

    // The same with Windows' line ends.
    std::string windows;
    for (const char c : text) windows += c == '\n' ? "\r\n" : std::string(1, c);
    CHECK(readGraph(windows).graph == g);

    g.remove(print);
    CHECK(g.find(start)->then.empty());
}

TEST_CASE("lines of a Flow graph that can't be read are said, with their number") {
    CHECK(readGraph("").problems.size() == 1);
    CHECK(readGraph("hello").problems.front().line == 1);
    CHECK(readGraph("flow 2").problems.front().text.find("newer") != std::string::npos);
    const ReadGraph r = readGraph("flow 1\nlanguage basic\nnode 1 start 0 0\n  then -> x\n  who <- 1\n  a = (1 2)\nnode 1 start 0 0\nnode 2 start 0\n  stray = 1\nvariable a number\nvariable b list none\n");
    std::vector<int> lines;
    for (const Problem& p : r.problems) lines.push_back(p.line);
    CHECK(lines == std::vector<int>{2, 4, 5, 6, 7, 8, 9, 10, 11});
}

TEST_CASE("a Flow graph's script is as someone would write it, in each language") {
    const std::filesystem::path folder = AYANA_TEST_FLOW;
    const ReadGraph g = readGraph(file(folder / "CoinPickup.flow"));
    REQUIRE(g.problems.empty());
    for (const auto& [language, ending] : {std::pair{Language::Lua, "lua"}, {Language::CSharp, "cs"}, {Language::Cpp, "cpp"}}) {
        CAPTURE(ending);
        const Script s = writeScript(g.graph, catalog(), "CoinPickup", language);
        CHECK(s.problems.empty());
        CHECK(s.text == file(folder / (std::string("CoinPickup.") + ending)));
        CHECK(writtenByFlow(s.text));
        CHECK_FALSE(changedByHand(s.text));
        CHECK(changedByHand(s.text + "-- mine\n"));
        CHECK(static_cast<std::ptrdiff_t>(s.nodes.size()) == std::count(s.text.begin(), s.text.end(), '\n'));
        // An error's line leads to its node.
        const usize at = s.text.find("coin.wav");
        REQUIRE(at != std::string::npos);
        CHECK(s.nodeAt(static_cast<int>(std::count(s.text.begin(), s.text.begin() + static_cast<std::ptrdiff_t>(at), '\n')) + 1) == 11);
    }
    CHECK_FALSE(writtenByFlow("-- coin.lua\n"));
}

TEST_CASE("the copy of a script that's watched says what it comes to and what it works out") {
    ReadGraph g = readGraph(file(std::filesystem::path(AYANA_TEST_FLOW) / "CoinPickup.flow"));
    REQUIRE(g.problems.empty());
    for (const auto& [language, at, value] : {std::tuple{Language::Lua, "flow.at(self, \"A/Coin.flow\", {})", "flow.value(self, \"A/Coin.flow\", 8, \"result\", "},
                                              {Language::CSharp, "Ayana.Flow.At(Entity, \"A/Coin.flow\", {});", "Ayana.Flow.Value(Entity, \"A/Coin.flow\", 8, \"result\", "},
                                              {Language::Cpp, "::ayana::module::flow::at(entity, \"A/Coin.flow\", {});", "::ayana::module::flow::value(entity, \"A/Coin.flow\", 8, \"result\", "}}) {
        g.graph.language = language;
        const Script s = writeWatched(g.graph, catalog(), "CoinPickup", "A/Coin.flow");
        CAPTURE(s.text);
        CHECK(s.problems.empty());
        CHECK_FALSE(writtenByFlow(s.text)); // never taken for the script itself
        CHECK(static_cast<std::ptrdiff_t>(s.nodes.size()) == std::count(s.text.begin(), s.text.end(), '\n'));
        CHECK(s.text.find(value) != std::string::npos);
        for (const Node& n : g.graph.nodes) { // every event and step, once
            if (catalog().find(n.kind)->role == NodeKind::Role::Value) continue;
            CAPTURE(n.id);
            const std::string call = std::vformat(at, std::make_format_args(n.id));
            const usize first = s.text.find(call);
            CHECK(first != std::string::npos);
            CHECK(s.text.find(call, first + 1) == std::string::npos);
        }
    }
    for (const Language l : {Language::Lua, Language::CSharp, Language::Cpp}) {
        Graph every = everyNode(catalog());
        every.language = l;
        CHECK(writeWatched(every, catalog(), "Every", "Every.flow").problems.empty());
    }
}

TEST_CASE("what's wrong with a Flow graph is said at its node") {
    const std::string head = "flow 1\nvariable score number 0\nvariable name text \"\"\n";
    const auto problems = [&](const std::string& nodes) { return script(head + nodes).problems; };
    CHECK(says(problems("node 1 nonsense 0 0\n"), 1, "no node"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 9\n"), 1, "isn't there"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 self 0 0\n"), 1, "isn't a step"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 if 0 0\n  condition <- 3 result\nnode 3 get 0 0\n  variable = \"score\"\n"), 2, "takes a bool, not a number"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 for_each 0 0\n"), 2, "needs something connected"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 set 0 0\n  variable = \"points\"\n"), 2, "no variable points"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 change 0 0\n  variable = \"name\"\n"), 2, "isn't a number"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 run 0 0\n  name = \"fly\"\n"), 2, "no function fly"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 print 0 0\n  message <- 3 result\nnode 3 add 0 0\n  a <- 3 result\n  b = 1\n"), 3, "depends on itself"));
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 print 0 0\n  words = \"a\"\n"), 2, "no input"));
    // Round and round: only with a wait in it.
    CHECK(says(problems("node 1 start 0 0\n  then -> 2\nnode 2 print 0 0\n  then -> 3\nnode 3 change 0 0\n  variable = \"score\"\n  then -> 2\n"), 2, "without end"));
    CHECK(problems("node 1 start 0 0\n  then -> 2\nnode 2 print 0 0\n  then -> 3\nnode 3 wait 0 0\n  then -> 2\n").empty());
    CHECK(says(problems("node 1 function 0 0\n  name = \"a\"\n  then -> 2\nnode 2 run 0 0\n  name = \"a\"\n"), 1, "without end"));
    CHECK(says(problems("node 1 function 0 0\n  name = \"a b\"\nnode 2 function 0 0\n  name = \"a_b\"\n"), 2, "two functions"));
    CHECK(says(script("flow 1\nvariable friend object none\n  shown\n").problems, 0, "Inspector"));
}

TEST_CASE("names a language keeps for itself aren't used") {
    const std::string graph = "flow 1\nvariable end number 1\nvariable class text \"a\"\nvariable game bool true\nvariable 2_fast number 0\nvariable Speed! number 0\n"
                              "node 1 start 0 0\n  then -> 2\nnode 2 change 0 0\n  variable = \"end\"\n";
    const std::string lua = script(graph).text, cs = script(graph, Language::CSharp).text, cpp = script(graph, Language::Cpp).text;
    CHECK(lua.find("end_1 += 1") != std::string::npos);
    CHECK(lua.find("game_1 == nil") != std::string::npos);
    CHECK(lua.find("_2_fast = ") != std::string::npos);
    CHECK(cs.find("string class1 = \"a\";") != std::string::npos);
    CHECK(cpp.find("std::string class1 = \"a\";") != std::string::npos);
    CHECK(className("coin pickup") == "CoinPickup");
    CHECK(script(graph, Language::Cpp).problems.empty());
}

TEST_CASE("everything a script can do is a Flow node") {
    REQUIRE(catalog().find("scene.spawn"));
    CHECK(catalog().find("scene.spawn")->role == NodeKind::Role::Step);
    CHECK(catalog().find("scene.find")->role == NodeKind::Role::Value);
    CHECK(catalog().find("physics.raycast")->output("found"));
    CHECK(catalog().find("SpriteRenderer.fps.set"));
    CHECK(catalog().find("timer_start") == nullptr); // each language's own
    for (const NodeKind& k : catalog().kinds()) {
        CAPTURE(k.id);
        CHECK_FALSE(k.title.empty());
        CHECK_FALSE(k.group.empty());
        CHECK((k.role == NodeKind::Role::Value) == k.ways.empty());
    }
    for (const Language l : {Language::Lua, Language::CSharp, Language::Cpp}) CHECK(writeScript(everyNode(catalog()), catalog(), "Every", l).problems.empty());
    Catalog none;
    CHECK_FALSE(none.addManifest("{"));
    CHECK_FALSE(none.addManifest("{\"functions\": 3, \"types\": []}"));
}

TEST_CASE("a wire goes where it fits") {
    Graph g;
    const int tag = g.add("object.tag", {}), equals = g.add("equals", {}), sum = g.add("add", {}), other = g.add("add", {}), condition = g.add("if", {}), start = g.add("start", {}),
              place = g.add("object.position", {});
    CHECK(connect(g, catalog(), tag, "result", equals, "a").empty());
    CHECK(connect(g, catalog(), equals, "result", condition, "condition").empty());
    CHECK(connect(g, catalog(), tag, "result", condition, "condition") == "It takes yes or no, not a text");
    CHECK(g.find(condition)->from["condition"].node == equals); // the one that was there stays
    CHECK(connect(g, catalog(), sum, "result", other, "a").empty());
    CHECK(connect(g, catalog(), other, "result", sum, "a") == "That would go round in a circle");
    CHECK(connect(g, catalog(), sum, "result", sum, "a") == "That would go round in a circle");
    CHECK_FALSE(connect(g, catalog(), sum, "nothing", other, "a").empty());
    // What was typed gives way to what's connected.
    g.find(sum)->values["b"] = Value::of(2.0);
    CHECK(connect(g, catalog(), place, "result", sum, "a").empty());
    CHECK_FALSE(g.find(sum)->values.contains("b"));
    CHECK(typeOf(g, catalog(), *g.find(sum), *catalog().find("add")->output("result")) == Type::Vector);
    // What comes next.
    CHECK(follow(g, catalog(), start, "then", condition).empty());
    CHECK(follow(g, catalog(), start, "then", tag) == "Only a step can come next");
    CHECK_FALSE(follow(g, catalog(), tag, "then", condition).empty());
    CHECK(g.find(start)->then["then"] == condition);
    CHECK(inputFor(*catalog().find("if"), Type::Bool)->name == "condition");
    CHECK(inputFor(*catalog().find("if"), Type::Vector) == nullptr);
    CHECK(outputFor(*catalog().find("split"), Type::Number)->name == "x");
}

TEST_CASE("copied nodes keep their wires") {
    Graph g;
    const int start = g.add("start", {}), wait = g.add("wait", {}), say = g.add("print", {}), name = g.add("object.name", {});
    g.find(start)->then["then"] = wait, g.find(wait)->then["then"] = say;
    g.find(say)->from["message"] = {name, "result"};
    const auto made = duplicate(g, {wait, say});
    REQUIRE(made.size() == 2);
    CHECK(g.nodes.size() == 6);
    CHECK(g.find(made.at(wait))->then["then"] == made.at(say));
    CHECK(g.find(made.at(say))->from["message"].node == name); // from outside: the same
    CHECK(g.find(start)->then["then"] == wait);
    CHECK(duplicate(g, {99}).empty());
}

TEST_CASE("a variable is renamed wherever it's used") {
    ReadGraph r = readGraph("flow 1\nvariable speed number 2\n  shown\n  range 0 5 1\nvariable score number 0\nnode 1 update 0 0\n  then -> 2\nnode 2 change 0 0\n  variable = \"score\"\n"
                            "  by <- 3 result\nnode 3 get 0 0\n  variable = \"speed\"\n");
    REQUIRE(r.problems.empty());
    CHECK(renameVariable(r.graph, "speed", "score") == "score_2");
    CHECK(renameVariable(r.graph, "score_2", "jump speed!") == "jump_speed");
    CHECK(renameVariable(r.graph, "nobody", "x").empty());
    CHECK(freeVariableName(r.graph, "2 fast") == "value_2_fast");
    CHECK(freeVariableName(r.graph, "") == "value");
    for (const Language l : {Language::Lua, Language::CSharp, Language::Cpp}) {
        const Script s = writeScript(r.graph, catalog(), "Test", l);
        CHECK(s.problems.empty());
        CHECK(s.shown.at("jump_speed") == (l == Language::Lua ? "jump_speed" : l == Language::CSharp ? "JumpSpeed" : "jumpSpeed")); // what an object's own value is kept by
        CHECK_FALSE(s.shown.contains("score"));
    }
    setVariableType(r.graph, *r.graph.variable("jump_speed"), Type::Object);
    CHECK_FALSE(r.graph.variable("jump_speed")->shown);
    CHECK(r.graph.variable("jump_speed")->max == 0.0);
}
