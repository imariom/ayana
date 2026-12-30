#pragma once

// Flow graphs in Proposals (TODO 8.8, D-431): what a graph that's proposed would write, what the nodes are, and what the Flow panel asks about one.
// Nothing here talks to a provider or changes a file.

#include "ValueJson.h"

#include <optional>
#include <string>
#include <vector>

namespace ayana::flow {
class Catalog;
}

namespace ayana::editor::assist {

// A graph's text, read and written as a script. It isn't one to propose when something is wrong with it: `error` has all of it, by node.
struct GraphRead {
    std::string error;
    std::string script; // in the graph's own language
    usize nodes = 0;
    bool part = false;  // it's a node that other graphs use, and writes no script of its own
};
GraphRead readProposed(const std::string& file, const std::string& text, const flow::Catalog& catalog);

// get_api's "nodes": those that say `query`, or else Flow's own and the names of the other groups; and how a graph is written.
Json nodesJson(const flow::Catalog& catalog, const std::string& query);

// "Change This Graph with AI": what's wanted, and the graph as it is.
struct GraphQuestion {
    std::string file; // from the project's folder
    std::string wanted;
    std::string text;
};
std::string requestText(const GraphQuestion& q);
std::string attachedText(const GraphQuestion& q);
std::optional<GraphQuestion> readGraphRequest(const std::string& request, const std::string& attached); // for the mock provider

} // namespace ayana::editor::assist
