// Flow graphs in Proposals (TODO 8.8, D-431): what the AI is told about nodes, and what a graph it proposes is held against.

#include "assist/GraphHelp.h"
#include "assist/MockProvider.h"
#include "assist/Proposal.h"
#include "flow/FlowGraph.h"
#include "flow/FlowNodes.h"

#include <ayana/core/Files.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <string>

using namespace ayana;
using namespace ayana::editor;
using assist::Json;

namespace {

const flow::Catalog& catalog() {
    static const flow::Catalog c;
    return c;
}

std::string example() { // the one in the instructions
    const std::string how = assist::nodesJson(catalog(), "")["how"];
    const usize from = how.find("flow 1"), to = how.find("\n\n\"language\"");
    REQUIRE(from != std::string::npos);
    REQUIRE(to != std::string::npos);
    return how.substr(from, to - from) + "\n";
}

assist::LookAtGraph look() {
    return [](const std::string& file, const std::string& text) {
        const assist::GraphRead r = assist::readProposed(file, text, catalog());
        return assist::GraphLook{r.error, r.part ? "" : "Assets/Coin.script", r.script, std::nullopt, r.nodes, false};
    };
}

assist::Proposal parsed(const Json& operations) {
    assist::Proposal p;
    const std::string error = assist::parseProposal({{"operations", operations}}, p);
    REQUIRE_MESSAGE(error.empty(), error);
    return p;
}

} // namespace

TEST_CASE("the graph that the AI is shown is right, in every language") {
    for (const char* language : {"lua", "csharp", "cpp"}) {
        std::string text = example();
        text.replace(text.find("language lua"), 12, std::string("language ") + language);
        const assist::GraphRead r = assist::readProposed("Assets/Coin.flow", text, catalog());
        CHECK_MESSAGE(r.error.empty(), r.error);
        CHECK(r.nodes == 5);
        CHECK(r.script.find("Coins: ") != std::string::npos);
        CHECK(r.script.find("One more for the counter") != std::string::npos);
    }
}

TEST_CASE("the AI is told what the nodes are") {
    const Json all = assist::nodesJson(catalog(), "");
    CHECK(all["nodes"].size() > 30);
    const Json wait = assist::nodesJson(catalog(), "wait");
    const auto one = std::ranges::find_if(wait["nodes"], [](const Json& n) { return n["id"] == "wait"; });
    REQUIRE(one != wait["nodes"].end());
    CHECK((*one)["kind"] == "step");
    CHECK((*one)["in"][0] == "seconds: number = 1");
    CHECK((*one)["ways"][0] == "then");
    CHECK(assist::nodesJson(catalog(), "no such thing")["nodes"].empty());
}

TEST_CASE("a graph that's proposed is checked whole") {
    const auto error = [](const std::string& text) { return assist::readProposed("Assets/A.flow", text, catalog()).error; };
    CHECK(error("hello").find("line 1") != std::string::npos);
    CHECK_FALSE(error("flow 1\n").empty());
    CHECK(error("flow 1\nnode 1 start 0 0\n  then -> 2\nnode 2 nowhere 0 0\n").find("node 2 (nowhere)") != std::string::npos);
    CHECK(assist::readProposed("Assets/A.flow", "flow 1\nnode 1 node_output 0 0\n  value <- 2 result\nnode 2 number 0 0\n", catalog()).part);

    const auto parse = [](const Json& op) {
        assist::Proposal p;
        return assist::parseProposal({{"operations", Json::array({op})}}, p);
    };
    for (const char* file : {"Coin.flow", "Assets/../Coin.flow", "Source/Coin.flow", "Assets/.flow", "Assets/Coin.lua", "Packages/a/Coin.flow", "Assets/a:b.flow"})
        CHECK_MESSAGE(!parse({{"op", "graph"}, {"file", file}, {"text", ""}}).empty(), file);
    CHECK(parse({{"op", "graph"}, {"file", "Assets/Scripts/Coin.flow"}, {"text", ""}}).empty());
    for (const char* file : {"Assets/a.lua", "Assets/A.cs", "Source/A.cpp", "Assets/A.flow"}) CHECK_MESSAGE(parse({{"op", "add_script"}, {"target", "x"}, {"file", file}}).empty(), file);
    for (const char* file : {"Assets/a.png", "Assets/A.cpp", "Source/A.h", "a.lua"}) CHECK_MESSAGE(!parse({{"op", "add_script"}, {"target", "x"}, {"file", file}}).empty(), file);
}

TEST_CASE("a graph can be made and given to an object in one proposal") {
    scene::Scene s{"Test"};
    const std::string coin = s.guid(s.create("Coin")).toString();
    const auto operations = [&](const std::string& text) {
        return parsed(Json::array({{{"op", "graph"}, {"file", "Assets/Coin.flow"}, {"text", text}}, {{"op", "add_script"}, {"target", coin}, {"file", "Assets/Coin.flow"}}}));
    };
    CHECK(assist::check(operations(example()), s, nullptr, {}, look()).empty());
    CHECK_FALSE(assist::check(operations("flow 1\nnode 1 nowhere 0 0\n"), s, nullptr, {}, look()).empty());
    CHECK(assist::check(operations("flow 1\nnode 1 node_output 0 0\n  value <- 2 result\nnode 2 number 0 0\n"), s, nullptr, {}, look()).find("no script") != std::string::npos);
    CHECK_FALSE(assist::check(operations(example()), s, nullptr).empty()); // nothing here knows graphs
    const auto script = [&](const char* file) { return parsed(Json::array({{{"op", "add_script"}, {"target", coin}, {"file", file}}})); };
    const assist::ReadScript read = [](const std::string& f) { return f == "Assets/A.cs" || f == "Assets/a.lua" || f == "Source/A.cpp" ? std::optional<std::string>("") : std::nullopt; };
    for (const char* file : {"Assets/a.lua", "Assets/A.cs", "Source/A.cpp"}) CHECK_MESSAGE(assist::check(script(file), s, nullptr, read).empty(), file);
    CHECK_FALSE(assist::check(script("Assets/gone.lua"), s, nullptr, read).empty());

    const std::vector<std::string> lines = assist::describe(operations(example()), s, look());
    REQUIRE(lines.size() > 4);
    CHECK(lines.front() == "Make Assets/Coin.flow, 5 nodes: it writes Assets/Coin.script");
    CHECK(lines.back() == "Add Assets/Coin.flow to 'Coin'");
    CHECK(lines[1].starts_with("\t+ "));
    CHECK(std::ranges::none_of(lines, [](const std::string& l) { return l.find("Written by Flow") != std::string::npos; }));
}

TEST_CASE("a request about a graph is read as it was asked") {
    const assist::GraphQuestion q{"Assets/Scripts/Coin.flow", "wait a second first", "flow 1\r\nnode 1 start 0 0\r\n"};
    const auto back = assist::readGraphRequest(assist::requestText(q), assist::attachedText(q));
    REQUIRE(back);
    CHECK(back->file == q.file);
    CHECK(back->wanted == q.wanted);
    CHECK(back->text == "flow 1\nnode 1 start 0 0\n");
    CHECK_FALSE(assist::readGraphRequest("Fix line 1", "[Script] a.lua, in Lua."));
}
