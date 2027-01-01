// Vector shapes (TODO 6.6, D-379), on every backend: each kind is drawn where its edge is, with its outline, glow, texture and strips.
#include "Room.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/TextureCache.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Shape2D.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>

using namespace ayana;
using namespace ayana::scene;
using math::vec2;
using math::vec3;
using math::vec4;
using test::Picture;

namespace {

struct Stage {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    assets::AssetDatabase database;
    render::TextureCache textures;
    Scene scene;
    float zoom = 40.0f; // pixels a unit; the middle of the picture is (0, 0)
    bool ok = false;
    static constexpr u32 kW = 240, kH = 200;

    Stage() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        if (ok) textures.init(*device, database);
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        textures.shutdown();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    EntityId add(const Shape2D& shape) {
        const EntityId e = scene.create("Shape");
        scene.set(e, shape);
        return e;
    }
    Picture draw(bool lit = false, bool in3D = false) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = kW, .height = kH, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{kW} * kH * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        render::RenderWorld world;
        world.drawGrid = false;
        world.clearColor = {0, 0, 0};
        const vec2 half{static_cast<float>(kW) * 0.5f / zoom, static_cast<float>(kH) * 0.5f / zoom};
        const vec4 view{-half.x, -half.y, half.x, half.y};
        scene.buildRenderWorld(world, &textures, nullptr, &view);
        if (lit) {
            world.lighting2D = true;
            world.ambient2D = {0.25f, 0.25f, 0.25f};
        }
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        if (in3D) {
            render::Camera camera;
            camera.position = {0, 0, 10};
            camera.lookAt({0, 0, 0});
            camera.orthoHeight = half.y * 2.0f;
            renderer.render(*cmd, world, camera, target, kW, kH);
        } else {
            render::Camera2D camera;
            camera.pixelPerfect = false;
            camera.zoom = zoom;
            renderer.render2D(*cmd, world, camera, target, kW, kH, 1.0f);
        }
        cmd->copyTextureToBuffer(target, back, 0);
        d.submit(cmd);
        d.endFrame();
        d.waitIdle();
        Picture p{kW, kH, {}};
        p.p.resize(usize{kW} * kH);
        std::memcpy(p.p.data(), d.mappedPointer(back), p.p.size() * 4);
        d.destroy(back);
        d.destroy(target);
        return p;
    }
    vec2 place(u32 x, u32 y) const { // the middle of a pixel
        return {(static_cast<float>(x) + 0.5f - static_cast<float>(kW) * 0.5f) / zoom, (static_cast<float>(kH) * 0.5f - static_cast<float>(y) - 0.5f) / zoom};
    }
    vec3 at(const Picture& p, vec2 v) const { return p.at(0.5f + v.x * zoom / static_cast<float>(kW), 0.5f - v.y * zoom / static_cast<float>(kH)); }
};

Shape2D path(std::vector<PathPoint> points, bool closed = true) {
    Shape2D s;
    s.kind = ShapeKind::Path;
    s.points = std::move(points);
    s.closed = closed;
    return s;
}

std::vector<Shape2D> kinds() {
    std::vector<Shape2D> all(4);
    all[0].size = {4, 3};
    all[0].rounding = 0.8f;
    all[1].kind = ShapeKind::Ellipse;
    all[1].size = {5, 2.5f};
    all[2].kind = ShapeKind::Star;
    all[2].size = {4, 4};
    all[2].tips = 5;
    all[2].inner = 0.6f;
    all[2].rounding = 0.1f;
    using enum PathJoint;
    all[3] = path({{{-2, -1.5f}}, {{2, -1.5f}, Smooth}, {{2.2f, 0.5f}, Smooth}, {{0, 0}, Smooth}, {{0, 1.8f}, Smooth}, {{-2.3f, 1}, Free, {1, 0.8f}, {-0.3f, -0.6f}}});
    return all;
}

// How many pixels aren't what the shape's own edge says, leaving out those the edge goes through. Every fifth pixel is asked about, further
// along in each row: asking is slow (seconds a picture, under the sanitizers), and a shape that's wrong is wrong in more than one.
int wrong(const Stage& s, const Picture& p, const Shape2D& shape, float pixel, int light = 250, int dark = 5) {
    int count = 0;
    for (u32 y = 0; y < Stage::kH; ++y)
        for (u32 x = y * 2 % 5; x < Stage::kW; x += 5) {
            const vec2 v = s.place(x, y);
            const float line = shape.outline * 0.5f;
            const bool inside = shapeHit(shape, v, 0.0f);
            Shape2D open = shape;
            open.filled = false;
            const bool nearEdge = shapeHit(open, v, pixel * 1.5f) && line == 0.0f;
            if (nearEdge) continue;
            const int c = p.p[y * Stage::kW + x][1];
            count += inside ? c < light : c > dark;
        }
    return count;
}

} // namespace

TEST_CASE("shapes: each kind is drawn where its edge is, at any size") {
    Stage s;
    REQUIRE(s.ok);
    int k = 0;
    for (const Shape2D& shape : kinds()) {
        CAPTURE(k++);
        const EntityId e = s.add(shape);
        for (const float zoom : {40.0f, 12.0f, 400.0f}) {
            CAPTURE(zoom);
            s.zoom = zoom;
            CHECK(wrong(s, s.draw(), shape, 1.0f / zoom) <= 1);
        }
        s.zoom = 40.0f;
        CHECK(wrong(s, s.draw(false, true), shape, 1.0f / 40.0f, 228, 215) <= 1); // the same before a 3D view's sky, and with its tone curve
        s.scene.destroy(e);
    }
}

TEST_CASE("shapes: edges are smooth, and turned, scaled and mirrored with their object") {
    Stage s;
    REQUIRE(s.ok);
    Shape2D shape;
    shape.size = {2, 1};
    const EntityId e = s.add(shape);
    s.scene.transform(e) = {.position = {1, 0.5f, 0}, .rotation = math::quat::fromEuler({0, 0, math::radians(90.0f)}), .scale = {1.5f, 2, 1}};
    const Picture p = s.draw(); // now 2 wide and 3 high
    CHECK(s.at(p, {1.9f, 1.9f}).x > 250);
    CHECK(s.at(p, {0.1f, -0.9f}).x > 250);
    CHECK(s.at(p, {2.1f, 0.5f}).x < 5);
    CHECK(s.at(p, {1, 2.1f}).x < 5);
    // A path that isn't the same both ways, mirrored: its high side is on the other.
    s.scene.destroy(e);
    const EntityId hill = s.add(path({{{-2, -1}}, {{2, -1}}, {{2, 1}}}));
    CHECK(s.at(s.draw(), {1.5f, 0.0f}).x > 250);
    s.scene.transform(hill).scale = {-1, 1, 1};
    const Picture m = s.draw();
    CHECK(s.at(m, {-1.5f, 0.0f}).x > 250);
    CHECK(s.at(m, {1.5f, 0.0f}).x < 5);
    // Half covered pixels along a slanted edge.
    int between = 0;
    for (const auto& c : m.p) between += c[1] > 20 && c[1] < 235;
    CHECK(between > 40);
}

TEST_CASE("shapes: an outline is as wide as it says, half of it outside, and a glow fades out") {
    Stage s;
    REQUIRE(s.ok);
    for (Shape2D shape : kinds()) {
        CAPTURE(static_cast<int>(shape.kind));
        shape.size = {3, 3};
        shape.rounding = 0.0f;
        if (shape.kind == ShapeKind::Path) shape.points = {{{-1.5f, -1.5f}}, {{1.5f, -1.5f}}, {{1.5f, 1.5f}}, {{-1.5f, 1.5f}}};
        shape.color = {1, 0, 0, 1};
        shape.outline = 0.4f;
        shape.outlineColor = {0, 1, 0, 1};
        const EntityId e = s.add(shape);
        const float low = shape.kind == ShapeKind::Star ? 1.0f : 0.0f; // look along the bottom's middle, or a star's top
        const vec2 edge = low > 0.0f ? vec2{0, 1.5f} : vec2{0, -1.5f};
        Picture p = s.draw();
        CHECK(s.at(p, {0, 0}).x > 250);
        CHECK(s.at(p, edge * 1.05f).y > 250);
        if (low == 0.0f) CHECK(s.at(p, edge * 0.92f).y > 250);
        if (low == 0.0f) CHECK(s.at(p, edge * 0.8f).x > 250);
        if (low == 0.0f) CHECK(s.at(p, edge * 1.17f).y < 5);
        // Only its line.
        s.scene.get<Shape2D>(e)->filled = false;
        p = s.draw();
        CHECK(s.at(p, {0, 0}).x < 5);
        CHECK(s.at(p, edge * 1.05f).y > 250);
        // And one that shines out over half a unit.
        s.scene.get<Shape2D>(e)->filled = true;
        s.scene.get<Shape2D>(e)->glow = 0.5f;
        p = s.draw();
        const float close = s.at(p, edge * 1.18f).y, far = s.at(p, edge * 1.32f).y;
        CHECK(close > far);
        CHECK(far > 3);
        CHECK(s.at(p, edge * 1.55f).y < 5);
        s.scene.destroy(e);
    }
}

TEST_CASE("shapes: an open path is a line, a see-through one is no darker where its pieces meet") {
    Stage s;
    REQUIRE(s.ok);
    using enum PathJoint;
    Shape2D line = path({{{-2, -1}, Smooth}, {{0, 1}, Smooth}, {{2, -1}, Smooth}}, false);
    line.outline = 0.3f;
    line.outlineColor = {1, 1, 1, 0.5f};
    s.add(line);
    const Picture p = s.draw();
    int on = 0, off = 0;
    int most = 0;
    for (u32 y = 0; y < Stage::kH; ++y)
        for (u32 x = 0; x < Stage::kW; ++x) {
            const int c = p.p[y * Stage::kW + x][1];
            most = std::max(most, c);
            Shape2D thin = line;
            thin.outline = 0.0f;
            const vec2 v = s.place(x, y);
            if (shapeHit(thin, v, 0.12f)) {
                ++on;
                CHECK(c > 60);
            } else if (!shapeHit(thin, v, 0.18f)) {
                ++off;
                CHECK(c < 5);
            }
        }
    CHECK(on > 500);
    CHECK(off > 5000);
    CHECK(most < 200); // half of white, never twice over
}

TEST_CASE("shapes: a texture repeats over the inside, and strips lie on the edges that face their way") {
    Stage s;
    REQUIRE(s.ok);
    render::MadePictures pictures;
    render::MadePicture halves; // red on the left, blue on the right
    halves.image.width = 2, halves.image.height = 1;
    halves.image.rgba = {255, 0, 0, 255, 0, 0, 255, 255};
    halves.version = 1;
    pictures["made:halves"] = halves;
    render::MadePicture grass; // green over white
    grass.image.width = 1, grass.image.height = 2;
    grass.image.rgba = {0, 255, 0, 255, 255, 255, 255, 255};
    grass.version = 2;
    pictures["made:grass"] = grass;
    s.textures.setMade(pictures);
    for (Shape2D shape : {Shape2D{.size = {4, 2}}, path({{{-2, -1}}, {{2, -1}}, {{2, 1}}, {{-2, 1}}})}) {
        CAPTURE(static_cast<int>(shape.kind));
        shape.texture = "made:halves";
        const EntityId e = s.add(shape);
        Picture p = s.draw();
        for (const float x : {-1.75f, -0.75f, 0.25f, 1.25f}) {
            CAPTURE(x);
            CHECK(s.at(p, {x, 0.3f}).x > 250); // the first half of each unit
            CHECK(s.at(p, {x + 0.5f, 0.3f}).z > 250);
            CHECK(s.at(p, {x, 0.3f}).z < 5);
        }
        s.scene.destroy(e);
    }
    Shape2D ground = path({{{-2, -1}}, {{2, -1}}, {{2, 1}}, {{-2, 1}}});
    ground.color = {1, 0, 0, 1};
    ground.edges.push_back({.texture = "made:grass", .height = 0.5f});
    s.add(ground);
    const Picture p = s.draw();
    CHECK(s.at(p, {0, 1.15f}).y > 250); // the top half of the picture, over the edge
    CHECK(s.at(p, {0, 1.15f}).z < 5);
    CHECK(s.at(p, {0, 0.85f}).z > 250); // the lower half under it
    CHECK(s.at(p, {0, 0.5f}).y < 5);    // then the inside
    CHECK(s.at(p, {0, -1.1f}).y < 5);   // nothing on what faces down
    CHECK(s.at(p, {-2.1f, 0}).y < 5);
}

TEST_CASE("shapes: they take the scene's light, among sprites in their order") {
    Stage s;
    REQUIRE(s.ok);
    Shape2D shape;
    shape.size = {4, 3};
    const EntityId e = s.add(shape);
    const float dark = s.at(s.draw(true), {0, 0}).x; // a quarter of the light: 137 in sRGB
    CHECK(dark > 125);
    CHECK(dark < 150);
    s.scene.get<Shape2D>(e)->emissive = 1.0f;
    CHECK(s.at(s.draw(true), {0, 0}).x > 250);
    s.scene.get<Shape2D>(e)->color = {1, 0, 0, 1};
    // A path over it and an ellipse over both, by their order.
    Shape2D over = path({{{-1, -1}}, {{1, -1}}, {{1, 1}}, {{-1, 1}}});
    over.color = {0, 1, 0, 1};
    over.order = 1;
    s.add(over);
    Shape2D top;
    top.kind = ShapeKind::Ellipse;
    top.size = {1, 1};
    top.color = {0, 0, 1, 1};
    top.order = 2;
    s.add(top);
    const Picture p = s.draw();
    CHECK(s.at(p, {0, 0}).z > 250);
    CHECK(s.at(p, {0.8f, 0.8f}).y > 250);
    CHECK(s.at(p, {1.5f, 0}).x > 250);
}

// Holes, gradients and lines that change width (TODO 9.13, D-461).
TEST_CASE("shapes: a shape right under another is cut out of it, with its outline and glow") {
    Stage s;
    REQUIRE(s.ok);
    for (Shape2D shape : kinds()) {
        CAPTURE(static_cast<int>(shape.kind));
        shape.color = {1, 0, 0, 1};
        const EntityId whole = s.add(shape);
        Shape2D cut;
        cut.hole = true;
        cut.size = {1, 1};
        cut.rounding = 0.0f;
        cut.color = {0, 0, 1, 1};
        const EntityId hole = s.scene.create("Hole", whole);
        s.scene.set(hole, cut);
        s.scene.transform(hole).position = {0.2f, -0.7f, 0};
        Picture p = s.draw();
        CHECK(s.at(p, {0.2f, -0.7f}).x < 5);
        CHECK(s.at(p, {0.2f, -0.7f}).z < 5); // nor is it drawn itself
        CHECK(s.at(p, {0.6f, -0.3f}).x < 5);
        CHECK(s.at(p, {-0.45f, -0.7f}).x > 250);
        // Its outline goes around the hole as well.
        s.scene.get<Shape2D>(whole)->outline = 0.2f;
        s.scene.get<Shape2D>(whole)->outlineColor = {0, 1, 0, 1};
        p = s.draw();
        CHECK(s.at(p, {0.2f, -0.25f}).y > 250);
        CHECK(s.at(p, {0.2f, -0.7f}).y < 5);
        s.scene.get<Shape2D>(whole)->glow = 0.3f;
        p = s.draw();
        CHECK(s.at(p, {0.2f, -0.4f}).y > 3);
        // Away with it: as it was.
        s.scene.destroy(hole);
        s.scene.get<Shape2D>(whole)->outline = s.scene.get<Shape2D>(whole)->glow = 0.0f;
        CHECK(s.at(s.draw(), {0.2f, -0.7f}).x > 250);
        s.scene.destroy(whole);
    }
}

TEST_CASE("shapes: a gradient goes from one color to the other, across or from the middle") {
    Stage s;
    REQUIRE(s.ok);
    for (const bool asPath : {false, true}) {
        CAPTURE(asPath);
        Shape2D shape;
        shape.size = {4, 4};
        shape.rounding = 0.0f;
        if (asPath) shape = path({{{-2, -2}}, {{2, -2}}, {{2, 2}}, {{-2, 2}}});
        shape.color = {1, 0, 0, 1};
        shape.gradientColor = {0, 0, 1, 1};
        shape.gradient = ShapeGradient::Linear; // down, as it's made
        const EntityId e = s.add(shape);
        Picture p = s.draw();
        CHECK(s.at(p, {0, 1.9f}).x > 240);
        CHECK(s.at(p, {0, 1.9f}).z < 70);
        CHECK(s.at(p, {0, -1.9f}).z > 240);
        CHECK(s.at(p, {0, -1.9f}).x < 70);
        CHECK(std::abs(s.at(p, {-1.5f, 0.5f}).x - s.at(p, {1.5f, 0.5f}).x) < 3); // the same all across
        CHECK(s.at(p, {0, 0.0f}).x > 80);
        CHECK(s.at(p, {0, 0.0f}).z > 80);
        s.scene.get<Shape2D>(e)->gradientAngle = 0.0f; // to the right
        p = s.draw();
        CHECK(s.at(p, {-1.9f, 0}).x > 240);
        CHECK(s.at(p, {1.9f, 0}).z > 240);
        s.scene.get<Shape2D>(e)->gradient = ShapeGradient::Radial;
        p = s.draw();
        CHECK(s.at(p, {0, 0}).x > 240);
        CHECK(s.at(p, {1.95f, 0}).z > 235);
        CHECK(s.at(p, {0, -1.95f}).z > 235);
        s.scene.get<Shape2D>(e)->gradientColor.w = 0.0f; // fades out
        p = s.draw();
        CHECK(s.at(p, {1.95f, 0}).z < 40);
        s.scene.destroy(e);
    }
}

TEST_CASE("shapes: a line that changes width ends in a tip") {
    Stage s;
    REQUIRE(s.ok);
    Shape2D line = path({{{-2, 0}}, {{2, 0}}}, false);
    line.outline = 1.0f;
    line.outlineColor = {1, 1, 1, 1};
    line.points[1].width = 0.0f;
    s.add(line);
    const Picture p = s.draw();
    CHECK(s.at(p, {-1.9f, 0.4f}).x > 250);
    CHECK(s.at(p, {-1.9f, 0.6f}).x < 5);
    CHECK(s.at(p, {0, 0.18f}).x > 250);
    CHECK(s.at(p, {0, 0.34f}).x < 5);
    CHECK(s.at(p, {1.2f, 0}).x > 250);
    CHECK(s.at(p, {1.2f, 0.2f}).x < 5);
    CHECK(s.at(p, {2.1f, 0}).x < 40);
}

TEST_CASE("shapes: what holes and gradients cost" * doctest::skip()) {
    Stage s;
    REQUIRE(s.ok);
    s.zoom = 8.0f;
    std::vector<EntityId> all, holes;
    for (int i = 0; i < 500; ++i) {
        Shape2D star;
        star.kind = ShapeKind::Star;
        const EntityId e = s.add(star);
        s.scene.transform(e).position = {static_cast<float>(i % 25) - 12.0f, static_cast<float>(i / 25) - 10.0f, 0};
        all.push_back(e);
    }
    const auto took = [&](const char* what) {
        const auto gather = [&] {
            render::RenderWorld world;
            const vec4 view{-20, -20, 20, 20};
            s.scene.buildRenderWorld(world, &s.textures, nullptr, &view);
        };
        gather();
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 100; ++i) gather();
        MESSAGE(std::string(what) << ": " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 100 << " ms to gather");
    };
    took("500 stars");
    for (const EntityId e : all) s.scene.get<Shape2D>(e)->gradient = ShapeGradient::Linear;
    took("with gradients");
    for (const EntityId e : all) {
        Shape2D cut;
        cut.hole = true;
        cut.size = {0.5f, 0.5f};
        holes.push_back(s.scene.create("Hole", e));
        s.scene.set(holes.back(), cut);
    }
    took("with a hole each");
    int k = 0;
    const auto start = std::chrono::steady_clock::now();
    for (; k < 20; ++k) {
        for (const EntityId h : holes) s.scene.transform(h).position.x = 0.01f * static_cast<float>(k);
        render::RenderWorld world;
        s.scene.buildRenderWorld(world, &s.textures, nullptr, nullptr);
    }
    MESSAGE("with every hole moving: " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / k << " ms");
}
