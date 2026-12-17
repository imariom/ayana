// Animated models: reading them, poses, and the Animator 3D (TODO 3.6, D-261). No GPU.
#include "AnimatedModel.h"

#include <ayana/assets/Import.h>
#include <ayana/scene/Animation3D.h>
#include <doctest/doctest.h>

#include <algorithm>

using namespace ayana;
using namespace ayana::scene;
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
        REQUIRE(m->clips.size() == 3);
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
    CHECK(s.get<Animator3D>(e)->tracks.size() == 2);
    CHECK(near(hat(), {-2 * std::sqrt(0.5f), 1 + 2 * std::sqrt(0.5f), 0}));
    system.update(s, 0.2f);
    CHECK(s.get<Animator3D>(e)->tracks.size() == 1); // the old one is gone
    CHECK(near(hat(), {0, 3.5f, 0}));
    s.get<Animator3D>(e)->clip = "Bend"; // setting the field fades as well
    system.update(s, 0.1f);
    CHECK(s.get<Animator3D>(e)->tracks.size() == 2);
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
