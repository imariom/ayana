#include "ayana/scene/Animation2D.h"

#include "ayana/core/Log.h"
#include "ayana/scene/Components.h"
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

AnimationClip2D parseClip(std::string_view text, std::vector<std::string>& errors) {
    AnimationClip2D c;
    eachLine(text, [&](int n, std::string_view key, std::string_view value) {
        const auto bad = [&](std::string_view why) { errors.push_back(std::format("line {}: {}", n, why)); };
        if (key == "texture") c.texture = value;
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
    return c;
}

std::string writeClip(const AnimationClip2D& c) {
    std::string out = "# Ayana animation clip (D-190)\n";
    if (!c.texture.empty()) out += "texture = " + c.texture + "\n";
    out += std::format("grid = {} {}\nframes = {}\nfps = {}\nloop = {}\n", c.columns, c.rows, framesText(c.frames), fmt(c.fps),
                       c.loop ? "true" : "false");
    for (const AnimationClip2D::Event& e : c.events) out += std::format("event = {} {}\n", e.frame, e.name);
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
            if (w.size() < 2 || !goodName(w[0]) || !number(w[1], s.speed)) {
                bad("a state is a name, a speed and its clip: state = Run 1 Animations/run.anim");
                return;
            }
            s.name = w[0];
            const usize at = value.find(w[1], w[0].size()) + w[1].size();
            s.clip = std::string(trim(value.substr(at)));
            a.states.push_back(std::move(s));
        } else if (key == "start") {
            a.start = value;
        } else if (key == "transition") {
            const usize arrow = value.find("->");
            const usize colon = value.find(':');
            A::Transition t;
            t.from = trim(value.substr(0, arrow));
            t.to = trim(value.substr(arrow + 2, colon == std::string_view::npos ? std::string_view::npos : colon - arrow - 2));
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
            a.transitions.push_back(std::move(t));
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
    for (const auto& s : a.states) out += std::format("state = {} {} {}\n", s.name, fmt(s.speed), s.clip);
    if (!a.start.empty()) out += "start = " + a.start + "\n";
    for (const auto& t : a.transitions) {
        out += std::format("transition = {} -> {}", t.from, t.to);
        if (!t.conditions.empty()) out += " : " + conditionsText(t.conditions);
        out += "\n";
    }
    return out;
}

std::vector<std::string> checkAnimator(const AnimatorController2D& a) {
    std::vector<std::string> out;
    if (a.states.empty()) out.push_back("It has no states.");
    else if (!a.state(a.start)) out.push_back(std::format("The start state '{}' isn't one of its states.", a.start));
    for (usize i = 0; i < a.states.size(); ++i)
        for (usize k = 0; k < i; ++k)
            if (a.states[i].name == a.states[k].name) out.push_back(std::format("Two states are called '{}'.", a.states[i].name));
    for (usize i = 0; i < a.params.size(); ++i)
        for (usize k = 0; k < i; ++k)
            if (a.params[i].name == a.params[k].name) out.push_back(std::format("Two parameters are called '{}'.", a.params[i].name));
    for (const auto& t : a.transitions) {
        if (t.from != "Any" && !a.state(t.from)) out.push_back(std::format("A transition starts at '{}', which isn't a state.", t.from));
        if (!a.state(t.to)) out.push_back(std::format("A transition goes to '{}', which isn't a state.", t.to));
        for (const auto& c : t.conditions)
            if (c.op != AnimatorController2D::Condition::Op::End && !a.param(c.param))
                out.push_back(std::format("A transition to '{}' reads '{}', which isn't a parameter.", t.to, c.param));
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
        m_warned.clear();
        return;
    }
    m_animators.erase(std::string(path));
    m_clips.erase(std::string(path));
    m_warned.erase(std::string(path));
}

const AnimatorController2D* AnimatorSystem2D::animator(const std::string& path) {
    if (path.empty()) return nullptr;
    if (const auto it = m_animators.find(path); it != m_animators.end()) return it->second.get();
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

namespace {
float* paramSlot(Animator2D& a, std::string_view name) {
    for (auto& [n, v] : a.params)
        if (n == name) return &v;
    return nullptr;
}

// Enters a state: its clock starts again.
void enter(Animator2D& a, const std::string& state) {
    a.state = state;
    a.time = 0.0f;
    a.clipIndex = -1;
}

bool conditionsHold(Animator2D& a, const AnimatorController2D& ctrl, const AnimatorController2D::Transition& t,
                    const AnimationClip2D* clip, float stateSpeed) {
    using Op = AnimatorController2D::Condition::Op;
    for (const auto& c : t.conditions) {
        if (c.op == Op::End) {
            if (!clip || a.time * std::max(0.0f, stateSpeed) < clip->length()) return false;
            continue;
        }
        const float* v = paramSlot(a, c.param);
        if (!v || !ctrl.param(c.param)) return false;
        switch (c.op) {
        case Op::Greater: if (!(*v > c.value)) return false; break;
        case Op::Less: if (!(*v < c.value)) return false; break;
        case Op::GreaterEqual: if (!(*v >= c.value)) return false; break;
        case Op::LessEqual: if (!(*v <= c.value)) return false; break;
        case Op::Equal: if (!(*v == c.value)) return false; break;
        case Op::NotEqual: if (!(*v != c.value)) return false; break;
        case Op::IsTrue: if (*v == 0.0f) return false; break;
        case Op::IsFalse: if (*v != 0.0f) return false; break;
        case Op::End: break;
        }
    }
    return true;
}
} // namespace

std::vector<AnimatorSystem2D::Event> AnimatorSystem2D::update(Scene& scene, float dt) {
    AYANA_PROFILE_SCOPE_IN(Game, "Animation");
    std::vector<Event> events;
    std::vector<EntityId> ids;
    scene.world().view<Animator2D>().each([&](EntityId id, Animator2D& a) {
        if (a.enabled && scene.isActiveInHierarchy(id)) ids.push_back(id);
    });
    std::sort(ids.begin(), ids.end(), [](EntityId x, EntityId y) { return x.bits() < y.bits(); }); // a fixed order
    for (const EntityId id : ids) {
        Animator2D& a = *scene.get<Animator2D>(id);
        const AnimatorController2D* ctrl = animator(a.animator);
        if (!ctrl) continue;
        if (a.loaded != a.animator) { // a new animator: its parameters' starting values, its start state
            a.loaded = a.animator;
            a.params.clear();
            for (const auto& p : ctrl->params) a.params.emplace_back(p.name, p.value);
            enter(a, ctrl->start);
        }
        // Transitions: "Any" first, then the current state's, in file order; one a frame.
        const AnimatorController2D::State* st = ctrl->state(a.state);
        const AnimationClip2D* stClip = st ? clip(st->clip) : nullptr;
        for (const bool any : {true, false}) {
            const AnimatorController2D::Transition* taken = nullptr;
            for (const auto& t : ctrl->transitions)
                if ((any ? t.from == "Any" && t.to != a.state : t.from == a.state) &&
                    conditionsHold(a, *ctrl, t, stClip, st ? st->speed : 1.0f)) {
                    taken = &t;
                    break;
                }
            if (!taken) continue;
            for (const auto& c : taken->conditions) // triggers are used up
                if (const auto* p = ctrl->param(c.param); p && p->type == AnimatorController2D::Param::Type::Trigger)
                    if (float* v = paramSlot(a, c.param)) *v = 0.0f;
            enter(a, taken->to);
            st = ctrl->state(a.state);
            stClip = st ? clip(st->clip) : nullptr;
            break;
        }
        if (!st || !stClip) continue;
        const float before = a.time * st->speed;
        a.time += std::max(0.0f, dt) * std::max(0.0f, a.speed);
        const float now = a.time * st->speed;
        // Events: each clip frame reached since last time, in order (several in one long frame, through loops).
        const i64 n = static_cast<i64>(stClip->frames.size());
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
        if (SpriteRenderer* sprite = scene.get<SpriteRenderer>(id)) {
            if (!stClip->texture.empty()) sprite->texture = stClip->texture;
            sprite->columns = stClip->columns;
            sprite->rows = stClip->rows;
            sprite->firstFrame = clipFrameAt(*stClip, now);
            sprite->frameCount = 1;
            sprite->fps = 0.0f;
        }
    }
    return events;
}

bool AnimatorSystem2D::setParam(Scene& scene, EntityId e, std::string_view name, float value,
                                AnimatorController2D::Param::Type want, std::string& error) {
    Animator2D* a = scene.exists(e) ? scene.get<Animator2D>(e) : nullptr;
    const AnimatorController2D* ctrl = a ? animator(a->animator) : nullptr;
    if (!ctrl) {
        error = a ? "its Animator 2D has no animator that can be read" : "it has no Animator 2D";
        return false;
    }
    const AnimatorController2D::Param* p = ctrl->param(name);
    if (!p) {
        error = std::format("its animator has no parameter '{}'", name);
        return false;
    }
    const bool numeric = p->type == AnimatorController2D::Param::Type::Float || p->type == AnimatorController2D::Param::Type::Int;
    const bool wantNumeric = want == AnimatorController2D::Param::Type::Float || want == AnimatorController2D::Param::Type::Int;
    if (numeric != wantNumeric || (!numeric && p->type != want)) {
        static constexpr const char* names[] = {"float", "int", "bool", "trigger"};
        error = std::format("'{}' is a {} parameter", name, names[static_cast<int>(p->type)]);
        return false;
    }
    if (a->loaded != a->animator) { // not started yet: start it now, so the value isn't lost
        a->loaded = a->animator;
        a->params.clear();
        for (const auto& q : ctrl->params) a->params.emplace_back(q.name, q.value);
        enter(*a, ctrl->start);
    }
    if (float* v = paramSlot(*a, name)) *v = p->type == AnimatorController2D::Param::Type::Int ? std::round(value) : value;
    return true;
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
