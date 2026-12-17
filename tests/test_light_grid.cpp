// Which lights reach which part of a 3D view (TODO 2.4), against asking every light. No GPU.
#include <ayana/render/LightGrid.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace ayana;

TEST_CASE("light grid: every light that reaches a point is in the list of the point's cell") {
    std::mt19937 rng(3);
    const auto random = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
    usize listed = 0, asked = 0;
    for (int round = 0; round < 12; ++round) {
        render::Camera camera;
        camera.position = {random(-5, 5), random(0, 5), random(-5, 5)};
        camera.rotation = math::quat::fromEuler({random(-0.8f, 0.8f), random(-3, 3), random(-0.5f, 0.5f)});
        camera.orthoHeight = round % 3 == 2 ? 12.0f : 0.0f;
        const float aspect = random(0.6f, 2.4f);
        std::vector<render::LocalLight> lights;
        for (int i = 0; i < 80; ++i) lights.push_back({.position = {random(-20, 20), random(-3, 8), random(-20, 20)}, .range = random(0.3f, 9.0f)});
        render::LightGrid grid;
        grid.build(lights, camera, aspect);
        for (int i = 0; i < 4000; ++i) {
            const float x = random(0, 1), y = random(0, 1), away = std::exp(random(-3, 4));
            const render::ViewRay ray = camera.ray({x * 2 - 1, 1 - y * 2}, aspect);
            const math::vec3 p = ray.origin + ray.direction * away;
            const float depth = math::dot(p - camera.position, camera.forward());
            const std::span<const u32> list = grid.lightsAt(x, y, depth);
            ++asked;
            listed += list.size();
            for (u32 n = 0; n < lights.size(); ++n)
                if (math::length(lights[n].position - p) < lights[n].range) {
                    INFO("round ", round, ", light ", n, ", depth ", depth);
                    REQUIRE(std::ranges::find(list, n) != list.end());
                }
        }
    }
    INFO("a list has ", static_cast<double>(listed) / static_cast<double>(asked), " lights");
    CHECK(listed < asked * 12); // of 80: it does leave most out
}

TEST_CASE("light grid: no lights, and none in view") {
    render::LightGrid grid;
    grid.build({}, {}, 1.0f);
    CHECK(grid.lightsAt(0.5f, 0.5f, 3.0f).empty());
    const std::vector<render::LocalLight> behind{{.position = {0, 2, 30}, .range = 2.0f}};
    grid.build(behind, {}, 1.0f);
    CHECK(grid.cells.size() == render::LightGrid::kCells);
}
