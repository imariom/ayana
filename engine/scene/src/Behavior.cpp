#include "ayana/scene/Behavior.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/scene/Timeline.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

// Running behavior trees (D-411). The file is in BehaviorFile.cpp.

namespace ayana::scene {

using math::vec3;
using Result = BehaviorSystem::Result;

namespace {
enum class Kind : u8 {
    Choose, Sequence, Together, Random, Repeat, Not, Always, Limit, Cooldown, If, Sees, Knows, Clue, Near, Chance,
    Wait, WalkTo, Patrol, LookAt, LookAround, Play, Do, Set, Add, Emit, Forget, Log, // in behaviorKinds()' order
};
constexpr int kNone = -1;

float turnBetween(float from, float to) { // radians, the short way
    return std::remainder(to - from, 2.0f * math::kPi);
}
} // namespace

struct BehaviorSystem::Flat {
    Kind kind = Kind::Sequence;
    const Behavior::Node* node = nullptr;
    std::vector<int> children;
};

struct BehaviorSystem::Tree {
    Behavior file;
    std::vector<Flat> nodes; // in the file's order from the top
    std::vector<int> top;

    int add(const Behavior::Node& n) {
        const int at = static_cast<int>(nodes.size());
        nodes.push_back({static_cast<Kind>(behaviorKind(n.kind) - behaviorKinds().data()), &n, {}});
        for (const Behavior::Node& c : n.children) {
            const int child = add(c);
            nodes[static_cast<usize>(at)].children.push_back(child);
        }
        return at;
    }
};

struct BehaviorSystem::State {
    std::string path;
    std::shared_ptr<const Tree> tree;
    std::vector<std::pair<std::string, BehaviorValue>> values;
    vec3 home{};
    struct Step {
        bool running = false;
        int at = 0;          // the child it's on; Random: the one it does; Repeat: how often it has; Patrol: the point it goes to
        float time = 0.0f;   // since it began
        float until = 0.0f;  // Wait: when it ends; Cooldown: when it can again, by the tree's clock
        vec3 goal{};         // WalkTo: where it was told to walk
        float from = 0.0f;   // LookAround: the way it faced
        bool back = false;   // Patrol
        Result ended = Result::None; // Together: how this one did
        Result last = Result::None;
        double seen = -1e9;  // by the clock
    };
    std::vector<Step> steps;
    int at = 0;
    double clock = 0.0;
    int walker = kNone;  // the step whose walk it is
    int current = kNone; // the last one that ran
    int waiting = kNone; // the script step that waits for finish
    std::optional<bool> finished;
    bool stopped = false, ended = false, again = false, turning = false; // again: from the top; turning: in update
    std::unordered_map<std::string, EntityId> found;

    BehaviorValue* value(std::string_view name) {
        const auto it = std::ranges::find(values, name, &std::pair<std::string, BehaviorValue>::first);
        return it != values.end() ? &it->second : nullptr;
    }
    void begin() {
        steps.assign(tree->nodes.size(), {});
        at = 0;
        walker = current = waiting = kNone;
        finished.reset();
        stopped = ended = again = false;
    }
    void fileValues(bool all) { // all: those there are too
        std::vector<std::pair<std::string, BehaviorValue>> now;
        for (const Behavior::Value& v : tree->file.values) {
            const BehaviorValue* had = all ? nullptr : value(v.name);
            now.emplace_back(v.name, had ? *had : v.value);
        }
        values = std::move(now);
    }
};

struct BehaviorSystem::Run {
    BehaviorSystem& system;
    Scene& scene;
    BehaviorHost& host;
    EntityId e;
    State& s;
    float dt;

    bool alive() const { return scene.exists(e) && !s.again && !s.stopped; }
    const Flat& flat(int i) const { return s.tree->nodes[static_cast<usize>(i)]; }
    State::Step& step(int i) const { return s.steps[static_cast<usize>(i)]; }
    const std::string& arg(int i, usize a) const { return flat(i).node->args[a]; }
    void warn(int i, std::string_view what) const {
        system.warnOnce(std::format("{} line {}, on '{}': {}: {}", s.path, flat(i).node->line, scene.exists(e) ? scene.name(e) : "", flat(i).node->kind, what));
    }

    float number(int i, usize a) const {
        const std::string& text = arg(i, a);
        BehaviorValue v;
        if (const BehaviorValue* named = s.value(text)) v = *named;
        else if (const auto read = parseBehaviorValue(text)) v = *read;
        if (const double* d = std::get_if<double>(&v)) return static_cast<float>(*d);
        warn(i, std::format("'{}' isn't a number", text));
        return 0.0f;
    }

    EntityId object(const std::string& name) const {
        if (const auto it = s.found.find(name); it != s.found.end() && scene.exists(it->second) && scene.name(it->second) == name) return it->second;
        const EntityId o = timelineObject(scene, e, name);
        if (o != kNoEntity) s.found[name] = o;
        return o;
    }
    // A place's object, or where it is; nothing when there's none now (no target).
    BehaviorValue thing(int i, const std::string& name) const {
        if (name == "self") return e;
        if (name == "home") return s.home;
        if (name == "target") {
            const SenseSystem::Known* k = system.m_senses ? system.m_senses->first(e, true) : nullptr;
            if (!k || !scene.exists(k->who)) return {};
            return k->who;
        }
        if (name == "clue") {
            const SenseSystem::Known* k = system.m_senses ? system.m_senses->clue(e) : nullptr;
            if (!k) return {};
            return k->place;
        }
        if (const BehaviorValue* v = s.value(name)) return *v;
        if (const EntityId o = object(name); o != kNoEntity) return o;
        warn(i, std::format("there's no value and no object '{}'", name));
        return {};
    }
    std::optional<vec3> place(int i, usize a) const {
        const std::string& name = arg(i, a);
        if (name.starts_with('('))
            if (const auto v = parseBehaviorValue(name); v && std::holds_alternative<vec3>(*v)) return std::get<vec3>(*v);
        // Someone it noticed is where it last knew of them.
        if (name == "target" && system.m_senses)
            if (const SenseSystem::Known* k = system.m_senses->first(e, true)) return k->place;
        const BehaviorValue v = thing(i, name);
        if (const vec3* at = std::get_if<vec3>(&v)) return *at;
        if (const EntityId* o = std::get_if<EntityId>(&v); o && scene.exists(*o)) return scene.worldMatrix(*o).cols[3].xyz();
        return std::nullopt;
    }
    BehaviorValue literal(int i, usize a) const {
        if (const auto v = parseBehaviorValue(arg(i, a))) return *v;
        return thing(i, arg(i, a));
    }

    bool isFlat() const {
        if (const auto* senses = scene.get<SensesComponent>(e)) return senses->flat;
        return scene.has<SpriteRenderer>(e) || scene.has<Collider2D>(e) || scene.has<RigidBody2D>(e);
    }
    vec3 here() const { return scene.worldMatrix(e).cols[3].xyz(); }
    float distance(vec3 to) const { // over the ground; another floor is far
        const vec3 d = to - here();
        if (isFlat()) return std::hypot(d.x, d.y);
        return std::hypot(d.x, d.z) + std::max(0.0f, std::abs(d.y) - 2.0f);
    }

    // The way it looks, in radians about the way up, and turning to another.
    float facing() const {
        const auto* senses = scene.get<SensesComponent>(e);
        const vec3 ahead = gazeOf(scene, e, senses ? *senses : SensesComponent{}).ahead;
        return std::atan2(-ahead.x, -ahead.z);
    }
    void turnBy(float radians) {
        const EntityId up = scene.parent(e);
        const math::quat world = math::quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, radians) * scene.worldRotation(e);
        scene.transform(e).rotation = math::normalize(up != kNoEntity ? math::conjugate(scene.worldRotation(up)) * world : world);
        host.moved(e);
    }
    void flip(bool left) {
        if (auto* sprite = scene.get<SpriteRenderer>(e)) sprite->flipX = left;
    }

    void stopWalk(int i) {
        if (s.walker != i) return;
        s.walker = kNone;
        if (scene.exists(e)) host.stopWalking(e);
    }
    void stop(int i) {
        State::Step& st = step(i);
        if (!st.running) return;
        for (const int c : flat(i).children) stop(c);
        stopWalk(i);
        if (s.waiting == i) s.waiting = kNone;
        if (flat(i).kind == Kind::Cooldown) st.until = static_cast<float>(s.clock) + number(i, 0);
        st.running = false;
        st.last = Result::None;
    }

    // One after another, from the child it's on.
    Result inOrder(int i) {
        State::Step& st = step(i);
        const std::vector<int>& children = flat(i).children;
        while (st.at < static_cast<int>(children.size())) {
            const Result r = run(children[static_cast<usize>(st.at)]);
            if (r != Result::Done) return r;
            ++st.at;
        }
        return Result::Done;
    }

    Result run(int i) {
        if (!alive()) return Result::Failed;
        State::Step& st = step(i);
        const bool fresh = !st.running;
        if (fresh) {
            const Kind k = flat(i).kind;
            if (k != Kind::Patrol) st.at = 0;
            st.time = 0.0f;
        } else {
            st.time += dt;
        }
        st.running = true;
        Result r = act(i, st, fresh);
        if (!alive()) r = Result::Failed;
        if (r != Result::Running) {
            for (const int c : flat(i).children) stop(c);
            stopWalk(i);
            if (s.waiting == i) s.waiting = kNone;
            st.running = false;
        }
        st.last = r;
        st.seen = s.clock;
        return r;
    }

    Result walk(int i, State::Step& st, bool fresh, vec3 to, float near, float speed, const std::string& map) {
        const float far = distance(to);
        if (far <= near) return Result::Done;
        const bool moved = math::length(to - st.goal) > 0.4f;
        if (fresh || s.walker != i || (moved && st.time >= 0.2f)) { // one that keeps moving: a new way five times a second
            std::string problem;
            const bool goes = speed > 0.0f && host.walk(e, map, to, speed, problem);
            if (!problem.empty()) warn(i, problem);
            if (speed <= 0.0f) warn(i, "the speed has to be over 0");
            if (!goes) return Result::Failed;
            s.walker = i;
            st.goal = to;
            st.time = 0.0f;
            return Result::Running;
        }
        // As near as there's a way.
        return host.walking(e) ? Result::Running : Result::Done;
    }

    Result check(int i, bool yes) {
        if (!yes) return Result::Failed;
        return inOrder(i);
    }

    Result act(int i, State::Step& st, bool fresh) {
        const std::vector<int>& children = flat(i).children;
        const auto done = [](bool yes) { return yes ? Result::Done : Result::Failed; };
        const Kind kind = flat(i).kind;
        if (kind >= Kind::Wait) s.current = i;
        switch (kind) {
        case Kind::Choose:
            for (usize c = 0; c < children.size(); ++c) {
                const Result r = run(children[c]);
                if (r == Result::Failed) {
                    if (!alive()) return r;
                    continue;
                }
                for (usize later = c + 1; later < children.size(); ++later) stop(children[later]);
                return r;
            }
            return Result::Failed;
        case Kind::Sequence: return inOrder(i);
        case Kind::Together: {
            if (fresh)
                for (const int c : children) step(c).ended = Result::None;
            bool all = true, failed = false;
            for (const int c : children) {
                if (step(c).ended == Result::None) {
                    const Result r = run(c);
                    if (!alive()) return Result::Failed;
                    if (r == Result::Running) {
                        all = false;
                        continue;
                    }
                    if (arg(i, 0) == "first") return r;
                    step(c).ended = r;
                }
                failed = failed || step(c).ended == Result::Failed;
            }
            return failed ? Result::Failed : all ? Result::Done : Result::Running;
        }
        case Kind::Random:
            if (children.empty()) return Result::Failed;
            if (fresh) st.at = std::min(static_cast<int>(system.random() * static_cast<float>(children.size())), static_cast<int>(children.size()) - 1);
            return run(children[static_cast<usize>(st.at)]);
        case Kind::Repeat: {
            if (fresh) st.goal.x = 0.0f; // how often it has
            const Result r = inOrder(i);
            if (r != Result::Done) return r;
            st.at = 0;
            const float times = number(i, 0);
            return ++st.goal.x >= times && times > 0.0f ? Result::Done : Result::Running;
        }
        case Kind::Not: {
            const Result r = inOrder(i);
            return r == Result::Running ? r : done(r == Result::Failed);
        }
        case Kind::Always: return inOrder(i) == Result::Running ? Result::Running : Result::Done;
        case Kind::Limit:
            if (st.time > number(i, 0)) return Result::Failed;
            return inOrder(i);
        case Kind::Cooldown: {
            if (fresh && static_cast<float>(s.clock) < st.until) return Result::Failed;
            const Result r = inOrder(i);
            // One that couldn't begin hasn't been done.
            if (r == Result::Done || (r == Result::Failed && !fresh)) st.until = static_cast<float>(s.clock) + number(i, 0);
            return r;
        }
        case Kind::If: {
            const BehaviorValue* v = s.value(arg(i, 0));
            if (!v) return Result::Failed;
            const BehaviorValue to = literal(i, 2);
            const std::string& is = arg(i, 1);
            if (const bool* yes = std::get_if<bool>(&to); yes && !std::holds_alternative<bool>(*v)) { // whether there is one: a number but 0, a place
                const double* n = std::get_if<double>(v);
                const bool has = n ? *n != 0.0 : !std::holds_alternative<std::monostate>(*v);
                return check(i, (has == *yes) == (is != "!="));
            }
            if (is == "=" || is == "!=") return check(i, (*v == to) == (is == "="));
            const double *a = std::get_if<double>(v), *b = std::get_if<double>(&to);
            if (!a || !b) {
                warn(i, "only numbers are more or less than others");
                return Result::Failed;
            }
            return check(i, is == "<" ? *a < *b : is == "<=" ? *a <= *b : is == ">" ? *a > *b : *a >= *b);
        }
        case Kind::Sees: {
            const SenseSystem::Known* k = system.m_senses ? system.m_senses->first(e, true) : nullptr;
            return check(i, k && k->seen);
        }
        case Kind::Knows: return check(i, system.m_senses && system.m_senses->first(e, true));
        case Kind::Clue: {
            const SenseSystem::Known* k = system.m_senses ? system.m_senses->clue(e) : nullptr;
            const std::string& how = arg(i, 0);
            return check(i, k && (how == "any" || (how == "seen" && k->how == Sense::Seen) || (how == "heard" && k->how == Sense::Heard) || (how == "hurt" && k->how == Sense::Hurt)));
        }
        case Kind::Near: {
            const std::optional<vec3> at = place(i, 0);
            return check(i, at && distance(*at) <= number(i, 1));
        }
        case Kind::Chance:
            if (fresh && system.random() * 100.0f >= number(i, 0)) return Result::Failed;
            return inOrder(i);

        case Kind::Wait:
            if (fresh) {
                const float least = number(i, 0), most = std::max(least, number(i, 1));
                st.until = least + (most - least) * system.random();
            }
            return st.time >= st.until ? Result::Done : Result::Running;
        case Kind::WalkTo: {
            const std::optional<vec3> to = place(i, 0);
            if (!to) return Result::Failed;
            return walk(i, st, fresh, *to, number(i, 2), number(i, 1), arg(i, 3));
        }
        case Kind::Patrol: {
            // By name, or one of the values: then several can share a file, each with points of its own.
            const BehaviorValue* named = s.value(arg(i, 0));
            const EntityId* set = named ? std::get_if<EntityId>(named) : nullptr;
            const std::string* text = named ? std::get_if<std::string>(named) : nullptr;
            const EntityId owner = set ? (scene.exists(*set) ? *set : kNoEntity) : object(text ? *text : arg(i, 0));
            const std::vector<EntityId> points = owner != kNoEntity ? scene.children(owner) : std::vector<EntityId>{};
            const int count = static_cast<int>(points.size());
            if (count == 0) {
                warn(i, std::format("there's no object '{}' with points under it", arg(i, 0)));
                return Result::Failed;
            }
            st.at = std::min(st.at, count - 1);
            const Result r = walk(i, st, fresh, scene.worldMatrix(points[static_cast<usize>(st.at)]).cols[3].xyz(), 0.5f, number(i, 1), arg(i, 3));
            if (r == Result::Running) return r;
            // The next, also after one there's no way to.
            if (count > 1) {
                if (arg(i, 2) == "random") {
                    st.at = (st.at + 1 + std::min(static_cast<int>(system.random() * static_cast<float>(count - 1)), count - 2)) % count;
                } else if (arg(i, 2) == "back") {
                    if (st.at == count - 1) st.back = true;
                    if (st.at == 0) st.back = false;
                    st.at += st.back ? -1 : 1;
                } else {
                    st.at = (st.at + 1) % count;
                }
            }
            return r;
        }
        case Kind::LookAt: {
            const std::optional<vec3> at = place(i, 0);
            if (!at) return Result::Failed;
            const vec3 to = *at - here();
            if (isFlat()) {
                if (std::abs(to.x) > 1e-3f) flip(to.x < 0.0f);
                return Result::Done;
            }
            if (std::hypot(to.x, to.z) < 1e-3f) return Result::Done;
            const float left = turnBetween(facing(), std::atan2(-to.x, -to.z)), most = number(i, 1) * dt * math::kPi / 180.0f;
            if (left != 0.0f) turnBy(std::clamp(left, -most, most));
            return std::abs(left) <= most + 0.01f ? Result::Done : Result::Running;
        }
        case Kind::LookAround: {
            const float seconds = std::max(number(i, 1), 0.01f), part = std::min(st.time / seconds, 1.0f);
            if (isFlat()) {
                const auto* sprite = scene.get<SpriteRenderer>(e);
                if (fresh) st.back = sprite && sprite->flipX;
                flip(part > 0.25f && part < 0.75f ? !st.back : st.back);
            } else {
                if (fresh) st.from = facing();
                const float to = st.from + std::sin(part * 2.0f * math::kPi) * number(i, 0) * math::kPi / 180.0f;
                turnBy(turnBetween(facing(), to));
            }
            return part >= 1.0f ? Result::Done : Result::Running;
        }
        case Kind::Play: {
            std::string problem;
            host.play(e, arg(i, 0), number(i, 1), problem);
            if (!problem.empty()) warn(i, problem);
            return done(problem.empty());
        }
        case Kind::Do: {
            const bool waits = arg(i, 1) == "true";
            if (fresh) {
                s.finished.reset();
                s.waiting = i; // it can finish at once
                if (!host.call(e, arg(i, 0))) {
                    warn(i, std::format("none of its scripts has a method '{}'", arg(i, 0)));
                    return Result::Failed;
                }
                if (!waits) return done(s.finished.value_or(true)); // ai.finish(self, false): it couldn't
            }
            return s.finished ? done(*s.finished) : Result::Running;
        }
        case Kind::Set: {
            BehaviorValue to = literal(i, 1);
            if (BehaviorValue* v = s.value(arg(i, 0))) *v = std::move(to);
            return Result::Done;
        }
        case Kind::Add: {
            BehaviorValue* v = s.value(arg(i, 0));
            const double* n = v ? std::get_if<double>(v) : nullptr;
            if (!n) {
                warn(i, std::format("'{}' isn't a number", arg(i, 0)));
                return Result::Failed;
            }
            *v = *n + static_cast<double>(number(i, 1));
            return Result::Done;
        }
        case Kind::Emit: host.emit(e, arg(i, 0)); return Result::Done;
        case Kind::Forget:
            if (system.m_senses) system.m_senses->forget(e);
            return Result::Done;
        case Kind::Log: log::info("{}: {}", scene.name(e), arg(i, 0)); return Result::Done;
        }
        return Result::Failed;
    }
};

void BehaviorSystem::reset() {
    m_trees.clear();
    m_states.clear();
    m_warned.clear();
}
void BehaviorSystem::invalidate(std::string_view path) {
    if (path.empty()) m_trees.clear();
    else m_trees.erase(std::string(path));
    m_warned.clear(); // what was wrong may be put right
}
void BehaviorSystem::warnOnce(const std::string& what) {
    if (m_warned.try_emplace(what, true).second) log::warn("Behavior: {}", what);
}
float BehaviorSystem::random() {
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return static_cast<float>(m_random >> 8) / static_cast<float>(1u << 24);
}

std::shared_ptr<const BehaviorSystem::Tree> BehaviorSystem::tree(const std::string& path) {
    if (path.empty()) return nullptr;
    if (const auto it = m_trees.find(path); it != m_trees.end()) return it->second;
    std::shared_ptr<Tree> t;
    if (const std::optional<std::string> text = m_loader ? m_loader(path) : std::nullopt) {
        std::vector<std::string> errors;
        t = std::make_shared<Tree>();
        t->file = parseBehavior(*text, errors);
        for (const Behavior::Node& n : t->file.nodes) {
            const int at = t->add(n);
            t->top.push_back(at);
        }
        for (const std::string& error : errors) log::error("{}: {}", path, error);
        if (!errors.empty()) t = nullptr; // half a tree would do something else
    } else {
        log::error("Behavior: can't read {}", path);
    }
    m_trees[path] = t;
    return t;
}

std::shared_ptr<BehaviorSystem::State> BehaviorSystem::state(const Scene& scene, EntityId e, std::string& problem) {
    const BehaviorTree* c = scene.exists(e) ? scene.get<BehaviorTree>(e) : nullptr;
    if (!c) {
        problem = std::format("'{}' has no Behavior Tree", scene.exists(e) ? scene.name(e) : "");
        return nullptr;
    }
    const std::shared_ptr<const Tree> t = tree(c->behavior);
    std::shared_ptr<State>& s = m_states[e];
    if (!t) {
        problem = c->behavior.empty() ? std::format("'{}' has a Behavior Tree with no behavior", scene.name(e)) : std::format("{} has mistakes in it", c->behavior);
        if (s && !s->turning) s = nullptr;
        return nullptr;
    }
    if (s && s->tree == t) return s;
    if (s && s->turning) return s; // changed by a script it called: at its next turn
    const bool same = s && s->path == c->behavior;
    if (!same) {
        s = std::make_shared<State>();
        s->path = c->behavior;
        s->home = scene.worldMatrix(e).cols[3].xyz();
    }
    s->tree = t;
    s->fileValues(!same);
    s->begin();
    return s;
}

void BehaviorSystem::update(Scene& scene, float dt, BehaviorHost& host) {
    if (dt <= 0.0f) return;
    std::erase_if(m_states, [&](const auto& s) { return !scene.exists(s.first) || !scene.has<BehaviorTree>(s.first); });
    if (scene.world().count<BehaviorTree>() == 0) return;
    AYANA_PROFILE_SCOPE_IN(Game, "Behavior trees");
    std::vector<EntityId> all;
    scene.world().view<BehaviorTree>().each([&](EntityId e, const BehaviorTree& b) {
        if (!b.behavior.empty()) all.push_back(e);
    });
    for (const EntityId e : all) {
        const BehaviorTree* c = scene.exists(e) ? scene.get<BehaviorTree>(e) : nullptr;
        if (!c) continue;
        std::string problem;
        const std::shared_ptr<State> s = state(scene, e, problem); // kept: a script may take the component away
        if (!s) continue;
        Run run{*this, scene, host, e, *s, dt};
        const auto stopAll = [&] {
            for (const int i : s->tree->top) run.stop(i);
        };
        if (s->again) {
            stopAll();
            s->begin();
        }
        if (!c->enabled || s->stopped || !scene.isActiveInHierarchy(e) || !host.runs(e)) {
            stopAll();
            s->at = 0;
            s->current = kNone;
            continue;
        }
        if (s->ended) continue;
        const bool loops = c->again;
        s->clock += dt;
        s->turning = true;
        s->current = kNone;
        bool failed = false;
        while (s->at < static_cast<int>(s->tree->top.size())) {
            const Result r = run.run(s->tree->top[static_cast<usize>(s->at)]);
            if (r == Result::Running) break;
            failed = r == Result::Failed;
            if (failed) break;
            ++s->at;
        }
        s->turning = false;
        if (!scene.exists(e)) continue;
        if (failed || s->at >= static_cast<int>(s->tree->top.size())) {
            s->at = 0;
            s->ended = !loops && !s->again;
            s->current = kNone;
        }
        if (s->stopped) stopAll();
    }
}

std::vector<BehaviorSystem::Shown> BehaviorSystem::shown(EntityId e) const {
    std::vector<Shown> out;
    const auto it = m_states.find(e);
    if (it == m_states.end() || !it->second) return out;
    for (const State::Step& st : it->second->steps) out.push_back({st.last, static_cast<float>(it->second->clock - st.seen)});
    return out;
}
std::vector<std::pair<std::string, BehaviorValue>> BehaviorSystem::values(EntityId e) const {
    const auto it = m_states.find(e);
    return it != m_states.end() && it->second ? it->second->values : std::vector<std::pair<std::string, BehaviorValue>>{};
}

std::optional<BehaviorValue> BehaviorSystem::get(const Scene& scene, EntityId e, std::string_view name, std::string& problem) {
    const std::shared_ptr<State> s = state(scene, e, problem);
    if (!s) return std::nullopt;
    if (const BehaviorValue* v = s->value(name)) return *v;
    problem = std::format("{} has no value '{}'", s->path, name);
    return std::nullopt;
}
void BehaviorSystem::set(const Scene& scene, EntityId e, std::string_view name, BehaviorValue value, std::string& problem) {
    const std::shared_ptr<State> s = state(scene, e, problem);
    if (!s) return;
    if (BehaviorValue* v = s->value(name)) *v = std::move(value);
    else problem = std::format("{} has no value '{}'", s->path, name);
}

std::string BehaviorSystem::step(EntityId e) const {
    const auto it = m_states.find(e);
    if (it == m_states.end() || !it->second || it->second->current == kNone) return {};
    const Behavior::Node& n = *it->second->tree->nodes[static_cast<usize>(it->second->current)].node;
    return !n.note.empty() ? n.note : n.kind == "do" ? n.args[0] : n.kind;
}
bool BehaviorSystem::finish(EntityId e, bool done) {
    const auto it = m_states.find(e);
    if (it == m_states.end() || !it->second || it->second->waiting == kNone) return false;
    it->second->finished = done;
    return true;
}
void BehaviorSystem::restart(const Scene& scene, EntityId e, std::string& problem) {
    const std::shared_ptr<State> s = state(scene, e, problem);
    if (!s) return;
    s->again = true;
    s->stopped = false;
    s->fileValues(true);
}
void BehaviorSystem::stop(const Scene& scene, EntityId e, std::string& problem) {
    if (const std::shared_ptr<State> s = state(scene, e, problem)) s->stopped = true, s->again = false;
}

} // namespace ayana::scene
