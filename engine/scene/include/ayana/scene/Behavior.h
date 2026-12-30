#pragma once

// Behavior trees (TODO 7.3 b, D-411): what a character does, as a .behavior file that's read like an outline, and run by the BehaviorTree
// component. What only the game can do (walking, a script's method) is asked of a BehaviorHost.

#include "ayana/math/Math.h"
#include "ayana/scene/Senses.h"

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace ayana::scene {

// One of a tree's values: nothing, yes or no, a number, a text, a place, an object.
using BehaviorValue = std::variant<std::monostate, bool, double, std::string, math::vec3, EntityId>;

// A behavior, as text. Each step is on a line of its own, and what's under it is further in:
//   value alarm = false               (its values, which scripts read and set with ai.get and ai.set)
//   value pace = 1.5
//
//   choose                            (the first that can; looked at again each frame, so that a higher one takes over)
//       knows                         # Chase
//           walk_to target speed=4
//           do catch_them             (a method of the object's scripts)
//       clue                          # Look into it
//           walk_to clue speed=2
//           look_around 60 seconds=3
//           forget
//       patrol Posts speed=pace       (from one child of the object Posts to the next)
// After a # is a note, which the editor shows on the step. A line that begins with one is kept as it is.
struct Behavior {
    struct Value {
        std::string name;
        BehaviorValue value;
        std::string note, above; // above: the # lines before it
        bool operator==(const Value&) const = default;
    };
    struct Node {
        std::string kind;              // a BehaviorKind's name
        std::vector<std::string> args; // as many as the kind's params, as written; a Literal with its quotes
        std::string note, above;
        std::vector<Node> children;
        int line = 0; // in the file it was read from
        bool operator==(const Node& o) const { return kind == o.kind && args == o.args && note == o.note && above == o.above && children == o.children; }
    };
    std::vector<Value> values;
    std::vector<Node> nodes; // done in order
    std::string below;       // the # lines after the last one
    bool operator==(const Behavior&) const = default;
};

struct BehaviorParam {
    enum class Kind : u8 {
        Text,
        Number,  // or the name of a value
        Switch,  // true or false
        Place,   // target, clue, self, home, the name of a value, (1 2 3), or an object's name
        Value,   // the name of a value
        Literal, // true, 3, "text", (1 2 3), or a Place
        Choice,
        Object,  // an object's name
        Clip,    // an animation
        Method,  // of the object's scripts
    };
    const char* name;
    Kind kind;
    const char* fallback;
    const char* tip;
    std::vector<const char*> choices = {};
};
struct BehaviorKind {
    enum class Group : u8 { Order, Change, Check, Action }; // Order: which of its steps; Change: how they end
    const char* name;
    const char* title;
    Group group;
    bool holds;      // it can have steps under it. A Check's are done for as long as it's true
    int plain;       // how many of the params are written without their name, first
    std::vector<BehaviorParam> params;
    const char* tip;
};
std::span<const BehaviorKind> behaviorKinds();
const BehaviorKind* behaviorKind(std::string_view name);
Behavior::Node makeBehaviorNode(const BehaviorKind& kind);

// A bad line is an error naming it; the rest is still read. Writing gives the text back in a fixed form.
Behavior parseBehavior(std::string_view text, std::vector<std::string>& errors);
std::string writeBehavior(const Behavior& behavior);
std::string writeBehaviorLine(const Behavior::Node& node); // without what's under it, and its note
std::string writeBehaviorValue(const BehaviorValue& value);
std::optional<BehaviorValue> parseBehaviorValue(std::string_view text); // true, 3, (1 2 3), "text", none
bool behaviorName(std::string_view name);                              // could be a value's

// What the game does for a tree.
class BehaviorHost {
public:
    virtual ~BehaviorHost() = default;
    // On a Navigation Mesh or a Tilemap: `map` by name, or the scene's only one. False, with `problem` if something's missing, if there's no way.
    virtual bool walk(EntityId e, std::string_view map, math::vec3 to, float speed, std::string& problem) = 0;
    virtual bool walking(EntityId e) = 0;
    virtual void stopWalking(EntityId e) = 0;
    virtual void play(EntityId e, std::string_view clip, float fade, std::string& problem) = 0;
    virtual void emit(EntityId e, std::string_view event) = 0;
    virtual bool call(EntityId e, std::string_view method) = 0; // false: no script has it
    virtual void moved(EntityId e) = 0;                         // turned by the tree
    virtual bool runs(EntityId) { return true; }                // in multiplayer, another computer may
};

class BehaviorSystem {
public:
    using TextLoader = std::function<std::optional<std::string>(const std::string& path)>;
    void setLoader(TextLoader loader) { m_loader = std::move(loader); }
    void setSenses(SenseSystem* senses) { m_senses = senses; }
    void seed(u32 seed) { m_random = seed | 1u; }
    void reset();
    void invalidate(std::string_view path = {}); // read again; the values stay

    void update(Scene& scene, float dt, BehaviorHost& host); // each frame, after the senses

    enum class Result : u8 { None, Running, Done, Failed };
    // For the editor: how each step is, in the file's order from the top, and how long ago it was last looked at.
    struct Shown {
        Result result = Result::None;
        float ago = 1e9f;
    };
    std::vector<Shown> shown(EntityId e) const;
    std::vector<std::pair<std::string, BehaviorValue>> values(EntityId e) const;

    // For scripts. `problem` says what's wrong.
    std::optional<BehaviorValue> get(const Scene& scene, EntityId e, std::string_view name, std::string& problem);
    void set(const Scene& scene, EntityId e, std::string_view name, BehaviorValue value, std::string& problem);
    std::string step(EntityId e) const;   // the note of the step it's on, else its method, else what it is. Empty: none
    bool finish(EntityId e, bool done);   // the script step that waits for it
    void restart(const Scene& scene, EntityId e, std::string& problem); // from the top, with the values the file has
    void stop(const Scene& scene, EntityId e, std::string& problem);    // until restart

private:
    struct Flat;
    struct Tree;
    struct State;
    struct Run; // one tree's turn
    std::shared_ptr<const Tree> tree(const std::string& path);
    std::shared_ptr<State> state(const Scene& scene, EntityId e, std::string& problem);
    void warnOnce(const std::string& what);
    float random(); // 0 to 1

    TextLoader m_loader;
    SenseSystem* m_senses = nullptr;
    std::unordered_map<std::string, std::shared_ptr<const Tree>> m_trees;
    std::unordered_map<EntityId, std::shared_ptr<State>> m_states;
    std::unordered_map<std::string, bool> m_warned;
    u32 m_random = 2463534243u;
};

} // namespace ayana::scene
