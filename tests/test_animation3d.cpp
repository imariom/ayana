// Animated models: reading them, poses, and the Animator 3D (TODO 3.6, D-261). No GPU.
#include "AnimatedModel.h"

#include <ayana/assets/Import.h>
#include <ayana/scene/Animation3D.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <random>

using namespace ayana;
using namespace ayana::scene;
using math::quat;
using math::vec3;

namespace {
struct Project {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "ayana_animation3d_test";
    assets::AssetDatabase db;
    Project() {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        writeAnimatedModel(dir / "column.gltf");
        db.open(dir);
    }
    ~Project() { std::filesystem::remove_all(dir); }
};
bool near(vec3 a, vec3 b, float by = 1e-3f) { return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)}) < by; }
vec3 nodeAt(const Rig& rig, const Pose& pose, std::string_view name) { return nodePlaces(rig, pose)[static_cast<usize>(rig.node(name))].cols[3].xyz(); }
} // namespace

TEST_CASE("animated models: the skeleton, what follows it, and the clips come from the file, and from the cache") {
    Project p;
    std::string error;
    for (int round = 0; round < 2; ++round) {
        const auto m = assets::importModel(p.dir / "column.gltf", {}, p.dir / "Cache", &error, assets::ModelForm::Animated);
        INFO(error);
        REQUIRE(m);
        REQUIRE(m->meshes.size() == 1); // one for the material, the hat with it
        CHECK(m->meshes[0].skin.size() == m->meshes[0].vertices.size());
        CHECK(m->nodes.size() == 5);
        REQUIRE(m->joints.size() == 4);
        CHECK(m->nodes[m->joints[0].node].name == "Low");
        CHECK(m->nodes[m->joints[3].node].name == "Hat");
        CHECK(m->meshes[0].skin.back().joints[0] == 3);
        CHECK(near(m->joints[3].boxMax, {0.5f, 0.8f, 0.5f}));
        REQUIRE(m->clips.size() == 4);
        CHECK(m->clips[0].name == "Bend");
        CHECK(m->clips[1].seconds == 2.0f);
        CHECK(m->clips[1].channels[0].values.size() == 6);
    }
    const auto half = assets::importModel(p.dir / "column.gltf", {.scale = 0.5f}, {}, &error, assets::ModelForm::Animated);
    REQUIRE(half);
    const Rig rig = Rig::of(assets::ModelData(*half));
    Pose pose = restPose(rig);
    sampleClip(*rig.clip("Slide"), 2.0f, pose);
    CHECK(near(nodeAt(rig, pose, "Hat"), {1, 1.5f, 0})); // all of it is half as large
    const Skinning s = skinning(rig, nodePlaces(rig, pose));
    CHECK(near(math::transformPoint(s.joints[2], {0.15f, 1.0f, 0}), {1.15f, 1.0f, 0}));
}

TEST_CASE("animated models: clips are sampled between their keys as each says") {
    Project p;
    const auto m = assets::importModel(p.dir / "column.gltf", {}, {}, nullptr, assets::ModelForm::Animated);
    REQUIRE(m);
    const Rig rig = Rig::of(assets::ModelData(*m));
    const auto after = [&](std::string_view clip, float seconds) {
        Pose pose = restPose(rig);
        sampleClip(*rig.clip(clip), seconds, pose);
        return nodeAt(rig, pose, "Hat");
    };
    CHECK(near(after("Bend", 0.0f), {0, 3, 0}));
    const float h = std::sqrt(0.5f);
    CHECK(near(after("Bend", 0.5f), {-2 * h, 1 + 2 * h, 0})); // half of a quarter turn
    CHECK(near(after("Bend", 1.0f), {-2, 1, 0}));
    CHECK(near(after("Bend", 9.0f), {-2, 1, 0}));
    CHECK(near(after("Step", 0.2f), {0, 3, 0}));
    CHECK(near(after("Step", 0.3f), {0, 3.5f, 0}));
    // The cubic one: it leaves 0 at 1 a second, and arrives at 2 at rest: 1 * 2 * (t^3 - 2t^2 + t) + 2 * (3t^2 - 2t^3), t from 0 to 1.
    CHECK(near(after("Slide", 1.0f), {0.25f + 1.0f, 3, 0}));
    CHECK(near(after("Slide", 2.0f), {2, 3, 0}));
    const assets::ModelClip& slide = *rig.clip("Slide");
    CHECK(clipTime(slide, 4.5f, true) == doctest::Approx(0.5f));
    CHECK(clipTime(slide, -0.5f, true) == doctest::Approx(1.5f));
    CHECK(clipTime(slide, 4.5f, false) == 2.0f);
    CHECK(rig.clip("") == &rig.clips[0]);
    CHECK_FALSE(rig.clip("Jump"));
}

TEST_CASE("animated models: some of its parts alone, or all but those, on the same joints (D-462)") {
    Project p;
    std::string error;
    const auto read = [&](const assets::ModelPick& pick, const char* cache = "") { return assets::importModel(p.dir / "column.gltf", {}, *cache ? p.dir / cache : std::filesystem::path{}, &error, assets::ModelForm::Animated, pick); };
    const auto all = read({}), hat = read({.names = {"Hat"}}), rest = read({.names = {"Hat"}, .without = true}), none = read({.names = {"Hat", "Column"}, .without = true});
    REQUIRE(all);
    REQUIRE(hat);
    REQUIRE(rest);
    REQUIRE(none);
    CHECK(hat->triangleCount() == 6);
    CHECK(hat->triangleCount() + rest->triangleCount() == all->triangleCount());
    CHECK(none->triangleCount() == 0);
    for (const auto* m : {&hat, &rest, &none}) {
        CHECK((*m)->joints.size() == all->joints.size());
        CHECK((*m)->nodes.size() == all->nodes.size());
        CHECK((*m)->clips.size() == all->clips.size());
    }
    CHECK_FALSE(read({.names = {"Cape"}}));
    CHECK(error.find("no part with triangles is called 'Cape'") != std::string::npos);
    for (int i = 0; i < 2; ++i) { // kept apart in the cache
        CHECK(read({.names = {"Hat"}}, "Cache")->triangleCount() == 6);
        CHECK(read({.names = {"Hat"}, .without = true}, "Cache")->triangleCount() == rest->triangleCount());
        CHECK(read({}, "Cache")->triangleCount() == all->triangleCount());
    }
}

TEST_CASE("animated models: the box around a pose holds every vertex of it") {
    Project p;
    const auto m = assets::importModel(p.dir / "column.gltf", {}, {}, nullptr, assets::ModelForm::Animated);
    REQUIRE(m);
    const Rig rig = Rig::of(assets::ModelData(*m));
    for (const char* clip : {"Bend", "Slide", "Step"})
        for (float t = 0.0f; t <= 2.0f; t += 0.23f) {
            Pose pose = restPose(rig);
            sampleClip(*rig.clip(clip), t, pose);
            const Skinning s = skinning(rig, nodePlaces(rig, pose));
            for (usize i = 0; i < m->meshes[0].vertices.size(); ++i) {
                const assets::SkinVertex& v = m->meshes[0].skin[i];
                vec3 at;
                for (usize k = 0; k < 4; ++k) at += math::transformPoint(s.joints[v.joints[k]], m->meshes[0].vertices[i].position) * (static_cast<float>(v.weights[k]) / 65535.0f);
                const bool inside = at.x >= s.boxMin.x - 1e-3f && at.y >= s.boxMin.y - 1e-3f && at.z >= s.boxMin.z - 1e-3f && at.x <= s.boxMax.x + 1e-3f && at.y <= s.boxMax.y + 1e-3f && at.z <= s.boxMax.z + 1e-3f;
                if (!inside) FAIL("outside at " << t << " of " << clip);
            }
        }
}

TEST_CASE("Animator 3D: plays, fades from one clip to another, and stops at its end without Loop") {
    Project p;
    AnimatorSystem3D system;
    system.setAssets(&p.db);
    Scene s;
    const EntityId e = s.create("Column"), sword = s.create("Sword", e);
    MeshRenderer mesh;
    mesh.model = "column.gltf";
    s.set(e, mesh);
    s.set<Animator3D>(e, {});
    s.transform(e).position = {10, 0, 0};
    s.set<JointFollower>(sword, {.joint = "High", .offset = {0, 0.5f, 0}});
    const Rig& rig = *system.rig("column.gltf");
    const auto hat = [&] { return s.get<Animator3D>(e)->nodes[static_cast<usize>(rig.node("Hat"))].cols[3].xyz(); };
    system.update(s, 0.0f);
    CHECK(near(hat(), {0, 3, 0})); // Bend, its first, at its start
    CHECK(s.get<Animator3D>(e)->joints.size() == 4);
    for (int i = 0; i < 59; ++i) system.update(s, 1.0f / 60.0f);
    CHECK(near(hat(), {-2, 1, 0}, 0.06f));
    CHECK(near(s.worldMatrix(sword).cols[3].xyz(), {10 - 1.5f, 1, 0}, 0.06f)); // the joint is turned, and the offset with it
    CHECK(s.worldAngle2D(sword) == doctest::Approx(math::kHalfPi).epsilon(0.03));

    // Not looping, it stays at its end. Then half way through a fade, both show.
    s.get<Animator3D>(e)->loop = false;
    system.update(s, 5.0f);
    CHECK(near(hat(), {-2, 1, 0}));
    std::string error;
    CHECK(system.play(s, e, "Step", 0.4f, error));
    CHECK(s.get<Animator3D>(e)->clip == "Step");
    system.update(s, 0.2f);
    CHECK(s.get<Animator3D>(e)->runs[0].tracks.size() == 2);
    CHECK(near(hat(), {-2 * std::sqrt(0.5f), 1 + 2 * std::sqrt(0.5f), 0}));
    system.update(s, 0.2f);
    CHECK(s.get<Animator3D>(e)->runs[0].tracks.size() == 1); // the old one is gone
    CHECK(near(hat(), {0, 3.5f, 0}));
    s.get<Animator3D>(e)->clip = "Bend"; // setting the field fades as well
    system.update(s, 0.1f);
    CHECK(s.get<Animator3D>(e)->runs[0].tracks.size() == 2);
    CHECK_FALSE(system.play(s, e, "Dance", {}, error));
    CHECK(error.find("Dance") != std::string::npos);
    CHECK_FALSE(system.play(s, sword, "Bend", {}, error));

    s.get<Animator3D>(e)->speed = 0.0f;
    system.update(s, 1.0f);
    const vec3 held = hat();
    system.update(s, 1.0f);
    CHECK(near(hat(), held));
    s.get<MeshRenderer>(e)->model = "other.gltf"; // nothing to animate: no crash, and nothing left over
    system.update(s, 0.1f);
    CHECK(s.get<Animator3D>(e)->joints.empty());
}

TEST_CASE("animators for 3D: the file says it all, gives it back, and mistakes are named") {
    const std::string text = "# Ayana animator (D-190)\n"
                             "param = speed float 0\nparam = aim float 0\nparam = jump trigger\n"
                             "event = 0.35 step Walk Slow\n"
                             "state = Move 1\nblend = Move speed : 0 Idle, 1.5 Walk Slow, 6 Run\n"
                             "state = Jump 1.5 Jump Up\nonce = Jump\nstart = Move\n"
                             "transition = Any -> Jump in 0.05 : jump\ntransition = Jump -> Move in 0.3 : end\n"
                             "layer = Arms aim Upper Spine\nstate = Free 1\nstate = Point 1 Aim\nstart = Free\ntransition = Free -> Point : aim > 0\n";
    std::vector<std::string> errors;
    const AnimatorController2D a = parseAnimator(text, errors);
    CHECK(errors.empty());
    CHECK(checkAnimator(a).empty());
    CHECK(writeAnimator(a) == text);
    REQUIRE(a.states[0].points.size() == 3);
    CHECK(a.states[0].points[1].clip == "Walk Slow");
    CHECK_FALSE(a.states[1].loop);
    CHECK(a.transitions[0].fade == 0.05f);
    CHECK(a.layers[0].joint == "Upper Spine");
    CHECK(a.layers[0].transitions[0].fade < 0.0f);
    errors.clear();
    (void)parseAnimator("blend = Move speed : 0 Idle\nstate = A 1\nblend = A speed 0 Idle\nblend = A speed : Idle\nlayer = Arms Spine\nevent = soon step Walk\ntransition = A -> A in soon\n", errors);
    CHECK(errors.size() == 6);
    const AnimatorController2D bad = parseAnimator("state = A 1\nblend = A speed : 0 X\nstart = A\nlayer = L big Spine\nstate = A 1\n", errors);
    CHECK(checkAnimator(bad).size() == 4); // speed, big, A twice, and where L starts
}

namespace {
struct Stage : Project {
    AnimatorSystem3D system;
    Scene s;
    EntityId e;
    explicit Stage(const std::string& animator) {
        std::ofstream(dir / "a.animator") << animator;
        db.refresh();
        system.setAssets(&db);
        e = s.create("Column");
        MeshRenderer mesh;
        mesh.model = "column.gltf";
        s.set(e, mesh);
        s.set<Animator3D>(e, {.fade = 0.0f, .animator = "a.animator"});
    }
    vec3 node(std::string_view name) { return s.get<Animator3D>(e)->nodes[static_cast<usize>(system.rig("column.gltf")->node(name))].cols[3].xyz(); }
    const std::string& state(usize run = 0) { return s.get<Animator3D>(e)->runs[run].state; }
    void set(const char* name, float v, AnimatorController2D::Param::Type type = AnimatorController2D::Param::Type::Float) {
        std::string error;
        const bool ok = system.setParam(s, e, name, v, type, error);
        INFO(error);
        CHECK(ok);
    }
};
} // namespace

TEST_CASE("Animator 3D with an animator: states, transitions with their times, and triggers") {
    Stage g("param = go bool false\nparam = hop trigger\nstate = Rest 1 Bend\nstate = Slide 1 Slide\nonce = Slide\nstate = Hop 2 Step\nonce = Hop\nstart = Rest\n"
            "transition = Rest -> Slide in 0.5 : go\ntransition = Any -> Hop : hop\ntransition = Hop -> Rest : end\n");
    g.system.update(g.s, 0.0f);
    CHECK(g.state() == "Rest");
    CHECK(near(g.node("Hat"), {0, 3, 0}));
    g.set("go", 1.0f, AnimatorController2D::Param::Type::Bool);
    g.system.update(g.s, 0.25f); // half way through the fade, and 0.25 seconds into both
    CHECK(g.state() == "Slide");
    CHECK(g.s.get<Animator3D>(g.e)->runs[0].tracks.size() == 2);
    const float bent = math::kHalfPi * 0.25f * 0.5f; // half of the bend, as rotations fade
    CHECK(near(g.node("Hat") - g.node("Low"), {-2 * std::sin(bent), 1 + 2 * std::cos(bent), 0}));
    for (int i = 0; i < 20; ++i) g.system.update(g.s, 0.25f);
    CHECK(near(g.node("Low"), {2, 0, 0})); // at its end, and it stays
    g.set("hop", 1.0f, AnimatorController2D::Param::Type::Trigger);
    g.system.update(g.s, 0.15f);
    CHECK(g.state() == "Hop");
    CHECK(near(g.node("Hat"), {0, 3.5f, 0})); // twice as fast: 0.3 seconds into it
    g.system.update(g.s, 0.15f);
    CHECK(g.state() == "Hop");
    g.system.update(g.s, 0.0f);
    CHECK(g.state() == "Rest"); // it had ended, and the trigger is used up
    std::string error;
    CHECK(g.system.playState(g.s, g.e, "Slide", 0.0f, error));
    CHECK_FALSE(g.system.playState(g.s, g.e, "Fly", 0.0f, error));
    CHECK_FALSE(g.system.play(g.s, g.e, "Bend", {}, error)); // clips are the animator's matter
    CHECK_FALSE(g.system.setParam(g.s, g.e, "go", 1.0f, AnimatorController2D::Param::Type::Float, error));
}

TEST_CASE("Animator 3D with an animator: a blend mixes the clips on either side, in step") {
    Stage g("param = way float 0\nstate = Move 1\nblend = Move way : 0 Bend, 2 Slide\nstart = Move\n");
    g.system.update(g.s, 0.0f);
    g.set("way", 1.0f); // half of each: 1.5 seconds once round
    g.system.update(g.s, 0.75f);
    const float bent = math::kHalfPi * 0.5f * 0.5f; // Bend half way, counting half
    CHECK(near(g.node("Low"), {1.25f * 0.5f, 0, 0}));
    CHECK(near(g.node("Hat") - g.node("Low"), {-2 * std::sin(bent), 1 + 2 * std::cos(bent), 0}));
    g.set("way", -5.0f);
    g.system.update(g.s, 0.25f); // from half way, a quarter of Bend's one second
    CHECK(near(g.node("Hat"), {-2 * std::sin(math::kHalfPi * 0.75f), 1 + 2 * std::cos(math::kHalfPi * 0.75f), 0}));
    g.set("way", 50.0f);
    g.system.update(g.s, 0.0f);
    CHECK(near(g.node("Hat") - g.node("Low"), {0, 3, 0})); // only Slide
}

TEST_CASE("Animator 3D with an animator: a layer plays on one joint and those under it") {
    Stage g("param = arms float 0\nparam = wave bool false\nstate = Slide 1 Slide\nonce = Slide\nstart = Slide\n"
            "layer = Top arms Middle\nstate = Free 1\nstate = Wave 1 Bend\nonce = Wave\nstart = Free\ntransition = Free -> Wave in 0 : wave\n");
    g.system.update(g.s, 0.0f);
    g.system.update(g.s, 2.0f);
    CHECK(near(g.node("Hat"), {2, 3, 0}));
    g.set("wave", 1.0f, AnimatorController2D::Param::Type::Bool);
    g.system.update(g.s, 1.0f);
    CHECK(g.state(1) == "Wave");
    CHECK(near(g.node("Hat"), {2, 3, 0})); // it doesn't count yet
    g.set("arms", 1.0f);
    g.system.update(g.s, 0.0f);
    CHECK(near(g.node("Hat"), {0, 1, 0})); // bent, at the place where the slide has taken it
    CHECK(near(g.node("Low"), {2, 0, 0})); // the bottom keeps to the slide
}

TEST_CASE("Animator 3D with an animator: events come once each time round, in order, however long the frames") {
    Stage g("state = Bend 1 Bend\nstart = Bend\nevent = 0 begin Bend\nevent = 0.4 left Bend\nevent = 0.9 right Bend\nevent = 0.1 other Slide\n");
    for (const float dt : {1.0f / 60.0f, 0.07f, 0.5f, 1.7f}) {
        g.s.get<Animator3D>(g.e)->loaded.clear();
        std::string heard;
        float time = 0.0f;
        while (time < 3.35f) {
            const float step = std::min(dt, 3.35f - time + 1e-5f);
            for (const auto& ev : g.system.update(g.s, step)) {
                CHECK(ev.entity == g.e);
                heard += ev.name[0];
            }
            time += step;
        }
        INFO("frames of " << dt);
        CHECK(heard == "blrblrblrb");
    }
}

TEST_CASE("Animator 3D: root motion moves the object, or its character, instead of the model") {
    Stage g("state = Slide 1 Slide\nstart = Slide\n");
    Animator3D& a = *g.s.get<Animator3D>(g.e);
    a.rootMotion = true;
    g.s.transform(g.e).position = {5, 1, 0};
    g.s.transform(g.e).rotation = quat::fromEuler({0, math::kHalfPi, 0}); // its x is the world's -z
    g.s.transform(g.e).scale = {2, 2, 2};
    for (int i = 0; i < 150; ++i) g.system.update(g.s, 1.0f / 60.0f); // two seconds once round: 2 units, and then half a second
    CHECK(near(g.node("Low"), {0, 0, 0})); // the model stays in its place
    const float half = 1 * 2.0f * (0.015625f - 2 * 0.0625f + 0.25f) + 2 * (3 * 0.0625f - 2 * 0.015625f); // of the curve, at a quarter
    CHECK(near(g.s.transform(g.e).position, {5, 1, -2 * (2 + half)}, 0.01f));

    // With a character controller above it, that gets the velocity.
    const EntityId body = g.s.create("Body");
    g.s.setParent(g.e, body, kNoEntity, false);
    g.s.set<CharacterController3D>(body, {.velocity = {9, -3, 9}});
    g.s.transform(g.e).position = {};
    a.loaded.clear();
    g.system.update(g.s, 0.5f);
    const vec3 v = g.s.get<CharacterController3D>(body)->velocity;
    CHECK(near(v, {0, -3, -2 * half / 0.5f}, 0.01f));
    CHECK(near(g.s.transform(g.e).position, {}));

    // One that turns: the body does, and goes on round each time.
    a.animator.clear();
    a.clip = "Turn";
    a.fade = 0.0f;
    for (int i = 0; i < 90; ++i) g.system.update(g.s, 1.0f / 60.0f);
    CHECK(math::nearlyEqualRotation(g.s.worldRotation(body), quat::fromAxisAngle({0, 1, 0}, math::kHalfPi * 1.5f), 1e-3f));
    CHECK(math::transformDir(a.nodes[static_cast<usize>(g.system.rig("column.gltf")->node("Low"))], {1, 0, 0}).x == doctest::Approx(1.0f)); // not the model as well
    g.s.transform(body).rotation = {};

    // A clip that bends: Middle as the root, a quarter around Z, isn't a turn around up; and none is made of it.
    a.animator.clear();
    a.clip = "Bend";
    a.rootJoint = "Middle";
    g.s.transform(g.e).rotation = {};
    for (int i = 0; i < 30; ++i) g.system.update(g.s, 1.0f / 60.0f);
    CHECK(g.s.worldRotation(body).y == doctest::Approx(0.0f));
    CHECK(near(g.node("Hat"), {-2 * std::sqrt(0.5f), 1 + 2 * std::sqrt(0.5f), 0}, 0.06f)); // the bend shows
}

// --- Inverse kinematics (TODO 3.8, D-263) ---

namespace {
// A leg that hangs down: hips, thigh, knee, ankle, the last turned in its parent so that not everything lines up; and an arm's length for each bone.
Rig legRig() {
    Rig r;
    r.nodes = {{"Root", -1, {0, 2, 0}, quat::fromEuler({0, 0.7f, 0})}, {"Thigh", 0, {0.2f, 0, 0}, quat::fromEuler({0.1f, 0, 0.2f})}, {"Knee", 1, {0, -1, 0}, quat::fromEuler({0.5f, 0, 0})},
               {"Foot", 2, {0, -0.8f, 0}, quat::fromEuler({-0.3f, 0.4f, 0})}, {"Toe", 3, {0, 0, 0.2f}}};
    return r;
}
quat turnIn(const Rig& rig, const Pose& p, i32 node) {
    quat q;
    for (i32 n = node; n >= 0; n = rig.nodes[static_cast<usize>(n)].parent) q = p.places[static_cast<usize>(n)].rotation * q;
    return q;
}
} // namespace

TEST_CASE("inverse kinematics: a limb reaches, keeps its lengths and how its end is turned, and bends to the pole") {
    const Rig rig = legRig();
    std::mt19937 rng(3);
    const auto random = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
    const vec3 hip = nodeAt(rig, restPose(rig), "Thigh");
    for (int i = 0; i < 300; ++i) {
        Pose p = restPose(rig);
        p.places[1].rotation = quat::fromEuler({random(-1, 1), random(-1, 1), random(-1, 1)});
        const quat foot = turnIn(rig, p, 3);
        const vec3 way = math::normalize(vec3{random(-1, 1), random(-1, 1), random(-1, 1)}), pole = hip + vec3{random(-3, 3), random(-3, 3), random(-3, 3)};
        const float away = random(0.0f, 2.6f);
        REQUIRE(reachFor(rig, p, 3, hip + way * away, 1.0f, pole));
        const vec3 knee = nodeAt(rig, p, "Knee"), end = nodeAt(rig, p, "Foot");
        INFO("round " << i << ", " << away << " away");
        CHECK(near(end, hip + way * std::clamp(away, 0.2f, 1.8f), 5e-3f)); // as far as it can: the bones are 1 and 0.8
        CHECK(math::length(knee - hip) == doctest::Approx(1.0f).epsilon(0.001));
        CHECK(math::nearlyEqualRotation(turnIn(rig, p, 3), foot, 1e-3f));
        const auto aside = [&](vec3 v) { return v - hip - way * math::dot(v - hip, way); };
        if (math::length(aside(knee)) > 0.05f && math::length(aside(pole)) > 0.2f) CHECK(math::dot(math::normalize(aside(knee)), math::normalize(aside(pole))) > 0.995f);
    }
    // Half of the way with half the weight; none at all changes nothing; and a joint with too little above it can't.
    Pose p = restPose(rig);
    const vec3 from = nodeAt(rig, p, "Foot"), to = hip + vec3{0.4f, -1.2f, 0.3f};
    CHECK(reachFor(rig, p, 3, to, 0.5f));
    CHECK(near(nodeAt(rig, p, "Foot"), (from + to) * 0.5f, 2e-3f));
    const vec3 stays = nodeAt(rig, p, "Foot");
    CHECK(reachFor(rig, p, 3, {}, 0.0f));
    CHECK(near(nodeAt(rig, p, "Foot"), stays));
    CHECK_FALSE(reachFor(rig, p, 1, to));
    CHECK_FALSE(reachFor(rig, p, -1, to));
}

TEST_CASE("inverse kinematics: a head looks at a point, but no further round than it may") {
    const Rig rig = legRig();
    const i32 foot = rig.node("Foot");
    const auto ahead = [&](const Pose& p) { return math::rotate(turnIn(rig, p, foot) * math::conjugate(turnIn(rig, restPose(rig), foot)), {0, 0, 1}); };
    Pose p = restPose(rig);
    const vec3 eye = nodeAt(rig, p, "Foot"), target = eye + vec3{2, 1, 3};
    lookToward(rig, p, foot, target);
    CHECK(near(ahead(p), math::normalize(vec3{2, 1, 3})));
    CHECK(near(nodeAt(rig, p, "Foot"), eye));
    p = restPose(rig);
    lookToward(rig, p, foot, eye + vec3{5, 0, 0}, 1.0f, math::radians(30.0f));
    CHECK(near(ahead(p), {0.5f, 0, std::sqrt(0.75f)}));
    p = restPose(rig);
    lookToward(rig, p, foot, eye + vec3{5, 0, 0}, 0.5f);
    CHECK(near(ahead(p), {std::sqrt(0.5f), 0, std::sqrt(0.5f)}));
    lookToward(rig, p, foot, eye - ahead(p)); // right behind: somewhere round, not nowhere
    CHECK(std::isfinite(ahead(p).x));
}

TEST_CASE("Animator 3D: many at once are posed as each would be alone, with their events in order") { // D-386
    Stage g("state = Bend 1 Bend\nstart = Bend\nevent = 0.4 left Bend\n"), alone("state = Bend 1 Bend\nstart = Bend\nevent = 0.4 left Bend\n");
    const auto pace = [](int i) { return 0.5f + 0.01f * static_cast<float>(i); };
    std::vector<EntityId> all;
    for (int i = 0; i < 100; ++i) {
        all.push_back(g.s.duplicate(g.e));
        g.s.get<Animator3D>(all.back())->speed = pace(i);
    }
    usize events = 0;
    for (int f = 0; f < 50; ++f) {
        const auto heard = g.system.update(g.s, 1.0f / 30.0f);
        events += heard.size();
        for (usize i = 1; i < heard.size(); ++i) CHECK(std::ranges::find(all, heard[i - 1].entity) >= std::ranges::find(all, heard[i].entity)); // as they come in the scene: a duplicate is right after its original
    }
    CHECK(events >= 100);
    for (const int i : {0, 37, 99}) {
        Animator3D& one = *alone.s.get<Animator3D>(alone.e);
        one.loaded.clear();
        one.speed = pace(i);
        for (int f = 0; f < 50; ++f) alone.system.update(alone.s, 1.0f / 30.0f);
        const Animator3D& same = *g.s.get<Animator3D>(all[static_cast<usize>(i)]);
        REQUIRE(same.joints.size() == one.joints.size());
        for (usize k = 0; k < one.joints.size(); ++k) CHECK(near(same.joints[k].cols[3].xyz(), one.joints[k].cols[3].xyz(), 1e-5f));
    }
}

TEST_CASE("Animator 3D: Start Anywhere puts each somewhere else in the clip, without what it skipped") {
    Stage g("state = Bend 1 Bend\nstart = Bend\nevent = 0.1 early Bend\n");
    std::vector<EntityId> all;
    for (int i = 0; i < 40; ++i) {
        all.push_back(g.s.duplicate(g.e));
        g.s.get<Animator3D>(all.back())->startAnywhere = true;
    }
    usize early = g.system.update(g.s, 0.001f).size();
    CHECK(early <= 1);
    std::array<int, 4> quarters{};
    for (const EntityId e : all) ++quarters[static_cast<usize>(g.s.get<Animator3D>(e)->runs[0].tracks[0].phase * 4.0f) % 4];
    for (const int n : quarters) CHECK(n >= 5);
    for (int i = 0; i < 100; ++i) early += g.system.update(g.s, 0.01f).size();
    CHECK(early >= 40); // and then each plays on from there
    CHECK(early <= 42);
}

TEST_CASE("decals on characters: a decal keeps its place on the skin from when it's there, and another when it's moved") {
    Project p;
    Scene s;
    AnimatorSystem3D system;
    system.setAssets(&p.db);
    const EntityId body = s.create("Body"), model = s.create("Model", body), beside = s.create("Beside", body), plain = s.create("Plain", model), hand = s.create("Hand", model), held = s.create("Held", hand);
    MeshRenderer mesh;
    mesh.model = "column.gltf";
    s.set(model, mesh);
    s.set<Animator3D>(model, {.clip = "Bend", .loop = false});
    s.transform(body).position = {10, 0, 0};
    for (const EntityId e : {beside, held}) s.set<Decal>(e, {.onCharacter = true});
    s.set<Decal>(plain, {});
    s.transform(beside).position = {0, 2.5f, 0.3f}; // under what moves the model, not under the model
    s.set<JointFollower>(hand, {.joint = "High"});
    s.transform(held).position = {0, 0.5f, 0.3f};
    const auto now = [&](EntityId e) { // where the skin has taken it, by the joint above the bend
        return math::transformPoint(s.worldMatrix(model) * s.get<Animator3D>(model)->joints[2], s.get<Decal>(e)->stuckAt.cols[3].xyz());
    };
    system.update(s, 1.0f); // all the way, in one step: it was placed on the model at rest
    CHECK(s.get<Decal>(beside)->stuckTo == model);
    CHECK_FALSE(s.exists(s.get<Decal>(plain)->stuckTo));
    CHECK(near(s.get<Decal>(beside)->stuckAt.cols[3].xyz(), {0, 2.5f, 0.3f}));
    CHECK(near(now(beside), {10 - 1.5f, 1, 0.3f}));
    CHECK(near(s.get<Decal>(held)->stuckAt.cols[3].xyz(), {0, 2.5f, 0.3f}));
    s.transform(beside).position = {-1, 1, 0.3f}; // onto it as it is now
    system.update(s, 0.0f);
    CHECK(near(s.get<Decal>(beside)->stuckAt.cols[3].xyz(), {0, 2, 0.3f}));
    const math::mat4 before = s.get<Decal>(beside)->stuckAt;
    s.get<Animator3D>(model)->clip = "Slide";
    for (int i = 0; i < 30; ++i) system.update(s, 1.0f / 30.0f);
    CHECK(std::memcmp(&before, &s.get<Decal>(beside)->stuckAt, sizeof before) == 0);
    CHECK(near(s.get<Decal>(held)->stuckAt.cols[3].xyz(), {0, 2.5f, 0.3f}));
    CHECK(onSkin(s, plain).character == model);
    s.remove<Animator3D>(model);
    CHECK_FALSE(s.exists(onSkin(s, beside).character));
}
