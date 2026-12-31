#pragma once

#include "FlowGraph.h"
#include "FlowNodes.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

// What's done to a graph by hand, with the reason when it can't be (TODO 8.6, D-428). What a graph may be without is for FlowScript to say.
namespace ayana::flow {

// A value's wire; the one that was there goes. "": done, or else why not.
std::string connect(Graph& graph, const Catalog& catalog, int from, std::string_view output, int to, std::string_view input);
// What comes next; from one way out there's one. "": done.
std::string follow(Graph& graph, const Catalog& catalog, int from, std::string_view way, int to);

// The first place a wire of this type can go to, or come from.
const NodeKind::Input* inputFor(const NodeKind& kind, Type from);
const NodeKind::Output* outputFor(const NodeKind& kind, Type to);

// Copies of these nodes, a little further: from each to its copy. Wires from outside stay, those between them are copied.
std::map<int, int> duplicate(Graph& graph, const std::set<int>& ids);

std::string freeVariableName(const Graph& graph, std::string_view wanted, const Variable* but = nullptr);
// With every node that names it. Gives the name it got.
std::string renameVariable(Graph& graph, std::string_view from, std::string_view to);
void setVariableType(Graph& graph, Variable& variable, Type type); // it starts as nothing much, and so do the values it's given

// A value's text for an input: what's set, or else what it starts as.
Value valueOf(const Node& node, const NodeKind::Input& input);
Value blank(Type type);

} // namespace ayana::flow
