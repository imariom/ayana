// ayana-flow: writes the script of a Flow graph (D-419), without the editor. For tests, and for builds that want to know that a project's scripts
// are what its graphs say.
//
//   ayana-flow --manifest ayana-manifest.json Coin.flow [--language lua|csharp|cpp] [--out Coin.lua]
//
// --watched: the copy that runs while the graph is watched in the editor.
// --every-node instead of a graph: one with every node there is, for the test that compiles them.
// Graphs beside it that are nodes of one's own (D-430) can be in it.
// Without --out it's printed. Exit code 1: the graph has a problem, said on stderr as "Coin.flow: node 3: ...".
#include "FlowNodes.h"
#include "FlowOwn.h"
#include "FlowScript.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace ayana;

namespace {
std::optional<std::string> read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}
int fail(const std::string& what) {
    std::fprintf(stderr, "ayana-flow: %s\n", what.c_str());
    return 2;
}
} // namespace

int main(int argc, char** argv) {
    std::string file, manifest, out, language;
    bool everyNode = false, watched = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        std::string* to = a == "--manifest" ? &manifest : a == "--out" ? &out : a == "--language" ? &language : nullptr;
        if (to) {
            if (++i == argc) return fail(std::string(a) + " needs a value");
            *to = argv[i];
        } else if (a == "--every-node") {
            everyNode = true, file = "EveryNode.flow";
        } else if (a == "--watched") {
            watched = true;
        } else if (a.starts_with("--") || !file.empty()) {
            return fail("what is " + std::string(a) + "?");
        } else {
            file = a;
        }
    }
    if (file.empty() || manifest.empty()) return fail("usage: ayana-flow --manifest ayana-manifest.json GRAPH.flow [--language lua|csharp|cpp] [--watched] [--out SCRIPT]");
    const auto text = everyNode ? std::optional(std::string("flow 1")) : read(file), api = read(manifest);
    if (!text) return fail("can't read " + file);
    flow::Catalog catalog;
    if (!api || !catalog.addManifest(*api)) return fail("can't read " + manifest);
    flow::ReadGraph graph = flow::readGraph(*text);
    if (!everyNode) { // the nodes of one's own that are beside it (D-430)
        std::vector<std::pair<std::string, flow::Graph>> own;
        const std::filesystem::path folder = std::filesystem::absolute(file).parent_path();
        for (const auto& e : std::filesystem::directory_iterator(folder))
            if (e.path().extension() == ".flow")
                if (const auto other = read(e.path())) own.emplace_back(e.path().stem().string(), flow::readGraph(*other).graph);
        std::sort(own.begin(), own.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        catalog.setOwn(own);
    }
    if (everyNode) graph.graph = flow::everyNode(catalog);
    if (!language.empty()) {
        const auto l = flow::languageFrom(language);
        if (!l) return fail("there's no language " + language + ": lua, csharp or cpp");
        graph.graph.language = *l;
    }
    const std::filesystem::path path(file);
    const std::string name = everyNode && !out.empty() ? std::filesystem::path(out).stem().string() : path.stem().string();
    const flow::Script script = watched ? flow::writeWatched(graph.graph, catalog, name, path.filename().generic_string()) : flow::writeScript(graph.graph, catalog, name);
    for (const flow::Problem& p : graph.problems) std::fprintf(stderr, "%s:%d: %s\n", file.c_str(), p.line, p.text.c_str());
    for (const flow::Problem& p : script.problems) std::fprintf(stderr, "%s: node %d: %s\n", file.c_str(), p.node, p.text.c_str());
    if (out.empty()) {
        std::fputs(script.text.c_str(), stdout);
    } else {
        std::ofstream to(out, std::ios::binary);
        to << script.text;
        if (!to) return fail("can't write " + out);
    }
    return graph.problems.empty() && script.problems.empty() ? 0 : 1;
}
