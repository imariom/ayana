#include "Online.h"

#include "ayana/scene/Components.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

// net.* (D-401).

namespace ayana::scripting::api {

namespace {

using Kind = CallbackValue::Kind;

bool need(Context& ctx, const char* what) {
    if (ctx.online) return true;
    ctx.fail(std::format("{}: only a running game can", what));
    return false;
}
bool there(Context& ctx, EntityId e, const char* what) {
    if (ctx.scene && ctx.scene->exists(e)) return true;
    ctx.fail(std::format("{}: the object doesn't exist anymore", what));
    return false;
}
scene::NetworkObject* sharedAbove(Context& ctx, EntityId e) {
    for (; e != scene::kNoEntity; e = ctx.scene->parent(e))
        if (auto* n = ctx.scene->get<scene::NetworkObject>(e)) return n;
    return nullptr;
}
bool goodName(Context& ctx, const char* what, std::string_view name) {
    if (!name.empty() && name.size() <= 64) return true;
    ctx.fail(std::format("{}: a name has 1 to 64 letters", what));
    return false;
}

} // namespace

bool net_host(Context& ctx, i32 players, i32 port, std::string_view password, std::string_view name) {
    if (!need(ctx, "net.host")) return false;
    if (port < 0 || port > 65535) {
        ctx.fail(std::format("net.host: a port is 1 to 65535, not {}", port));
        return false;
    }
    net::HostOptions o;
    o.port = static_cast<u16>(port);
    o.players = static_cast<u32>(std::clamp(players, 1, static_cast<i32>(net::kMostPlayers)));
    o.password = password;
    o.playerName = name;
    if (!ctx.online->host(std::move(o))) return false;
    ctx.online->loaded(ctx.host ? ctx.host->currentScene() : std::string());
    return true;
}

bool net_join(Context& ctx, std::string_view address, std::string_view password, std::string_view name) {
    if (!need(ctx, "net.join")) return false;
    net::JoinOptions o;
    o.address = address;
    o.password = password;
    o.playerName = name;
    return ctx.online->join(std::move(o));
}

void net_leave(Context& ctx) {
    if (ctx.online) ctx.online->leave();
}
bool net_online(Context& ctx) { return ctx.online && ctx.online->shared.ready(); }
bool net_is_host(Context& ctx) { return !ctx.online || ctx.online->session.state() != net::State::Joined; }
std::string net_problem(Context& ctx) { return ctx.online ? ctx.online->problem() : std::string(); }
std::string net_address(Context&) { return net::addressHere(); }
i32 net_port(Context& ctx) { return ctx.online && ctx.online->session.hosting() ? ctx.online->session.port() : 0; }
i32 net_player(Context& ctx) { return ctx.online && ctx.online->session.online() ? static_cast<i32>(ctx.online->session.self()) : 1; }
i32 net_player_count(Context& ctx) { return ctx.online && ctx.online->session.online() ? static_cast<i32>(ctx.online->session.players().size()) : 1; }
i32 net_player_at(Context& ctx, i32 index) {
    if (!ctx.online || !ctx.online->session.online()) return index == 1 ? 1 : 0;
    const auto& all = ctx.online->session.players();
    return index >= 1 && index <= static_cast<i32>(all.size()) ? static_cast<i32>(all[static_cast<usize>(index - 1)].id) : 0;
}
std::string net_player_name(Context& ctx, i32 player) {
    const net::Player* p = ctx.online && player > 0 ? ctx.online->session.player(static_cast<net::PlayerId>(player)) : nullptr;
    return p ? p->name : std::string();
}
i32 net_ping(Context& ctx, i32 player) {
    if (!ctx.online || !ctx.online->session.online() || player <= 0) return -1;
    if (player == net_player(ctx)) return 0;
    return ctx.online->session.quality(static_cast<net::PlayerId>(player)).pingMs;
}
i32 net_sender(Context& ctx) { return ctx.online ? static_cast<i32>(ctx.online->sender) : 0; }

void net_kick(Context& ctx, i32 player, std::string_view why) {
    if (!ctx.online || !ctx.online->session.hosting() || player <= 0) return;
    ctx.online->session.kick(static_cast<net::PlayerId>(player), std::string(why));
}

i32 net_owner(Context& ctx, EntityId e) {
    if (!there(ctx, e, "net.owner")) return 0;
    const scene::NetworkObject* n = sharedAbove(ctx, e);
    return n ? n->owner : 1;
}
void net_set_owner(Context& ctx, EntityId e, i32 player) {
    if (!there(ctx, e, "net.set_owner")) return;
    auto* n = ctx.scene->get<scene::NetworkObject>(e);
    if (!n) return ctx.fail(std::format("net.set_owner: '{}' has no Network Object", ctx.scene->name(e)));
    if (player < 0) return ctx.fail(std::format("net.set_owner: there's no player {}", player));
    if (net_is_host(ctx)) n->owner = player;
}
bool net_mine(Context& ctx, EntityId e) {
    if (!there(ctx, e, "net.mine")) return false;
    if (!ctx.online || !ctx.online->session.online()) return true;
    const scene::NetworkObject* n = sharedAbove(ctx, e);
    return !n || n->owner == (ctx.online->session.hosting() ? 1 : net_player(ctx));
}

void net_simulate(Context&, i32 lag, float loss) {
    net::simulate({.lagMs = std::max(lag, 0), .jitterMs = 0.0f, .lossPercent = std::isfinite(loss) ? loss : 0.0f});
}

void net_put(Context& ctx, i32 what, i64 entity, i32 player, std::string_view name, i32 kind, double number, math::vec3 vector, i64 value_entity, std::string_view text) {
    static constexpr const char* kNames[] = {"net.set", "net.send", "net.send_to", "net.send_all", "net.set_input"};
    if (what < 0 || what > 4) return ctx.fail("net: unknown call");
    const char* called = kNames[what];
    if (!goodName(ctx, called, name)) return;
    if (kind < 0 || kind > static_cast<i32>(Kind::Entity)) return ctx.fail(std::format("{}: unknown kind of value", called));
    CallbackValue v;
    v.kind = static_cast<Kind>(kind);
    v.number = number;
    v.vector = vector;
    v.entity = EntityId::fromBits(static_cast<u64>(value_entity));
    v.text = text;
    if ((v.kind == Kind::Number && !std::isfinite(number)) || (v.kind == Kind::Vector && !(std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z))))
        return ctx.fail(std::format("{}: '{}' isn't a number", called, name));
    if (text.size() > 32 * 1024) return ctx.fail(std::format("{}: '{}' is longer than 32768 letters", called, name));
    if (what == 0) {
        const EntityId e = EntityId::fromBits(static_cast<u64>(entity));
        if (!there(ctx, e, called)) return;
        auto* n = ctx.scene->get<scene::NetworkObject>(e);
        if (!n) return ctx.fail(std::format("net.set: '{}' has no Network Object, so nobody else would know", ctx.scene->name(e)));
        if (v.kind == Kind::Entity) return ctx.fail("net.set: an object can't be a shared value; share its name, or send it with net.send_all");
        if (!net_is_host(ctx)) return; // the host's to say
        std::erase_if(n->values, [&](const scene::ScriptProperty& p) { return p.name == name; });
        if (v.kind == Kind::Nil) return;
        scene::ScriptProperty p;
        p.name = name;
        p.type = v.kind == Kind::Bool     ? scene::ScriptValueType::Bool
                 : v.kind == Kind::String ? scene::ScriptValueType::String
                 : v.kind == Kind::Vector ? scene::ScriptValueType::Vector
                                          : scene::ScriptValueType::Number;
        p.number = v.kind == Kind::Number ? v.number : 0.0;
        p.flag = v.kind == Kind::Bool && v.number != 0.0;
        p.text = v.text;
        p.vector = v.kind == Kind::Vector ? v.vector : math::vec3{};
        n->values.push_back(std::move(p));
        return;
    }
    if (!need(ctx, called)) return;
    if (what == 4) {
        if (v.kind != Kind::Number && v.kind != Kind::Bool && v.kind != Kind::Vector && v.kind != Kind::Nil)
            return ctx.fail("net.set_input: a number, a vector, true or false");
        if (v.kind == Kind::Bool) v.kind = Kind::Number;
        if (v.kind == Kind::Nil) {
            ctx.online->mine.erase(nameHash(name));
            return;
        }
        if (ctx.online->mine.size() >= 10 && !ctx.online->mine.contains(nameHash(name))) return ctx.fail("net.set_input: a player can give 10 values at most");
        ctx.online->mine[nameHash(name)] = v;
        return;
    }
    if (what == 3 && !net_is_host(ctx)) return ctx.fail("net.send_all: only the host sends to everyone; net.send tells the host");
    if (what == 2 && !net_is_host(ctx) && player != 1) return ctx.fail("net.send_to: only the host sends to other players; net.send tells the host");
    // At home at once: the host's own, and everything in a game for one.
    const bool hosting = !ctx.online->session.online() || ctx.online->session.hosting();
    const bool here = hosting && (what != 2 || player == 1);
    if (hosting && ctx.online->session.online() && what != 1 && player != 1) ctx.online->say(name, v, what == 2 ? static_cast<net::PlayerId>(std::max(player, 0)) : net::kNobody);
    if (!hosting) ctx.online->say(name, v, net::kHost);
    if (here && ctx.host) {
        const net::PlayerId before = std::exchange(ctx.online->sender, net::kHost);
        ctx.host->emit("net:" + std::string(name), v);
        ctx.online->sender = before;
    }
}

i32 net_take(Context& ctx, i32 what, i64 entity, std::string_view name) {
    ctx.taken = {};
    const EntityId e = EntityId::fromBits(static_cast<u64>(entity));
    if (!there(ctx, e, what == 0 ? "net.get" : "net.input")) return 0;
    if (what == 4) {
        if (const CallbackValue* v = ctx.online ? ctx.online->given(e, name) : nullptr) ctx.taken = *v;
        return static_cast<i32>(ctx.taken.kind);
    }
    const auto* n = ctx.scene->get<scene::NetworkObject>(e);
    if (!n) return 0;
    for (const scene::ScriptProperty& p : n->values) {
        if (p.name != name) continue;
        switch (p.type) {
        case scene::ScriptValueType::Bool: ctx.taken.kind = Kind::Bool; ctx.taken.number = p.flag ? 1.0 : 0.0; break;
        case scene::ScriptValueType::String: ctx.taken.kind = Kind::String; ctx.taken.text = p.text; break;
        case scene::ScriptValueType::Vector: ctx.taken.kind = Kind::Vector; ctx.taken.vector = p.vector; break;
        default: ctx.taken.kind = Kind::Number; ctx.taken.number = p.number; break;
        }
    }
    return static_cast<i32>(ctx.taken.kind);
}
double net_taken_number(Context& ctx) { return ctx.taken.number; }
math::vec3 net_taken_vector(Context& ctx) { return ctx.taken.vector; }
std::string net_taken_text(Context& ctx) { return ctx.taken.text; }

} // namespace ayana::scripting::api
