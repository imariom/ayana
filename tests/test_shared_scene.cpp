#include <ayana/multiplayer/SharedScene.h>
#include <ayana/multiplayer/Values.h>
#include <ayana/reflect/Registry.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Prefab.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <thread>

// Shared objects (TODO 7.1 b, D-399): scenes of one program that are kept alike over this computer's own network.

using namespace ayana;
using namespace ayana::net;
using namespace ayana::scene;

namespace {

std::map<std::string, Scene> prefabs() {
    Scene crate("crate");
    const EntityId root = crate.create("Crate");
    crate.set<NetworkObject>(root, {.shared = {"SpriteRenderer.color"}});
    crate.set<SpriteRenderer>(root);
    crate.create("Lid", root);
    std::map<std::string, Scene> all;
    all.emplace("Prefabs/crate.prefab", std::move(crate));
    return all;
}

Scene level() {
    Scene s("level");
    for (const char* name : {"Door", "Boss"}) {
        const EntityId e = s.create(name);
        s.set<NetworkObject>(e, {.shared = {"SpriteRenderer", "PointLight2D.no_such_field"}});
        s.set<SpriteRenderer>(e);
    }
    s.set<RigidBody2D>(s.create("Rock"));
    s.set<NetworkObject>(s.roots()[2]);
    s.create("Scenery");
    return s;
}

EntityId named(const Scene& s, std::string_view name) {
    for (const EntityId e : s.all())
        if (s.name(e) == name) return e;
    return kNoEntity;
}

void eachShared(const Scene& s, const std::function<void(EntityId, const NetworkObject&)>& f) {
    for (const EntityId e : s.all())
        if (const NetworkObject* n = s.get<NetworkObject>(e)) f(e, *n);
}

struct Computer {
    const std::map<std::string, Scene>& levels;
    std::map<std::string, Scene> files = prefabs();
    Session session;
    Scene scene;
    std::unique_ptr<SharedScene> shared;
    std::string toLoad;
    int removed = 0;

    explicit Computer(const std::map<std::string, Scene>& l) : levels(l) {
        shared = std::make_unique<SharedScene>(session, scene,
                                               SharedScene::Hooks{
                                                   .make = [this](const std::string& prefab, const Guid& guid) -> EntityId {
                                                       const auto at = files.find(prefab);
                                                       return at == files.end() ? kNoEntity : instantiatePrefab(scene, at->second, prefab, kNoEntity, guid);
                                                   },
                                                   .remove =
                                                       [this](EntityId e) {
                                                           scene.destroy(e);
                                                           ++removed;
                                                       },
                                                   .moved = {},
                                                   .load = [this](const std::string& path) { toLoad = path; },
                                               });
    }
    void load(const std::string& path) {
        scene = levels.at(path);
        shared->loaded(path);
    }
    EntityId make(const std::string& prefab) { return instantiatePrefab(scene, files.at(prefab), prefab, kNoEntity); }
    void frame() {
        shared->receive();
        if (!toLoad.empty()) load(std::exchange(toLoad, {})); // after a frame, as games do
        shared->send();
    }
};

struct Party {
    std::map<std::string, Scene> levels;
    Computer host{levels}, ann{levels}, ben{levels};
    Party() {
        levels.emplace("Scenes/one.scene", level());
        levels.emplace("Scenes/two.scene", level());
        std::string error;
        REQUIRE(host.session.host({.game = {"Test", "1"}, .port = 0}, error));
        host.load("Scenes/one.scene");
    }
    void join(Computer& c) {
        std::string error;
        REQUIRE(c.session.join({.game = {"Test", "1"}, .address = "127.0.0.1:" + std::to_string(host.session.port())}, error));
        REQUIRE(until([&] { return c.shared->ready(); }));
    }
    bool until(const std::function<bool()>& done, double seconds = 15.0) {
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < seconds) {
            for (Computer* c : {&host, &ann, &ben}) c->frame();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    }
    // Every shared object is in both, and the same.
    bool alike(Computer& c) {
        usize mine = 0;
        bool same = true;
        const Scene& a = host.scene;
        const Scene& b = c.scene;
        eachShared(a, [&](EntityId e, const NetworkObject& n) {
            ++mine;
            const EntityId o = b.find(a.guid(e));
            if (o == kNoEntity || !b.has<NetworkObject>(o)) {
                same = false;
                return;
            }
            const Transform &s = a.transform(e), &t = b.transform(o);
            same = same && s.position == t.position && s.scale == t.scale && s.rotation.x == t.rotation.x && s.rotation.w == t.rotation.w;
            same = same && a.info(e).active == b.info(o).active && n.owner == b.get<NetworkObject>(o)->owner && n.values == b.get<NetworkObject>(o)->values;
            const EntityId p = a.parent(e), q = b.parent(o);
            same = same && (p == kNoEntity ? q == kNoEntity : q != kNoEntity && a.guid(p) == b.guid(q));
            if (const auto* sprite = a.get<SpriteRenderer>(e)) same = same && sprite->color == b.get<SpriteRenderer>(o)->color;
        });
        usize theirs = 0;
        eachShared(b, [&](EntityId, const NetworkObject&) { ++theirs; });
        return same && mine == theirs;
    }
};

} // namespace

TEST_CASE("shared values: written and read back, and broken ones are refused") {
    registerReflection();
    Scene s;
    const EntityId e = s.create("A"), other = s.create("B");
    SpriteRenderer sprite;
    sprite.texture = "Art/hero.png";
    sprite.color = {0.1f, 0.2f, 0.3f, 0.4f};
    s.set<SpriteRenderer>(e, sprite);
    s.set<SpriteRenderer>(other);
    usize parts = 0;
    for (const reflect::TypeInfo* type : reflect::registry().components()) { // every component there is
        const SharedPart part = sharedPart(type->name);
        if (!part) continue;
        ++parts;
        if (!type->component->has(s.world(), e)) type->component->add(s.world(), e);
        if (!type->component->has(s.world(), other)) type->component->add(s.world(), other);
        Writer w, again;
        part.write(w, s, e);
        Reader r(w.data());
        INFO(std::string(type->name));
        CHECK(part.read(r, s, other));
        part.write(again, s, other);
        CHECK(again.data() == w.data());
        for (usize cut = 0; cut < w.size(); cut += 1 + w.size() / 16) { // too short is refused, wherever it ends
            Reader shorter(std::span(w.data()).first(cut));
            CHECK_FALSE(part.read(shorter, s, other));
        }
    }
    CHECK(parts > 50);
    CHECK(s.get<SpriteRenderer>(other)->texture == "Art/hero.png");
    for (const char* no : {"Scripts", "Transform", "Transform.position", "Hierarchy", "PrefabLink", "NetworkObject", "SpriteRenderer.nothing", "Nothing", "", "."})
        CHECK_FALSE(sharedPart(no));
    for (const char* no : {"/etc/passwd", "../secret", "a/../../b", "C:\\x", "\\\\server\\x", "a\nb"}) CHECK_FALSE(safeAssetPath(no));
    CHECK(safeAssetPath("Art/hero.png"));

    std::mt19937 random(3);
    const SharedPart part = sharedPart("SpriteRenderer");
    for (int i = 0; i < 3000; ++i) {
        std::vector<u8> noise(random() % 80);
        for (u8& b : noise) b = static_cast<u8>(random());
        if (!noise.empty()) noise[0] = 1;
        Reader r(noise);
        part.read(r, s, other); // whatever comes of it
        CHECK(std::isfinite(s.get<SpriteRenderer>(other)->color.y));
    }
}

TEST_CASE("a shared scene: what the host does, everyone sees" * doctest::skip(!available())) {
    Party p;
    p.join(p.ann);
    CHECK(p.alike(p.ann));
    CHECK((p.ann.scene.get<RigidBody2D>(named(p.ann.scene, "Rock"))->type == physics::BodyType::Kinematic));
    Scene& s = p.host.scene;
    const auto same = [&](Computer& c) { return p.until([&] { return p.alike(c); }, 5.0); };

    // Moved, turned, coloured, switched off, with values of scripts.
    const EntityId door = named(s, "Door"), boss = named(s, "Boss");
    s.transform(door).position = {3.0f, 4.0f, 5.0f};
    s.transform(door).rotation = math::normalize(math::quat{0.1f, -0.7f, 0.2f, 0.3f});
    s.transform(boss).scale = {2.0f, 2.0f, 2.0f};
    s.get<SpriteRenderer>(boss)->color = {1.0f, 0.0f, 0.0f, 1.0f};
    s.info(door).active = false;
    s.get<NetworkObject>(boss)->values = {{.name = "health", .number = 70.0}, {.name = "mood", .type = ScriptValueType::String, .text = "angry"}};
    CHECK_FALSE(p.alike(p.ann));
    CHECK(same(p.ann));

    // Made from a prefab, with its parts, and put into another.
    const EntityId crate = p.host.make("Prefabs/crate.prefab");
    CHECK(same(p.ann));
    const EntityId copy = p.ann.scene.find(s.guid(crate));
    REQUIRE(copy != kNoEntity);
    CHECK(p.ann.scene.children(copy).size() == 1);
    s.setParent(crate, boss);
    s.get<SpriteRenderer>(crate)->color = {0.0f, 1.0f, 0.0f, 1.0f};
    CHECK(same(p.ann));

    // Someone who comes late gets it all as it is now, and what's gone is gone for them too.
    s.destroy(door);
    CHECK(same(p.ann));
    CHECK(p.ann.removed == 1);
    p.join(p.ben);
    CHECK(p.alike(p.ben));
    CHECK(named(p.ben.scene, "Door") == kNoEntity);
    CHECK(named(p.ben.scene, "Scenery") != kNoEntity); // not shared: nobody's business

    // While everything moves, things come and go.
    std::mt19937 random(11);
    std::vector<EntityId> crates;
    for (int i = 0; i < 150; ++i) {
        if (random() % 4 == 0) crates.push_back(p.host.make("Prefabs/crate.prefab"));
        if (random() % 6 == 0 && !crates.empty()) {
            s.destroy(crates.back());
            crates.pop_back();
        }
        for (const EntityId c : crates) s.transform(c).position.x += 0.25f;
        for (Computer* c : {&p.host, &p.ann, &p.ben}) c->frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(crates.size() > 5);
    CHECK(same(p.ann));
    CHECK(same(p.ben));

    // Another scene: everyone goes along.
    p.host.load("Scenes/two.scene");
    CHECK(p.until([&] { return p.ann.shared->ready() && p.ben.shared->ready() && p.alike(p.ann) && p.alike(p.ben); }));
    CHECK(p.host.shared->traffic().objects == 3);
}

TEST_CASE("a shared scene: whose is what" * doctest::skip(!available())) {
    Party p;
    p.join(p.ann);
    Scene& s = p.host.scene;
    const EntityId hers = p.host.make("Prefabs/crate.prefab"), kept = p.host.make("Prefabs/crate.prefab");
    s.get<NetworkObject>(kept)->ownerLeft = OwnerLeft::Keep;
    p.host.shared->setOwner(hers, p.ann.session.self());
    p.host.shared->setOwner(kept, p.ann.session.self());
    REQUIRE(p.until([&] { return p.alike(p.ann); }));
    const EntityId there = p.ann.scene.find(s.guid(hers));
    CHECK((p.ann.shared->mine(there) && !p.host.shared->mine(hers)));
    CHECK((p.host.shared->mine(named(s, "Door")) && !p.ann.shared->mine(named(p.ann.scene, "Door"))));
    p.ann.session.leave();
    REQUIRE(p.until([&] { return !s.exists(hers); }));
    REQUIRE(s.exists(kept));
    CHECK(p.host.shared->mine(kept));
}

TEST_CASE("a shared scene on a bad line, and with someone who sends nonsense" * doctest::skip(!available())) {
    simulate({.lagMs = 40, .jitterMs = 5.0f, .lossPercent = 10.0f});
    Party p;
    p.join(p.ann);
    Scene& s = p.host.scene;
    std::vector<EntityId> crates;
    for (int i = 0; i < 60; ++i) crates.push_back(p.host.make("Prefabs/crate.prefab"));
    for (int i = 0; i < 100; ++i) {
        for (usize k = 0; k < crates.size(); ++k) s.transform(crates[k]).position.y = static_cast<float>(i) * 0.1f + static_cast<float>(k);
        for (Computer* c : {&p.host, &p.ann}) c->frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(p.until([&] { return p.alike(p.ann); }));
    simulate({});

    // Real messages of a host, for later: what a session without a scene hears.
    std::vector<std::vector<u8>> real;
    {
        std::string why;
        Session ear;
        REQUIRE(ear.join({.game = {"Test", "1"}, .address = "127.0.0.1:" + std::to_string(p.host.session.port())}, why));
        bool asked = false;
        s.transform(crates[0]).rotation = {0.0f, 0.6f, 0.0f, 0.8f};
        p.until([&] {
            ear.poll();
            Message m;
            while (ear.nextMessage(m)) {
                real.push_back(m.bytes);
                if (asked) continue;
                asked = true; // the first is the scene: "loaded"
                Writer w;
                w.number<u8>(7);
                w.bytes(std::span(m.bytes).subspan(1, 4));
                ear.send(kHost, w.data(), Delivery::Sure);
            }
            for (const EntityId c : crates) s.transform(c).position.x += 0.1f;
            s.get<SpriteRenderer>(crates[1])->color.x += 0.01f;
            s.get<NetworkObject>(crates[2])->values = {{.name = "n", .number = static_cast<double>(real.size())}};
            if (real.size() == 20) s.destroy(crates.back());
            if (real.size() == 20) crates.pop_back();
            return real.size() > 60;
        });
        REQUIRE(real.size() > 60);
        ear.leave();
        REQUIRE(p.until([&] { return p.host.session.players().size() == 2; }));
    }

    // Noise of a player: they're out, and the game goes on.
    std::mt19937 random(5);
    std::string error;
    Session bad;
    REQUIRE(bad.join({.game = {"Test", "1"}, .address = "127.0.0.1:" + std::to_string(p.host.session.port())}, error));
    REQUIRE(p.until([&] {
        bad.poll();
        return bad.online();
    }));
    bad.send(kHost, std::vector<u8>{7, 1, 2}, Delivery::Sure);
    REQUIRE(p.until([&] {
        bad.poll();
        return bad.state() == State::Offline;
    }));
    CHECK(p.host.session.players().size() == 2);

    // And noise of a host: whoever joined it leaves, whatever it says.
    Session liar;
    REQUIRE(liar.host({.game = {"Test", "1"}, .port = 0}, error));
    for (int round = 0; round < 60; ++round) {
        REQUIRE(p.ben.session.join({.game = {"Test", "1"}, .address = "127.0.0.1:" + std::to_string(liar.port())}, error));
        const auto poll = [&](const std::function<bool()>& done) {
            return p.until([&] {
                liar.poll();
                return done();
            });
        };
        REQUIRE(poll([&] { return p.ben.session.online(); }));
        const PlayerId ben = p.ben.session.self();
        Writer hello;
        hello.number<u8>(1);
        hello.number<u32>(1);
        hello.text("Scenes/one.scene");
        liar.send(ben, hello.data(), Delivery::Sure);
        for (int i = 0; i < 40; ++i) {
            Writer w;
            w.number(static_cast<u8>(2 + random() % 5));
            w.number<u32>(1);
            const u32 n = random() % 60;
            for (u32 k = 0; k < n; ++k) w.number(static_cast<u8>(random() % 3 ? random() % 4 : random()));
            liar.send(ben, w.data(), Delivery::Sure);
        }
        // Mostly real ones with a few bytes changed: they get further than noise.
        if (round % 5 != 0) {
            p.ben.session.leave();
            REQUIRE(p.ben.session.join({.game = {"Test", "1"}, .address = "127.0.0.1:" + std::to_string(liar.port())}, error));
            REQUIRE(poll([&] { return p.ben.session.online(); }));
            const PlayerId again = p.ben.session.self();
            for (usize i = 0; i < real.size(); ++i) {
                std::vector<u8> m = real[i];
                if (i > 0 && m.size() > 5 && random() % 6 == 0)
                    for (u32 k = 0; k < 1 + random() % 3; ++k) m[5 + random() % (m.size() - 5)] = static_cast<u8>(random());
                if (i > 0 && m.size() > 5 && random() % 40 == 0) m.resize(5 + random() % (m.size() - 5));
                liar.send(again, m, Delivery::Sure);
                if (i == 0) p.until([&] { liar.poll(); return p.ben.shared->traffic().objects == 0; }, 0.05);
            }
            liar.kick(again, "Enough");
        }
        CHECK(poll([&] { return p.ben.session.state() == State::Offline; }));
    }
}
