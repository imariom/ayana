// Virtualized geometry's hierarchy (TODO 4.14, D-289): clusters of a mesh at every level of detail, and the choice the
// GPU makes among them, worked out here on the CPU.
#include "BumpyModel.h"

#include <ayana/assets/Import.h>
#include <ayana/render/Mesh.h>
#include <ayana/render/RenderWorld.h>
#include <ayana/render/VirtualMesh.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>

using namespace ayana;
using namespace ayana::render;

namespace {
// The GPU's rule (virtual_geometry.slang): a cluster is drawn if its group is too coarse to be seen as it is from here,
// and the group it came from would be fine enough. Errors in pixels at `away`, for a view 1000 pixels high.
u64 trianglesAt(const VirtualMeshData& m, float away) {
    const auto pixels = [&](float error, math::vec4 sphere) {
        const float d = std::max(away - sphere.w, 0.05f);
        return error / d * 1000.0f;
    };
    u64 n = 0;
    for (const auto& c : m.clusters) {
        const bool coarse = c.errors.x > 1e29f || pixels(c.errors.x, c.group) > 1.0f;
        const bool fineBelow = c.refined.w < 0.0f || pixels(c.errors.y, c.refined) <= 1.0f;
        if (coarse && fineBelow) n += c.triangles;
    }
    return n;
}
} // namespace

TEST_CASE("virtual mesh: clusters of at most 128 triangles, by level, fewer each level, and fewer drawn further away") {
    const LargeMesh rock = makeRock(5);
    REQUIRE(rock.indices.size() / 3 == 20480);
    const VirtualMeshData m = buildVirtualMesh(rock);
    CHECK(m.sourceTriangles == 20480);
    REQUIRE(m.levels.size() >= 3);
    CHECK(m.levels[0].indexCount / 3 == 20480); // the full mesh first
    for (usize l = 1; l < m.levels.size(); ++l) CHECK(m.levels[l].indexCount < m.levels[l - 1].indexCount);
    for (const auto& c : m.clusters) {
        CHECK(c.triangles <= 128);
        CHECK(c.triangles > 0);
    }
    CHECK(m.clusters.back().errors.x > 1e29f); // the simplest is never simplified further
    // Nearer: more detail, up to the full mesh; far: the simplest, never nothing.
    const u64 near = trianglesAt(m, 1.5f), middle = trianglesAt(m, 40.0f), far = trianglesAt(m, 4000.0f);
    CHECK(near <= 20480);
    CHECK(near > middle);
    CHECK(middle >= far);
    CHECK(far > 0);
    CHECK(far <= m.levels.back().indexCount / 3 + 128);
}

TEST_CASE("virtual mesh: a cut at an error is a whole mesh, coarser as the error grows; the rock's shape for picking") {
    const VirtualMeshData m = buildVirtualMesh(makeRock(5));
    CHECK(cutAt(m, 0.0f).size() == u64{20480} * 3); // nothing allowed: the full mesh
    usize previous = cutAt(m, 0.0f).size();
    for (float e = 1e-4f; e < 1.0f; e *= 4.0f) {
        const std::vector<u32> cut = cutAt(m, e);
        CAPTURE(e);
        CHECK(cut.size() % 3 == 0);
        CHECK(cut.size() <= previous);
        CHECK(!cut.empty());
        // Closed, as the rock is: every edge has its other way round in some triangle (no cracks between clusters).
        std::map<std::pair<u32, u32>, int> edges;
        for (usize i = 0; i < cut.size(); i += 3)
            for (usize k = 0; k < 3; ++k) ++edges[{cut[i + k], cut[i + (k + 1) % 3]}];
        // (The simplifier may fold a sliver over, so an edge can be in two triangles the same way round: not a crack.)
        int open = 0;
        for (const auto& [edge, n] : edges)
            if (!edges.contains({edge.second, edge.first})) ++open;
        CHECK(open == 0);
        previous = cut.size();
    }
    const MeshData& shape = rockShape();
    CHECK(shape.indices.size() == u64{1280} * 3);
    for (const Vertex& v : shape.vertices) CHECK(math::length(v.position) < 1.4f);
}

TEST_CASE("virtual mesh: each level's geometry comes before the finer ones', in pieces that say what they are") {
    VirtualMeshData m = buildVirtualMesh(makeRock(5));
    const VirtualMeshData whole = m;
    for (usize l = 0; l < m.levels.size(); ++l) {
        const auto& level = m.levels[l];
        for (u32 i = 0; i < level.indexCount; ++i) CHECK_MESSAGE(m.indices[level.firstIndex + i] < level.firstVertex + level.vertexCount, "level ", l);
        if (l > 0) CHECK(m.levels[l - 1].firstIndex == level.firstIndex + level.indexCount);
    }
    CHECK(m.levels.back().firstIndex == 0);
    const assets::VirtualSource s = assets::sourceOf(std::move(m));
    CHECK(s.vertexCount == whole.vertices.size());
    std::vector<assets::VirtualVertex> vertices(s.vertexCount);
    std::vector<u32> indices(s.indexCount);
    u32 level = ~0u;
    for (const auto& p : s.pieces) {
        CHECK(p.level <= level);
        level = p.level;
        const auto bytes = s.read(p);
        REQUIRE(bytes);
        if (p.indices) std::memcpy(indices.data() + p.first, bytes->data(), bytes->size());
        else std::memcpy(vertices.data() + p.first, bytes->data(), bytes->size());
    }
    CHECK(indices == whole.indices);
    CHECK(std::memcmp(vertices.data(), whole.vertices.data(), vertices.size() * sizeof(vertices[0])) == 0);
    for (const math::vec3 n : {math::vec3{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {0, -1, 0}, {0.5f, -0.3f, -0.8f}, {-0.6f, 0.7f, 0.1f}})
        CHECK(math::length(assets::unfoldNormal(assets::foldNormal(n)) - math::normalize(n)) < 1e-3f);
}

TEST_CASE("virtual mesh: a model imported as one keeps its clusters in a file, and is a simpler mesh besides (D-362)") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("ayana_virtual_import-" + std::to_string(std::random_device{}()));
    fs::create_directories(dir);
    bumpy::write(dir, "ball", {.around = 256});
    bumpy::write(dir, "small", {.around = 64});
    assets::ImportSettings text;
    assets::ModelImport{.clusters = true}.store(text);
    const assets::ModelImport on = assets::ModelImport::from(text);
    CHECK(on.clusters);
    std::string error;
    for (int again = 0; again < 3; ++again) { // made; from the cache; and made again, as its file is gone
        CAPTURE(again);
        const auto model = assets::importModel(dir / "ball.gltf", on, dir / "cache", &error);
        REQUIRE_MESSAGE(model, error);
        REQUIRE(model->meshes.size() == 1);
        const assets::ModelMesh& mesh = model->meshes[0];
        REQUIRE(mesh.clusters);
        const assets::VirtualSource& s = *mesh.clusters;
        CHECK(s.sourceTriangles == bumpy::triangles(256));
        CHECK(s.bytes.empty());
        REQUIRE(fs::exists(s.file));
        CHECK(fs::file_size(s.file) == u64{s.vertexCount} * 32 + u64{s.indexCount} * 4);
        CHECK(model->kept.size() == 2);
        for (const std::string& file : model->kept) CHECK(fs::exists(dir / "cache" / file));
        for (const auto& p : s.pieces) CHECK(s.read(p));
        CHECK(mesh.indices.size() / 3 <= 20'000);
        CHECK(mesh.tangents.size() == mesh.vertices.size());
        CHECK_FALSE(mesh.levels.empty());
        for (const auto& l : mesh.levels)
            for (const u32 i : l.indices) REQUIRE(i < mesh.vertices.size());
        for (const auto& v : mesh.vertices) { // on the ball, with its picture where it was
            const float around = std::atan2(-v.position.z, v.position.x) / math::kTwoPi, u = v.uv.x * 0.5f - around;
            if (std::abs(v.position.y) < 0.9f) CHECK(std::abs(u - std::round(u)) < 1e-3f);
        }
        if (again == 1) fs::remove(s.file);
    }
    // None for a small one, an animated one, or without a place to keep it: then it's in memory.
    CHECK_FALSE(assets::importModel(dir / "small.gltf", on, dir / "cache")->meshes[0].clusters);
    CHECK_FALSE(assets::importModel(dir / "ball.gltf", on, dir / "cache", nullptr, assets::ModelForm::Animated)->meshes[0].clusters);
    CHECK_FALSE(assets::importModel(dir / "ball.gltf", {}, dir / "cache")->meshes[0].clusters);
    const auto unkept = assets::importModel(dir / "ball.gltf", on, {});
    REQUIRE(unkept->meshes[0].clusters);
    CHECK(unkept->kept.empty());
    CHECK(unkept->meshes[0].clusters->read(unkept->meshes[0].clusters->pieces.back()));
    fs::remove_all(dir);
}

TEST_CASE("mesh: every built-in shape faces outward and fits its collider's size") {
    using render::MeshId;
    const std::pair<MeshId, math::vec3> kSizes[] = {{MeshId::Plane, {1, 0, 1}}, {MeshId::Cube, {1, 1, 1}}, {MeshId::Sphere, {1, 1, 1}},
                                              {MeshId::Capsule, {1, 2, 1}}, {MeshId::Cylinder, {1, 1, 1}}, {MeshId::Cone, {1, 1, 1}}};
    for (const auto& [id, size] : kSizes) {
        CAPTURE(static_cast<int>(id));
        const render::MeshData& m = render::shapeOf(id);
        REQUIRE(m.tangents.size() == m.vertices.size());
        math::vec3 lo(1e9f), hi(-1e9f);
        for (const render::Vertex& v : m.vertices) {
            lo = math::min(lo, v.position);
            hi = math::max(hi, v.position);
            CHECK(math::length(v.normal) == doctest::Approx(1.0f));
        }
        CHECK(math::length(hi - lo - size) < 0.01f);
        for (usize i = 0; i + 2 < m.indices.size(); i += 3) {
            const render::Vertex &a = m.vertices[m.indices[i]], &b = m.vertices[m.indices[i + 1]], &c = m.vertices[m.indices[i + 2]];
            const math::vec3 across = math::cross(b.position - a.position, c.position - a.position);
            if (math::length(across) < 1e-7f) continue; // at a sphere's pole
            CHECK(math::dot(across, a.normal + b.normal + c.normal) > 0.0f);
        }
    }
}
