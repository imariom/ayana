#include "ayana/scene/Animation2D.h"

#include "ayana/assets/Aseprite.h"

#include "ayana/core/Log.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/SpineImport.h"
#include "ayana/scene/SpriteSkin.h"
#include "ayana/core/Profile.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <type_traits>
#include <format>
#include <sstream>

namespace ayana::scene {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

std::vector<std::string_view> words(std::string_view s) {
    std::vector<std::string_view> out;
    usize i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        const usize start = i;
        while (i < s.size() && s[i] != ' ' && s[i] != '\t') ++i;
        if (i > start) out.push_back(s.substr(start, i - start));
    }
    return out;
}

template <typename T> bool number(std::string_view s, T& out) {
    if constexpr (std::is_floating_point_v<T>) {
        // strtof, not from_chars: Apple's float from_chars needs macOS 26 (as SceneFileV1 does).
        if (s.empty() || s.front() == ' ') return false;
        const std::string text(s);
        char* end = nullptr;
        const float v = std::strtof(text.c_str(), &end);
        if (end != text.c_str() + text.size() || !std::isfinite(v)) return false;
        out = static_cast<T>(v);
        return true;
    } else {
        const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
        return r.ec == std::errc{} && r.ptr == s.data() + s.size();
    }
}

bool goodName(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

// Every `key = value` line, with its number for errors.
template <typename F> void eachLine(std::string_view text, F&& f) {
    int n = 0;
    usize at = 0;
    while (at <= text.size()) {
        const usize end = std::min(text.find('\n', at), text.size());
        const std::string_view line = trim(text.substr(at, end - at));
        ++n;
        at = end + 1;
        if (line.empty() || line[0] == '#') continue;
        const usize eq = line.find('=');
        if (eq == std::string_view::npos) f(n, std::string_view(), line);
        else f(n, trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
        if (end == text.size()) break;
    }
}

std::string fmt(float v) {
    std::string s = std::format("{}", v);
    return s;
}

} // namespace

const AnimatorController2D::Param* AnimatorController2D::param(std::string_view name) const {
    for (const Param& p : params)
        if (p.name == name) return &p;
    return nullptr;
}

const AnimatorController2D::State* AnimatorController2D::state(std::string_view name) const {
    for (const State& s : states)
        if (s.name == name) return &s;
    return nullptr;
}

std::string framesText(const std::vector<i32>& frames) {
    std::string out;
    for (usize i = 0; i < frames.size();) {
        usize j = i;
        while (j + 1 < frames.size() && frames[j + 1] == frames[j] + 1) ++j;
        if (!out.empty()) out += ' ';
        out += j - i >= 2 ? std::format("{}-{}", frames[i], frames[j]) : std::to_string(frames[i]);
        if (j - i == 1) out += ' ' + std::to_string(frames[j]);
        i = j + 1;
    }
    return out;
}

std::optional<std::vector<i32>> parseFrames(std::string_view text, std::string& error) {
    std::vector<i32> frames;
    for (const std::string_view w : words(text)) {
        const usize dash = w.find('-', 1);
        i32 a = 0, b = 0;
        if (dash == std::string_view::npos ? !number(w, a) : !number(w.substr(0, dash), a) || !number(w.substr(dash + 1), b)) {
            error = std::format("'{}' isn't a frame or a range of frames (like 0-3)", w);
            return std::nullopt;
        }
        if (dash == std::string_view::npos) b = a;
        if (a < 0 || b < 0 || std::abs(b - a) > 4096) {
            error = std::format("'{}': frames are cells of the sheet, from 0", w);
            return std::nullopt;
        }
        for (i32 f = a; a <= b ? f <= b : f >= b; f += a <= b ? 1 : -1) frames.push_back(f);
    }
    if (frames.empty()) {
        error = "a clip needs at least one frame";
        return std::nullopt;
    }
    return frames;
}

float AnimationClip2D::length() const {
    if (pictures) return fps > 0.0f ? static_cast<float>(frames.size()) / fps : 0.0f;
    if (seconds > 0.0f) return seconds;
    float last = 0.0f;
    for (const BoneTrack& t : bones)
        if (!t.keys.empty()) last = std::max(last, t.keys.back().at);
    return last;
}

i64 AnimationClip2D::steps() const {
    if (pictures) return static_cast<i64>(frames.size());
    return std::max<i64>(1, static_cast<i64>(std::ceil(length() * fps - 1e-4f)));
}

const char* trackKindName(AnimationClip2D::BoneTrack::Kind kind) {
    using Kind = AnimationClip2D::BoneTrack::Kind;
    return kind == Kind::Turn ? "turn" : kind == Kind::Move ? "move" : "stretch";
}

std::string trackText(const AnimationClip2D::BoneTrack& track) {
    std::string out;
    for (const auto& k : track.keys) {
        out += std::format("{}{} {}", out.empty() ? "" : ", ", fmt(k.at), fmt(k.value.x));
        if (track.kind != AnimationClip2D::BoneTrack::Kind::Turn) out += " " + fmt(k.value.y);
    }
    return out;
}

std::optional<std::vector<AnimationClip2D::BoneTrack::Key>> parseTrack(std::string_view text, AnimationClip2D::BoneTrack::Kind kind,
                                                                       std::string& error) {
    const bool one = kind == AnimationClip2D::BoneTrack::Kind::Turn;
    std::vector<AnimationClip2D::BoneTrack::Key> out;
    for (usize at = 0; at <= text.size();) {
        const usize comma = std::min(text.find(',', at), text.size());
        const std::string_view part = trim(text.substr(at, comma - at));
        at = comma + 1;
        if (part.empty() && at > text.size() && !out.empty()) break; // a comma at the end
        const auto w = words(part);
        AnimationClip2D::BoneTrack::Key k;
        const bool ok = w.size() == (one ? 2u : 3u) && number(w[0], k.at) && number(w[1], k.value.x) && (one || number(w[2], k.value.y)) &&
                        std::isfinite(k.at) && k.at >= 0.0f && std::isfinite(k.value.x) && std::isfinite(k.value.y);
        if (!ok) {
            error = one ? std::format("'{}': each key is seconds and degrees: 0 0, 0.5 30", part)
                        : std::format("'{}': each key is seconds and two numbers: 0 0 0, 0.5 0 0.1", part);
            return std::nullopt;
        }
        if (!out.empty() && k.at <= out.back().at) {
            error = std::format("'{}': keys go in rising order of their seconds", part);
            return std::nullopt;
        }
        out.push_back(k);
    }
    if (out.empty()) {
        error = "a track has a key at least";
        return std::nullopt;
    }
    return out;
}

AnimationClip2D parseClip(std::string_view text, std::vector<std::string>& errors) {
    AnimationClip2D c;
    bool pictured = false; // a grid or frames line
    eachLine(text, [&](int n, std::string_view key, std::string_view value) {
        const auto bad = [&](std::string_view why) { errors.push_back(std::format("line {}: {}", n, why)); };
        if (key == "grid" || key == "frames") pictured = true;
        if (key == "turn" || key == "move" || key == "stretch") {
            using Kind = AnimationClip2D::BoneTrack::Kind;
            AnimationClip2D::BoneTrack t;
            t.kind = key == "turn" ? Kind::Turn : key == "move" ? Kind::Move : Kind::Stretch;
            const usize colon = value.find(':');
            t.bone = std::string(trim(value.substr(0, colon)));
            std::string error;
            if (colon == std::string_view::npos || t.bone.empty()) bad(std::format("a track is a bone's name, ':' and its keys: {} = Arm : 0 0, 0.5 30", key));
            else if (auto keys = parseTrack(value.substr(colon + 1), t.kind, error)) {
                t.keys = std::move(*keys);
                c.bones.push_back(std::move(t));
            } else bad(error);
        } else if (key == "seconds") {
            if (!number(value, c.seconds) || !std::isfinite(c.seconds) || c.seconds < 0.0f) bad("seconds is a number, 0 or more");
        } else if (key == "texture") c.texture = value;
        else if (key == "grid") {
            const auto w = words(value);
            if (w.size() != 2 || !number(w[0], c.columns) || !number(w[1], c.rows) || c.columns < 1 || c.rows < 1)
                bad("grid is two whole numbers above 0: columns and rows");
        } else if (key == "frames") {
            std::string error;
            if (auto f = parseFrames(value, error)) c.frames = std::move(*f);
            else bad(error);
        } else if (key == "fps") {
            if (!number(value, c.fps) || !std::isfinite(c.fps) || c.fps < 0.0f) bad("fps is a number, 0 or more");
        } else if (key == "loop") {
            if (value == "true" || value == "false") c.loop = value == "true";
            else bad("loop is true or false");
        } else if (key == "event") {
            const auto w = words(value);
            AnimationClip2D::Event e;
            if (w.size() != 2 || !number(w[0], e.frame) || e.frame < 0 || !goodName(w[1]))
                bad("an event is a frame (from 0) and a name: event = 2 step");
            else {
                e.name = w[1];
                c.events.push_back(std::move(e));
            }
        } else {
            bad(std::format("unknown setting '{}'", key.empty() ? value : key));
        }
    });
    c.pictures = pictured || c.bones.empty();
    return c;
}

std::string writeClip(const AnimationClip2D& c) {
    std::string out = "# Ayana animation clip (D-190)\n";
    if (!c.texture.empty()) out += "texture = " + c.texture + "\n";
    if (c.pictures || c.bones.empty()) out += std::format("grid = {} {}\nframes = {}\n", c.columns, c.rows, framesText(c.frames));
    out += std::format("fps = {}\nloop = {}\n", fmt(c.fps), c.loop ? "true" : "false");
    if (c.seconds > 0.0f) out += std::format("seconds = {}\n", fmt(c.seconds));
    for (const AnimationClip2D::BoneTrack& t : c.bones) out += std::format("{} = {} : {}\n", trackKindName(t.kind), t.bone, trackText(t));
    for (const AnimationClip2D::Event& e : c.events) out += std::format("event = {} {}\n", e.frame, e.name);
    return out;
}

std::string blendText(const std::vector<AnimatorController2D::State::Point>& points) {
    std::string out;
    for (const auto& p : points) out += std::format("{}{} {}", out.empty() ? "" : ", ", fmt(p.at), p.clip);
    return out;
}

std::optional<std::vector<AnimatorController2D::State::Point>> parseBlend(std::string_view text, std::string& error) {
    std::vector<AnimatorController2D::State::Point> out;
    for (usize at = 0; at <= text.size();) {
        const usize comma = std::min(text.find(',', at), text.size());
        const std::string_view part = trim(text.substr(at, comma - at));
        at = comma + 1;
        const auto w = words(part);
        AnimatorController2D::State::Point p;
        if (w.size() < 2 || !number(w[0], p.at)) {
            error = std::format("'{}': each clip of a blend comes after the parameter's value there: 0 Idle, 3.4 Walk", part);
            return std::nullopt;
        }
        p.clip = std::string(trim(part.substr(w[0].size())));
        out.push_back(std::move(p));
    }
    std::ranges::stable_sort(out, {}, &AnimatorController2D::State::Point::at);
    return out;
}

std::string conditionsText(const std::vector<AnimatorController2D::Condition>& conditions) {
    using Op = AnimatorController2D::Condition::Op;
    std::string out;
    for (const auto& c : conditions) {
        if (!out.empty()) out += ", ";
        switch (c.op) {
        case Op::IsTrue: out += c.param; break;
        case Op::IsFalse: out += "!" + c.param; break;
        case Op::End: out += "end"; break;
        default: {
            static constexpr const char* ops[] = {">", "<", ">=", "<=", "==", "!="};
            out += std::format("{} {} {}", c.param, ops[static_cast<int>(c.op)], fmt(c.value));
        }
        }
    }
    return out;
}

std::optional<std::vector<AnimatorController2D::Condition>> parseConditions(std::string_view text, std::string& error) {
    using C = AnimatorController2D::Condition;
    std::vector<C> out;
    usize at = 0;
    while (at <= text.size()) {
        const usize comma = std::min(text.find(',', at), text.size());
        const std::string_view part = trim(text.substr(at, comma - at));
        at = comma + 1;
        if (part.empty()) {
            if (comma == text.size()) break;
            error = "an empty condition between commas";
            return std::nullopt;
        }
        const auto w = words(part);
        C c;
        if (w.size() == 1) {
            if (w[0] == "end") c.op = C::Op::End;
            else {
                c.op = w[0][0] == '!' ? C::Op::IsFalse : C::Op::IsTrue;
                c.param = w[0][0] == '!' ? w[0].substr(1) : w[0];
            }
        } else if (w.size() == 3) {
            static constexpr std::pair<const char*, C::Op> ops[] = {{">", C::Op::Greater},       {"<", C::Op::Less},
                                                                     {">=", C::Op::GreaterEqual}, {"<=", C::Op::LessEqual},
                                                                     {"==", C::Op::Equal},        {"!=", C::Op::NotEqual}};
            bool found = false;
            for (const auto& [s, op] : ops)
                if (w[1] == s) {
                    c.op = op;
                    found = true;
                }
            c.param = w[0];
            if (!found || !number(w[2], c.value)) {
                error = std::format("'{}': a condition is a parameter, > < >= <= == or !=, and a number", part);
                return std::nullopt;
            }
        } else {
            error = std::format("'{}' isn't a condition (speed > 0.1, grounded, !grounded, end)", part);
            return std::nullopt;
        }
        if (c.op != C::Op::End && !goodName(c.param)) {
            error = std::format("'{}': a parameter's name is letters, digits and _", part);
            return std::nullopt;
        }
        out.push_back(std::move(c));
        if (comma == text.size()) break;
    }
    return out;
}

AnimatorController2D parseAnimator(std::string_view text, std::vector<std::string>& errors) {
    using A = AnimatorController2D;
    A a;
    eachLine(text, [&](int n, std::string_view key, std::string_view value) {
        // Whose states these are: the last layer's, or the body's.
        A::Layer* layer = a.layers.empty() ? nullptr : &a.layers.back();
        std::vector<A::State>& states = layer ? layer->states : a.states;
        const auto bad = [&](std::string_view why) { errors.push_back(std::format("line {}: {}", n, why)); };
        const auto w = words(value);
        if (key == "param") {
            A::Param p;
            static constexpr std::pair<const char*, A::Param::Type> types[] = {
                {"float", A::Param::Type::Float}, {"int", A::Param::Type::Int}, {"bool", A::Param::Type::Bool},
                {"trigger", A::Param::Type::Trigger}};
            bool known = false;
            if (w.size() >= 2)
                for (const auto& [s, t] : types)
                    if (w[1] == s) {
                        p.type = t;
                        known = true;
                    }
            if (w.size() < 2 || !goodName(w[0]) || !known) {
                bad("a parameter is a name and float, int, bool or trigger: param = speed float 0");
                return;
            }
            p.name = w[0];
            if (w.size() >= 3) {
                if (p.type == A::Param::Type::Bool) p.value = w[2] == "true" ? 1.0f : 0.0f;
                else if (!number(w[2], p.value)) bad("a parameter's starting value is a number");
            }
            a.params.push_back(std::move(p));
        } else if (key == "state") {
            // name speed clip: the clip's path is the rest of the line (it may have spaces).
            A::State s;
            if (w.size() < 2 || !goodName(w[0]) || !number(w[1], s.speed)) { // its clip may come from a blend line
                bad("a state is a name, a speed and its clip: state = Run 1 Animations/run.anim");
                return;
            }
            s.name = w[0];
            const usize at = value.find(w[1], w[0].size()) + w[1].size();
            s.clip = std::string(trim(value.substr(at)));
            states.push_back(std::move(s));
        } else if (key == "at") { // for the editor's graph: at = Run 230 90
            const auto state = std::ranges::find(states, w.empty() ? std::string_view() : std::string_view(w[0]), &A::State::name);
            if (state == states.end() || w.size() != 3 || !number(w[1], state->x) || !number(w[2], state->y)) bad("a place is a state and where it is in the graph: at = Run 230 90");
            else state->placed = true;
        } else if (key == "once" || key == "blend") {
            const usize colon = value.find(':');
            const auto head = words(value.substr(0, colon));
            const auto state = std::ranges::find(states, head.empty() ? std::string_view() : std::string_view(head[0]), &A::State::name);
            if (state == states.end()) {
                bad(std::format("there's no state '{}' before this line", head.empty() ? std::string_view() : head[0]));
            } else if (key == "once") {
                state->loop = false;
            } else if (head.size() != 2 || colon == std::string_view::npos || !goodName(head[1])) {
                bad("a blend is a state, a parameter and its clips: blend = Move speed : 0 Idle, 3.4 Walk");
            } else {
                std::string error;
                if (auto points = parseBlend(value.substr(colon + 1), error)) {
                    state->blend = head[1];
                    state->points = std::move(*points);
                } else {
                    bad(error);
                }
            }
        } else if (key == "event") {
            A::ClipEvent e;
            if (w.size() < 3 || !number(w[0], e.seconds) || e.seconds < 0.0f) {
                bad("an event is the seconds into a clip, a name and the clip: event = 0.35 step Walk");
                return;
            }
            e.name = w[1];
            const usize at = value.find(w[1], w[0].size()) + w[1].size();
            e.clip = std::string(trim(value.substr(at)));
            a.events.push_back(std::move(e));
        } else if (key == "layer") {
            float count = 0.0f;
            if (w.size() < 3 || !goodName(w[0]) || (!goodName(w[1]) && !number(w[1], count))) {
                bad("a layer is a name, how much it counts and the joint it starts at: layer = Arms 1 Spine");
                return;
            }
            const usize at = value.find(w[1], w[0].size()) + w[1].size();
            a.layers.push_back({.name = std::string(w[0]), .joint = std::string(trim(value.substr(at))), .weight = std::string(w[1])});
        } else if (key == "start") {
            (layer ? layer->start : a.start) = value;
        } else if (key == "transition") {
            const usize arrow = value.find("->");
            const usize colon = value.find(':');
            A::Transition t;
            t.from = trim(value.substr(0, arrow));
            t.to = trim(value.substr(arrow + 2, colon == std::string_view::npos ? std::string_view::npos : colon - arrow - 2));
            if (const auto to = words(t.to); to.size() == 3 && to[1] == "in") {
                if (!number(to[2], t.fade) || t.fade < 0.0f) {
                    bad("a transition's time is in seconds: Idle -> Run in 0.2");
                    return;
                }
                t.to = std::string(to[0]);
            }
            if (arrow == std::string_view::npos || !goodName(t.from) || !goodName(t.to)) {
                bad("a transition is: from -> to : conditions");
                return;
            }
            if (colon != std::string_view::npos) {
                std::string error;
                if (auto c = parseConditions(value.substr(colon + 1), error)) t.conditions = std::move(*c);
                else {
                    bad(error);
                    return;
                }
            }
            (layer ? layer->transitions : a.transitions).push_back(std::move(t));
        } else {
            bad(std::format("unknown setting '{}'", key.empty() ? value : key));
        }
    });
    return a;
}

std::string writeAnimator(const AnimatorController2D& a) {
    using T = AnimatorController2D::Param::Type;
    std::string out = "# Ayana animator (D-190)\n";
    for (const auto& p : a.params) {
        static constexpr const char* names[] = {"float", "int", "bool", "trigger"};
        out += std::format("param = {} {}", p.name, names[static_cast<int>(p.type)]);
        if (p.type == T::Bool) out += p.value != 0.0f ? " true" : " false";
        else if (p.type != T::Trigger) out += " " + fmt(p.value);
        out += "\n";
    }
    const auto graph = [&](const std::vector<AnimatorController2D::State>& states, const std::string& start, const std::vector<AnimatorController2D::Transition>& transitions) {
        for (const auto& s : states) {
            out += std::format("state = {} {}{}{}\n", s.name, fmt(s.speed), s.clip.empty() ? "" : " ", s.clip);
            if (!s.loop) out += "once = " + s.name + "\n";
            if (s.placed) out += std::format("at = {} {:.0f} {:.0f}\n", s.name, s.x, s.y);
            if (!s.blend.empty()) out += std::format("blend = {} {} : {}\n", s.name, s.blend, blendText(s.points));
        }
        if (!start.empty()) out += "start = " + start + "\n";
        for (const auto& t : transitions) {
            out += std::format("transition = {} -> {}", t.from, t.to);
            if (t.fade >= 0.0f) out += " in " + fmt(t.fade);
            if (!t.conditions.empty()) out += " : " + conditionsText(t.conditions);
            out += "\n";
        }
    };
    for (const auto& e : a.events) out += std::format("event = {} {} {}\n", fmt(e.seconds), e.name, e.clip);
    graph(a.states, a.start, a.transitions);
    for (const auto& l : a.layers) {
        out += std::format("layer = {} {} {}\n", l.name, l.weight, l.joint);
        graph(l.states, l.start, l.transitions);
    }
    return out;
}

std::vector<std::string> checkAnimator(const AnimatorController2D& a) {
    std::vector<std::string> out;
    std::vector<std::string_view> names; // of all states: the body's and the layers'
    const auto graph = [&](const std::vector<AnimatorController2D::State>& states, const std::string& start, const std::vector<AnimatorController2D::Transition>& transitions, const std::string& whose) {
        const auto has = [&](std::string_view name) { return std::ranges::find(states, name, &AnimatorController2D::State::name) != states.end(); };
        if (states.empty()) out.push_back(whose + " has no states.");
        else if (!has(start)) out.push_back(std::format("The start state '{}' isn't one of its states.", start));
        for (const auto& s : states) {
            if (std::ranges::find(names, s.name) != names.end()) out.push_back(std::format("Two states are called '{}'.", s.name));
            names.push_back(s.name);
            if (!s.blend.empty() && !a.param(s.blend)) out.push_back(std::format("'{}' blends by '{}', which isn't a parameter.", s.name, s.blend));
        }
        for (const auto& t : transitions) {
            if (t.from != "Any" && !has(t.from)) out.push_back(std::format("A transition starts at '{}', which isn't a state.", t.from));
            if (!has(t.to)) out.push_back(std::format("A transition goes to '{}', which isn't a state.", t.to));
            for (const auto& c : t.conditions)
                if (c.op != AnimatorController2D::Condition::Op::End && !a.param(c.param))
                    out.push_back(std::format("A transition to '{}' reads '{}', which isn't a parameter.", t.to, c.param));
        }
    };
    graph(a.states, a.start, a.transitions, "It");
    for (usize i = 0; i < a.params.size(); ++i)
        for (usize k = 0; k < i; ++k)
            if (a.params[i].name == a.params[k].name) out.push_back(std::format("Two parameters are called '{}'.", a.params[i].name));
    for (const auto& l : a.layers) {
        graph(l.states, l.start, l.transitions, std::format("The layer '{}'", l.name));
        if (float count = 0.0f; !number(l.weight, count) && !a.param(l.weight)) out.push_back(std::format("The layer '{}' counts by '{}', which isn't a parameter.", l.name, l.weight));
    }
    return out;
}

i32 clipFrameAt(const AnimationClip2D& clip, float seconds) {
    if (clip.frames.empty()) return 0;
    const i64 n = static_cast<i64>(clip.frames.size());
    i64 k = clip.fps > 0.0f ? static_cast<i64>(std::floor(std::max(0.0f, seconds) * clip.fps + 1e-4f)) : 0;
    k = clip.loop ? k % n : std::min(k, n - 1);
    return clip.frames[static_cast<usize>(k)];
}

// --- Editing a clip as blocks (D-224) ---

namespace {
// The clip with these of its blocks, in this order and as long as they say now; events follow theirs.
void rebuild(AnimationClip2D& clip, const std::vector<ClipBlock>& was, const std::vector<std::pair<usize, i32>>& now) {
    std::vector<i32> frames;
    std::vector<std::optional<i32>> starts(was.size());
    std::vector<i32> lengths(was.size());
    for (const auto& [block, length] : now) {
        starts[block] = static_cast<i32>(frames.size());
        lengths[block] = length;
        frames.insert(frames.end(), static_cast<usize>(length), was[block].cell);
    }
    std::erase_if(clip.events, [&](AnimationClip2D::Event& e) {
        for (usize i = 0; i < was.size(); ++i) {
            if (e.frame < was[i].start || e.frame >= was[i].start + was[i].length) continue;
            if (!starts[i]) return true;
            e.frame = *starts[i] + std::min(e.frame - was[i].start, lengths[i] - 1);
            return false;
        }
        return false; // past the end: it never happened
    });
    clip.frames = std::move(frames);
}

std::vector<std::pair<usize, i32>> inOrder(const std::vector<ClipBlock>& blocks) {
    std::vector<std::pair<usize, i32>> all;
    for (usize i = 0; i < blocks.size(); ++i) all.push_back({i, blocks[i].length});
    return all;
}
} // namespace

std::vector<ClipBlock> clipBlocks(const AnimationClip2D& clip) {
    std::vector<ClipBlock> blocks;
    for (usize i = 0; i < clip.frames.size(); ++i) {
        if (!blocks.empty() && blocks.back().cell == clip.frames[i]) ++blocks.back().length;
        else blocks.push_back({clip.frames[i], static_cast<i32>(i), 1});
    }
    return blocks;
}

void moveClipBlock(AnimationClip2D& clip, usize block, usize to) {
    const std::vector<ClipBlock> blocks = clipBlocks(clip);
    if (block >= blocks.size()) return;
    std::vector<std::pair<usize, i32>> order = inOrder(blocks);
    const std::pair<usize, i32> moved = order[block];
    order.erase(order.begin() + static_cast<std::ptrdiff_t>(block));
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(std::min(to, order.size())), moved);
    rebuild(clip, blocks, order);
}

void resizeClipBlock(AnimationClip2D& clip, usize block, i32 length) {
    const std::vector<ClipBlock> blocks = clipBlocks(clip);
    if (block >= blocks.size()) return;
    std::vector<std::pair<usize, i32>> order = inOrder(blocks);
    order[block].second = std::clamp(length, 1, 1000);
    rebuild(clip, blocks, order);
}

void removeClipBlock(AnimationClip2D& clip, usize block) {
    const std::vector<ClipBlock> blocks = clipBlocks(clip);
    if (block >= blocks.size() || blocks.size() == 1) return;
    std::vector<std::pair<usize, i32>> order = inOrder(blocks);
    order.erase(order.begin() + static_cast<std::ptrdiff_t>(block));
    rebuild(clip, blocks, order);
}

void insertClipCell(AnimationClip2D& clip, i32 at, i32 cell) {
    at = std::clamp(at, 0, static_cast<i32>(clip.frames.size()));
    clip.frames.insert(clip.frames.begin() + at, cell);
    for (AnimationClip2D::Event& e : clip.events)
        if (e.frame >= at) ++e.frame;
}

// --- Running them ------------------------------------------------------------------------------------------------

void AnimatorSystem2D::invalidate(std::string_view path) {
    if (path.empty()) {
        m_animators.clear();
        m_clips.clear();
        m_once.clear();
        m_spines.clear();
        m_warned.clear();
        return;
    }
    m_animators.erase(std::string(path));
    m_clips.erase(std::string(path));
    m_spines.erase(std::string(path));
    const std::string tags = std::string(path) + "#"; // an Aseprite file's tags (D-282), a Spine file's animations (D-378)
    std::erase_if(m_once, [&](const auto& c) { return c.first == path || c.first.starts_with(tags); });
    std::erase_if(m_clips, [&](const auto& c) { return c.first.starts_with(tags); });
    std::erase_if(m_warned, [&](const auto& w) { return w.first.starts_with(tags); });
    m_warned.erase(std::string(path));
}

const assets::SpineFile* AnimatorSystem2D::spine(const std::string& path) {
    if (const auto it = m_spines.find(path); it != m_spines.end()) return it->second.get();
    const std::optional<std::string> text = m_loader ? m_loader(path) : std::nullopt;
    std::string error = "it can't be read";
    std::optional<assets::SpineFile> file = text ? assets::readSpineFile(*text, &error) : std::nullopt;
    if (!file) log::error("{}: {}", path, error);
    return (m_spines[path] = file ? std::make_shared<const assets::SpineFile>(std::move(*file)) : nullptr).get();
}

const AnimatorController2D* AnimatorSystem2D::animator(const std::string& path) {
    if (path.empty()) return nullptr;
    if (const auto it = m_animators.find(path); it != m_animators.end()) return it->second.get();
    if (path.ends_with(".json")) { // Spine's: a state for each animation (D-378)
        const assets::SpineFile* file = spine(path);
        return (m_animators[path] = file ? std::make_unique<AnimatorController2D>(spineAnimator(*file, path)) : nullptr).get();
    }
    const std::optional<std::string> text = m_loader ? m_loader(path) : std::nullopt;
    std::vector<std::string> errors;
    auto a = text ? std::make_unique<AnimatorController2D>(parseAnimator(*text, errors)) : nullptr;
    if (a) for (std::string& e : checkAnimator(*a)) errors.push_back(std::move(e));
    if ((!a || !errors.empty()) && !m_warned[path]) {
        m_warned[path] = true;
        if (!a) log::error("Animator '{}' can't be read", path);
        for (const std::string& e : errors) log::warn("Animator '{}': {}", path, e);
    }
    return (m_animators[path] = std::move(a)).get();
}

const AnimationClip2D* AnimatorSystem2D::clip(const std::string& path) {
    if (path.empty()) return nullptr;
    if (const auto it = m_clips.find(path); it != m_clips.end()) return it->second.get();
    // "Art/hero.json#run": an animation of a character made in Spine (D-378).
    if (const usize hash = path.find(".json#"); hash != std::string::npos) {
        const assets::SpineFile* file = spine(path.substr(0, hash + 5));
        std::optional<AnimationClip2D> made = file ? spineClip(*file, path.substr(hash + 6)) : std::nullopt;
        if (file && !made && !m_warned[path]) {
            m_warned[path] = true;
            log::error("Animation clip '{}': the file has no animation of that name", path);
        }
        return (m_clips[path] = made ? std::make_unique<AnimationClip2D>(std::move(*made)) : nullptr).get();
    }
    // "Art/hero.aseprite#run": an Aseprite file's tag, with the file's frames and times (D-282).
    if (const usize hash = path.find('#'); hash != std::string::npos) {
        const std::string file = path.substr(0, hash), tag = path.substr(hash + 1);
        const std::optional<std::string> bytes = m_loader ? m_loader(file) : std::nullopt;
        const std::span<const u8> data = bytes ? std::span(reinterpret_cast<const u8*>(bytes->data()), bytes->size()) : std::span<const u8>{};
        std::string error;
        const std::optional<assets::AsepriteFile> read = bytes ? assets::readAseprite(data, &error) : std::nullopt;
        const std::optional<assets::AsepriteClip> made = read ? assets::asepriteClip(*read, tag) : std::nullopt;
        std::unique_ptr<AnimationClip2D> c;
        if (made) {
            c = std::make_unique<AnimationClip2D>();
            c->texture = file;
            c->frames = made->frames; // of the texture's frames, which are the file's
            c->fps = made->fps;
            c->loop = made->loop;
        } else if (!m_warned[path]) {
            m_warned[path] = true;
            log::error("Animation clip '{}': {}", path, !bytes ? "the file can't be read" : !read ? error : "the file has no tag of that name");
        }
        return (m_clips[path] = std::move(c)).get();
    }
    const std::optional<std::string> text = m_loader ? m_loader(path) : std::nullopt;
    std::vector<std::string> errors;
    auto c = text ? std::make_unique<AnimationClip2D>(parseClip(*text, errors)) : nullptr;
    if ((!c || !errors.empty()) && !m_warned[path]) {
        m_warned[path] = true;
        if (!c) log::error("Animation clip '{}' can't be read", path);
        for (const std::string& e : errors) log::warn("Animation clip '{}': {}", path, e);
    }
    return (m_clips[path] = std::move(c)).get();
}

const AnimationClip2D* AnimatorSystem2D::clip(const AnimatorController2D::State& state) {
    const AnimationClip2D* c = clip(state.clip);
    if (!c || state.loop || !c->loop) return c;
    std::unique_ptr<AnimationClip2D>& once = m_once[state.clip];
    if (!once) {
        once = std::make_unique<AnimationClip2D>(*c);
        once->loop = false;
    }
    return once.get();
}

namespace {
float* paramSlot(Animator2D& a, std::string_view name) {
    for (auto& [n, v] : a.params)
        if (n == name) return &v;
    return nullptr;
}

// Enters a state: its clock starts again.
constexpr float kBoneFade = 0.15f; // seconds a Sprite Skin's pose takes to go from one state's clip to the next's

void enter(Animator2D& a, const std::string& state) {
    if (!a.state.empty() && a.state != state) {
        a.fadeFrom = a.state;
        a.fadeTime = a.time;
        a.fadeLeft = kBoneFade;
    }
    a.state = state;
    a.time = 0.0f;
    a.clipIndex = -1;
}

} // namespace

bool conditionsHold(const AnimatorController2D& animator, const AnimatorParams& params, const std::vector<AnimatorController2D::Condition>& conditions, bool ended) {
    using Op = AnimatorController2D::Condition::Op;
    for (const auto& c : conditions) {
        if (c.op == Op::End) {
            if (!ended) return false;
            continue;
        }
        const auto at = std::ranges::find(params, c.param, &std::pair<std::string, float>::first);
        if (at == params.end() || !animator.param(c.param)) return false;
        const float v = at->second;
        switch (c.op) {
        case Op::Greater: if (!(v > c.value)) return false; break;
        case Op::Less: if (!(v < c.value)) return false; break;
        case Op::GreaterEqual: if (!(v >= c.value)) return false; break;
        case Op::LessEqual: if (!(v <= c.value)) return false; break;
        case Op::Equal: if (!(v == c.value)) return false; break;
        case Op::NotEqual: if (!(v != c.value)) return false; break;
        case Op::IsTrue: if (v == 0.0f) return false; break;
        case Op::IsFalse: if (v != 0.0f) return false; break;
        case Op::End: break;
        }
    }
    return true;
}

bool setAnimatorParam(const AnimatorController2D& animator, AnimatorParams& params, std::string_view name, float value, AnimatorController2D::Param::Type want,
                      std::string& error) {
    using Type = AnimatorController2D::Param::Type;
    const AnimatorController2D::Param* p = animator.param(name);
    if (!p) return error = std::format("its animator has no parameter '{}'", name), false;
    const bool numeric = p->type == Type::Float || p->type == Type::Int, wantNumeric = want == Type::Float || want == Type::Int;
    if (numeric != wantNumeric || (!numeric && p->type != want)) {
        static constexpr const char* names[] = {"float", "int", "bool", "trigger"};
        return error = std::format("'{}' is a {} parameter", name, names[static_cast<int>(p->type)]), false;
    }
    for (auto& [n, v] : params)
        if (n == name) v = p->type == Type::Int ? std::round(value) : value;
    return true;
}

void AnimatorSystem2D::step(Scene& scene, EntityId id, float dt, std::vector<Event>& events) {
    Animator2D& a = *scene.get<Animator2D>(id);
    const AnimatorController2D* ctrl = animator(a.animator);
    if (!ctrl) return;
    if (a.loaded != a.animator) { // a new animator: its parameters' starting values, its start state
        a.loaded = a.animator;
        a.params.clear();
        for (const auto& p : ctrl->params) a.params.emplace_back(p.name, p.value);
        enter(a, ctrl->start);
    }
    // Transitions: "Any" first, then the current state's, in file order; one a frame.
    const std::string shown = std::exchange(a.shown, {}); // by a timeline (D-365), which knows when: no transitions, no time of its own
    if (!shown.empty()) {
        if (shown != a.state) enter(a, shown);
        a.time = a.shownTime;
        a.fadeLeft = 0.0f;
    }
    const AnimatorController2D::State* st = ctrl->state(a.state);
    const AnimationClip2D* stClip = st ? clip(*st) : nullptr;
    for (const bool any : {true, false}) {
        if (!shown.empty()) break;
        const AnimatorController2D::Transition* taken = nullptr;
        for (const auto& t : ctrl->transitions)
            if ((any ? t.from == "Any" && t.to != a.state : t.from == a.state) &&
                conditionsHold(*ctrl, a.params, t.conditions, stClip && a.time * std::max(0.0f, st->speed) >= stClip->length())) {
                taken = &t;
                break;
            }
        if (!taken) continue;
        for (const auto& c : taken->conditions) // triggers are used up
            if (const auto* p = ctrl->param(c.param); p && p->type == AnimatorController2D::Param::Type::Trigger)
                if (float* v = paramSlot(a, c.param)) *v = 0.0f;
        enter(a, taken->to);
        st = ctrl->state(a.state);
        stClip = st ? clip(*st) : nullptr;
        break;
    }
    if (!st || !stClip) return;
    const float before = a.time * st->speed;
    const float step = shown.empty() ? std::max(0.0f, dt) * std::max(0.0f, a.speed) : 0.0f;
    a.time += step;
    a.fadeTime += step;
    a.fadeLeft = std::max(0.0f, a.fadeLeft - step);
    const float now = a.time * st->speed;
    // Events: each clip frame reached since last time, in order (several in one long frame, through loops).
    const i64 n = stClip->steps();
    const auto stepAt = [&](float t) {
        const i64 k = stClip->fps > 0.0f ? static_cast<i64>(std::floor(t * stClip->fps + 1e-4f)) : 0;
        return stClip->loop ? k : std::min(k, n - 1);
    };
    const i64 from = a.clipIndex < 0 ? -1 : stepAt(before), to = stepAt(now);
    for (i64 k = from + 1; k <= to && k - from <= 4 * n; ++k)
        for (const auto& e : stClip->events)
            if (e.frame == static_cast<i32>(k % n)) events.push_back({id, e.name});
    a.clipIndex = static_cast<i32>(to % std::max<i64>(n, 1));
    // The Sprite Renderer shows the frame (a still image of it: the animator is its clock).
    if (SpriteRenderer* sprite = stClip->pictures ? scene.get<SpriteRenderer>(id) : nullptr) {
        if (!stClip->texture.empty()) sprite->texture = stClip->texture;
        sprite->columns = stClip->columns;
        sprite->rows = stClip->rows;
        sprite->firstFrame = clipFrameAt(*stClip, now);
        sprite->frameCount = 1;
        sprite->fps = 0.0f;
    }
}

void AnimatorSystem2D::show(Scene& scene, EntityId id) {
    std::vector<Event> ignored;
    if (scene.has<Animator2D>(id)) step(scene, id, 0.0f, ignored);
    if (SpriteSkin* skin = scene.get<SpriteSkin>(id)) poseSkin(scene, id, *skin);
}

std::vector<AnimatorSystem2D::Event> AnimatorSystem2D::update(Scene& scene, float dt) {
    AYANA_PROFILE_SCOPE_IN(Game, "Animation");
    std::vector<Event> events;
    std::vector<EntityId> ids;
    scene.world().view<Animator2D>().each([&](EntityId id, Animator2D& a) {
        if (a.enabled && scene.isActiveInHierarchy(id)) ids.push_back(id);
    });
    std::sort(ids.begin(), ids.end(), [](EntityId x, EntityId y) { return x.bits() < y.bits(); }); // a fixed order
    for (const EntityId id : ids) step(scene, id, dt, events);
    poseSkins(scene);
    return events;
}

// Sprite Skins (D-299): the bones as their Animator 2D's state's clip has them, faded from the state before, with the
// scripts' turns on top.
void AnimatorSystem2D::poseSkins(Scene& scene) {
    scene.world().view<SpriteSkin>().each([&](EntityId id, SpriteSkin& skin) { poseSkin(scene, id, skin); });
}

void AnimatorSystem2D::poseSkin(Scene& scene, EntityId id, SpriteSkin& skin) {
    if (!skin.enabled || skin.bones.empty() || !scene.isActiveInHierarchy(id)) {
        skin.pose.clear();
        skin.showing.clear();
        skin.order.clear();
        skin.aims.clear();
        return;
    }
    const Animator2D* a = scene.get<Animator2D>(id);
    const AnimatorController2D* ctrl = a && a->enabled && !a->loaded.empty() ? animator(a->loaded) : nullptr;
    const auto clipOf = [&](const std::string& state, float time, float& seconds) -> const AnimationClip2D* {
        const AnimatorController2D::State* st = ctrl ? ctrl->state(state) : nullptr;
        const AnimationClip2D* c = st ? clip(*st) : nullptr;
        seconds = st ? time * st->speed : 0.0f;
        return c && (!c->bones.empty() || c->skin) ? c : nullptr;
    };
    float now = 0.0f, then = 0.0f;
    const AnimationClip2D* playing = a ? clipOf(a->state, a->time, now) : nullptr;
    const AnimationClip2D* before = a && a->fadeLeft > 0.0f ? clipOf(a->fadeFrom, a->fadeTime, then) : nullptr;
    const std::vector<SkinAim> aims = skinAims(scene, id, skin, m_textures);
    skin.aims.clear();
    if (!playing && !before && skin.turns.empty() && aims.empty()) {
        skin.pose.clear();
        skin.showing.clear();
        skin.order.clear();
        return;
    }
    poseSpriteSkin(skin, playing, now, before, then, before ? 1.0f - a->fadeLeft / kBoneFade : 1.0f, aims);
}

bool AnimatorSystem2D::setParam(Scene& scene, EntityId e, std::string_view name, float value,
                                AnimatorController2D::Param::Type want, std::string& error) {
    Animator2D* a = scene.exists(e) ? scene.get<Animator2D>(e) : nullptr;
    const AnimatorController2D* ctrl = a ? animator(a->animator) : nullptr;
    if (!ctrl) {
        error = a ? "its Animator 2D has no animator that can be read" : "it has no Animator 2D";
        return false;
    }
    if (a->loaded != a->animator) { // not started yet: start it now, so the value isn't lost
        a->loaded = a->animator;
        a->params.clear();
        for (const auto& q : ctrl->params) a->params.emplace_back(q.name, q.value);
        enter(*a, ctrl->start);
    }
    return setAnimatorParam(*ctrl, a->params, name, value, want, error);
}

std::optional<float> AnimatorSystem2D::param(Scene& scene, EntityId e, std::string_view name, std::string& error) {
    Animator2D* a = scene.exists(e) ? scene.get<Animator2D>(e) : nullptr;
    const AnimatorController2D* ctrl = a ? animator(a->animator) : nullptr;
    if (!ctrl || !ctrl->param(name)) {
        error = !a ? "it has no Animator 2D" : !ctrl ? "its Animator 2D has no animator that can be read"
                                                     : std::format("its animator has no parameter '{}'", name);
        return std::nullopt;
    }
    if (a->loaded != a->animator) return ctrl->param(name)->value;
    const float* v = paramSlot(*a, name);
    return v ? *v : 0.0f;
}

std::string AnimatorSystem2D::state(const Scene& scene, EntityId e) const {
    const Animator2D* a = scene.exists(e) ? scene.get<Animator2D>(e) : nullptr;
    return a ? a->state : std::string();
}

bool AnimatorSystem2D::play(Scene& scene, EntityId e, std::string_view name, std::string& error) {
    Animator2D* a = scene.exists(e) ? scene.get<Animator2D>(e) : nullptr;
    const AnimatorController2D* ctrl = a ? animator(a->animator) : nullptr;
    if (!ctrl || !ctrl->state(name)) {
        error = !a ? "it has no Animator 2D" : !ctrl ? "its Animator 2D has no animator that can be read"
                                                     : std::format("its animator has no state '{}'", name);
        return false;
    }
    if (a->loaded != a->animator) {
        a->loaded = a->animator;
        a->params.clear();
        for (const auto& q : ctrl->params) a->params.emplace_back(q.name, q.value);
    }
    enter(*a, std::string(name));
    return true;
}

float AnimatorSystem2D::stateTime(const Scene& scene, EntityId e) const {
    const Animator2D* a = scene.exists(e) ? scene.get<Animator2D>(e) : nullptr;
    return a ? a->time : 0.0f;
}

} // namespace ayana::scene
