// Reflections by rays (D-385): a mirror shows what's nowhere in the picture, as it is. Where the device has no rays, the screen's in their place.
#include "Room.h"

#include <ayana/render/Mesh.h>
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <format>

using namespace ayana;
using math::vec3;
using test::Picture;
using test::Room;

namespace {

// The mirror is the wall at z -4. The camera looks at it from z 2; what's at the other end, z 4, is behind the camera, and seems to stand at z -12.
struct MirrorRoom : Room {
    MirrorRoom(float roughness = 0.0f) {
        if (!ok) return;
        mirror({0, 0, -4.05f}, {8, 4, 0.1f}, roughness);
        camera.position = {0, 0, 2};
        camera.lookAt({0, 0, -4});
        world.post.tracedReflections = 1.0f;
    }
    bool traces() const { return device->info().rayQueries; }
    // Where something `x` to the side and `y` up at z 4 shows up in the picture.
    vec3 seen(const Picture& p, float x, float y = 0.0f) const {
        const float far = 14.0f * std::tan(camera.fovY * 0.5f) * 2.0f;
        return p.at(0.5f + x / far, 0.5f - y / far);
    }
    render::GpuMaterial& material(vec3 color) {
        render::GpuMaterial& m = *glows.emplace_back(std::make_unique<render::GpuMaterial>());
        m.asset.baseColor = color;
        m.asset.roughness = 1.0f;
        return m;
    }
};
#define SKIP_WITHOUT_RAYS(r)                                                          \
    REQUIRE((r).ok);                                                                  \
    if (!(r).traces()) {                                                              \
        MESSAGE("no ray queries on " << (r).device->info().adapterName);              \
        return;                                                                       \
    }

} // namespace

TEST_CASE("traced reflections: a mirror shows what's behind the camera, without a probe") {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    r.lamp({-2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {0, 0, 1});
    r.lamp({2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {1, 0, 0});
    const Picture on = r.run(1); // from the first frame on
    CHECK(r.seen(on, -2).z > 200);
    CHECK(r.seen(on, -2).x < 20);
    CHECK(r.seen(on, 2).x > 200);
    CHECK(r.seen(on, 2).z < 20);
    CHECK(r.seen(on, 0).x < 5);
    CHECK(r.seen(on, -2, 1.2f).z < 20); // above them, nothing
    // One goes, one moves: so do their pictures.
    r.world.draws.erase(r.world.draws.begin() + 1);
    r.world.draws.back().model = math::translation({0, 0.5f, 3.95f}) * math::scaling(vec3{1, 1, 0.1f});
    const Picture then = r.run(1);
    CHECK(r.seen(then, -2).z < 5);
    CHECK(r.seen(then, 2).x < 5);
    CHECK(r.seen(then, 0, 0.5f).x > 200);
    // Rougher: smeared over more of the wall, and a matt wall mirrors nothing.
    r.world.draws[0].material.roughness = 0.9f;
    CHECK(r.seen(r.run(1), 0, 0.5f).x < 5);
    r.world.draws.resize(1); // nothing to hit but itself
    CHECK(r.seen(r.run(2), 0).x < 5);
    r.world.post.tracedReflections = 0.0f;
    CHECK(r.seen(r.run(1), 0).x < 5);
}

TEST_CASE("traced reflections: pictures, holes and colors are as on the thing itself") {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    // Left half green, right half see-through, on a sheet 4 wide that faces the mirror. A blue lamp stands behind its right side, and a red one behind the left.
    std::vector<std::array<u8, 4>> texels(64 * 64);
    for (usize i = 0; i < texels.size(); ++i) texels[i] = i % 64 < 32 ? std::array<u8, 4>{0, 255, 0, 255} : std::array<u8, 4>{0, 0, 0, 0};
    const auto texture = r.device->createTexture({.width = 64, .height = 64, .initialData = texels.data()});
    render::GpuMaterial& leaf = r.material({0, 0, 0});
    leaf.asset.emissive = {1, 1, 1};
    leaf.asset.blend = render::MaterialBlend::Cutout;
    leaf.asset.doubleSided = true;
    leaf.baseColor = leaf.emissive = texture;
    render::DrawItem& sheet = r.box({0, 0, 3.9f}, {4, 1, 1});
    sheet.mesh = render::MeshId::Quad;
    sheet.gpuMaterial = &leaf;
    r.lamp({1, 0, 4}, {1, 1, 0.1f}, {0, 0, 1});
    r.lamp({-1, 0, 4}, {1, 1, 0.1f}, {1, 0, 0});
    const Picture on = r.run(1);
    CHECK(r.seen(on, -1).y > 200); // the sheet
    CHECK(r.seen(on, -1).x < 20);
    CHECK(r.seen(on, 1).z > 200); // through it
    CHECK(r.seen(on, 1).y < 20);
    // As far as light goes, the same: the sun shines through the holes and not through the rest.
    r.world.draws.resize(1);
    r.world.sun.direction = {0, 0, 1};
    r.world.sun.intensity = 3.0f;
    r.world.sun.color = {1, 1, 1};
    r.world.sun.shadows = true;
    r.box({0, 0, 4}, {6, 3, 0.1f}).gpuMaterial = &r.material({1, 1, 1});
    render::DrawItem& between = r.box({0, 0, 3}, {4, 1, 1});
    between.mesh = render::MeshId::Quad;
    between.gpuMaterial = &leaf;
    leaf.asset.emissive = {0, 0, 0};
    r.world.draws[0].castsShadow = false; // the mirror itself is in the sun's way
    r.world.draws[2].mesh = render::MeshId::Quad;
    const Picture shaded = r.run(1);
    CHECK(r.seen(shaded, 2.6f, 0).x > 150);
    CHECK(r.seen(shaded, 1, 0).x > 150);
    r.device->destroy(texture);
}

TEST_CASE("traced reflections: the sun, its shadows and lamps out of the picture are at work in a mirror") {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    // A white wall behind the camera, and a plate between it and the sun, which stands high over there.
    r.box({0, 0, 4}, {8, 4, 0.1f}).gpuMaterial = &r.material({1, 1, 1});
    render::DrawItem& plate = r.box({-1.5f, 1.0f, 3}, {1, 1, 0.05f});
    plate.material.baseColor = {0, 0, 0};
    r.world.draws[0].castsShadow = false;
    r.world.sun.direction = math::normalize(vec3{0, -1, 1}); // the plate's shadow: one lower, at y 0
    r.world.sun.intensity = 3.0f;
    r.world.sun.color = {1, 1, 1};
    r.world.sun.shadows = true;
    Picture on = r.run(1);
    CHECK(r.seen(on, 1.5f).x > 100);
    CHECK(r.seen(on, -1.5f).x < 30);
    r.world.sun.shadows = false;
    CHECK(r.seen(r.run(1), -1.5f).x > 100);
    // At night, by a lamp behind the camera that reaches nothing in view.
    r.world.sun.intensity = 0.0f;
    r.world.lights.push_back({.position = {1.5f, 0, 3}, .range = 2.5f, .color = {0, 2, 0}});
    on = r.run(1);
    CHECK(r.seen(on, 1.5f).y > 100);
    CHECK(r.seen(on, -1.5f, -0.5f).y < 20);
    r.world.lights[0].shadows = true;
    r.box({1.5f, 0, 3.5f}, {0.5f, 0.5f, 0.05f}).material.baseColor = {0, 0, 0}; // in its way
    on = r.run(1);
    CHECK(r.seen(on, 1.88f).y < 20); // just beside it, the wall is in its shadow
    CHECK(r.seen(on, 1.5f, 1.0f).y > 40); // and further up it isn't
}

TEST_CASE("traced reflections: a posed mesh is seen as it's posed, and a mirror in a mirror") {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    // A square on one joint, which takes it 2 to the left in one frame and 2 to the right in the next.
    const std::vector<render::Vertex> vertices = {{{-0.5f, -0.5f, 0}, {0, 0, 1}, {0, 1}}, {{0.5f, -0.5f, 0}, {0, 0, 1}, {1, 1}}, {{0.5f, 0.5f, 0}, {0, 0, 1}, {1, 0}}, {{-0.5f, 0.5f, 0}, {0, 0, 1}, {0, 0}}};
    const std::vector<u32> indices = {0, 1, 2, 0, 2, 3};
    const std::vector<assets::SkinVertex> skin(4, {.joints = {1, 0, 0, 0}, .weights = {65535, 0, 0, 0}});
    render::GpuMesh mesh = render::uploadMesh(*r.device, vertices, indices, "posed", {}, skin);
    r.lamp({0, 0, 3.9f}, {1, 1, 1}, {1, 1, 1});
    render::DrawItem& d = r.world.draws.back();
    d.gpuMesh = &mesh;
    d.firstJoint = 0;
    d.jointCount = 2;
    d.id = 5;
    d.boxMin = {-3, -1, -1};
    d.boxMax = {3, 1, 1};
    const_cast<render::GpuMaterial*>(d.gpuMaterial)->asset.doubleSided = true;
    for (const float side : {-2.0f, 2.0f, -2.0f}) {
        r.world.joints = {math::mat4::identity(), math::translation({side, 0, 0})};
        const Picture on = r.run(1);
        CAPTURE(side);
        CHECK(r.seen(on, side).x > 200);
        CHECK(r.seen(on, -side).x < 5);
        CHECK(r.seen(on, 0).x < 5);
    }
    r.device->waitIdle();
    render::destroyMesh(*r.device, mesh);
}

TEST_CASE("traced reflections: past everything there's the sky, also where the bounced light says it's dark") {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    r.world.skyAmbient = r.world.groundAmbient = {0.5f, 0.5f, 0.5f};
    r.box({-2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}).material.baseColor = {0, 0, 0};
    const float sky = r.seen(r.run(1), 1.5f).x;
    CHECK(sky > 100);
    r.world.globalLight = {.enabled = true, .center = {0, 0, 0}, .size = {10, 6, 10}, .spacing = 1.0f, .intensity = 1.0f};
    const Picture on = r.run(8); // while its probes know little of the light yet
    CHECK(r.seen(on, 1.5f).x == doctest::Approx(sky).epsilon(0.05));
    CHECK(r.seen(on, -2).x < sky * 0.5f);
}

TEST_CASE("traced reflections: a scene that grows is all there") {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    r.lamp({-2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {0, 0, 1});
    CHECK(r.seen(r.run(1), -2).z > 200);
    // Balls behind the wall that nobody sees, which take more room than there was, for triangles and for objects.
    for (int i = 0; i < 600; ++i) r.box({static_cast<float>(i % 20) - 10, static_cast<float>(i / 20) - 10, 20}, {0.5f, 0.5f, 0.5f}).mesh = i % 2 ? render::MeshId::Sphere : render::MeshId::Capsule;
    std::vector<render::GpuMesh> more;
    for (int i = 0; i < 8; ++i) more.push_back(render::uploadMesh(*r.device, render::makeSphere(0.5f, 96, 48), "ball"));
    for (int i = 0; i < 8; ++i) r.box({static_cast<float>(i) - 4, 0, 24}, {1, 1, 1}).gpuMesh = &more[static_cast<usize>(i)];
    r.lamp({2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {1, 0, 0});
    const Picture on = r.run(1);
    CHECK(r.seen(on, -2).z > 200);
    CHECK(r.seen(on, 2).x > 200);
    CHECK(r.renderer.stats().tracedObjects == 611);
    CHECK(r.renderer.stats().tracedTriangles > 60000);
    // And smaller again: what's gone is let go of after a while.
    r.world.draws.erase(r.world.draws.begin() + 2, r.world.draws.end() - 1);
    const Picture less = r.run(70);
    CHECK(r.seen(less, -2).z > 200);
    CHECK(r.seen(less, 2).x > 200);
    CHECK(r.renderer.stats().tracedTriangles == 12);
    r.device->waitIdle();
    for (render::GpuMesh& m : more) render::destroyMesh(*r.device, m);
}

TEST_CASE("traced reflections: without the hardware for it, the screen's are in their place") {
    Room r;
    REQUIRE(r.ok);
    r.mirror({0, -0.1f, 0}, {20, 0.2f, 20});
    r.lamp({-1, 1, -4}, {1, 2, 0.2f}, {1, 0, 0});
    r.camera.position = {0, 1.5f, 3};
    r.camera.lookAt({0, 0, -2});
    r.world.post.reflections = 1.0f;
    const Picture screen = r.run(3);
    r.world.post = {.tracedReflections = 1.0f};
    const Picture traced = r.run(3);
    int off = 0; // the same with rays or without: it's all on the screen
    for (usize i = 0; i < screen.p.size(); ++i) off += std::abs(int(screen.p[i][2]) - int(traced.p[i][2])) > 60;
    CHECK(off < static_cast<int>(screen.p.size()) / 100);
}

TEST_CASE("traced reflections: cost" * doctest::skip()) {
    MirrorRoom r;
    SKIP_WITHOUT_RAYS(r);
    r.world.draws.clear();
    r.mirror({0, -0.1f, 0}, {20, 0.2f, 20}, 0.05f);
    r.camera.position = {0, 2, 8};
    r.camera.lookAt({0, 0.5f, 0});
    r.world.skyAmbient = {0.5f, 0.5f, 0.6f};
    r.world.sun.shadows = true;
    r.world.sun.intensity = 3.0f;
    for (int i = 0; i < 400; ++i) {
        render::DrawItem& d = r.box({static_cast<float>(i % 20) - 10.0f, 0.5f, 6.0f - static_cast<float>(i / 20)}, {0.5f, 0.9f, 0.5f});
        d.mesh = i % 2 ? render::MeshId::Sphere : render::MeshId::Cube;
        d.material.baseColor = {0.5f, 0.5f, 0.6f};
        d.material.roughness = 1.0f;
    }
    const auto took = [&](const char* what) {
        double ms = 0.0;
        r.run(60, 1920, 1080, &ms);
        std::printf("%s: %.2f ms:%s\n", what, ms, r.parts.c_str());
    };
    for (const float rough : {0.05f, 0.25f}) {
        r.world.draws[0].material.roughness = rough;
        r.world.post = {};
        took("none");
        r.world.post.reflections = 1.0f;
        took("the screen");
        r.world.post.tracedReflections = 1.0f;
        took("rays");
        for (int i = 0; i < 32; ++i) r.world.lights.push_back({.position = {static_cast<float>(i % 8) * 2.5f - 9, 2, static_cast<float>(i / 8) * 4.0f - 8}, .range = 4, .color = {1, 1, 1}});
        took("rays, 32 lamps");
        r.world.lights.clear();
    }
    r.world.draws[0].material.roughness = 0.12f;
    r.world.globalLight = {.enabled = true, .center = {0, 2, 0}, .size = {16, 6, 14}, .spacing = 0.6f, .intensity = 1.0f};
    took("rays and bounced light");
    r.world.globalLight.enabled = false;
    r.world.reflectionProbes.push_back({.id = 1, .center = {0, 2, 0}, .half = {10, 3, 10}, .always = true});
    took("rays and a probe");
    r.world.reflectionProbes.clear();
    r.camera.position = {0, 0.5f, 8};
    r.camera.lookAt({0, 0, 0});
    r.box({0, 0, -9}, {20, 20, 0.1f});
    for (const auto& [w, h] : {std::pair{1920u, 1080u}, std::pair{2560u, 1440u}})
        for (const bool smooth : {false, true}) {
            double ms = 0.0;
            r.world.antiAlias = smooth;
            r.run(30, w, h, &ms);
            std::printf("full picture %u, %d: %.2f ms:%s\n", w, smooth, ms, r.parts.c_str());
    }
    std::printf("%u objects, %llu triangles\n", r.renderer.stats().tracedObjects, static_cast<unsigned long long>(r.renderer.stats().tracedTriangles));
}
