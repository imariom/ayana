// Morph targets (TODO 9.7, D-454): reading them from a file, and how clips change and blend them. No GPU. The model: tests/gameplay/morphs/make_face.py.
#include <ayana/assets/Import.h>
#include <ayana/render/Mesh.h>
#include <ayana/scene/Animation3D.h>
#include <doctest/doctest.h>

#include <algorithm>

using namespace ayana;
using namespace ayana::scene;
using math::vec3;

namespace {
const std::filesystem::path kFace = std::filesystem::path(AYANA_SOURCE_DIR) / "tests/gameplay/morphs/project/Assets/Models/face.gltf";
bool near(vec3 a, vec3 b, float by = 1e-3f) { return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)}) < by; }
const assets::ShapeChange* changeOf(const assets::ModelMesh& m, u32 shape) {
    const auto it = std::ranges::find(m.changes, shape, &assets::ShapeChange::shape);
    return it == m.changes.end() ? nullptr : &*it;
}
} // namespace

TEST_CASE("morph targets: they come from the file by name, in every form, and from the cache") {
    const std::filesystem::path cache = std::filesystem::temp_directory_path() / "ayana_morphs_test";
    std::filesystem::remove_all(cache);
    for (const assets::ModelForm form : {assets::ModelForm::Whole, assets::ModelForm::Parts, assets::ModelForm::Animated})
        for (int round = 0; round < 2; ++round) {
            std::string error;
            const auto m = assets::importModel(kFace, {.clusters = true}, cache, &error, form);
            INFO(error << " form " << static_cast<int>(form) << " round " << round);
            REQUIRE(m);
            REQUIRE(m->shapes.size() == 3); // the face and the lid share Wide
            CHECK(m->shapes[0].name == "Wide");
            CHECK(m->shapes[1].name == "Nose");
            CHECK(m->shapes[2].name == "Shape 1");
            CHECK(m->shapes[0].rest == 0.0f);
            CHECK(m->shapes[1].rest == 0.25f);
            REQUIRE(m->meshes.size() == (form == assets::ModelForm::Parts ? 3u : 1u));
            const assets::ModelMesh& face = m->meshes[0];
            CHECK_FALSE(face.clusters);
            const assets::ShapeChange *wide = changeOf(face, 0), *nose = changeOf(face, 1);
            REQUIRE(wide);
            REQUIRE(nose);
            CHECK(nose->moved.size() < 81); // only those that move
            for (const auto& v : wide->moved) {
                const vec3 at = face.vertices[v.vertex].position;
                CHECK(near(v.position, {(std::abs(std::abs(at.x) - 0.2f) < 1e-3f ? 1.0f : 0.5f) * at.x, 0, 0})); // the small lid has its own
            }
            float most = 0.0f;
            for (const auto& v : nose->moved) {
                most = std::max(most, v.position.z);
                CHECK(math::length(face.vertices[v.vertex].normal + v.normal) == doctest::Approx(1.0f).epsilon(1e-3));
            }
            CHECK(most == doctest::Approx(0.8f));
            if (form != assets::ModelForm::Animated) continue;
            REQUIRE(m->clips.size() == 2);
            CHECK(m->clips[0].channels.empty());
            CHECK(m->clips[0].shapes.size() == 2);
            CHECK(m->clips[0].seconds == 1.0f);
            CHECK(m->clips[1].shapes[1].values.size() == 6);
            CHECK(m->joints[0].boxMax.x >= 1.5f); // room for its shapes
            CHECK(m->joints[0].boxMax.z >= 0.8f);
        }
    const auto half = assets::importModel(kFace, {.scale = 0.5f}, {}, nullptr, assets::ModelForm::Whole);
    REQUIRE(half);
    float most = 0.0f;
    for (const auto& v : changeOf(half->meshes[0], 1)->moved) most = std::max(most, v.position.z);
    CHECK(most == doctest::Approx(0.4f));
    std::filesystem::remove_all(cache);
}

TEST_CASE("morph targets: vertices split for their tangents change shape with the one they were") {
    assets::ModelMesh m;
    // Two triangles on one edge, whose pictures lie mirrored: the edge's vertices need two tangents.
    m.vertices = {{{0, 0, 0}, {0, 0, 1}, {0, 0}}, {{0, 1, 0}, {0, 0, 1}, {0, 1}}, {{1, 0, 0}, {0, 0, 1}, {1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {1, 0}}};
    m.indices = {0, 2, 1, 0, 1, 3};
    m.changes = {{.shape = 4, .moved = {{0, {0, 0, 1}, {}}, {1, {0, 0, 2}, {}}}}};
    assets::generateTangents(m);
    REQUIRE(m.vertices.size() == 6);
    REQUIRE(m.changes[0].moved.size() == 4);
    for (const auto& v : m.changes[0].moved) CHECK(v.position.z == (m.vertices[v.vertex].position.y > 0.5f ? 2.0f : 1.0f));
}

TEST_CASE("morph targets: clips move them between their keys, and poses blend them") {
    const auto m = assets::importModel(kFace, {}, {}, nullptr, assets::ModelForm::Animated);
    REQUIRE(m);
    const Rig rig = Rig::of(assets::ModelData(*m));
    const auto after = [&](std::string_view clip, float seconds) {
        Pose pose = restPose(rig);
        sampleClip(*rig.clip(clip), seconds, pose);
        return pose;
    };
    CHECK(restPose(rig).shapes == std::vector<float>{0.0f, 0.25f, 0.0f});
    CHECK(after("Talk", 0.25f).shapes[0] == doctest::Approx(0.5f));
    CHECK(after("Talk", 0.5f).shapes[0] == doctest::Approx(1.0f));
    CHECK(after("Sniff", 0.5f).shapes[1] == doctest::Approx(0.5f));
    CHECK(after("Sniff", 0.25f).shapes[1] == doctest::Approx(0.15625f)); // slow at first: cubic
    Pose mixed = after("Talk", 0.5f);
    blendPose(mixed, after("Sniff", 1.0f), 0.5f);
    CHECK(mixed.shapes[0] == doctest::Approx(0.5f));
    CHECK(mixed.shapes[1] == doctest::Approx(0.625f));
    // A layer, of some joints only: what its clip says counts, and the rest stays.
    Pose layered = after("Talk", 0.5f), other = restPose(rig);
    other.shapes = {0.0f, 1.0f, 1.0f};
    other.said = {false, true, false};
    blendPose(layered, other, 1.0f, std::vector<float>(rig.nodes.size(), 0.0f));
    CHECK(layered.shapes == std::vector<float>{1.0f, 1.0f, 0.0f});
}

TEST_CASE("morph targets: a mesh is written with its shapes, and only where they move it") {
    const auto m = assets::importModel(kFace, {}, {}, nullptr, assets::ModelForm::Parts);
    REQUIRE(m);
    const auto morph = render::MeshMorph::of(m->meshes[0]);
    REQUIRE(morph);
    CHECK_FALSE(morph->shownBy(std::vector<float>{0.0f, 0.0f, 1.0f})); // the tail's
    CHECK(morph->shownBy(std::vector<float>{0.0f, 0.1f, 0.0f}));
    std::vector<render::Vertex> out = morph->vertices;
    vec3 low, high;
    morph->write(std::vector<float>{1.0f, 0.5f, 0.0f}, out.data(), low, high);
    CHECK(near(low, {-1.5f, -1.0f, 0.0f}));
    CHECK(near(high, {1.5f, 1.0f, 0.4f}));
    for (const render::Vertex& v : out) CHECK(math::length(v.normal) == doctest::Approx(1.0f).epsilon(1e-4));
    morph->write(std::vector<float>{0.0f, 0.0f, 0.0f}, out.data(), low, high); // and back
    for (usize i = 0; i < out.size(); ++i) CHECK(near(out[i].position, morph->vertices[i].position, 1e-6f));
}

TEST_CASE("morph targets: a simpler version of a mesh keeps the points that its shapes need") {
    const auto m = assets::importModel(kFace, {}, {}, nullptr, assets::ModelForm::Parts);
    REQUIRE(m);
    assets::ModelMesh flat = m->meshes[0];
    flat.changes.clear();
    assets::makeLevels(flat);
    REQUIRE_FALSE(flat.levels.empty());
    CHECK(flat.levels.front().error < 1e-3f); // without its shapes it's a square
    for (const assets::ModelLevel& l : m->meshes[0].levels) CHECK(l.error > 1e-3f);
}
