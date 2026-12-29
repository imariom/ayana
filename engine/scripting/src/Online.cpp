#include "Online.h"

#include "ayana/core/Log.h"
#include "ayana/net/Bytes.h"
#include "ayana/scene/Components.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace ayana::scripting {

using api::CallbackValue;
using scene::EntityId;
using scene::kNoEntity;

namespace {

constexpr usize kMostKeys = 12, kLongestSaid = 60 * 1024;
constexpr usize kPadButtons = static_cast<usize>(platform::GamepadButton::Count), kPadAxes = static_cast<usize>(platform::GamepadAxis::Count);
constexpr usize kMouseButtons = static_cast<usize>(platform::MouseButton::Count), kKeys = static_cast<usize>(platform::Key::Count);

// What a player's input has besides the actions.
enum Parts : u8 { kHeldKeys = 1, kMouse = 2, kPointer = 4, kPad = 8, kGiven = 16 };

u8 small(float v) { return static_cast<u8>(static_cast<i8>(std::lround(std::clamp(v, -1.0f, 1.0f) * 127.0f))); }
float large(u8 v) { return static_cast<float>(static_cast<i8>(v)) / 127.0f; }

void write(net::Writer& w, const CallbackValue& v, const scene::Scene& scene) {
    w.number(static_cast<u8>(v.kind));
    switch (v.kind) {
    case CallbackValue::Kind::Nil: break;
    case CallbackValue::Kind::Bool: w.number<u8>(v.number != 0.0); break;
    case CallbackValue::Kind::Number: w.number(std::bit_cast<u64>(v.number)); break;
    case CallbackValue::Kind::String: w.text(v.text); break;
    case CallbackValue::Kind::Vector:
        w.real(v.vector.x);
        w.real(v.vector.y);
        w.real(v.vector.z);
        break;
    case CallbackValue::Kind::Entity: {
        const Guid g = scene.exists(v.entity) ? scene.guid(v.entity) : Guid{};
        w.number(g.hi);
        w.number(g.lo);
        break;
    }
    }
}

bool read(net::Reader& r, CallbackValue& v, const scene::Scene& scene) {
    const u8 kind = r.number<u8>();
    if (!r.ok() || kind > static_cast<u8>(CallbackValue::Kind::Entity)) return false;
    v.kind = static_cast<CallbackValue::Kind>(kind);
    switch (v.kind) {
    case CallbackValue::Kind::Nil: break;
    case CallbackValue::Kind::Bool: v.number = r.number<u8>() ? 1.0 : 0.0; break;
    case CallbackValue::Kind::Number:
        v.number = std::bit_cast<f64>(r.number<u64>());
        if (!std::isfinite(v.number)) return false;
        break;
    case CallbackValue::Kind::String: v.text = r.text(kLongestSaid); break;
    case CallbackValue::Kind::Vector:
        v.vector.x = r.real();
        v.vector.y = r.real();
        v.vector.z = r.real();
        if (!std::isfinite(v.vector.x) || !std::isfinite(v.vector.y) || !std::isfinite(v.vector.z)) return false;
        break;
    case CallbackValue::Kind::Entity: {
        Guid g;
        g.hi = r.number<u64>();
        g.lo = r.number<u64>();
        v.entity = scene.find(g);
        if (v.entity == kNoEntity) v.kind = CallbackValue::Kind::Nil; // it's gone, or was never here
        break;
    }
    }
    return r.ok();
}

} // namespace

u32 nameHash(std::string_view name) {
    u32 h = 2166136261u;
    for (const char c : name) h = (h ^ static_cast<u8>(c)) * 16777619u;
    return h;
}

// --- A player's input ---

void PlayerInput::feed(std::span<const u8> bytes) {
    state.beginFrame();
    actions.endFrame(&state);
    if (bytes.empty() || !read(bytes)) {
        state.releaseAll();
        actions.give({});
        pointer.reset();
        given.clear();
    }
}

bool PlayerInput::read(std::span<const u8> bytes) {
    net::Reader r(bytes);
    const u8 parts = r.number<u8>();
    std::vector<math::vec2> values(actions.count());
    for (usize i = 0; i < values.size(); ++i) {
        values[i].x = large(r.number<u8>());
        if (actions.kindAt(i) == platform::InputActions::Kind::Vector) values[i].y = large(r.number<u8>());
    }
    std::vector<bool> keys(kKeys);
    if (parts & kHeldKeys)
        for (u8 n = r.number<u8>(); n > 0 && r.ok(); --n)
            if (const u16 k = r.number<u16>(); k < kKeys) keys[k] = true;
    const u8 mouse = parts & kMouse ? r.number<u8>() : u8{0};
    std::optional<math::vec3> at;
    if (parts & kPointer) {
        const float x = r.real(), y = r.real();
        if (!std::isfinite(x) || !std::isfinite(y)) return false;
        at = math::vec3{x, y, 0.0f};
    }
    const u32 pad = parts & kPad ? r.number<u32>() : 0;
    float axes[kPadAxes] = {};
    if (parts & kPad)
        for (float& a : axes) a = large(r.number<u8>());
    std::map<u32, CallbackValue> values2;
    if (parts & kGiven)
        for (u8 n = r.number<u8>(); n > 0 && r.ok(); --n) {
            const u32 name = r.number<u32>();
            const u8 vector = r.number<u8>();
            CallbackValue v;
            v.kind = vector ? CallbackValue::Kind::Vector : CallbackValue::Kind::Number;
            float f[3] = {};
            for (int i = 0; i < (vector ? 3 : 1); ++i)
                if (f[i] = r.real(); !std::isfinite(f[i])) return false;
            v.number = f[0];
            if (vector) v.vector = {f[0], f[1], f[2]};
            values2[name] = v;
        }
    if (!r.done()) return false;

    actions.give(values);
    pointer = at;
    given = std::move(values2);
    platform::Event e;
    for (usize k = 1; k < kKeys; ++k) {
        e.key = static_cast<platform::Key>(k);
        if (keys[k] == state.keyDown(e.key)) continue;
        e.type = keys[k] ? platform::EventType::KeyDown : platform::EventType::KeyUp;
        state.handle(e);
    }
    for (usize b = 0; b < kMouseButtons; ++b) {
        e.mouseButton = static_cast<platform::MouseButton>(b);
        const bool down = (mouse >> b) & 1;
        if (down == state.mouseDown(e.mouseButton)) continue;
        e.type = down ? platform::EventType::MouseButtonDown : platform::EventType::MouseButtonUp;
        state.handle(e);
    }
    e.gamepadId = 1;
    for (usize b = 0; b < kPadButtons; ++b) {
        e.gamepadButton = static_cast<platform::GamepadButton>(b);
        const bool down = (pad >> b) & 1;
        if (down == state.gamepadDown(e.gamepadButton)) continue;
        e.type = down ? platform::EventType::GamepadButtonDown : platform::EventType::GamepadButtonUp;
        state.handle(e);
    }
    for (usize a = 0; a < kPadAxes; ++a) {
        e.gamepadAxis = static_cast<platform::GamepadAxis>(a);
        if (state.gamepadAxis(e.gamepadAxis) == axes[a]) continue;
        e.type = platform::EventType::GamepadAxisMoved;
        e.axisValue = axes[a];
        state.handle(e);
    }
    return true;
}

// --- The session ---

Online::Online(scene::Scene& scene)
    : shared(session, scene,
             net::SharedScene::Hooks{
                 .make = [this](const std::string& prefab, const Guid& guid) { return m_game ? m_game->makeShared(prefab, guid) : kNoEntity; },
                 .remove = [this](EntityId e) { if (m_game) m_game->removeShared(e); },
                 .moved = [this](EntityId e) { if (m_game) m_game->sharedMoved(e); },
                 .load =
                     [this](const std::string& path) {
                         std::string error;
                         if (m_game && m_game->loadShared(path, error)) return;
                         m_problem = "The host's scene can't be opened: " + (error.empty() ? path : error);
                         log::error("{}", m_problem);
                     },
                 .input = [this] { return readInput(); },
             }),
      m_scene(&scene) {}

bool Online::host(net::HostOptions options) {
    options.game = m_of;
    m_problem.clear();
    m_ready = false;
    return session.host(options, m_problem);
}

bool Online::join(net::JoinOptions options) {
    options.game = m_of;
    m_problem.clear();
    m_ready = false;
    return session.join(options, m_problem);
}

void Online::leave() {
    session.leave();
    m_steps.clear();
    m_frames.clear();
    mine.clear();
    m_ready = false;
}

void Online::receive(float dt) {
    if (session.state() == net::State::Offline && !m_ready) {
        shared.receive(dt); // an end that hasn't been told yet
    } else {
        shared.receive(dt);
        if (m_game) latch(m_game->onlineContext());
    }
    if (!m_game) return;
    const auto number = [](u32 v) {
        CallbackValue c;
        c.kind = CallbackValue::Kind::Number;
        c.number = v;
        return c;
    };
    if (!m_ready && shared.ready()) {
        m_ready = true;
        m_game->tellScripts("net_ready", number(session.self()));
    }
    net::Event e;
    while (shared.nextEvent(e)) {
        switch (e.kind) {
        case net::Event::Kind::Ready: break; // for someone who joined it's when the scene is there too
        case net::Event::Kind::PlayerJoined: m_game->tellScripts("net_player_joined", number(e.player)); break;
        case net::Event::Kind::PlayerLeft:
            m_game->tellScripts("net_player_left", number(e.player));
            m_steps.erase(e.player);
            m_frames.erase(e.player);
            break;
        case net::Event::Kind::Ended: {
            if (m_problem.empty()) m_problem = e.text;
            leave();
            CallbackValue why;
            why.kind = CallbackValue::Kind::String;
            why.text = m_problem;
            m_game->tellScripts("net_ended", why);
            break;
        }
        }
    }
    net::PlayerId from = net::kNobody;
    std::vector<u8> bytes;
    while (shared.nextSaid(from, bytes)) {
        net::Reader r(bytes);
        const std::string name = r.text(128);
        CallbackValue v;
        if (!r.ok() || !read(r, v, *m_scene) || !r.done()) {
            log::warn("Player {} sent a message that can't be read", from);
            if (session.hosting()) session.kick(from, "Something wrong was received");
            continue;
        }
        // Under a name of its own: a player can't set off the game's other events at the host.
        sender = from;
        m_game->tellScripts("net:" + name, v);
        sender = net::kNobody;
    }
    if (!m_problem.empty() && session.state() == net::State::Joined && !shared.ready() && m_problem.starts_with("The host's scene")) {
        const std::string why = m_problem;
        leave();
        CallbackValue v;
        v.kind = CallbackValue::Kind::String;
        v.text = why;
        m_game->tellScripts("net_ended", v);
    }
}

// What was pressed counts for the next step, also when it's let go before that.
void Online::latch(const api::Context& ctx) {
    if (!session.online() || !ctx.input || !ctx.inputEnabled || !ctx.actions) return;
    const platform::InputState& in = *ctx.input;
    const std::vector<math::vec2> now = ctx.actions->values(&in);
    m_actions.resize(now.size());
    const auto size = [](math::vec2 v) { return v.x * v.x + v.y * v.y; };
    for (usize i = 0; i < now.size(); ++i)
        if (size(now[i]) > size(m_actions[i])) m_actions[i] = now[i];
    for (usize k = 1; k < kKeys; ++k)
        if (in.keyPressed(static_cast<platform::Key>(k)) && std::ranges::find(m_keys, static_cast<u16>(k)) == m_keys.end()) m_keys.push_back(static_cast<u16>(k));
    for (usize b = 0; b < kMouseButtons; ++b) m_mouse |= static_cast<u32>(in.mousePressed(static_cast<platform::MouseButton>(b))) << b;
    for (usize b = 0; b < kPadButtons; ++b) m_pad |= static_cast<u32>(in.padPressed(-1, static_cast<platform::GamepadButton>(b))) << b;
}

std::vector<u8> Online::readInput() {
    if (!m_game) return {};
    api::Context& ctx = m_game->onlineContext();
    if (!ctx.actions) return {};
    const platform::InputState* in = ctx.inputEnabled ? ctx.input : nullptr;
    std::vector<math::vec2> values = ctx.actions->values(in);
    std::vector<u16> keys = std::exchange(m_keys, {});
    u32 mouse = std::exchange(m_mouse, 0), pad = std::exchange(m_pad, 0);
    const std::vector<math::vec2> pressed = std::exchange(m_actions, {});
    for (usize i = 0; i < values.size() && i < pressed.size(); ++i)
        if (ctx.actions->kindAt(i) == platform::InputActions::Kind::Button) values[i].x = std::max(values[i].x, pressed[i].x);
    float axes[kPadAxes] = {};
    bool anyAxis = false;
    if (in) {
        for (usize k = 1; k < kKeys; ++k)
            if (in->keyDown(static_cast<platform::Key>(k)) && std::ranges::find(keys, static_cast<u16>(k)) == keys.end()) keys.push_back(static_cast<u16>(k));
        for (usize b = 0; b < kMouseButtons; ++b) mouse |= static_cast<u32>(in->mouseDown(static_cast<platform::MouseButton>(b))) << b;
        for (usize b = 0; b < kPadButtons; ++b) pad |= static_cast<u32>(in->gamepadDown(static_cast<platform::GamepadButton>(b))) << b;
        for (usize a = 0; a < kPadAxes; ++a) anyAxis |= small(axes[a] = in->gamepadAxis(static_cast<platform::GamepadAxis>(a))) != 0;
    }
    if (keys.size() > kMostKeys) keys.resize(kMostKeys);
    const bool flat = m_scene->hasCamera2D();
    net::Writer w;
    w.number(static_cast<u8>((keys.empty() ? 0 : kHeldKeys) | (mouse ? kMouse : 0) | (flat ? kPointer : 0) | (pad || anyAxis ? kPad : 0) | (mine.empty() ? 0 : kGiven)));
    for (usize i = 0; i < values.size(); ++i) {
        w.number(small(values[i].x));
        if (ctx.actions->kindAt(i) == platform::InputActions::Kind::Vector) w.number(small(values[i].y));
    }
    if (!keys.empty()) {
        w.number(static_cast<u8>(keys.size()));
        for (const u16 k : keys) w.number(k);
    }
    if (mouse) w.number(static_cast<u8>(mouse));
    if (flat) {
        const math::vec3 at = api::camera_screen_to_world(ctx, ctx.pointer);
        (void)ctx.takeError();
        w.real(std::isfinite(at.x) ? at.x : 0.0f);
        w.real(std::isfinite(at.y) ? at.y : 0.0f);
    }
    if (pad || anyAxis) {
        w.number(pad);
        for (const float a : axes) w.number(small(a));
    }
    if (!mine.empty()) {
        w.number(static_cast<u8>(mine.size()));
        for (const auto& [name, v] : mine) {
            const bool vector = v.kind == CallbackValue::Kind::Vector;
            w.number(name);
            w.number<u8>(vector);
            w.real(vector ? v.vector.x : static_cast<float>(v.number));
            if (vector) {
                w.real(v.vector.y);
                w.real(v.vector.z);
            }
        }
    }
    return w.data();
}

PlayerInput& Online::of(std::map<net::PlayerId, PlayerInput>& all, net::PlayerId p) {
    const auto [at, fresh] = all.try_emplace(p);
    if (fresh && m_game && m_game->onlineContext().actions) at->second.actions = *m_game->onlineContext().actions;
    return at->second;
}

// The objects of others ask for actions too: they exist, and nothing is held.
void Online::nobodyKnowsActions() {
    if (m_nobody.actions.count() == 0 && m_game && m_game->onlineContext().actions) {
        m_nobody.actions = *m_game->onlineContext().actions;
        m_nobody.feed({});
    }
}

void Online::beginStep() {
    m_inStep = true;
    if (!session.online()) return;
    shared.beginStep();
    const net::PlayerId self = session.hosting() ? net::kHost : session.self();
    of(m_steps, self).feed(shared.inputOf(self));
    if (session.hosting())
        for (const net::Player& p : session.players())
            if (p.id != self) of(m_steps, p.id).feed(shared.inputOf(p.id));
}

void Online::beginFrame() {
    m_inStep = false;
    if (!session.hosting()) return;
    for (const net::Player& p : session.players())
        if (p.id != net::kHost) of(m_frames, p.id).feed(shared.inputOf(p.id));
}

net::PlayerId Online::ownerOf(EntityId e) const {
    for (; e != kNoEntity && m_scene->exists(e); e = m_scene->parent(e))
        if (const auto* n = m_scene->get<scene::NetworkObject>(e)) return static_cast<net::PlayerId>(n->owner);
    return net::kNobody;
}

PlayerInput* Online::inputFor(EntityId e, bool fixed) {
    if (!session.online()) return nullptr;
    nobodyKnowsActions();
    const net::PlayerId owner = ownerOf(e);
    if (owner == net::kNobody) return nullptr; // not shared: a menu, a camera
    const net::PlayerId self = session.hosting() ? net::kHost : session.self();
    if (owner == self) {
        if (!fixed) return nullptr;
        const auto at = m_steps.find(self);
        return at != m_steps.end() ? &at->second : nullptr;
    }
    if (!session.hosting()) return &m_nobody;
    auto& all = fixed ? m_steps : m_frames;
    const auto at = all.find(owner);
    return at != all.end() ? &at->second : &m_nobody;
}

const CallbackValue* Online::given(EntityId e, std::string_view name) const {
    const net::PlayerId owner = ownerOf(e), self = session.hosting() || !session.online() ? net::kHost : session.self();
    const u32 key = nameHash(name);
    if (!m_inStep || !session.online()) {
        if (owner == self || owner == net::kNobody) {
            const auto at = mine.find(key);
            return at != mine.end() ? &at->second : nullptr;
        }
    }
    const auto at = m_steps.find(owner);
    if (at == m_steps.end()) return nullptr;
    const auto value = at->second.given.find(key);
    return value != at->second.given.end() ? &value->second : nullptr;
}

void Online::say(std::string_view name, const CallbackValue& value, net::PlayerId to) {
    net::Writer w;
    w.text(name);
    write(w, value, *m_scene);
    shared.say(w.data(), to);
}

} // namespace ayana::scripting
