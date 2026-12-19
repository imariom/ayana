// Motion matching (TODO 4.16, D-291): the library made from the explorer's idle, walk and run, the search that skips
// what can't be nearer, and a figure that stands, starts, turns and stops as it's asked. No GPU.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/Animation3D.h>
#include <ayana/scene/MotionMatching.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <random>

using namespace ayana;
using namespace ayana::scene;
using math::vec3;

namespace {
const char* kModels = "samples/LostGate/Assets/Models"; // the explorer, with Idle, Walk and Run in place

struct Figure {
    assets::AssetDatabase db;
    Scene scene;
    AnimatorSystem3D animators;
    EntityId man;
    explicit Figure(float seconds) {
        REQUIRE(db.open(std::filesystem::path(AYANA_SOURCE_DIR) / kModels));
        animators.setAssets(&db);
        man = scene.create("Explorer");
        MeshRenderer mesh;
        mesh.model = "explorer.glb";
        scene.set(man, mesh);
        scene.set<Animator3D>(man, {.clip = "Idle"});
        scene.set<MotionMatcher>(man, {.walkSpeed = 1.2f, .runSpeed = 3.0f, .librarySeconds = seconds});
    }
    MotionMatcher& matcher() { return *scene.get<MotionMatcher>(man); }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) animators.update(scene, 1.0f / 60.0f);
    }
    bool ready() { // the library is made on a worker thread
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - start < std::chrono::minutes(3)) {
            run(1.0f / 60.0f);
            if (matcher().searches > 0) return true;
        }
        return false;
    }
    vec3 at() { return scene.worldMatrix(man).cols[3].xyz(); }
    vec3 facing() { return math::rotate(scene.worldRotation(man), {0, 0, 1}); }
};

const Rig& explorer(assets::AssetDatabase& db, AnimatorSystem3D& animators) {
    REQUIRE(db.open(std::filesystem::path(AYANA_SOURCE_DIR) / kModels));
    animators.setAssets(&db);
    const Rig* rig = animators.rig("explorer.glb");
    REQUIRE(rig);
    return *rig;
}
} // namespace

TEST_CASE("motion matching: the library's search finds what looking at every frame finds, comparing fewer") {
    assets::AssetDatabase db;
    AnimatorSystem3D animators;
    const Rig& rig = explorer(db, animators);
    const MotionDatabase lib = MotionDatabase::build(rig, {.walkSpeed = 1.2f, .runSpeed = 3.0f, .seconds = 120.0f});
    REQUIRE(lib.ok());
    CHECK(lib.frames() == 3600);
    // Its figure stands, walks and runs, and turns.
    float fastest = 0.0f, turned = 0.0f;
    for (u32 i = 1; i < lib.frames(); ++i) {
        fastest = std::max(fastest, lib.frame(i).speed);
        turned = std::max(turned, std::abs(std::remainder(lib.frame(i).heading - lib.frame(i - 1).heading, math::kTwoPi)) * MotionDatabase::kRate);
    }
    CHECK(fastest > 2.5f);
    CHECK(turned > 1.0f);
    std::mt19937 random(7);
    u32 compared = 0;
    for (int n = 0; n < 40; ++n) {
        const u32 from = random() % (lib.frames() - MotionDatabase::kAhead);
        std::array<float, 12> path{};
        std::uniform_real_distribution<float> place(-3.0f, 3.0f), turn(-2.0f, 2.0f);
        for (usize i = 0; i < 3; ++i) {
            path[i * 2] = place(random) * 0.3f;
            path[i * 2 + 1] = place(random) + 3.0f;
            const float a = turn(random) * static_cast<float>(i + 1) / 3.0f;
            path[6 + i * 2] = std::sin(a);
            path[6 + i * 2 + 1] = std::cos(a);
        }
        const auto q = lib.query(from, path);
        float quick = 0.0f, slow = 0.0f;
        u32 tested = 0;
        const u32 a = lib.search(q, quick, &tested);
        lib.searchSlowly(q, slow);
        CHECK(quick == doctest::Approx(slow).epsilon(1e-5));
        CHECK(lib.searchable(a));
        compared += tested;
    }
    CHECK(compared < 40u * lib.frames() / 2); // most groups were skipped
}

TEST_CASE("motion matching: a figure stands, starts, turns to where it's asked to go, and stops") {
    Figure f(300.0f);
    REQUIRE(f.ready());
    f.run(1.5f);
    const vec3 still = f.at();
    f.run(1.5f);
    CHECK(math::length(f.at() - still) < 0.3f); // asked for nothing: it stays

    f.matcher().desiredVelocity = {0, 0, 1.6f}; // along +Z, which it faces
    f.run(2.0f);
    const vec3 going = f.at();
    f.run(1.0f);
    const vec3 second = f.at() - going;
    CAPTURE(second);
    CHECK(second.z > 1.0f); // about 1.6 a second, on its way
    CHECK(second.z < 2.4f);

    f.matcher().desiredVelocity = {2.0f, 0, 0}; // to its right... in the world: +X
    f.run(2.5f);
    CAPTURE(f.facing());
    CHECK(f.facing().x > 0.75f); // it has turned that way
    const vec3 turning = f.at();
    f.run(1.0f);
    CHECK(f.at().x - turning.x > 1.0f);

    f.matcher().desiredVelocity = {};
    f.run(1.5f);
    const vec3 stopping = f.at();
    f.run(0.5f);
    CHECK(math::length(f.at() - stopping) < 0.2f); // stopped within a second and a half
    CHECK(f.matcher().jumps > 0);
    MESSAGE("searches " << f.matcher().searches << ", jumps " << f.matcher().jumps << ", the last search " << f.matcher().searchMs << " ms over "
                        << f.matcher().compared << " frames");
}

TEST_CASE("motion matching: an hour of motion searched in under half a millisecond (TODO 4.16)" * doctest::skip()) {
    // Timing means something only on the reference Mac, in a Release build: run with -tc="*an hour of motion*" --no-skip.
    assets::AssetDatabase db;
    AnimatorSystem3D animators;
    const Rig& rig = explorer(db, animators);
    const auto made = std::chrono::steady_clock::now();
    const MotionDatabase lib = MotionDatabase::build(rig, {.walkSpeed = 1.2f, .runSpeed = 3.0f, .seconds = 3600.0f});
    const double buildSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - made).count();
    REQUIRE(lib.ok());
    CHECK(lib.frames() == 108000);
    std::mt19937 random(11);
    double total = 0.0, worst = 0.0;
    for (int n = 0; n < 200; ++n) {
        const u32 from = random() % (lib.frames() - MotionDatabase::kAhead);
        // A path that one of the library's own frames has, so it's one a figure would really ask for.
        const u32 like = random() % (lib.frames() - MotionDatabase::kAhead);
        std::array<float, 12> path{};
        const MotionDatabase::Frame& o = lib.frame(like);
        for (usize i = 0; i < 3; ++i) {
            const MotionDatabase::Frame& later = lib.frame(like + MotionDatabase::kAhead * static_cast<u32>(i + 1) / 3);
            const float c = std::cos(-o.heading), s = std::sin(-o.heading), x = later.x - o.x, z = later.z - o.z;
            path[i * 2] = x * c + z * s;
            path[i * 2 + 1] = -x * s + z * c;
            path[6 + i * 2] = std::sin(later.heading - o.heading);
            path[6 + i * 2 + 1] = std::cos(later.heading - o.heading);
        }
        const auto q = lib.query(from, path);
        float best = 0.0f;
        const auto start = std::chrono::steady_clock::now();
        lib.search(q, best, nullptr, from);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        total += ms;
        worst = std::max(worst, ms);
    }
    MESSAGE("an hour, " << lib.frames() << " frames, made in " << buildSeconds << " s; a search takes " << total / 200.0 << " ms, at worst " << worst << " ms");
    CHECK(total / 200.0 < 0.5);
}
