#include "ayana/multiplayer/SharedScene.h"

#include "ayana/multiplayer/Values.h"
#include "ayana/net/Bytes.h"

#include "ayana/core/Log.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/Components.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ayana::net {

using scene::EntityId;
using scene::kNoEntity;
using scene::NetworkObject;
using scene::Transform;

namespace {

// From the host, but the last three.
enum Kind : u8 {
    kScene = 1, // this scene now
    kMade,      // objects, and all that's shared of them
    kWhole,     // that was everything
    kChanged,   // values, and where things came to rest
    kGone,
    kMoves,     // where things are; the only one that may get lost
    kOwn,       // to one player: where the host has their objects, and after which of their inputs. May get lost
    kReady,     // to the host: the scene is loaded
    kInputs,    // to the host: the last few steps' input. May get lost
    kSaid,      // both ways: the game's own
};

constexpr usize kPacket = 1100;          // what surely fits one packet: a part of the moves lost isn't all of them
constexpr usize kMessage = 32 * 1024;    // the others are cut into messages of about this
constexpr u32 kMovesEvery = 2;            // steps: 30 times a second
constexpr usize kInputsAgain = 8;         // steps' input in each message: this many messages in a row have to be lost
constexpr usize kMostWaiting = 12;        // steps' input the host keeps for a player: more only makes them late
constexpr usize kPlacesKept = 64;
constexpr float kPull = 0.15f;            // of what a player's object is off goes with each answer: 60 a second, so half in 4 steps
constexpr float kRestsAlike = 0.03f;     // two characters on the ground: the same height, as far as anyone can tell
constexpr float kFarOff = 3.0f;           // world units: further than this it's put right at once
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
void writeMove(Writer& w, const Transform& t, bool scaled, bool grounded) {
    const float q[4] = {t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w};
    int largest = 0;
    for (int i = 1; i < 4; ++i)
        if (std::abs(q[i]) > std::abs(q[largest])) largest = i;
    w.number<u8>(static_cast<u8>(largest | (scaled ? 4 : 0) | (grounded ? 8 : 0)));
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
bool readMove(Reader& r, Transform& t, bool& grounded) {
    const u8 head = r.number<u8>();
    if (head > 15) return false;
    grounded = (head & 8) != 0;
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

bool finite(math::vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
math::vec3 readVec3(Reader& r) {
    math::vec3 v;
    v.x = r.real();
    v.y = r.real();
    v.z = r.real();
    return v;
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
        // The others': where it was at the host's steps, the newest last.
        struct Place {
            double tick = 0.0;
            Transform at;
            bool grounded = false;
        };
        std::deque<Place> places;
        bool body = false; // physics moves it at the host
    };
    // Someone else's computer, at the host.
    struct Viewer {
        bool ready = false;
        struct Input {
            u32 step = 0;
            Bytes bytes;
        };
        std::deque<Input> waiting; // for the steps to come
        Bytes input;               // this step's
        u32 newest = 0, done = 0;  // steps of theirs: heard of, and gone through
        bool started = false;
        bool fresh = false;        // the last step had an input of its own: where things are is after `done`
        int missed = 0;            // steps in a row without one
        int spare = 0, spareFor = 0; // the fewest that waited lately, over how many steps
        Bytes answer;              // for the next message
    };
    // This player's own objects after a step of theirs.
    struct Ahead {
        u32 step = 0;
        struct One {
            u32 id = 0;
            math::vec3 position, velocity;
        };
        std::vector<One> objects;
    };

    Session& session;
    scene::Scene& scene;
    Hooks hooks;
    std::string path;
    u32 epoch = 0; // which scene: goes up with each load, and what's about another is ignored
    u32 tick = 0, lastMoves = 0;
    u32 nextId = 1;
    bool whole = false; // someone who joined: all of it has come
    bool wanted = false; // ... and the host's scene isn't loaded yet
    std::unordered_map<u32, Object> objects;
    std::unordered_map<EntityId, u32> ids;
    std::unordered_map<PlayerId, Viewer> viewers; // the host's: the others
    bool stepped = false; // since the last send()
    // Of someone who joined.
    u32 step = 0;                   // their own steps
    std::deque<Viewer::Input> said; // inputs, the newest last
    std::deque<Ahead> ahead;
    Bytes input;                    // this step's; at the host its own player's
    struct Answer {
        u32 step = 0;
        struct One {
            u32 id = 0;
            math::vec3 position;
            math::quat rotation;
            math::vec3 velocity;
            bool grounded = false;
        };
        std::vector<One> objects;
    };
    std::optional<Answer> answer; // to be applied at the next step
    float error = 0.0f;
    double hostNow = 0.0, late = 0.0, shown = 0.0; // in the host's steps: now, by how much what's heard is late at worst, and what's shown
    std::deque<Event> events;
    std::vector<std::pair<PlayerId, Bytes>> toSay; // at the end of the frame
    std::deque<std::pair<PlayerId, Bytes>> heardSaid;
    Traffic traffic;

    Impl(Session& s, scene::Scene& sc, Hooks h) : session(s), scene(sc), hooks(std::move(h)) {}

    void say(PlayerId to, const Writer& w, Delivery how = Delivery::Sure) {
        session.send(to, w.data(), how);
        ++traffic.messages;
        traffic.bytesOut += w.size();
    }
    void tell(const Writer& w, Delivery how = Delivery::Sure) {
        for (const auto& [player, v] : viewers)
            if (v.ready) say(player, w, how);
    }
    void forget() {
        objects.clear();
        ids.clear();
        whole = false;
        ahead.clear();
        answer.reset();
        hostNow = late = shown = 0.0;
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
        viewers[player].ready = false;
        Writer w;
        w.number<u8>(kScene);
        w.number(epoch);
        w.text(path);
        say(player, w);
    }

    void sendChanges() {
        if (!std::exchange(stepped, false)) ++tick; // a game that stands still, or has no steps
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
            if (n->movement && (tick - lastMoves >= kMovesEvery || (bits & kPlace))) {
                const bool moves = !samePlace(now, o.place);
                if (!moves && o.moving) bits |= kPlace; // it came to rest: this one surely arrives, and exactly
                o.moving = moves && !(bits & kPlace);
                o.place = now;
                if (o.moving) {
                    moved.count(id);
                    moved.number(o.seats);
                    writeMove(moved, now, now.scale != o.scale, groundedOf(o.entity));
                    if (++nMoved; moved.size() >= kPacket) flush(kMoves, moved, nMoved);
                }
            } else if (!n->movement && (bits & kPlace)) {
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
        if (tick - lastMoves >= kMovesEvery) lastMoves = tick;
        for (auto& [player, v] : viewers) {
            if (v.answer.empty()) continue;
            Writer w;
            w.number<u8>(kOwn);
            w.number(epoch);
            w.bytes(std::exchange(v.answer, {}));
            say(player, w, Delivery::Latest);
        }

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
        i32& owns = scene.get<NetworkObject>(o->entity)->owner;
        if (std::exchange(owns, static_cast<i32>(owner)) != static_cast<i32>(owner)) o->places.clear();
        if (o->seats != seats) o->places.clear();
        o->seats = seats;
        follow(*o);
        const EntityId under = parent == Guid{} ? kNoEntity : scene.find(parent);
        if (scene.parent(o->entity) != under) scene.setParent(o->entity, under, kNoEntity, false);
        return true;
    }
    // At once.
    void put(EntityId e, const Transform& t) {
        scene.transform(e) = t;
        if (hooks.moved) hooks.moved(e);
    }
    // This player's to move, ahead of the host. What physics pushes around isn't: nobody can tell here what else pushes it.
    bool own(const Object& o) const {
        const NetworkObject& n = *scene.get<NetworkObject>(o.entity);
        return n.movement && !o.body && n.owner == static_cast<i32>(session.self());
    }
    // Where it was at a step of the host's. Shown when its time comes, but the first and what others don't move.
    void place(Object& o, const Transform& t, bool grounded, u32 at) {
        if (own(o) && !o.places.empty()) return; // it's ahead of this; kOwn puts it right
        const double when = at;
        if (o.places.empty()) put(o.entity, t);
        if (!o.places.empty() && when <= o.places.back().tick) return; // it came late: something newer is known
        // It stood still until just before.
        if (!o.places.empty() && when - o.places.back().tick > 10.0) {
            Object::Place stood = o.places.back();
            stood.tick = when - kMovesEvery;
            o.places.push_back(stood);
        }
        o.places.push_back({when, t, grounded});
        if (o.places.size() > kPlacesKept) o.places.pop_front();
    }
    void heard(u32 at) {
        const double t = at;
        if (hostNow == 0.0 || t > hostNow || hostNow - t > 120.0) hostNow = t; // the quickest so far is the best guess of the host's now
        else late = std::max(late, hostNow - t);
        tick = std::max(tick, at);
    }
    // What others move: between two places that are known, a little behind the host.
    void show(float dt) {
        if (session.state() != State::Joined || hostNow == 0.0) return;
        const double passed = static_cast<double>(dt) * 60.0;
        hostNow += passed * 0.999; // a hair slow: a later, quicker message puts it right
        late -= late * std::min(passed * 0.005, 1.0);
        const double aim = hostNow - std::clamp(2.0 * kMovesEvery + late * 1.2, 0.0, 30.0);
        if (shown == 0.0 || std::abs(aim - shown) > 30.0) shown = aim;
        else shown += passed + std::clamp((aim - shown) * 0.05, -passed * 0.5, passed * 0.5);
        for (auto& [id, o] : objects) {
            if (o.places.empty() || !object(id) || own(o)) continue;
            while (o.places.size() > 1 && o.places[1].tick <= shown) o.places.pop_front();
            const Object::Place& a = o.places.front();
            Transform t = a.at;
            math::vec3 velocity{};
            if (o.places.size() > 1 && shown > a.tick) {
                const Object::Place& b = o.places[1];
                const double span = b.tick - a.tick;
                const float part = static_cast<float>(std::clamp((shown - a.tick) / span, 0.0, 1.0));
                const math::vec3 way = b.at.position - a.at.position;
                if (math::length(way) < 2.0f * static_cast<float>(span)) { // faster than 120 units a second it was put there
                    t.position = a.at.position + way * part;
                    t.rotation = math::slerp(a.at.rotation, b.at.rotation, part);
                    t.scale = a.at.scale + (b.at.scale - a.at.scale) * part;
                    velocity = way * static_cast<float>(60.0 / span);
                }
            }
            if (auto* c = scene.get<scene::CharacterController3D>(o.entity)) {
                c->velocity = velocity;
                c->onGround = a.grounded;
            }
            if (auto* c = scene.get<scene::CharacterController2D>(o.entity)) {
                c->velocity = {velocity.x, velocity.y};
                c->onGround = a.grounded;
            }
            if (!samePlace(t, scene.transform(o.entity))) put(o.entity, t);
        }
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
    void calm(Object& o) {
        const bool character = scene.has<scene::CharacterController2D>(o.entity) || scene.has<scene::CharacterController3D>(o.entity);
        const auto still = [&](auto* b) {
            if (!b) return;
            o.body = o.body || (b->type == physics::BodyType::Dynamic && !character);
            b->type = physics::BodyType::Kinematic;
        };
        still(scene.get<scene::RigidBody2D>(o.entity));
        still(scene.get<scene::RigidBody3D>(o.entity));
    }
    void follow(const Object& o) {
        const bool led = !own(o);
        if (auto* c = scene.get<scene::CharacterController2D>(o.entity)) c->led = led;
        if (auto* c = scene.get<scene::CharacterController3D>(o.entity)) c->led = led;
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
                calm(*o);
            }
            if (!readSeat(r, o)) return false;
            Transform t;
            if (!readPlace(r, t)) return false;
            if (o) place(*o, t, false, at);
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
        if (r.ok()) heard(at);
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
                if (o && (bits & kSeat) && o->places.empty()) put(o->entity, t); // under another parent
                if (o) place(*o, t, groundedOf(o->entity), at);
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
        const u64 n = r.count();
        if (r.ok()) heard(at);
        for (u64 i = 0; r.ok() && i < n; ++i) {
            Object* o = object(r.count());
            const u8 seats = r.number<u8>();
            Transform t = !o ? Transform{} : o->places.empty() ? scene.transform(o->entity) : o->places.back().at;
            bool grounded = false;
            if (!readMove(r, t, grounded)) return false;
            if (o && o->seats == seats) place(*o, t, grounded, at);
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
            tick = step = 0;
            said.clear();
            wanted = true;
            hooks.load(where);
            return true;
        }
        if (of != epoch || wanted) return kind == kMoves || kind == kOwn; // the host waits for us: only what may come late can be about the scene before
        switch (kind) {
        case kMade: return readMade(r);
        case kWhole:
            if (!whole) removeRest();
            whole = true;
            return r.done();
        case kChanged: return readChanged(r);
        case kGone: return readGone(r);
        case kMoves: return readMoves(r);
        case kOwn: return readOwn(r);
        case kSaid: heardSaid.emplace_back(kHost, Bytes(bytes.begin() + 5, bytes.end())); return true;
        default: return false;
        }
    }

    // --- Steps: a player's input, and what came of it ---

    math::vec3 velocityOf(EntityId e) const {
        if (const auto* c = scene.get<scene::CharacterController3D>(e)) return c->velocity;
        if (const auto* c = scene.get<scene::CharacterController2D>(e)) return {c->velocity.x, c->velocity.y, 0.0f};
        return {};
    }
    void setVelocity(EntityId e, math::vec3 v) {
        if (auto* c = scene.get<scene::CharacterController3D>(e)) c->velocity = v;
        if (auto* c = scene.get<scene::CharacterController2D>(e)) c->velocity = {v.x, v.y};
    }
    bool groundedOf(EntityId e) const {
        if (const auto* c = scene.get<scene::CharacterController3D>(e)) return c->onGround;
        if (const auto* c = scene.get<scene::CharacterController2D>(e)) return c->onGround;
        return false;
    }

    // The host, before a step: what the last one came to is each player's answer, and the next input is taken.
    void hostStep() {
        ++tick;
        stepped = true;
        input = hooks.input ? hooks.input() : Bytes{};
        for (auto& [player, v] : viewers) {
            if (!v.ready) continue;
            if (v.fresh) {
                Writer w;
                w.number(v.done);
                u64 n = 0;
                Writer all;
                for (const auto& [id, o] : objects) {
                    if (!scene.exists(o.entity)) continue;
                    const NetworkObject* net = scene.get<NetworkObject>(o.entity);
                    if (!net || !net->movement || net->owner != static_cast<i32>(player)) continue;
                    const Transform& t = scene.transform(o.entity);
                    const math::vec3 velocity = velocityOf(o.entity);
                    all.count(id);
                    for (const float f : {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w, velocity.x, velocity.y, velocity.z})
                        all.real(f);
                    all.number<u8>(groundedOf(o.entity) ? 1 : 0);
                    if (++n; all.size() > kPacket - 64) break; // nobody steers that many
                }
                w.count(n);
                w.bytes(all.data());
                if (n > 0) v.answer = w.data();
            }
            takeInput(v);
        }
    }

    void takeInput(Viewer& v) {
        v.fresh = false;
        if (!v.started) { // two in hand before the first: the next ones needn't be in time to the step
            if (v.waiting.size() < 2) return;
            v.started = true;
        }
        // Too many in hand only make the player late: the ones they can spare go, one at a time.
        v.spare = v.spareFor == 0 ? static_cast<int>(v.waiting.size()) : std::min(v.spare, static_cast<int>(v.waiting.size()));
        if (++v.spareFor >= 60) {
            if (v.spare > 3) skipInput(v);
            v.spareFor = 0;
        }
        while (v.waiting.size() > kMostWaiting) skipInput(v);
        if (v.waiting.empty()) { // late or lost: they likely still hold what they held, but not forever
            if (++v.missed > 15) v.input.clear();
            return;
        }
        // Steps went by without theirs. A few of these are in hand from now on; the rest have been gone through in a way.
        while (v.missed > 2 && v.waiting.size() > 1) {
            skipInput(v);
            --v.missed;
        }
        v.missed = 0;
        v.input = std::move(v.waiting.front().bytes);
        v.done = v.waiting.front().step;
        v.waiting.pop_front();
        v.fresh = true;
    }
    static void skipInput(Viewer& v) {
        v.done = v.waiting.front().step;
        v.waiting.pop_front();
    }

    bool readInputs(Reader& r, Viewer& v) {
        const u32 last = r.number<u32>();
        const u64 n = r.count();
        if (!r.ok() || n == 0 || n > kInputsAgain || last < n) return false;
        for (u64 i = 0; i < n; ++i) { // the oldest first
            std::span<const u8> blob;
            if (!readBlob(r, blob) || blob.size() > kMostInput) return false;
            const u32 of = last - static_cast<u32>(n - 1 - i);
            if (of <= v.newest) continue; // said before
            if (v.newest != 0 && of - v.newest > 600) return false; // ten seconds at once
            v.newest = of;
            v.waiting.push_back({of, {blob.begin(), blob.end()}});
        }
        while (v.waiting.size() > 4 * kMostWaiting) skipInput(v);
        return r.done();
    }

    // Someone who joined, before a step.
    void joinedStep() {
        if (!whole) return;
        if (step > 0) { // what the last one came to
            Ahead a;
            a.step = step;
            for (const auto& [id, o] : objects)
                if (object(id) && own(o)) a.objects.push_back({id, scene.transform(o.entity).position, velocityOf(o.entity)});
            ahead.push_back(std::move(a));
            if (ahead.size() > 240) ahead.pop_front(); // four seconds without an answer
        }
        if (answer) obey(*std::exchange(answer, std::nullopt));
        ++step;
        stepped = true;
        input = hooks.input ? hooks.input() : Bytes{};
        if (input.size() > kMostInput) input.clear();
        said.push_back({step, input});
        if (said.size() > kInputsAgain) said.pop_front();
    }

    // The host's answer is about a step that's long over here. What was off then is still off now, so that's what is put right: a part
    // with each answer, which nobody sees. No step is run again: scripts would do twice what they do once.
    void obey(const Answer& a) {
        while (!ahead.empty() && ahead.front().step < a.step) ahead.pop_front();
        if (ahead.empty() || ahead.front().step != a.step) return;
        error = 0.0f;
        for (const Answer::One& told : a.objects) {
            Object* o = object(told.id);
            const auto was = std::ranges::find(ahead.front().objects, told.id, &Ahead::One::id);
            if (!o || !own(*o) || was == ahead.front().objects.end()) continue;
            math::vec3 off = told.position - was->position, faster = told.velocity - was->velocity;
            // Two computers never land in the very same step. A fall that the host has ended is none to put right: it ends here as well, or
            // has, and a push up now would only lift the character off the ground again. Nor do they rest at the very same height.
            const bool standing = groundedOf(o->entity);
            if ((told.grounded && was->velocity.y <= 0.0f) || (standing && told.velocity.y <= 0.0f)) faster.y = 0.0f;
            if (told.grounded && standing && std::abs(off.y) < kRestsAlike) off.y = 0.0f;
            const float far = math::length(off);
            error = std::max(error, far);
            Transform now = scene.transform(o->entity);
            const math::vec3 by = far > kFarOff ? off : far > 1e-4f ? off * kPull : math::vec3{};
            if (far > kFarOff) now.rotation = told.rotation;
            if (by != math::vec3{}) {
                now.position = now.position + by;
                put(o->entity, now);
            }
            const bool pushed = math::length(faster) > 1e-2f;
            if (pushed) setVelocity(o->entity, velocityOf(o->entity) + faster);
            for (Ahead& later : ahead)
                for (Ahead::One& one : later.objects)
                    if (one.id == told.id) {
                        one.position = one.position + by;
                        if (pushed) one.velocity = one.velocity + faster;
                    }
        }
    }

    bool readOwn(Reader& r) {
        Answer a;
        a.step = r.number<u32>();
        const u64 n = r.count();
        for (u64 i = 0; r.ok() && i < n; ++i) {
            const u64 id = r.count();
            Answer::One one;
            one.position = readVec3(r);
            const math::vec3 turn = readVec3(r);
            one.rotation = {turn.x, turn.y, turn.z, r.real()};
            one.velocity = readVec3(r);
            one.grounded = r.number<u8>() != 0;
            if (!r.ok() || id > ~u32{0} || !finite(one.position) || !finite(turn) || !std::isfinite(one.rotation.w) || !finite(one.velocity)) return false;
            one.id = static_cast<u32>(id);
            a.objects.push_back(one);
        }
        if (!r.done()) return false;
        if (!answer || a.step > answer->step) answer = std::move(a);
        return true;
    }

    void sendInputs() {
        if (!whole || said.empty() || !std::exchange(stepped, false)) return;
        Writer w;
        w.number<u8>(kInputs);
        w.number(epoch);
        w.number(said.back().step);
        w.count(said.size());
        for (const Viewer::Input& i : said) {
            w.count(i.bytes.size());
            w.bytes(i.bytes);
        }
        say(kHost, w, Delivery::Latest);
    }

    bool hearPlayer(PlayerId from, std::span<const u8> bytes) {
        Reader r(bytes);
        const u8 kind = r.number<u8>();
        const u32 of = r.number<u32>();
        Viewer& v = viewers[from];
        if (r.ok() && kind == kInputs) return of != epoch || !v.ready || readInputs(r, v);
        if (r.ok() && kind == kSaid) {
            if (of == epoch && v.ready) heardSaid.emplace_back(from, Bytes(bytes.begin() + 5, bytes.end()));
            return true;
        }
        if (kind != kReady || !r.done()) return false;
        if (of != epoch || v.ready) return true; // of the scene before: another one is on its way
        v = {};
        v.ready = true;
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

void SharedScene::receive(float dt) {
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
        m->traffic.bytesIn += message.bytes.size();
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
    m->show(dt);
}

void SharedScene::beginStep() {
    if (m->session.hosting()) m->hostStep();
    else if (m->session.state() == State::Joined) m->joinedStep();
}

void SharedScene::send() {
    if (m->session.hosting() && m->epoch > 0) m->sendChanges();
    else if (m->session.state() == State::Joined) m->sendInputs();
    for (const auto& [to, bytes] : std::exchange(m->toSay, {})) {
        Writer w;
        w.number<u8>(kSaid);
        w.number(m->epoch);
        w.bytes(bytes);
        if (!m->session.hosting()) {
            if (m->whole) m->say(kHost, w);
        } else if (to == kNobody) {
            m->tell(w);
        } else if (const auto at = m->viewers.find(to); at != m->viewers.end() && at->second.ready) {
            m->say(to, w);
        }
    }
}

bool SharedScene::shares(EntityId e) const { return m->ids.contains(e); }

void SharedScene::say(std::span<const u8> bytes, PlayerId to) {
    if (m->session.online()) m->toSay.emplace_back(to, Bytes(bytes.begin(), bytes.end()));
}

bool SharedScene::nextSaid(PlayerId& from, std::vector<u8>& bytes) {
    if (m->heardSaid.empty()) return false;
    from = m->heardSaid.front().first;
    bytes = std::move(m->heardSaid.front().second);
    m->heardSaid.pop_front();
    return true;
}

std::span<const u8> SharedScene::inputOf(PlayerId player) const {
    if (player == (m->session.hosting() ? kHost : m->session.self())) return m->input;
    const auto at = m->viewers.find(player);
    return at != m->viewers.end() ? std::span<const u8>(at->second.input) : std::span<const u8>{};
}

float SharedScene::lastError() const { return m->error; }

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
