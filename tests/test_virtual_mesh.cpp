// Virtualized geometry's hierarchy (TODO 4.14, D-289): clusters of a mesh at every level of detail, and the choice the
// GPU makes among them, worked out here on the CPU.
#include <ayana/render/VirtualMesh.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>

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
