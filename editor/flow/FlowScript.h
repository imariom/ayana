#pragma once

#include "FlowGraph.h"
#include "FlowNodes.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

// The script a graph writes, in Lua, C# or C++ (D-419, D-426). It's meant to be read: one function for each event, names from the graph, and the nodes'
// notes as comments. The three do the same.
namespace ayana::flow {

struct Script {
    std::string text;
    std::vector<int> nodes; // for each line of the text, the node it came from; 0: none
    std::map<std::string, std::string> shown; // the variables that are in the Inspector: what each is called there
    std::vector<Problem> problems; // with one, it isn't to be run
    int nodeAt(int line) const { return line >= 1 && line <= static_cast<int>(nodes.size()) ? nodes[static_cast<usize>(line - 1)] : 0; } // from 1
};
// `name`: the graph's file without its folder and ".flow". C# and C++ name the class for it.
Script writeScript(const Graph& graph, const Catalog& catalog, std::string_view name);
Script writeScript(const Graph& graph, const Catalog& catalog, std::string_view name, Language language); // another than its own
// The copy that runs while the graph is watched (TODO 8.7): it does the same, and says which nodes it comes to (flow.at) and what they give
// (flow.value). `path`: the graph's, for telling graphs apart. The panel shows it; it's never written over the script, or in a built game.
Script writeWatched(const Graph& graph, const Catalog& catalog, std::string_view name, std::string_view path);

std::string className(std::string_view name);  // coin pickup: CoinPickup
bool writtenByFlow(std::string_view script);   // its first line says so
bool changedByHand(std::string_view script);   // it does, but the rest isn't what Flow wrote

} // namespace ayana::flow
