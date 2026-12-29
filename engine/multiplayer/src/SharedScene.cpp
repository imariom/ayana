#include "ayana/multiplayer/SharedScene.h"

#include "ayana/multiplayer/Values.h"
#include "ayana/net/Bytes.h"

#include "ayana/core/Log.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/Components.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ayana::net {

using scene::EntityId;
using scene::kNoEntity;
using scene::NetworkObject;
using scene::Transform;

namespace {

// From the host, but the last.
enum Kind : u8 {
    kScene = 1, // this scene now
    kMade,      // objects, and all that's shared of them
    kWhole,     // that was everything
    kChanged,   // values, and where things came to rest
    kGone,
    kMoves,     // where things are; the only one that may get lost
    kReady,     // to the host: the scene is loaded
};

constexpr usize kPacket = 1100;          // what surely fits one packet: a part of the moves lost isn't all of them
constexpr usize kMessage = 32 * 1024;    // the others are cut into messages of about this
constexpr usize kMostParts = 60, kLongestName = 256, kLongestPath = 1024;

// Of what changed, one bit each. The object's own parts follow.
enum Bits : u64 { kSeat = 1, kPlace = 2, kValues = 4 };
constexpr int kFirstPart = 3;

using Bytes = std::vector<u8>;

void writeGuid(Writer& w, const Guid& g) {
    w.number(g.hi);
    w.number(g.lo);
}
Guid readGuid(Reader& r) {
    Guid g;
    g.hi = r.number<u64>();
    g.lo = r.number<u64>();
    return g;
}

void writePlace(Writer& w, const Transform& t) {
    for (const float f : {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w, t.scale.x, t.scale.y, t.scale.z})
        w.real(f);
}
bool readPlace(Reader& r, Transform& t) {
    float f[10];
    for (float& x : f) {
        x = r.real();
        if (!std::isfinite(x)) return false;
    }
    t.position = {f[0], f[1], f[2]};
    t.rotation = {f[3], f[4], f[5], f[6]};
    t.scale = {f[7], f[8], f[9]};
    return r.ok();
}
bool samePlace(const Transform& a, const Transform& b) {
    return a.position == b.position && a.scale == b.scale && a.rotation.x == b.rotation.x && a.rotation.y == b.rotation.y &&
           a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w;
}

// On the way, a place is smaller: the turn in 3 numbers of 2 bytes (the largest of the 4 follows from the others), and the scale only
// when it isn't as it was at the last rest.
void writeMove(Writer& w, const Transform& t, bool scaled) {
    const float q[4] = {t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w};
    int largest = 0;
    for (int i = 1; i < 4; ++i)
        if (std::abs(q[i]) > std::abs(q[largest])) largest = i;
    w.number<u8>(static_cast<u8>(largest | (scaled ? 4 : 0)));
    w.real(t.position.x);
    w.real(t.position.y);
    w.real(t.position.z);
    for (int i = 0; i < 4; ++i) {
        if (i == largest) continue;
        const float v = std::clamp((q[largest] < 0.0f ? -q[i] : q[i]) * 1.41421356f, -1.0f, 1.0f); // none of these is over 1/√2
        w.number(static_cast<u16>(std::lround(v * 32767.0f) + 32767));
    }
    if (scaled) {
        w.real(t.scale.x);
        w.real(t.scale.y);
        w.real(t.scale.z);
    }
}
bool readMove(Reader& r, Transform& t) {
    const u8 head = r.number<u8>();
    if (head > 7) return false;
    t.position.x = r.real();
    t.position.y = r.real();
    t.position.z = r.real();
    float q[4], rest = 1.0f;
    const int largest = head & 3;
    for (int i = 0; i < 4; ++i) {
        if (i == largest) continue;
        q[i] = (static_cast<float>(r.number<u16>()) - 32767.0f) / 32767.0f * 0.70710678f;
        rest -= q[i] * q[i];
    }
    q[largest] = std::sqrt(std::max(rest, 0.0f));
    t.rotation = {q[0], q[1], q[2], q[3]};
    if (head & 4) {
        t.scale.x = r.real();
        t.scale.y = r.real();
        t.scale.z = r.real();
    }
    return r.ok() && std::isfinite(t.position.x) && std::isfinite(t.position.y) && std::isfinite(t.position.z) && std::isfinite(t.scale.x) &&
           std::isfinite(t.scale.y) && std::isfinite(t.scale.z);
}

const reflect::TypeDesc& valuesType() { return reflect::describe<std::vector<scene::ScriptProperty>>(); }

} // namespace

struct SharedScene::Impl {
    struct Part {
        std::string name;
        SharedPart part;
        Bytes last; // the host's: as the others have it
    };
    struct Object {
        u32 id = 0;
        EntityId entity = kNoEntity;
        Guid guid;
        std::vector<Part> parts;
        // The host's: what the others have been told.
        std::string prefab;
        Bytes seat, values;
        Transform place;    // the last one sent
        math::vec3 scale{}; // at the last rest
        bool moving = false;
        // Both: goes up when the parent changes. A move from before is about another place.
        u8 seats = 0;
        u32 heard = 0; // the others': the step of the last place
    };

    Session& session;
    scene::Scene& scene;
    Hooks hooks;
    std::string path;
    u32 epoch = 0; // which scene: goes up with each load, and what's about another is ignored
    u32 tick = 0;
    u32 nextId = 1;
    bool whole = false; // someone who joined: all of it has come
    bool wanted = false; // ... and the host's scene isn't loaded yet
    std::unordered_map<u32, Object> objects;
    std::unordered_map<EntityId, u32> ids;
    std::unordered_map<PlayerId, bool> viewers; // the host's: who has the scene loaded
    std::unordered_set<EntityId> warned;
    std::deque<Event> events;
    Traffic traffic;

    Impl(Session& s, scene::Scene& sc, Hooks h) : session(s), scene(sc), hooks(std::move(h)) {}

    void say(PlayerId to, const Writer& w, Delivery how = Delivery::Sure) {
        session.send(to, w.data(), how);
        ++traffic.messages;
        traffic.bytes += w.size();
    }
    void tell(const Writer& w, Delivery how = Delivery::Sure) {
        for (const auto& [player, ready] : viewers)
            if (ready) say(player, w, how);
    }
    void forget() {
        objects.clear();
        ids.clear();
        warned.clear();
        whole = false;
    }

    // --- The host ---

    Bytes seatOf(const Object& o) {
        Writer w;
        w.number<u8>(scene.info(o.entity).active);
        w.number(static_cast<u32>(scene.get<NetworkObject>(o.entity)->owner));
        const EntityId parent = scene.parent(o.entity);
        writeGuid(w, parent == kNoEntity ? Guid{} : scene.guid(parent));
        w.number(o.seats);
        return w.data();
    }
    Bytes valuesOf(const Object& o) {
        Writer w;
        writeValue(w, scene, valuesType(), &scene.get<NetworkObject>(o.entity)->values);
        return w.data();
    }
    Bytes partOf(const Object& o, const Part& p) {
        Writer w;
        p.part.write(w, scene, o.entity);
        return w.data();
    }

    // What's in the scene and wasn't told about yet, parents first.
    std::vector<u32> findNew() {
        std::vector<std::pair<int, EntityId>> found;
        scene.world().view<NetworkObject>().each([&](EntityId e, NetworkObject&) {
            if (ids.contains(e)) return;
            int depth = 0;
            for (EntityId p = scene.parent(e); p != kNoEntity; p = scene.parent(p)) ++depth;
            found.emplace_back(depth, e);
        });
        std::ranges::stable_sort(found, {}, &std::pair<int, EntityId>::first);
        std::vector<u32> made;
        for (const auto& [depth, e] : found) {
            Object o;
            o.id = nextId++;
            o.entity = e;
            o.guid = scene.guid(e);
            // An object of a prefab can be made again from it; its parts come with it. One that was in the scene is there already.
            if (const auto* link = scene.get<scene::PrefabLink>(e); link && link->instance == o.guid) o.prefab = link->prefab;
            const NetworkObject& n = *scene.get<NetworkObject>(e);
            for (const std::string& name : n.shared) {
                const SharedPart part = sharedPart(name);
                if (!part || o.parts.size() == kMostParts) {
                    log::warn("{}: its Network Object can't share \"{}\"", scene.name(e), name);
                    continue;
                }
                o.parts.push_back({name, part, {}});
                o.parts.back().last = partOf(o, o.parts.back());
            }
            o.seat = seatOf(o);
            o.values = valuesOf(o);
            o.place = scene.transform(e);
            o.scale = o.place.scale;
            ids[e] = o.id;
            made.push_back(o.id);
            objects[o.id] = std::move(o);
        }
        return made;
    }

    // As they were last told, so that the changes after it fit; only the place is today's.
    void tellMade(const std::vector<u32>& which, PlayerId only = kNobody) {
        for (usize at = 0; at < which.size();) {
            Writer body;
            u64 n = 0;
            for (; at < which.size() && body.size() < kMessage; ++at, ++n) {
                const Object& o = objects.at(which[at]);
                body.count(o.id);
                writeGuid(body, o.guid);
                body.text(o.prefab);
                body.bytes(o.seat);
                writePlace(body, o.place);
                body.count(o.values.size());
                body.bytes(o.values);
                body.count(o.parts.size());
                for (const Part& p : o.parts) {
                    body.text(p.name);
                    body.count(p.last.size());
                    body.bytes(p.last);
                }
            }
            Writer w;
            w.number<u8>(kMade);
            w.number(epoch);
            w.number(tick);
            w.count(n);
            w.bytes(body.data());
            if (only != kNobody) say(only, w);
            else tell(w);
        }
    }

    void tellAll(PlayerId player) {
        std::vector<u32> all;
        for (const auto& [id, o] : objects) all.push_back(id);
        std::ranges::sort(all); // as they came: parents first, and what hangs on what came later is put right by its seat
        tellMade(all, player);
        Writer w;
        w.number<u8>(kWhole);
        w.number(epoch);
        say(player, w);
    }

    void tellScene(PlayerId player) {
        viewers[player] = false;
        Writer w;
        w.number<u8>(kScene);
        w.number(epoch);
        w.text(path);
        say(player, w);
    }

    void sendChanges() {
        ++tick;
        std::vector<u32> gone;
        for (const auto& [id, o] : objects)
            if (!scene.exists(o.entity) || !scene.has<NetworkObject>(o.entity)) gone.push_back(id);
        const std::vector<u32> made = findNew();
        tellMade(made);
        const std::unordered_set<u32> isNew(made.begin(), made.end());

        Writer changed, moved;
        u64 nChanged = 0, nMoved = 0;
        const auto flush = [&](Kind kind, Writer& body, u64& n) {
            if (n == 0) return;
            Writer w;
            w.number<u8>(kind);
            w.number(epoch);
            w.number(tick);
            w.count(n);
            w.bytes(body.data());
            tell(w, kind == kMoves ? Delivery::Latest : Delivery::Sure);
            body.clear();
            n = 0;
        };
        for (auto& [id, o] : objects) {
            if (isNew.contains(id) || !scene.exists(o.entity)) continue;
            const NetworkObject* n = scene.get<NetworkObject>(o.entity);
            if (!n) continue;
            u64 bits = 0;
            const Transform& now = scene.transform(o.entity);
            Bytes seat = seatOf(o);
            if (seat != o.seat) {
                // The parent is in bytes 5 to 20. Under another one the same place is elsewhere.
                if (!std::equal(seat.begin() + 5, seat.begin() + 21, o.seat.begin() + 5)) {
                    ++o.seats;
                    seat = seatOf(o);
                }
                o.seat = std::move(seat);
                bits |= kSeat | kPlace;
            }
            if (Bytes v = valuesOf(o); v != o.values) {
                o.values = std::move(v);
                bits |= kValues;
            }
            for (usize i = 0; i < o.parts.size(); ++i)
                if (Bytes b = partOf(o, o.parts[i]); b != o.parts[i].last) {
                    o.parts[i].last = std::move(b);
                    bits |= u64{1} << (kFirstPart + i);
                }
            if (n->movement) {
                const bool moves = !samePlace(now, o.place);
                if (!moves && o.moving) bits |= kPlace; // it came to rest: this one surely arrives, and exactly
                o.moving = moves && !(bits & kPlace);
                o.place = now;
                if (o.moving) {
                    moved.count(id);
                    moved.number(o.seats);
                    writeMove(moved, now, now.scale != o.scale);
                    if (++nMoved; moved.size() >= kPacket) flush(kMoves, moved, nMoved);
                }
            } else if (bits & kPlace) {
                o.place = now;
            }
            if (!bits) continue;
            changed.count(id);
            changed.count(bits);
            if (bits & kSeat) changed.bytes(o.seat);
            if (bits & kPlace) {
                writePlace(changed, now);
                o.scale = now.scale;
            }
            const auto blob = [&](const Bytes& b) {
                changed.count(b.size());
                changed.bytes(b);
            };
            if (bits & kValues) blob(o.values);
            for (usize i = 0; i < o.parts.size(); ++i)
                if (bits & (u64{1} << (kFirstPart + i))) blob(o.parts[i].last);
            if (++nChanged; changed.size() >= kMessage) flush(kChanged, changed, nChanged);
        }
        flush(kChanged, changed, nChanged);
        flush(kMoves, moved, nMoved);

        if (gone.empty()) return;
        Writer w;
        w.number<u8>(kGone);
        w.number(epoch);
        w.count(gone.size());
        for (const u32 id : gone) {
            w.count(id);
            ids.erase(objects.at(id).entity);
            objects.erase(id);
        }
        tell(w);
    }

    void playerLeft(PlayerId player) {
        viewers.erase(player);
        std::vector<EntityId> theirs;
        scene.world().view<NetworkObject>().each([&](EntityId e, NetworkObject& n) {
            if (n.owner == static_cast<i32>(player)) theirs.push_back(e);
        });
        for (const EntityId e : theirs) {
            NetworkObject* n = scene.exists(e) ? scene.get<NetworkObject>(e) : nullptr; // it may have gone with another
            if (!n) continue;
            n->owner = kHost;
            if (n->ownerLeft == scene::OwnerLeft::Remove) hooks.remove(e);
        }
    }

    // --- Someone who joined ---

    Object* object(u64 id) {
        const auto at = id <= ~u32{0} ? objects.find(static_cast<u32>(id)) : objects.end();
        return at != objects.end() && scene.exists(at->second.entity) && scene.has<NetworkObject>(at->second.entity) ? &at->second : nullptr;
    }

    bool readSeat(Reader& r, Object* o) {
        const u8 active = r.number<u8>();
        const u32 owner = r.number<u32>();
        const Guid parent = readGuid(r);
        const u8 seats = r.number<u8>();
        if (!r.ok() || active > 1 || owner > 0x7fffffffu) return false;
        if (!o) return true;
        scene.info(o->entity).active = active != 0;
        scene.get<NetworkObject>(o->entity)->owner = static_cast<i32>(owner);
        o->seats = seats;
        const EntityId under = parent == Guid{} ? kNoEntity : scene.find(parent);
        if (scene.parent(o->entity) != under) scene.setParent(o->entity, under, kNoEntity, false);
        return true;
    }
    void place(Object& o, const Transform& t, u32 at) {
        o.heard = at;
        scene.transform(o.entity) = t;
        if (hooks.moved) hooks.moved(o.entity);
    }
    // Something with its length in front: who doesn't have the object, or the part, can pass over it.
    static bool readBlob(Reader& r, std::span<const u8>& out) {
        const u64 n = r.count();
        if (!r.ok() || n > r.left()) return false;
        out = r.bytes(static_cast<usize>(n));
        return true;
    }
    bool readValues(Reader& r, Object* o) {
        std::span<const u8> blob;
        if (!readBlob(r, blob)) return false;
        if (!o) return true;
        std::vector<scene::ScriptProperty> values;
        Reader in(blob);
        if (!readValue(in, scene, valuesType(), &values) || !in.done()) return false;
        scene.get<NetworkObject>(o->entity)->values = std::move(values);
        return true;
    }
    bool readPart(Reader& r, Object* o, const Part* p) {
        std::span<const u8> blob;
        if (!readBlob(r, blob)) return false;
        if (!o || !p || !p->part) return true;
        Reader in(blob);
        return p->part.read(in, scene, o->entity);
    }

    // It's the host's to move: here it only goes where it's told.
    void calm(EntityId e) {
        if (auto* b = scene.get<scene::RigidBody2D>(e)) b->type = physics::BodyType::Kinematic;
        if (auto* b = scene.get<scene::RigidBody3D>(e)) b->type = physics::BodyType::Kinematic;
    }

    bool readMade(Reader& r) {
        const u32 at = r.number<u32>();
        const u64 n = r.count();
        for (u64 i = 0; r.ok() && i < n; ++i) {
            const u64 id = r.count();
            const Guid guid = readGuid(r);
            const std::string prefab = r.text(kLongestPath);
            if (!r.ok() || id == 0 || id > ~u32{0} || objects.contains(static_cast<u32>(id)) || guid == Guid{} || !safeAssetPath(prefab)) return false;
            EntityId e = scene.find(guid);
            if (e == kNoEntity && !prefab.empty()) e = hooks.make(prefab, guid);
            if (e == kNoEntity || !scene.has<NetworkObject>(e)) {
                log::warn("The host has an object that can't be made here: {}", prefab.empty() ? "it isn't in the scene, nor a prefab" : prefab);
                e = kNoEntity;
            }
            Object* o = nullptr;
            if (e != kNoEntity) {
                Object made;
                made.id = static_cast<u32>(id);
                made.entity = e;
                made.guid = guid;
                o = &(objects[made.id] = std::move(made));
                ids[e] = o->id;
                calm(e);
            }
            if (!readSeat(r, o)) return false;
            Transform t;
            if (!readPlace(r, t)) return false;
            if (o) place(*o, t, at);
            if (!readValues(r, o)) return false;
            const u64 parts = r.count();
            if (parts > kMostParts) return false;
            for (u64 k = 0; k < parts; ++k) {
                Part p;
                p.name = r.text(kLongestName);
                if (!r.ok()) return false;
                // Only what this copy of the object shares too: the host can't reach for anything else.
                if (o && std::ranges::find(scene.get<NetworkObject>(e)->shared, p.name) != scene.get<NetworkObject>(e)->shared.end())
                    p.part = sharedPart(p.name);
                if (!readPart(r, o, &p)) return false;
                if (o) o->parts.push_back(std::move(p));
            }
        }
        return r.done();
    }

    bool readChanged(Reader& r) {
        const u32 at = r.number<u32>();
        const u64 n = r.count();
        for (u64 i = 0; r.ok() && i < n; ++i) {
            const u64 id = r.count(), bits = r.count();
            Object* o = object(id);
            const auto known = objects.find(static_cast<u32>(id));
            if (!r.ok()) return false;
            if ((bits & kSeat) && !readSeat(r, o)) return false;
            if (bits & kPlace) {
                Transform t;
                if (!readPlace(r, t)) return false;
                if (o) place(*o, t, at);
            }
            if ((bits & kValues) && !readValues(r, o)) return false;
            for (u64 k = kFirstPart; k < 64; ++k) {
                if (!(bits & (u64{1} << k))) continue;
                const Part* p = known != objects.end() && k - kFirstPart < known->second.parts.size() ? &known->second.parts[k - kFirstPart] : nullptr;
                if (!readPart(r, o, p)) return false;
            }
        }
        return r.done();
    }

    bool readMoves(Reader& r) {
        const u32 at = r.number<u32>();
        tick = std::max(tick, at);
        const u64 n = r.count();
        for (u64 i = 0; r.ok() && i < n; ++i) {
            Object* o = object(r.count());
            const u8 seats = r.number<u8>();
            Transform t = o ? scene.transform(o->entity) : Transform{};
            if (!readMove(r, t)) return false;
            if (o && o->seats == seats && at > o->heard) place(*o, t, at); // an older one came later: it isn't there anymore
        }
        return r.done();
    }

    bool readGone(Reader& r) {
        const u64 n = r.count();
        for (u64 i = 0; r.ok() && i < n; ++i) {
            const u64 id = r.count();
            Object* o = object(id);
            const EntityId e = o ? o->entity : kNoEntity;
            if (id <= ~u32{0}) objects.erase(static_cast<u32>(id));
            if (e == kNoEntity) continue;
            ids.erase(e);
            hooks.remove(e);
        }
        return r.done();
    }

    // What this copy of the scene has and the host's hasn't anymore.
    void removeRest() {
        std::vector<EntityId> rest;
        scene.world().view<NetworkObject>().each([&](EntityId e, NetworkObject&) {
            if (!ids.contains(e)) rest.push_back(e);
        });
        for (const EntityId e : rest)
            if (scene.exists(e)) hooks.remove(e);
    }

    bool hearHost(std::span<const u8> bytes) {
        Reader r(bytes);
        const u8 kind = r.number<u8>();
        const u32 of = r.number<u32>();
        if (!r.ok()) return false;
        if (kind == kScene) {
            const std::string where = r.text(kLongestPath);
            if (!r.done() || !safeAssetPath(where)) return false;
            forget();
            epoch = of;
            tick = 0;
            wanted = true;
            hooks.load(where);
            return true;
        }
        if (of != epoch || wanted) return kind == kMoves; // the host waits for us: only a late move can be about the scene before
        switch (kind) {
        case kMade: return readMade(r);
        case kWhole:
            if (!whole) removeRest();
            whole = true;
            return r.done();
        case kChanged: return readChanged(r);
        case kGone: return readGone(r);
        case kMoves: return readMoves(r);
        default: return false;
        }
    }

    bool hearPlayer(PlayerId from, std::span<const u8> bytes) {
        Reader r(bytes);
        const u8 kind = r.number<u8>();
        const u32 of = r.number<u32>();
        if (kind != kReady || !r.done()) return false;
        bool& ready = viewers[from];
        if (of != epoch || ready) return true; // of the scene before: another one is on its way
        ready = true;
        tellAll(from);
        return true;
    }
};

SharedScene::SharedScene(Session& session, scene::Scene& scene, Hooks hooks) : m(std::make_unique<Impl>(session, scene, std::move(hooks))) {}
SharedScene::~SharedScene() = default;

void SharedScene::loaded(const std::string& path) {
    m->forget();
    if (m->session.state() == State::Joined) {
        if (!m->wanted) return; // its own idea: the host's is still to come
        m->wanted = false;
        Writer w;
        w.number<u8>(kReady);
        w.number(m->epoch);
        m->say(kHost, w);
        return;
    }
    m->path = path;
    ++m->epoch;
    if (!m->session.hosting()) return;
    m->findNew();
    for (const Player& p : m->session.players())
        if (p.id != m->session.self()) m->tellScene(p.id);
}

void SharedScene::receive() {
    m->session.poll();
    if (!m->session.hosting()) m->viewers.clear();
    // The events come first: who joined is known before what they say.
    Event e;
    while (m->session.nextEvent(e)) {
        if (m->session.hosting() && e.kind == Event::Kind::PlayerJoined && m->epoch > 0) m->tellScene(e.player);
        if (m->session.hosting() && e.kind == Event::Kind::PlayerLeft) m->playerLeft(e.player);
        m->events.push_back(std::move(e));
    }
    Message message;
    while (m->session.nextMessage(message)) {
        ++m->traffic.messages;
        m->traffic.bytes += message.bytes.size();
        if (m->session.hosting()) {
            if (m->session.player(message.from) && !m->hearPlayer(message.from, message.bytes)) {
                log::warn("Player {} sent something wrong", message.from);
                m->session.kick(message.from, "Something wrong was received");
            }
        } else if (!m->hearHost(message.bytes)) {
            log::error("The host sent something wrong");
            m->session.leave();
            m->events.push_back({Event::Kind::Ended, kNobody, "Something wrong was received from the host"});
            return;
        }
    }
}

void SharedScene::send() {
    if (m->session.hosting() && m->epoch > 0) m->sendChanges();
}

bool SharedScene::ready() const { return m->session.hosting() || (m->session.state() == State::Joined && m->whole); }
u32 SharedScene::tick() const { return m->tick; }

bool SharedScene::mine(EntityId e) const {
    const NetworkObject* n = m->scene.exists(e) ? m->scene.get<NetworkObject>(e) : nullptr;
    if (!n || !m->session.online()) return true;
    const PlayerId self = m->session.hosting() ? kHost : m->session.self();
    return n->owner == static_cast<i32>(self);
}

void SharedScene::setOwner(EntityId e, PlayerId owner) {
    if (NetworkObject* n = m->session.state() != State::Joined && m->scene.exists(e) ? m->scene.get<NetworkObject>(e) : nullptr)
        n->owner = static_cast<i32>(owner);
}

bool SharedScene::nextEvent(Event& out) {
    if (m->events.empty()) return false;
    out = std::move(m->events.front());
    m->events.pop_front();
    return true;
}

SharedScene::Traffic SharedScene::traffic() const {
    Traffic t = m->traffic;
    t.objects = m->objects.size();
    return t;
}

} // namespace ayana::net
