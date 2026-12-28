// Material graphs (TODO 6.1, D-374): what they write, keep and refuse.
#include "ShaderGraph.h"

#include <ayana/core/Files.h>
#include <ayana/render/ShaderAsset.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <random>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::editor;
namespace fs = std::filesystem;

namespace {

std::string problemsOf(const std::vector<ShaderGraphProblem>& problems) {
    std::string all;
    for (const ShaderGraphProblem& p : problems) all += std::to_string(p.node) + ": " + p.text + "\n";
    return all;
}
// What slangc says about a graph's shader, for everything it draws. Empty: it compiles.
std::string compiled(const ShaderGraph& graph, const fs::path& cache) {
    std::vector<ShaderGraphProblem> problems;
    const std::string text = writeShaderGraph(graph, problems);
    if (!problems.empty()) return problemsOf(problems) + text;
    std::vector<std::string> errors;
    const render::ShaderAsset asset = render::parseShader(text, errors);
    if (!errors.empty()) return errors.front() + "\n" + text;
    for (const render::ShaderUse use : {render::ShaderUse::Sprite, render::ShaderUse::Mesh}) {
        if (!(use == render::ShaderUse::Sprite ? asset.sprite : asset.mesh)) continue;
        std::string wrong;
        if (!render::compiledShader(render::wrapShader(asset, text, use, "graph.shader"), "spirv", cache, wrong)) return wrong + "\n" + text;
    }
    return {};
}

} // namespace

TEST_CASE("material graphs: a new one says what it does, and reads back as it was") {
    const ShaderGraph g = ShaderGraph::fresh();
    std::vector<ShaderGraphProblem> problems;
    const std::string text = writeShaderGraph(g, problems);
    INFO(text);
    CHECK(problems.empty());
    CHECK(text.find("//@ color tint = 1 0.8 0.4  What color the glow has") != std::string::npos);
    CHECK(text.find("//@ float amount = 0.5 0 2  How strong it is") != std::string::npos);
    CHECK(text.find("s.emissive = ") != std::string::npos);
    const auto file = readShaderGraph(text);
    REQUIRE(file);
    CHECK(file->errors.empty());
    CHECK_FALSE(file->edited);
    CHECK(file->graph == g);
    std::string windows; // as Git may give it to someone on Windows
    for (const char c : text) windows += c == '\n' ? std::string("\r\n") : std::string(1, c);
    const auto same = readShaderGraph(windows);
    REQUIRE(same);
    CHECK_FALSE(same->edited);
    CHECK(same->graph == g);
}

TEST_CASE("material graphs: code changed by hand is noticed, and a shader without a graph is left alone") {
    std::vector<ShaderGraphProblem> problems;
    std::string text = writeShaderGraph(ShaderGraph::fresh(), problems);
    text.insert(text.find("    s.emissive"), "    s.alpha = 0.5;\n");
    const auto file = readShaderGraph(text);
    REQUIRE(file);
    CHECK(file->edited);
    const std::string alone = withoutShaderGraph(text);
    CHECK(alone.find("//#") == std::string::npos);
    CHECK(alone.find("s.alpha = 0.5;") != std::string::npos);
    CHECK_FALSE(readShaderGraph(alone));
    CHECK_FALSE(readShaderGraph("//@ sprite\nvoid surface(inout Surface s) {}\n"));
}

TEST_CASE("material graphs: what can't be read is said, and nothing falls over") {
    const auto file = readShaderGraph("//# graph 1 0\n//# node 1 surface 0 0\n//# node 1 add 0 0\n//# node 2 nonsense 0 0\n//#   in 0 1 1 1 1\n//# node 3 add 0 0\n"
                                      "//#   in 9 1 1 1 1\n//# link 3 0 3 0\n//# link 7 0 1 0\n//# link 1e30 0 0 0\nfloat x;\n//# node 4 add nan 0\n");
    REQUIRE(file);
    CHECK(file->errors.size() == 9);
    CHECK(file->graph.nodes.size() == 2);
    CHECK(file->graph.links.empty());
    REQUIRE(readShaderGraph("//# graph 1"));
    CHECK(readShaderGraph("//# graph 1")->errors.size() == 1); // no Surface
}

TEST_CASE("material graphs: wires never go round, an input takes one, and a node takes its wires along") {
    ShaderGraph g;
    const int surface = g.add(ShaderGraph::kSurface, {}), a = g.add("add", {}), b = g.add("add", {}), color = g.add("fixedcolor", {});
    CHECK(g.add(ShaderGraph::kSurface, {}) == 0);
    CHECK(g.add("nonsense", {}) == 0);
    CHECK(g.connect({a, 0, b, 0}));
    CHECK_FALSE(g.connect({b, 0, a, 0}));
    CHECK_FALSE(g.connect({a, 0, a, 0}));
    CHECK_FALSE(g.connect({a, 3, surface, 0}));
    CHECK(g.widthOf(b, 0) == 1);
    CHECK(g.connect({color, 0, a, 1}));
    CHECK(g.widthOf(b, 0) == 3); // through a
    CHECK(g.connect({color, 0, b, 0}));
    CHECK(g.into(b, 0)->from == color);
    CHECK(g.links.size() == 2);
    g.remove(color);
    CHECK(g.links.empty());
    g.remove(surface);
    CHECK(g.find(surface));
}

TEST_CASE("material graphs: settings are named so the shader can use them") {
    ShaderGraph g;
    const int surface = g.add(ShaderGraph::kSurface, {}), one = g.add("number", {0, 0}), two = g.add("number", {0, 10});
    CHECK(g.find(one)->name == "amount");
    CHECK(g.find(two)->name == "amount2");
    CHECK(g.freeName("Glow strength") == "Glow_strength");
    CHECK(g.freeName("2nd") == "setting2nd");
    CHECK(g.freeName("float") == "float5"); // a word of the shader's own, as float2 to float4 are
    CHECK(g.freeName("amount", one) == "amount");
    g.find(two)->name = "amount";
    g.connect({one, 0, surface, 1});
    std::vector<ShaderGraphProblem> problems;
    shaderGraphCode(g, problems);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].node == two);
}

TEST_CASE("material graphs: only what's known at a corner can move it") {
    ShaderGraph g;
    g.add(ShaderGraph::kSurface, {});
    const int corners = g.add(ShaderGraph::kCorners, {}), picture = g.add("picture", {}), center = g.add("center", {});
    g.connect({picture, 0, corners, 0});
    std::vector<ShaderGraphProblem> problems;
    shaderGraphCode(g, problems);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].node == picture);
    problems.clear();
    g.connect({center, 0, corners, 0});
    CHECK(shaderGraphCode(g, problems).find("v.position += v.center;") != std::string::npos);
    CHECK(problems.empty());
}

TEST_CASE("material graphs: every node compiles, connected and not, for sprites and meshes" * doctest::skip(!scripting::useShaderCompiler())) {
    const fs::path cache = fs::temp_directory_path() / ("ayana-shader-graph-" + std::to_string(std::random_device{}()));
    fs::create_directories(cache);
    std::vector<std::pair<std::string, std::future<std::string>>> runs;
    // Two shaders for each few nodes, side by side: with their own values, and with a color, a number and a UV in each input.
    std::vector<const ShaderNodeKind*> kinds;
    for (const ShaderNodeKind& k : shaderNodeKinds())
        if (!k.outputs.empty() && std::string_view(k.id) != "center") kinds.push_back(&k);
    for (const bool wired : {false, true})
        for (usize at = 0; at < kinds.size(); at += 6) {
            ShaderGraph g;
            const int surface = g.add(ShaderGraph::kSurface, {}), color = g.add("fixedcolor", {}), number = g.add("value", {}), uv = g.add("uv", {});
            int sum = g.add("value", {});
            std::string names;
            for (usize i = at; i < std::min(at + 6, kinds.size()); ++i) {
                const int n = g.add(kinds[i]->id, {});
                names += std::string(kinds[i]->id) + " ";
                const int sources[] = {color, number, uv};
                if (wired)
                    for (usize k = 0; k < kinds[i]->inputs.size(); ++k) REQUIRE(g.connect({sources[(k + i) % 3], 0, n, static_cast<int>(k)}));
                for (usize o = 0; o < kinds[i]->outputs.size(); ++o) {
                    const int add = g.add("add", {});
                    g.connect({sum, 0, add, 0});
                    g.connect({n, static_cast<int>(o), add, 1});
                    sum = add;
                }
            }
            for (int i = 0; i < 7; ++i) g.connect({sum, 0, surface, i});
            runs.emplace_back(names, std::async(std::launch::async, [g, cache] { return compiled(g, cache); }));
        }
    ShaderGraph corners; // what moves corners, all at once
    corners.add(ShaderGraph::kSurface, {});
    int sum = corners.add("value", {});
    for (const ShaderNodeKind* k : kinds)
        if (!k->pixelOnly) {
            const int n = corners.add(k->id, {}), add = corners.add("add", {});
            corners.connect({sum, 0, add, 0});
            corners.connect({n, 0, add, 1});
            sum = add;
        }
    const int center = corners.add("center", {}), last = corners.add("add", {});
    corners.connect({sum, 0, last, 0});
    corners.connect({center, 0, last, 1});
    corners.connect({last, 0, corners.add(ShaderGraph::kCorners, {}), 0});
    runs.emplace_back("corners", std::async(std::launch::async, [corners, cache] { return compiled(corners, cache); }));
    runs.emplace_back("fresh", std::async(std::launch::async, [cache] { return compiled(ShaderGraph::fresh(), cache); }));
    for (auto& [names, run] : runs) {
        const std::string wrong = run.get();
        INFO(names, "\n", wrong);
        CHECK(wrong.empty());
    }
    std::error_code ec;
    fs::remove_all(cache, ec);
}

// tools/samples/gen_curios.py has this write the code of the graphs it describes, with AYANA_WRITE_GRAPHS set.
TEST_CASE("material graphs: the samples' are as the editor writes them") {
    const char* write = std::getenv("AYANA_WRITE_GRAPHS"); // a folder
    usize seen = 0;
    for (const auto& e : fs::recursive_directory_iterator(write ? write : AYANA_SAMPLES)) {
        if (e.path().extension() != ".shader") continue;
        const std::string text = readTextFile(e.path()).value_or(std::string());
        const auto file = readShaderGraph(text);
        if (!file) continue;
        ++seen;
        INFO(e.path().string());
        REQUIRE(file->errors.empty());
        std::vector<ShaderGraphProblem> problems;
        const std::string now = writeShaderGraph(file->graph, problems);
        CHECK_MESSAGE(problems.empty(), problemsOf(problems));
        if (write) std::ofstream(e.path(), std::ios::binary) << now;
        else {
            std::string was;
            for (const char c : text)
                if (c != '\r') was += c;
            CHECK(was == now);
        }
    }
    CHECK(seen >= 5);
}

TEST_CASE("material graphs: the samples' compile" * doctest::skip(!scripting::useShaderCompiler())) {
    const fs::path cache = fs::temp_directory_path() / ("ayana-sample-graphs-" + std::to_string(std::random_device{}()));
    fs::create_directories(cache);
    std::vector<std::pair<std::string, std::future<std::string>>> runs;
    for (const auto& e : fs::recursive_directory_iterator(AYANA_SAMPLES)) {
        if (e.path().extension() != ".shader") continue;
        if (const auto file = readShaderGraph(readTextFile(e.path()).value_or(std::string())))
            runs.emplace_back(e.path().string(), std::async(std::launch::async, [g = file->graph, cache] { return compiled(g, cache); }));
    }
    CHECK(runs.size() >= 5);
    for (auto& [name, run] : runs) {
        const std::string wrong = run.get();
        INFO(name, "\n", wrong);
        CHECK(wrong.empty());
    }
    std::error_code ec;
    fs::remove_all(cache, ec);
}
