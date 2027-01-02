// The line around what's selected in an editor's view (D-471): only around it, seen through what's in front, and gone without a selection.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <memory>
#include <vector>

using namespace ayana;

namespace {

constexpr u32 kW = 160, kH = 120;
using RGB = std::array<u8, 3>;

struct View {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    bool ok = false;

    View() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend) return;
        device = rhi::createDevice(*backend);
        ok = device && renderer.init(*device, rhi::Format::BGRA8Unorm);
    }
    ~View() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    View(const View&) = delete;
    View& operator=(const View&) = delete;

    template <typename Draw>
    std::vector<RGB> picture(Draw&& draw) {
        rhi::Device& d = *device;
        const rhi::TextureHandle target = d.createTexture(
            {.width = kW, .height = kH, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const rhi::BufferHandle readback =
            d.createBuffer({.size = u64{kW} * kH * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        draw(*cmd, target);
        cmd->copyTextureToBuffer(target, readback, 0);
        d.submit(cmd);
        d.endFrame();
        d.waitIdle();
        const auto* src = static_cast<const u8*>(d.mappedPointer(readback));
        std::vector<RGB> out;
        for (usize i = 0; i < usize{kW} * kH; ++i) out.push_back({src[i * 4 + 2], src[i * 4 + 1], src[i * 4]});
        d.destroy(readback);
        d.destroy(target);
        return out;
    }
    std::vector<RGB> in3D(const render::RenderWorld& world, const render::Camera& camera) {
        return picture([&](rhi::CommandList& cmd, rhi::TextureHandle t) { renderer.render(cmd, world, camera, t, kW, kH); });
    }
    std::vector<RGB> in2D(const render::RenderWorld& world, const render::Camera2D& camera) {
        return picture([&](rhi::CommandList& cmd, rhi::TextureHandle t) { renderer.render2D(cmd, world, camera, t, kW, kH, 1.0f); });
    }
};

RGB at(const std::vector<RGB>& p, u32 x, u32 y) { return p[usize{y} * kW + x]; }
bool isLine(RGB c) { return c[0] < 30 && c[1] > 225 && c[2] < 30; } // the tests' line is green

// Where the pictures differ: how many pixels, and the box around them (x0, y0, x1, y1).
struct Changed {
    u32 count = 0, x0 = kW, y0 = kH, x1 = 0, y1 = 0;
};
Changed changed(const std::vector<RGB>& a, const std::vector<RGB>& b) {
    Changed c;
    for (u32 y = 0; y < kH; ++y)
        for (u32 x = 0; x < kW; ++x)
            if (at(a, x, y) != at(b, x, y)) {
                ++c.count;
                c.x0 = std::min(c.x0, x), c.x1 = std::max(c.x1, x);
                c.y0 = std::min(c.y0, y), c.y1 = std::max(c.y1, y);
            }
    return c;
}

render::DrawItem cube(math::vec3 where, float size) {
    render::DrawItem d;
    d.mesh = render::MeshId::Cube;
    d.model = math::translation(where) * math::scaling({size, size, size});
    d.material.baseColor = {0.5f, 0.5f, 0.5f};
    return d;
}

} // namespace

TEST_CASE("a selected mesh has a line around it, also behind another") {
    View view;
    REQUIRE(view.ok);
    render::Camera camera; // flat, 12 units high: 10 pixels to a unit
    camera.position = {0, 0, 10};
    camera.rotation = {};
    camera.orthoHeight = 12.0f;
    render::RenderWorld world;
    world.drawGrid = false;
    world.draws = {cube({-4, 0, 0}, 2.0f), cube({4, 0, 0}, 2.0f), cube({4, 0, 4}, 4.0f)}; // the last in front of the second
    const std::vector<RGB> plain = view.in3D(world, camera);

    world.outline.color = {0, 1, 0, 1};
    world.outline.width = 2.0f;
    world.outline.draws = {{0, 1}};
    const std::vector<RGB> first = view.in3D(world, camera);
    // The cube is on x 30 to 49 and y 50 to 69.
    CHECK(isLine(at(first, 29, 60)));
    CHECK(isLine(at(first, 50, 60)));
    CHECK(isLine(at(first, 40, 49)));
    CHECK(isLine(at(first, 40, 70)));
    CHECK(at(first, 40, 60) == at(plain, 40, 60));
    CHECK(at(first, 31, 60) == at(plain, 31, 60));
    const Changed c = changed(plain, first);
    CHECK(c.x0 >= 27);
    CHECK(c.x1 <= 52);
    CHECK(c.y0 >= 47);
    CHECK(c.y1 <= 72);

    world.outline.draws = {{1, 1}};
    const std::vector<RGB> hidden = view.in3D(world, camera);
    CHECK(isLine(at(hidden, 109, 60))); // on the cube in front
    CHECK(at(hidden, 120, 60) == at(plain, 120, 60));

    world.outline.draws = {{0, 3}}; // one line around those that touch
    const std::vector<RGB> all = view.in3D(world, camera);
    CHECK(isLine(at(all, 99, 60)));
    CHECK(at(all, 109, 60) == at(plain, 109, 60));

    world.outline.draws.clear();
    CHECK(changed(plain, view.in3D(world, camera)).count == 0);
}

TEST_CASE("a selected sprite has a line around what's seen of it") {
    View view;
    REQUIRE(view.ok);
    // The left half of the picture is see-through.
    const std::array<u8, 8> half = {255, 0, 0, 0, 255, 0, 0, 255};
    const rhi::TextureHandle texture = view.device->createTexture(
        {.width = 2, .height = 1, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = half.data()});
    render::Camera2D camera;
    camera.pixelPerfect = false;
    camera.zoom = 10.0f;
    render::RenderWorld world;
    world.drawGrid = false;
    world.sprites.push_back({.texture = texture, .center = {0, 0}, .size = {4, 4}}); // x 60 to 99, seen from 80 on; y 40 to 79
    const std::vector<RGB> plain = view.in2D(world, camera);
    world.outline.color = {0, 1, 0, 1};
    world.outline.width = 2.0f;
    world.outline.sprites = {{0, 1}};
    const std::vector<RGB> lined = view.in2D(world, camera);
    CHECK(isLine(at(lined, 100, 60)));
    CHECK(isLine(at(lined, 90, 39)));
    CHECK(at(lined, 90, 60) == at(plain, 90, 60));
    const Changed c = changed(plain, lined);
    CHECK(c.x0 >= 70); // not around the see-through half
    CHECK(c.x1 <= 102);
    world.outline.sprites.clear();
    CHECK(changed(plain, view.in2D(world, camera)).count == 0);
    view.device->destroy(texture);
}
