#include "ayana/platform/InputActions.h"

#include "ayana/platform/InputNames.h"
#include "ayana/platform/InputState.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace ayana::platform {

namespace {

constexpr float kDeadZone = 0.2f;
constexpr float kDownAt = 0.5f;

// 0 inside the dead zone, then rising to 1 (the sign kept).
float deadZone(float v) {
    const float size = std::abs(v);
    if (size <= kDeadZone) return 0.0f;
    const float scaled = std::min(1.0f, (size - kDeadZone) / (1.0f - kDeadZone));
    return v < 0.0f ? -scaled : scaled;
}

float size2(math::vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

std::vector<std::string_view> split(std::string_view text, char by) {
    std::vector<std::string_view> parts;
    usize start = 0;
    for (usize i = 0; i <= text.size(); ++i)
        if (i == text.size() || text[i] == by) {
            parts.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    return parts;
}

} // namespace

std::optional<InputActions::Kind> InputActions::kindFromName(std::string_view name) {
    if (name == "button") return Kind::Button;
    if (name == "axis") return Kind::Axis;
    if (name == "vector") return Kind::Vector;
    return std::nullopt;
}

std::string_view InputActions::kindName(Kind kind) {
    switch (kind) {
    case Kind::Button: return "button";
    case Kind::Axis: return "axis";
    case Kind::Vector: return "vector";
    }
    return "button";
}

bool InputActions::validName(std::string_view name) {
    if (name.empty() || name.size() > 64 || name[0] < 'a' || name[0] > 'z') return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

std::string InputActions::normalize(std::string_view binding) {
    std::string out;
    for (const char c : binding)
        if (c != ' ' && c != '\t') out += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    return out;
}

std::string InputActions::check(Kind kind, std::string_view binding) {
    std::string error;
    parse(kind, normalize(binding), error);
    return error;
}

std::vector<InputActions::Definition> InputActions::builtIns() {
    return {{"horizontal", Kind::Axis, {"a/d", "left/right", "pad_left_x", "pad_dpad_left/pad_dpad_right"}},
            {"vertical", Kind::Axis, {"s/w", "down/up", "-pad_left_y", "pad_dpad_down/pad_dpad_up"}},
            {"move", Kind::Vector,
             {"a/d/s/w", "left/right/down/up", "pad_left_stick", "pad_dpad_left/pad_dpad_right/pad_dpad_down/pad_dpad_up"}}};
}

std::optional<InputActions::Binding> InputActions::parse(Kind kind, std::string_view text, std::string& error) {
    if (text.empty()) {
        error = "the binding is empty";
        return std::nullopt;
    }
    Binding b;
    for (std::string_view part : split(text, '/')) {
        Control c;
        if (part.starts_with('-')) {
            c.flip = true;
            part.remove_prefix(1);
        }
        if (part.empty()) {
            error = std::format("'{}' has an empty part", text);
            return std::nullopt;
        }
        if (part == "pad_left_stick" || part == "pad_right_stick") {
            c.type = Control::Type::Stick;
            c.rightStick = part == "pad_right_stick";
        } else if (part.starts_with("mouse_")) {
            const auto m = mouseButtonFromName(part.substr(6));
            if (!m) {
                error = std::format("'{}' isn't a mouse button (mouse_left, mouse_right, mouse_middle, mouse_x1, mouse_x2)", part);
                return std::nullopt;
            }
            c.type = Control::Type::Mouse;
            c.mouse = *m;
        } else if (part.starts_with("pad_")) {
            if (const auto a = padAxisFromName(part.substr(4))) {
                c.type = Control::Type::PadAxis;
                c.axis = *a;
            } else if (const auto pb = padButtonFromName(part.substr(4))) {
                c.type = Control::Type::PadButton;
                c.button = *pb;
            } else {
                error = std::format("'{}' isn't a gamepad button, axis or stick", part);
                return std::nullopt;
            }
        } else if (const auto k = keyFromName(part)) {
            c.type = Control::Type::Key;
            c.key = *k;
        } else {
            error = std::format("'{}' isn't a key, mouse button or gamepad control", part);
            return std::nullopt;
        }
        if (c.flip && c.type != Control::Type::PadAxis) {
            error = std::format("'-' flips a gamepad axis, not '{}'", part);
            return std::nullopt;
        }
        b.parts.push_back(c);
    }
    const usize n = b.parts.size();
    const bool hasStick = std::any_of(b.parts.begin(), b.parts.end(), [](const Control& c) { return c.type == Control::Type::Stick; });
    switch (kind) {
    case Kind::Button:
        if (n != 1 || hasStick) error = std::format("a button action takes one key, mouse button or pad control, not '{}'", text);
        break;
    case Kind::Axis:
        if ((n != 1 && n != 2) || hasStick)
            error = std::format("an axis action takes one control or two (negative/positive), not '{}'", text);
        break;
    case Kind::Vector:
        if (!(n == 1 && hasStick) && !(n == 4 && !hasStick))
            error = std::format("a vector action takes a stick (pad_left_stick) or four controls (left/right/down/up), not '{}'", text);
        break;
    }
    if (!error.empty()) return std::nullopt;
    return b;
}

std::vector<std::string> InputActions::define(const std::vector<Definition>& project) {
    std::vector<std::string> problems;
    m_actions.clear();
    const auto add = [&](const Definition& d) {
        if (!validName(d.name)) {
            problems.push_back(std::format("input action '{}': names are lower-case letters, digits and _", d.name));
            return;
        }
        if (find(d.name)) {
            problems.push_back(std::format("input action '{}' is defined twice; the first is used", d.name));
            return;
        }
        Action a;
        a.definition.name = d.name;
        a.definition.kind = d.kind;
        for (const std::string& text : d.bindings) {
            std::string error;
            const std::string normal = normalize(text);
            if (auto b = parse(d.kind, normal, error)) {
                a.definition.bindings.push_back(normal);
                a.parsed.push_back(std::move(*b));
            } else {
                problems.push_back(std::format("input action '{}': {}", d.name, error));
            }
        }
        a.bindings = a.definition.bindings;
        m_actions.push_back(std::move(a));
    };
    for (const Definition& d : project) add(d);
    for (const Definition& d : builtIns())
        if (!find(d.name)) add(d);
    return problems;
}

const InputActions::Action* InputActions::find(std::string_view name) const {
    for (const Action& a : m_actions)
        if (a.definition.name == name) return &a;
    return nullptr;
}

InputActions::Action* InputActions::find(std::string_view name) {
    for (Action& a : m_actions)
        if (a.definition.name == name) return &a;
    return nullptr;
}

std::optional<InputActions::Kind> InputActions::kind(std::string_view name) const {
    const Action* a = find(name);
    return a ? std::optional<Kind>(a->definition.kind) : std::nullopt;
}

std::vector<std::string> InputActions::names() const {
    std::vector<std::string> out;
    for (const Action& a : m_actions) out.push_back(a.definition.name);
    return out;
}

const std::vector<std::string>& InputActions::bindings(std::string_view name) const {
    static const std::vector<std::string> none;
    const Action* a = find(name);
    return a ? a->bindings : none;
}

bool InputActions::isDefault(std::string_view name) const {
    const Action* a = find(name);
    return !a || a->bindings == a->definition.bindings;
}

std::string InputActions::setBinding(std::string_view name, usize slot, std::string_view binding) {
    Action* a = find(name);
    if (!a) return std::format("there's no input action '{}'", name);
    if (slot > a->bindings.size())
        return std::format("'{}' has {} binding{}; the slot can be 1 to {}", name, a->bindings.size(),
                           a->bindings.size() == 1 ? "" : "s", a->bindings.size() + 1);
    const std::string normal = normalize(binding);
    if (normal.empty()) {
        if (slot < a->bindings.size()) {
            a->bindings.erase(a->bindings.begin() + static_cast<std::ptrdiff_t>(slot));
            a->parsed.erase(a->parsed.begin() + static_cast<std::ptrdiff_t>(slot));
        }
        return {};
    }
    std::string error;
    auto b = parse(a->definition.kind, normal, error);
    if (!b) return error;
    if (slot == a->bindings.size()) {
        a->bindings.push_back(normal);
        a->parsed.push_back(std::move(*b));
    } else {
        a->bindings[slot] = normal;
        a->parsed[slot] = std::move(*b);
    }
    return {};
}

std::vector<std::string> InputActions::setBindings(std::string_view name, const std::vector<std::string>& bindings) {
    std::vector<std::string> problems;
    Action* a = find(name);
    if (!a) return {std::format("there's no input action '{}'", name)};
    a->bindings.clear();
    a->parsed.clear();
    for (const std::string& text : bindings) {
        std::string error;
        const std::string normal = normalize(text);
        if (auto b = parse(a->definition.kind, normal, error)) {
            a->bindings.push_back(normal);
            a->parsed.push_back(std::move(*b));
        } else {
            problems.push_back(std::format("input action '{}': {}", name, error));
        }
    }
    return problems;
}

void InputActions::reset(std::string_view name) {
    Action* a = find(name);
    if (!a) return;
    a->bindings.clear();
    a->parsed.clear();
    setBindings(name, a->definition.bindings);
}

float InputActions::value(const Control& c, const InputState& in) {
    switch (c.type) {
    case Control::Type::Key: return in.keyDown(c.key) ? 1.0f : 0.0f;
    case Control::Type::Mouse: return in.mouseDown(c.mouse) ? 1.0f : 0.0f;
    case Control::Type::PadButton: return in.padDown(-1, c.button) ? 1.0f : 0.0f;
    case Control::Type::PadAxis: {
        const float v = deadZone(in.padAxis(-1, c.axis));
        return c.flip ? -v : v;
    }
    case Control::Type::Stick: return size2(stick(c, in));
    }
    return 0.0f;
}

math::vec2 InputActions::stick(const Control& c, const InputState& in) {
    // The pad whose stick is pushed farthest; y up.
    const GamepadAxis ax = c.rightStick ? GamepadAxis::RightX : GamepadAxis::LeftX;
    const GamepadAxis ay = c.rightStick ? GamepadAxis::RightY : GamepadAxis::LeftY;
    math::vec2 best{};
    float bestLength = 0.0f;
    for (int i = 0; i < InputState::kMaxPads; ++i) {
        if (!in.padConnected(i)) continue;
        const math::vec2 v{in.padAxis(i, ax), -in.padAxis(i, ay)};
        if (const float l = size2(v); l > bestLength) {
            bestLength = l;
            best = v;
        }
    }
    if (bestLength <= kDeadZone) return {};
    const float scaled = std::min(1.0f, (bestLength - kDeadZone) / (1.0f - kDeadZone));
    return {best.x / bestLength * scaled, best.y / bestLength * scaled};
}

math::vec2 InputActions::read(const Action& a, const InputState* in) {
    if (!in) return {};
    if (a.given) return *a.given;
    math::vec2 best{};
    float bestSize = 0.0f;
    for (const Binding& b : a.parsed) {
        math::vec2 v{};
        const auto& p = b.parts;
        if (p.size() == 1 && p[0].type == Control::Type::Stick) v = stick(p[0], *in);
        else if (p.size() == 1) v = {std::clamp(value(p[0], *in), -1.0f, 1.0f), 0.0f};
        else if (p.size() == 2) {
            const float neg = std::max(0.0f, value(p[0], *in)), pos = std::max(0.0f, value(p[1], *in));
            v = {std::clamp(pos - neg, -1.0f, 1.0f), 0.0f};
        } else if (p.size() == 4) {
            const auto part = [&](usize i) { return std::max(0.0f, value(p[i], *in)); };
            v = {part(1) - part(0), part(3) - part(2)};
            if (const float l = size2(v); l > 1.0f) v = {v.x / l, v.y / l}; // diagonals are as fast as straight
        }
        if (a.definition.kind == Kind::Button) v.x = std::abs(v.x) > kDownAt ? 1.0f : 0.0f; // a trigger past half
        if (const float size = size2(v); size > bestSize) {
            bestSize = size;
            best = v;
        }
    }
    return best;
}

bool InputActions::down(std::string_view name, const InputState* in) const {
    const Action* a = find(name);
    return a && size2(read(*a, in)) > kDownAt;
}

bool InputActions::pressed(std::string_view name, const InputState* in) const {
    const Action* a = find(name);
    return a && !a->wasDown && down(name, in);
}

bool InputActions::released(std::string_view name, const InputState* in) const {
    const Action* a = find(name);
    return a && a->wasDown && !down(name, in);
}

float InputActions::axis(std::string_view name, const InputState* in) const {
    const Action* a = find(name);
    return a ? read(*a, in).x : 0.0f;
}

math::vec2 InputActions::vector(std::string_view name, const InputState* in) const {
    const Action* a = find(name);
    return a ? read(*a, in) : math::vec2{};
}

std::vector<math::vec2> InputActions::values(const InputState* in) const {
    std::vector<math::vec2> out;
    for (const Action& a : m_actions) out.push_back(read(a, in));
    return out;
}
void InputActions::give(const std::vector<math::vec2>& values) {
    for (usize i = 0; i < m_actions.size(); ++i) m_actions[i].given = i < values.size() ? values[i] : math::vec2{};
}
void InputActions::endFrame(const InputState* in) {
    for (Action& a : m_actions) a.wasDown = size2(read(a, in)) > kDownAt;
}

std::string InputActions::lastPressed(const InputState& in) {
    for (usize k = 1; k < static_cast<usize>(Key::Count); ++k)
        if (in.keyPressed(static_cast<Key>(k))) return std::string(keyName(static_cast<Key>(k)));
    for (usize b = 0; b < static_cast<usize>(MouseButton::Count); ++b)
        if (in.mousePressed(static_cast<MouseButton>(b)))
            return "mouse_" + std::string(mouseButtonName(static_cast<MouseButton>(b)));
    for (usize b = 0; b < static_cast<usize>(GamepadButton::Count); ++b)
        if (in.padPressed(-1, static_cast<GamepadButton>(b)))
            return "pad_" + std::string(padButtonName(static_cast<GamepadButton>(b)));
    return {};
}

} // namespace ayana::platform
