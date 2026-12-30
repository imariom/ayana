#include <ayana/multiplayer/SharedScene.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Physics3D.h>
#include <ayana/scene/Prefab.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// Movement in a shared scene (TODO 7.1 c, D-400): one's own character answers at once and stays where the host has it, and others move
// smoothly, on a line with 150 ms of lag there and back that loses packets. In real time: the lag is.

using namespace ayana;
using namespace ayana::net;
using namespace ayana::scene;
using math::vec3;

namespace {

constexpr float kStep = 1.0f / 60.0f;
constexpr const char* kHero = "Prefabs/hero.prefab";

Scene heroPrefab() {
    Scene s("hero");
    const EntityId e = s.create("Hero");
    s.set<NetworkObject>(e);
    s.set<Collider3D>(e, {.shape = ColliderShape3D::Capsule, .radius = 0.3f, .height = 1.8f});
    s.set<CharacterController3D>(e);
    return s;
}

Scene arena() {
    Scene s("arena");
    const EntityId floor = s.create("Floor");
    s.transform(floor).position = {0.0f, -0.5f, 0.0f};
    s.set<Collider3D>(floor, {.size = {80.0f, 1.0f, 80.0f}});
    const EntityId wall = s.create("Wall");
    s.transform(wall).position = {6.0f, 1.0f, 0.0f};
    s.set<Collider3D>(wall, {.size = {1.0f, 3.0f, 80.0f}});
    return s;
}

struct Computer {
    Session session;
    Scene scene = arena();
    Scene hero = heroPrefab();
    std::unique_ptr<Physics3D> physics = createPhysics3D();
    std::unique_ptr<SharedScene> shared;
    i8 x = 0, z = 0; // what this player holds
    bool jump = false;
    bool load = false;

    Computer() {
        shared = std::make_unique<SharedScene>(session, scene,
                                               SharedScene::Hooks{
                                                   .make = [this](const std::string&, const Guid& guid) {
                                                       const EntityId e = instantiatePrefab(scene, hero, kHero, kNoEntity, guid);
                                                       physics->addEntity(scene, e);
                                                       return e;
                                                   },
                                                   .remove =
                                                       [this](EntityId e) {
                                                           physics->removeEntity(scene, e);
                                                           scene.destroy(e);
                                                       },
                                                   .moved = [this](EntityId e) { physics->syncTransform(scene, e); },
                                                   .load = [this](const std::string&) { load = true; },
                                                   .input = [this] { return std::vector<u8>{static_cast<u8>(x), static_cast<u8>(z), static_cast<u8>(jump)}; },
                                               });
        physics->start(scene, {});
    }
    // The game's script, the same everywhere: runs on whoever's input is there.
    void script() {
        for (const EntityId e : scene.all()) {
            const NetworkObject* n = scene.get<NetworkObject>(e);
            auto* c = scene.get<CharacterController3D>(e);
            if (!n || !c || c->led) continue;
            const auto in = shared->inputOf(static_cast<PlayerId>(n->owner));
            const float vx = in.empty() ? 0.0f : static_cast<float>(static_cast<i8>(in[0])), vz = in.empty() ? 0.0f : static_cast<float>(static_cast<i8>(in[1]));
            const float pace = c->onGround ? 0.35f : 0.05f; // it takes a moment to turn: what came before matters
            c->velocity.x += (vx * 5.0f - c->velocity.x) * pace;
            c->velocity.z += (vz * 5.0f - c->velocity.z) * pace;
            if (!in.empty() && in[2] && c->onGround) c->velocity.y = 6.0f;
        }
    }
    void frame(float dt = kStep) {
        shared->receive(dt);
        if (std::exchange(load, false)) shared->loaded("Scenes/arena.scene");
        physics->syncActive(scene);
        physics->step(scene, dt, [this](float) {
            shared->beginStep();
            script();
        });
        shared->send();
    }
    EntityId make(PlayerId owner, vec3 at) {
        const EntityId e = instantiatePrefab(scene, hero, kHero, kNoEntity);
        scene.transform(e).position = at;
        scene.get<NetworkObject>(e)->owner = static_cast<i32>(owner);
        physics->addEntity(scene, e);
        return e;
    }
    vec3 at(EntityId e) { return scene.transform(e).position; }
};

struct Party {
    Computer host, ann, ben;
    std::chrono::steady_clock::time_point next = std::chrono::steady_clock::now();
    Party() {
        std::string error;
        REQUIRE(host.session.host({.game = {"Test", "1"}, .port = 0}, error));
        host.shared->loaded("Scenes/arena.scene");
        for (Computer* c : {&ann, &ben}) REQUIRE(c->session.join({.game = {"Test", "1"}, .address = "127.0.0.1:" + std::to_string(host.session.port())}, error));
        for (int i = 0; i < 900 && !(ann.shared->ready() && ben.shared->ready()); ++i) frame();
        REQUIRE((ann.shared->ready() && ben.shared->ready()));
    }
    void frame() { // in real time
        for (Computer* c : {&host, &ann, &ben}) c->frame();
        // Never several at once to catch up, after a stall of a busy computer: that would make the 150 ms longer than they are.
        next = std::max(next + std::chrono::microseconds(16667), std::chrono::steady_clock::now());
        std::this_thread::sleep_until(next);
    }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) frame();
    }
};

} // namespace

TEST_CASE("movement: ahead of the host, and where it says, at 150 ms with loss" * doctest::skip(!available())) {
    simulate({.lagMs = 75, .jitterMs = 4.0f, .lossPercent = 5.0f});
    Party p;
    const EntityId hero = p.host.make(p.ann.session.self(), {0.0f, 1.0f, 0.0f});
    const Guid guid = p.host.scene.guid(hero);
    for (int i = 0; i < 300 && (p.ann.scene.find(guid) == kNoEntity || p.ben.scene.find(guid) == kNoEntity); ++i) p.frame();
    const EntityId hers = p.ann.scene.find(guid), seen = p.ben.scene.find(guid);
    REQUIRE((hers != kNoEntity && seen != kNoEntity));
    CHECK_FALSE(p.ann.scene.get<CharacterController3D>(hers)->led);
    CHECK(p.ben.scene.get<CharacterController3D>(seen)->led);
    p.run(1.0f);

    // Standing still is standing still: it isn't lifted off the ground and dropped again by what the host says.
    int lifted = 0;
    for (int i = 0; i < 60; ++i) {
        p.frame();
        const auto* c = p.ann.scene.get<CharacterController3D>(hers);
        if (!c->onGround || c->velocity.y != 0.0f) ++lifted;
    }
    CHECK(lifted == 0);

    // It answers in the next step, long before the host can have heard of it.
    const vec3 before = p.ann.at(hers);
    p.ann.x = -1;
    for (int i = 0; i < 4; ++i) p.frame();
    CHECK(p.ann.at(hers).x < before.x - 0.05f);
    CHECK(std::abs(p.host.at(hero).x - before.x) < 0.02f);

    // Running about, turning, jumping, into the wall: it's never far from the host's answers, and others see it glide.
    float worst = 0.0f, astray = 0.0f;
    int frozen = 0, late = 0;
    std::vector<vec3> path; // the host's, frame by frame
    vec3 last = p.ben.at(seen);
    const i8 ways[][2] = {{-1, 0}, {0, 1}, {1, 0}, {1, 1}, {1, 0}, {0, -1}, {-1, -1}, {0, 0}};
    for (int k = 0; k < 16; ++k) {
        p.ann.x = ways[k % 8][0];
        p.ann.z = ways[k % 8][1];
        p.ann.jump = k % 3 == 1;
        for (int i = 0; i < 24; ++i) {
            p.frame();
            worst = std::max(worst, p.ann.shared->lastError());
            path.push_back(p.host.at(hero));
            const vec3 now = p.ben.at(seen);
            if (path.size() > 60) {
                // The nearest place on the last second of the host's path, and how long ago it was there.
                float nearest = 1e9f;
                usize when = 0;
                for (usize n = path.size() - 60; n + 1 < path.size(); ++n) {
                    const vec3 way = path[n + 1] - path[n];
                    const float length2 = math::dot(way, way);
                    const float part = length2 > 0.0f ? std::clamp(math::dot(now - path[n], way) / length2, 0.0f, 1.0f) : 0.0f;
                    if (const float d = math::length(path[n] + way * part - now); d < nearest) {
                        nearest = d;
                        when = path.size() - n;
                    }
                }
                astray = std::max(astray, nearest);
                late = std::max(late, static_cast<int>(when));
                // Standing still while the host's never did around then.
                const vec3 there = path[path.size() - when + 1] - path[path.size() - when];
                if (math::length(now - last) < 1e-5f && math::length(there) > 0.03f) ++frozen;
            }
            last = now;
        }
    }
    MESSAGE("one's own was off by ", worst, " at most; others strayed ", astray, " from the host's path, at most ", late, " frames late, and stood still for ", frozen, " frames");
    CHECK(worst < 0.6f);
    CHECK(astray < 0.25f); // a corner cut where a message was lost
    CHECK(frozen < 12); // of 384
    p.ann.x = p.ann.z = 0;
    p.ann.jump = false;
    p.run(1.5f);
    CHECK(math::length(p.ann.at(hers) - p.host.at(hero)) < 0.02f);
    CHECK(math::length(p.ben.at(seen) - p.host.at(hero)) < 0.002f);

    // The host throws it: nobody here could know. It's right again soon.
    p.host.scene.get<CharacterController3D>(hero)->velocity = {-4.0f, 7.0f, 0.0f};
    const float ground = p.ann.at(hers).y;
    p.run(0.6f);
    CHECK(p.ann.at(hers).y > ground + 0.8f); // it flies here too
    p.run(2.0f);
    CHECK(math::length(p.ann.at(hers) - p.host.at(hero)) < 0.05f);
    // And puts it elsewhere: at once, not through everything in between.
    p.host.scene.transform(hero).position = {-20.0f, 1.0f, 10.0f};
    p.host.physics->syncTransform(p.host.scene, hero);
    p.run(1.0f);
    CHECK(math::length(p.ann.at(hers) - p.host.at(hero)) < 0.05f);
    CHECK(math::length(p.ben.at(seen) - p.host.at(hero)) < 0.05f);
    simulate({});
}
