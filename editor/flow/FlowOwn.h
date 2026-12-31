#pragma once

#include "FlowGraph.h"
#include "FlowNodes.h"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Nodes of one's own (TODO 8.8, D-430): a graph in a file of its own that other graphs use as one node. Input and Output nodes in it are the node's pins,
// and When It Runs is where it begins, if it does something. It writes no script: what's in it is put in its place in each graph that uses it, before
// that graph's script is written, so that it does the same in every language.
namespace ayana::flow {

bool isNode(const Graph& graph);                  // one of those three is in it
std::string ownId(std::string_view file);         // "Bounce Back", a file's name without ".flow": "own.bounce_back", which graphs name it by
NodeKind ownKind(std::string_view file, const Graph& graph, const Catalog& catalog);
bool uses(const Graph& graph, std::string_view id); // it has this node in it
void renameKind(Graph& graph, std::string_view from, std::string_view to);

// A graph with what's in its own nodes in their place.
struct Expanded {
    Graph graph;
    std::map<int, int> outer; // a node that came from inside one: that one, in the graph itself
    std::map<std::pair<int, std::string>, std::pair<int, std::string>> gives; // a value inside: what it's an output of
    std::vector<Problem> problems;
};
Expanded expand(const Graph& graph, const Catalog& catalog);
// A node's graph as one that a script can be written of, to show what it does: it begins as a function, and its inputs are what they start as.
Graph alone(const Graph& node, const Catalog& catalog, std::string_view file);

// Takes these nodes out of `graph` into one of their own, which it gets in their place. "": done, and `node` is what's in it. Else why not, and nothing
// is changed. Reading a variable stays outside, and becomes an input.
std::string makeNode(Graph& graph, const Catalog& catalog, const std::set<int>& ids, std::string_view file, Graph& node);

} // namespace ayana::flow
