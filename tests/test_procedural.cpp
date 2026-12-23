// Procedural content (TODO 4.21, D-296): a Scatter places things by its rules on the ground below, the same each time;
// a Road lies on the ground with fences along it; both are made again when their rules change, and not when the scene
// is saved and read back.
#include <ayana/scene/Procedural.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace ayana;
using math::vec3;
using scene::EntityId;

namespace {
// Flat at 0 for x below 5; a slope of 45 degrees up to x = 10; then a plateau at 5.
float heightAt(float x) { return x < 5.0f ? 0.0f : x < 10.0f ? x - 5.0f : 5.0f; }
std::optional<scene::GroundHit> ground(vec3 from, vec3 to) {
    if (from.y < heightAt(from.x) || to.y > heightAt(from.x)) return std::nullopt;
    const vec3 n = from.x >= 5.0f && from.x < 10.0f ? math::normalize(vec3{-1, 1, 0}) : vec3{0, 1, 0};
    return scene::GroundHit{{from.x, heightAt(from.x), from.z}, n};
}

std::vector<EntityId> placed(const scene::Scene& s, EntityId owner) {
    std::vector<EntityId> out;
    for (const EntityId c : s.children(owner))
        if (s.has<scene::Generated>(c)) out.push_back(c);
    return out;
}

scene::ScatterRule tree() {
    scene::ScatterRule r;
    r.name = "Tree";
    r.density = 0.2f;
    r.spacing = 1.5f;
    r.maxSlope = 20.0f;
    r.maxHeight = 3.0f;
    r.size = {0.4f, 3.0f, 0.4f};
    return r;
}
} // namespace

TEST_CASE("procedural: a scatter keeps to its rules, places the same each time, and again when they change") {
    scene::Scene s;
    const EntityId forest = s.create("Forest");
    scene::Scatter sc;
    sc.size = {30, 30};
    sc.rules.push_back(tree());
    scene::ScatterRule rock;
    rock.name = "Rock";
    rock.mesh = render::MeshId::Sphere;
    rock.density = 0.3f;
    rock.spacing = 0.5f;
    rock.minSlope = 30.0f; // only on the slope
    rock.maxSlope = 60.0f;
    sc.rules.push_back(rock);
    s.set(forest, sc);
    REQUIRE(scene::stale(s, forest));
    const usize n = scene::generate(s, forest, ground);
    CHECK_FALSE(scene::stale(s, forest));
    const std::vector<EntityId> made = placed(s, forest);
    REQUIRE(made.size() == n);
    int trees = 0, rocks = 0;
    std::vector<vec3> treesAt;
    for (const EntityId e : made) {
        const vec3 at = s.worldMatrix(e).cols[3].xyz();
        const std::string& name = s.name(e);
        if (name == "Tree") {
            ++trees;
            CHECK(at.x < 5.0f);                  // on the flat and low: not the slope, not the plateau
            CHECK(at.y >= 1.2f - 1e-4f); // standing on it, half its height up: 3 tall, made 0.8 to 1.2 as large
            CHECK(at.y <= 1.8f + 1e-4f);
            treesAt.push_back(at);
        } else {
            ++rocks;
            CHECK(at.x >= 5.0f);
            CHECK(at.x < 10.0f);
        }
    }
    CHECK(trees > 20);
    CHECK(rocks > 5);
    for (usize i = 0; i < treesAt.size(); ++i)
        for (usize j = i + 1; j < treesAt.size(); ++j) CHECK(math::length(treesAt[i] - treesAt[j]) >= 1.5f - 1e-4f);

    // The same again: the same things in the same places, the same objects.
    const Guid first = s.guid(made.front());
    const vec3 firstAt = s.worldMatrix(made.front()).cols[3].xyz();
    CHECK(scene::generate(s, forest, ground) == n);
    REQUIRE(!placed(s, forest).empty());
    CHECK(s.guid(placed(s, forest).front()) == first);
    CHECK(s.worldMatrix(placed(s, forest).front()).cols[3].xyz() == firstAt);

    // A rule changes: it's out of date, and made again with more.
    s.get<scene::Scatter>(forest)->rules[0].density = 0.4f;
    CHECK(scene::stale(s, forest));
    CHECK(scene::generateStale(s, ground) == 1);
    CHECK(placed(s, forest).size() > n);

    // Saved and read back: still up to date.
    const auto again = scene::readScene(scene::writeScene(s));
    REQUIRE(again);
    for (const EntityId e : again->all())
        if (again->has<scene::Scatter>(e)) CHECK_FALSE(scene::stale(*again, e));
}

TEST_CASE("procedural: a scatter painted only on part of its box places things only there") {
    scene::Scene s;
    const EntityId forest = s.create("Forest");
    scene::Scatter sc;
    sc.size = {4, 4};
    sc.cell = 1.0f;
    sc.paintedOnly = true;
    scene::ScatterRule r = tree();
    r.density = 2.0f;
    r.spacing = 0.1f;
    sc.rules.push_back(r);
    const auto [nx, nz] = scene::scatterCells(sc);
    REQUIRE(nx == 4);
    sc.painted.assign(static_cast<usize>(nx * nz), 0);
    for (i32 z = 0; z < nz; ++z)
        for (i32 x = 0; x < 2; ++x) sc.painted[static_cast<usize>(z * nx + x)] = 1; // the -X half
    s.transform(forest).position = {-10, 0, 0};
    s.set(forest, sc);
    scene::generate(s, forest, ground);
    const std::vector<EntityId> made = placed(s, forest);
    CHECK(made.size() > 5);
    for (const EntityId e : made) CHECK(s.worldMatrix(e).cols[3].xyz().x <= -10.0f + 1e-4f);
}

TEST_CASE("procedural: a road lies on the ground along its curve, with fences along both sides") {
    scene::Scene s;
    const EntityId way = s.create("Way");
    scene::Road road;
    road.points = {{-4, 0, 0}, {4, 0, 2}, {12, 0, 2}}; // up the slope and onto the plateau
    road.step = 1.0f;
    road.fenceSpacing = 2.0f;
    s.set(way, road);
    scene::generate(s, way, ground);
    int pieces = 0, posts = 0, rails = 0;
    for (const EntityId e : placed(s, way)) {
        const vec3 at = s.worldMatrix(e).cols[3].xyz();
        const std::string& name = s.name(e);
        if (name == "Road") {
            ++pieces;
            // On the ground, half its thickness above; a piece across the foot of the slope rides a little higher.
            CHECK(std::abs(at.y - (heightAt(at.x) + 0.05f)) < 0.2f);
        }
        if (name == "Fence Post") ++posts;
        if (name == "Fence Rail") ++rails;
    }
    CHECK(pieces >= 15); // some 16 units of road, a piece each unit
    CHECK(pieces <= 20);
    CHECK(posts >= 14); // every 2 units, on both sides
    CHECK(rails >= posts - 2);
    // Moved, it's laid again where it now is.
    CHECK_FALSE(scene::stale(s, way));
    s.get<scene::Road>(way)->points.back() = {12, 0, 8};
    CHECK(scene::stale(s, way));
}
