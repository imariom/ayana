#pragma once

#include <ayana/scripting/Api.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace ayana::editor {

// What the watched Flow graphs did while the game played (TODO 8.7, D-429): for each graph and object, when its script last came to each node, and what
// each value was. The Flow panel shows it. Times are of `clock`, which stops with the game, so that what's lit stays while it's paused.
class FlowWatch final : public scripting::api::FlowWatcher {
public:
    struct Value {
        double at = 0.0;
        scripting::api::CallbackValue value;
    };
    struct Object {
        double last = -1.0;
        u64 order = 0;
        struct Came {
            double at = 0.0;
            u64 order = 0; // which of two came first
        };
        std::map<int, Came> nodes;
        std::map<std::pair<int, std::string>, Value, std::less<>> values;
    };
    struct Stop {
        std::string graph;
        int node = 0;
        scene::EntityId object = scene::kNoEntity;
    };

    double clock = 0.0;
    std::set<std::string> watched;                      // graphs, by their path in the project
    std::map<std::string, std::set<int>, std::less<>> stops; // the nodes the game stops at
    std::optional<Stop> stopped;                        // it came to one: the first in this frame

    void at(scene::EntityId object, std::string_view graph, i32 node) override {
        Object& o = of(graph, object);
        o.last = clock;
        o.nodes[node] = {clock, ++o.order};
        const auto s = stops.find(graph);
        if (!stopped && s != stops.end() && s->second.contains(node)) stopped = Stop{std::string(graph), node, object};
    }
    void value(scene::EntityId object, std::string_view graph, i32 node, std::string_view output, scripting::api::CallbackValue value) override {
        of(graph, object).values.insert_or_assign({node, std::string(output)}, Value{clock, std::move(value)});
    }
    void start() { // the game does
        m_seen.clear();
        stopped.reset();
        clock = 0.0;
    }
    // What `object` did, or when it doesn't run the graph, the one that did something last. Null: none did.
    const Object* seen(std::string_view graph, scene::EntityId object, scene::EntityId* which = nullptr) const {
        const auto g = m_seen.find(graph);
        if (g == m_seen.end() || g->second.empty()) return nullptr;
        auto best = g->second.find(object);
        if (best == g->second.end()) {
            best = g->second.begin();
            for (auto it = g->second.begin(); it != g->second.end(); ++it)
                if (it->second.last > best->second.last) best = it;
        }
        if (which) *which = best->first;
        return &best->second;
    }

private:
    static constexpr usize kMost = 256; // objects of a graph: a game that makes thousands doesn't fill the memory
    Object& of(std::string_view graph, scene::EntityId object) {
        auto g = m_seen.find(graph);
        if (g == m_seen.end()) g = m_seen.emplace(std::string(graph), Objects{}).first;
        if (g->second.size() >= kMost && !g->second.contains(object)) {
            auto oldest = g->second.begin();
            for (auto it = g->second.begin(); it != g->second.end(); ++it)
                if (it->second.last < oldest->second.last) oldest = it;
            g->second.erase(oldest);
        }
        return g->second[object];
    }
    struct ByBits {
        bool operator()(scene::EntityId a, scene::EntityId b) const { return a.bits() < b.bits(); }
    };
    using Objects = std::map<scene::EntityId, Object, ByBits>;
    std::map<std::string, Objects, std::less<>> m_seen;
};

} // namespace ayana::editor
