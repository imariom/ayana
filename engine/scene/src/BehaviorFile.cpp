#include "ayana/scene/Behavior.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <functional>
#include <utility>

// The .behavior file (D-411): the steps there are, reading and writing. Running one is in Behavior.cpp.

namespace ayana::scene {

namespace {

using P = BehaviorParam::Kind;
using G = BehaviorKind::Group;

const std::vector<BehaviorKind>& kinds() {
    static const std::vector<BehaviorKind> all{
        {"choose", "Choose", G::Order, true, 0, {}, "Does the first of its steps that can be done. It looks from the top again each frame, so a higher one takes over from a lower one."},
        {"sequence", "Sequence", G::Order, true, 0, {}, "Does its steps one after another. When one fails, the rest isn't done and the sequence has failed."},
        {"together", "Together", G::Order, true, 0,
         {{"ends", P::Choice, "all", "all: when each of them has ended. first: as soon as one has, and the others stop", {"all", "first"}}},
         "Does all its steps at the same time."},
        {"random", "Random", G::Order, true, 0, {}, "Does one of its steps, a different one now and then."},

        {"repeat", "Repeat", G::Change, true, 1, {{"times", P::Number, "0", "How many times. 0: until one of them fails"}}, "Does what's under it again and again."},
        {"not", "Not", G::Change, true, 0, {}, "Has failed when what's under it is done, and is done when that has failed."},
        {"always", "Always", G::Change, true, 0, {}, "Is done even when what's under it has failed."},
        {"limit", "Limit", G::Change, true, 1, {{"seconds", P::Number, "5", "How long it may take"}}, "Stops what's under it when that takes too long, and has failed."},
        {"cooldown", "Cooldown", G::Change, true, 1, {{"seconds", P::Number, "5", "How long until it can be done again"}}, "Once done, what's under it can't be done again for a while."},

        {"if", "If", G::Check, true, 3,
         {{"value", P::Value, "", "One of the tree's values"},
          {"is", P::Choice, "=", "How they compare", {"=", "!=", "<", "<=", ">", ">="}},
          {"to", P::Literal, "true", "What it's compared with: true, 3, \"a text\", or another value"}},
         "Whether one of the tree's values is so."},
        {"sees", "Sees Someone", G::Check, true, 0, {}, "Whether its Senses have noticed someone, and see them now."},
        {"knows", "Knows of Someone", G::Check, true, 0, {}, "Whether its Senses have noticed someone, and it hasn't forgotten them."},
        {"clue", "Has a Clue", G::Check, true, 1,
         {{"how", P::Choice, "any", "How it knows", {"any", "seen", "heard", "hurt"}}},
         "Whether its Senses saw a glimpse of someone, heard something, or felt harm. \"clue\" is where."},
        {"near", "Near", G::Check, true, 2, {{"place", P::Place, "target", "What it's near to"}, {"distance", P::Number, "2", "How near"}}, "Whether something is close."},
        {"chance", "Chance", G::Check, true, 1, {{"percent", P::Number, "50", "How often"}}, "Is true now and then. It's decided when it begins."},

        {"wait", "Wait", G::Action, false, 1,
         {{"seconds", P::Number, "1", "How long"}, {"to", P::Number, "0", "Over the seconds: each time a different while, up to this one"}}, "Does nothing for a while."},
        {"walk_to", "Walk To", G::Action, false, 1,
         {{"place", P::Place, "target", "Where to: target, clue, home, one of the values, (1 0 2), or an object by its name. It follows one that moves"},
          {"speed", P::Number, "2", "Units a second"},
          {"near", P::Number, "0.5", "It's there when it's this close"},
          {"map", P::Object, "", "The object with the Navigation Mesh or Tilemap to walk on. None: the scene's"}},
         "Walks there around what's in the way."},
        {"patrol", "Patrol", G::Action, false, 1,
         {{"points", P::Object, "", "An object whose children are the points, by its name, or one of the values that holds it"},
          {"speed", P::Number, "2", "Units a second"},
          {"order", P::Choice, "around", "around: from the last to the first. back: the way it came", {"around", "back", "random"}},
          {"map", P::Object, "", "The object with the Navigation Mesh or Tilemap to walk on. None: the scene's"}},
         "Walks to the next of some points. Each time it's done it's at one of them."},
        {"look_at", "Look At", G::Action, false, 1,
         {{"place", P::Place, "target", "What to look at"}, {"turn", P::Number, "360", "Degrees a second"}}, "Turns until it faces something. In 2D it flips its sprite."},
        {"look_around", "Look Around", G::Action, false, 1,
         {{"degrees", P::Number, "60", "How far to each side"}, {"seconds", P::Number, "3", "How long"}}, "Looks to one side, then to the other."},
        {"play", "Play Animation", G::Action, false, 1,
         {{"clip", P::Clip, "", "The animation"}, {"fade", P::Number, "0.2", "Seconds from the one before"}}, "Begins an animation, and goes on at once."},
        {"do", "Do", G::Action, false, 1,
         {{"method", P::Method, "", "A method of one of the object's scripts"},
          {"wait", P::Switch, "false", "On: it takes until the script says ai.finish(self)"}},
         "Has one of the object's scripts do something."},
        {"set", "Set", G::Action, false, 2, {{"value", P::Value, "", "One of the tree's values"}, {"to", P::Literal, "true", "What it becomes: true, 3, \"a text\", (1 2 3), target, clue"}}, "Changes one of the tree's values."},
        {"add", "Add", G::Action, false, 2, {{"value", P::Value, "", "One of the tree's values, a number"}, {"amount", P::Number, "1", "How much. Below 0 takes away"}}, "Adds to one of the tree's values."},
        {"emit", "Emit Event", G::Action, false, 1, {{"event", P::Text, "", "Its name. Scripts hear it with events.on, with this object"}}, "Tells scripts that something happened."},
        {"forget", "Forget", G::Action, false, 0, {}, "Its Senses forget everyone, and where they were."},
        {"log", "Log", G::Action, false, 1, {{"text", P::Text, "", "What to write"}}, "Writes a line in the Console."},
    };
    return all;
}

std::string_view trim(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::optional<double> number(std::string_view s) {
    const std::string text(s);
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    // Not "inf", "nan" or "0x10".
    if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(v) || text.find_first_not_of("0123456789+-.eE") != std::string::npos) return std::nullopt;
    return v;
}

std::string inQuotes(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') out += "\\n";
        else if (c != '\r') out += c;
    }
    return out + '"';
}
std::string withoutQuotes(std::string_view s) {
    if (s.size() < 2 || s.front() != '"' || s.back() != '"') return std::string(s);
    std::string out;
    for (usize i = 1; i + 1 < s.size(); ++i) {
        if (s[i] == '\\' && i + 2 < s.size()) {
            ++i;
            out += s[i] == 'n' ? '\n' : s[i];
        } else {
            out += s[i];
        }
    }
    return out;
}

// The next word, taken off the front: a "text in quotes" and a (1 2 3) are one, after a name= too. Empty: no more, or a note.
std::string_view word(std::string_view& s, std::string& error) {
    s = trim(s);
    if (s.empty() || s.front() == '#') return {};
    usize i = 0;
    for (; i < s.size() && s[i] != ' ' && s[i] != '\t'; ++i) {
        if (s[i] == '"') {
            for (++i; i < s.size() && s[i] != '"'; ++i)
                if (s[i] == '\\') ++i;
            if (i >= s.size()) error = "a quote that doesn't end";
        } else if (s[i] == '(') {
            while (i < s.size() && s[i] != ')') ++i;
            if (i >= s.size()) error = "a ( that doesn't end";
        }
    }
    const usize n = std::min(i, s.size());
    const std::string_view w = s.substr(0, n);
    s.remove_prefix(n);
    return w;
}

std::string plainNumber(double v) {
    std::string s = std::format("{:.6g}", v);
    return s == "-0" ? "0" : s;
}

bool isPoint(std::string_view arg) { // (1 2 3)
    const auto v = arg.starts_with('(') ? parseBehaviorValue(arg) : std::nullopt;
    return v && std::holds_alternative<math::vec3>(*v);
}

bool same(std::string_view arg, const BehaviorParam& p) { return arg == p.fallback; }

std::string argText(const std::string& arg, const BehaviorParam& p) {
    if (p.kind == P::Literal) return arg.empty() ? "\"\"" : arg;
    if (p.kind == P::Place && isPoint(arg)) return arg;
    return arg.empty() || arg.find_first_of(" \t#\"()=\\\n") != std::string::npos ? (p.kind == P::Choice ? arg : inQuotes(arg)) : arg;
}

// What's wrong with an argument, or empty.
std::string wrong(const std::string& arg, const BehaviorParam& p, const std::vector<Behavior::Value>& values) {
    const auto known = [&](std::string_view name) { return std::ranges::any_of(values, [&](const Behavior::Value& v) { return v.name == name; }); };
    switch (p.kind) {
    case P::Number:
        if (!number(arg) && !known(arg)) return std::format("{}: '{}' isn't a number or one of the values", p.name, arg);
        break;
    case P::Switch:
        if (arg != "true" && arg != "false") return std::format("{} is true or false, not '{}'", p.name, arg);
        break;
    case P::Value:
        if (arg.empty()) return "which value?";
        if (!known(arg)) return std::format("there's no value '{}' (value {} = ... at the top makes one)", arg, arg);
        break;
    case P::Choice:
        if (!std::ranges::any_of(p.choices, [&](const char* c) { return arg == c; })) {
            std::string list;
            for (const char* c : p.choices) list += (list.empty() ? "" : ", ") + std::string(c);
            return std::format("{} is one of {}, not '{}'", p.name, list, arg);
        }
        break;
    case P::Method:
    case P::Clip:
    case P::Text:
    case P::Place:
        if (arg.empty()) return std::format("the {} is missing", p.name);
        break;
    case P::Object:
        if (arg.empty() && std::string_view(p.name) == "points") return "the points are missing: an object whose children they are";
        break;
    case P::Literal: break;
    }
    return {};
}

void check(const std::vector<Behavior::Node>& nodes, const std::vector<Behavior::Value>& values, std::vector<std::string>& errors) {
    for (const Behavior::Node& n : nodes) {
        const BehaviorKind& k = *behaviorKind(n.kind);
        for (usize i = 0; i < k.params.size(); ++i)
            if (const std::string w = wrong(n.args[i], k.params[i], values); !w.empty()) errors.push_back(std::format("line {}: {}: {}", n.line, n.kind, w));
        if (k.holds && n.children.empty() && k.group != G::Check) errors.push_back(std::format("line {}: {} has nothing under it", n.line, n.kind));
        check(n.children, values, errors);
    }
}

constexpr int kDeepest = 64;
constexpr usize kMost = 4000;

} // namespace

std::span<const BehaviorKind> behaviorKinds() { return kinds(); }
const BehaviorKind* behaviorKind(std::string_view name) {
    const auto it = std::ranges::find_if(kinds(), [&](const BehaviorKind& k) { return name == k.name; });
    return it != kinds().end() ? &*it : nullptr;
}

Behavior::Node makeBehaviorNode(const BehaviorKind& kind) {
    Behavior::Node n;
    n.kind = kind.name;
    for (const BehaviorParam& p : kind.params) n.args.emplace_back(p.fallback);
    return n;
}

bool behaviorName(std::string_view name) {
    if (name.empty() || name.size() > 64 || (name[0] >= '0' && name[0] <= '9')) return false;
    for (const std::string_view taken : {"target", "clue", "self", "home", "true", "false", "none"})
        if (name == taken) return false;
    return std::ranges::all_of(name, [](char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
}

std::string writeBehaviorValue(const BehaviorValue& value) {
    struct Write {
        std::string operator()(std::monostate) const { return "none"; }
        std::string operator()(bool b) const { return b ? "true" : "false"; }
        std::string operator()(double d) const { return plainNumber(d); }
        std::string operator()(const std::string& s) const { return inQuotes(s); }
        std::string operator()(math::vec3 v) const { return std::format("({} {} {})", plainNumber(v.x), plainNumber(v.y), plainNumber(v.z)); }
        std::string operator()(EntityId) const { return "none"; } // an object isn't written
    };
    return std::visit(Write{}, value);
}

std::optional<BehaviorValue> parseBehaviorValue(std::string_view s) {
    s = trim(s);
    if (s == "none") return BehaviorValue{};
    if (s == "true") return true;
    if (s == "false") return false;
    if (const auto n = number(s)) return *n;
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') return withoutQuotes(s);
    if (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
        s = s.substr(1, s.size() - 2);
        std::array<double, 3> v{};
        std::string error;
        for (double& d : v) {
            const auto n = number(word(s, error));
            if (!n) return std::nullopt;
            d = *n;
        }
        if (!trim(s).empty()) return std::nullopt;
        return math::vec3{static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])};
    }
    return std::nullopt;
}

Behavior parseBehavior(std::string_view text, std::vector<std::string>& errors) {
    Behavior b;
    struct Level {
        int in;
        std::vector<Behavior::Node>* list;
        Behavior::Node* owner;
    };
    std::vector<Level> levels{{-1, &b.nodes, nullptr}};
    std::string above;
    int line = 0, skip = -1; // skip: a step that couldn't be read was this far in, and so what's under it isn't either
    usize count = 0;
    for (usize at = 0; at < text.size();) {
        const usize end = std::min(text.find('\n', at), text.size());
        std::string_view s = text.substr(at, end - at);
        at = end + 1;
        ++line;
        const auto bad = [&](const std::string& what) { errors.push_back(std::format("line {}: {}", line, what)); };
        int in = 0;
        for (const char c : s) {
            if (c == '\t') in += 4 - in % 4;
            else if (c == ' ') ++in;
            else break;
        }
        s = trim(s);
        if (s.empty()) continue;
        if (s.front() == '#') {
            above += (above.empty() ? "" : "\n") + std::string(s);
            continue;
        }
        if (skip >= 0 && in > skip) continue;
        skip = -1;
        std::string error;
        const std::string kind(word(s, error));
        const auto noteOf = [](std::string_view rest) {
            rest = trim(rest);
            return rest.starts_with('#') ? std::string(trim(rest.substr(1))) : std::string();
        };
        if (kind == "value") {
            const std::string name(word(s, error)), is(word(s, error)), value(word(s, error));
            const auto v = parseBehaviorValue(value);
            if (!error.empty()) bad(error);
            else if (!behaviorName(name)) bad(std::format("a value's name is letters, digits and _, and not one the tree has itself: '{}'", name));
            else if (is != "=" || !v) bad(std::format("value {} = true, 3, \"text\", (1 2 3) or none", name));
            else if (std::ranges::any_of(b.values, [&](const Behavior::Value& o) { return o.name == name; })) bad(std::format("there are two values '{}'", name));
            else if (!b.nodes.empty()) bad("the values come before the first step");
            else b.values.push_back({name, *v, noteOf(s), std::exchange(above, {})});
            continue;
        }
        const BehaviorKind* k = behaviorKind(kind);
        if (!k) {
            bad(std::format("there's no step '{}'", kind));
            skip = in;
            continue;
        }
        while (levels.size() > 1 && levels.back().in >= in) levels.pop_back();
        if (levels.back().owner && !behaviorKind(levels.back().owner->kind)->holds) {
            bad(std::format("{} can't have steps under it", levels.back().owner->kind));
            skip = in;
            continue;
        }
        if (static_cast<int>(levels.size()) > kDeepest || ++count > kMost) {
            bad("that's too many steps");
            break;
        }
        Behavior::Node n = makeBehaviorNode(*k);
        n.line = line;
        n.above = std::exchange(above, {});
        for (int plain = 0;;) {
            const std::string_view w = word(s, error);
            if (w.empty() || !error.empty()) break;
            usize i = k->params.size();
            std::string_view value = w;
            if (const usize eq = w.find('='); eq != std::string_view::npos && eq > 0 && std::ranges::all_of(w.substr(0, eq), [](char c) { return c == '_' || (c >= 'a' && c <= 'z'); })) {
                for (i = 0; i < k->params.size() && w.substr(0, eq) != k->params[i].name; ++i) {}
                if (i == k->params.size()) {
                    bad(std::format("{} has no {}", kind, w.substr(0, eq)));
                    continue;
                }
                value = w.substr(eq + 1);
            } else if (plain < k->plain) {
                i = static_cast<usize>(plain++);
            } else {
                bad(std::format("{}: what's '{}'?", kind, w));
                continue;
            }
            if (k->params[i].kind == P::Literal) {
                const bool name = !value.empty() && value.front() != '"' && value.front() != '(' && !parseBehaviorValue(value);
                if (value.empty() || (!name && !parseBehaviorValue(value))) bad(std::format("{}: '{}' isn't a value", kind, value));
                else n.args[i] = std::string(value);
            } else {
                n.args[i] = withoutQuotes(value);
            }
        }
        if (!error.empty()) bad(error);
        n.note = noteOf(s);
        std::vector<Behavior::Node>& list = *levels.back().list;
        list.push_back(std::move(n));
        levels.push_back({in, &list.back().children, &list.back()});
    }
    b.below = above;
    check(b.nodes, b.values, errors);
    return b;
}

std::string writeBehaviorLine(const Behavior::Node& n) {
    const BehaviorKind* k = behaviorKind(n.kind);
    std::string out = n.kind;
    if (!k) return out;
    int last = 0; // the plain ones up to the last that isn't as usual
    for (int i = 0; i < k->plain; ++i)
        if (!same(n.args[static_cast<usize>(i)], k->params[static_cast<usize>(i)])) last = i + 1;
    // The first is always said: "wait 1", "walk_to target".
    last = std::max(last, std::min(k->plain, 1));
    if (n.kind == "clue" && n.args[0] == "any") last = 0;
    for (usize i = 0; i < k->params.size(); ++i) {
        const BehaviorParam& p = k->params[i];
        if (static_cast<int>(i) < k->plain) {
            if (static_cast<int>(i) < last) out += " " + argText(n.args[i], p);
        } else if (!same(n.args[i], p)) {
            out += std::format(" {}={}", p.name, argText(n.args[i], p));
        }
    }
    return out;
}

std::string writeBehavior(const Behavior& b) {
    std::string out;
    const auto lines = [&](const std::string& above, usize in) {
        for (usize at = 0; at < above.size();) {
            const usize end = std::min(above.find('\n', at), above.size());
            out += std::string(in, ' ') + above.substr(at, end - at) + "\n";
            at = end + 1;
        }
    };
    const auto note = [](const std::string& n) {
        std::string one = n;
        std::ranges::replace(one, '\n', ' ');
        return one.empty() ? std::string() : "  # " + one;
    };
    for (const Behavior::Value& v : b.values) {
        lines(v.above, 0);
        out += std::format("value {} = {}{}\n", v.name, writeBehaviorValue(v.value), note(v.note));
    }
    if (!b.values.empty() && !b.nodes.empty()) out += "\n";
    const std::function<void(const std::vector<Behavior::Node>&, usize)> nodes = [&](const std::vector<Behavior::Node>& list, usize in) {
        for (const Behavior::Node& n : list) {
            lines(n.above, in);
            out += std::string(in, ' ') + writeBehaviorLine(n) + note(n.note) + "\n";
            nodes(n.children, in + 4);
        }
    };
    nodes(b.nodes, 0);
    lines(b.below, 0);
    return out;
}

} // namespace ayana::scene
