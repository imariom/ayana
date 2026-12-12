// Polish 5.6 (D-143): Water 2D reflects what's above its waterline by rendering it again, mirrored, so even
// something above the top of the view shows in the water; its own order puts it among the sprites; ripples move it.
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <memory>
#include <vector>

using namespace ayana;

namespace {

struct Gpu {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    bool ok = false;
    Gpu() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend) return;
        device = rhi::createDevice(*backend);
        ok = device && renderer.init(*device, rhi::Format::BGRA8Unorm);
    }
    ~Gpu() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;
};

constexpr u32 kW = 320, kH = 192; // the camera below: 16 pixels a unit, x -10..10, y -6..6

std::vector<u8> draw(Gpu& gpu, const render::RenderWorld& world) {
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 16.0f;
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle target = d.createTexture(
        {.width = kW, .height = kH, .format = rhi::Format::BGRA8Unorm,
         .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const rhi::BufferHandle readback = d.createBuffer(
        {.size = u64{kW} * kH * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    gpu.renderer.render2D(*cmd, world, cam, target, kW, kH, 1.0f);
    cmd->copyTextureToBuffer(target, readback, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    std::vector<u8> px(u64{kW} * kH * 4);
    std::memcpy(px.data(), d.mappedPointer(readback), px.size());
    d.destroy(readback);
    d.destroy(target);
    return px;
}

struct Rgb {
    int r, g, b;
};
Rgb at(const std::vector<u8>& px, float wx, float wy) { // a world point's pixel
    const auto x = static_cast<u32>((wx + 10.0f) * 16.0f), y = static_cast<u32>((6.0f - wy) * 16.0f);
    const u8* p = &px[(u64{y} * kW + x) * 4];
    return {p[2], p[1], p[0]};
}

rhi::TextureHandle solid(rhi::Device& d, u8 r, u8 g, u8 b) {
    const std::array<u8, 4> px = {r, g, b, 255};
    return d.createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8UnormSrgb,
                            .usage = rhi::TextureUsage::Sampled, .initialData = px.data()});
}

render::SpriteDraw square(rhi::TextureHandle tex, float x, float y, i32 order = 0) {
    render::SpriteDraw s;
    s.texture = tex;
    s.center = {x, y};
    s.order = order;
    return s;
}

render::Water2DDraw clearWater(float waterline, float bottom) {
    render::Water2DDraw w;
    w.rect = {-10.0f, bottom, 10.0f, waterline};
    w.band = waterline - bottom;
    w.strength = 1.0f;
    w.tint = {1, 1, 1, 1};
    return w;
}

} // namespace

TEST_CASE("water 2D: a sprite above the waterline shows mirrored below it, and only there") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle red = solid(d, 255, 0, 0);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    world.sprites.push_back(square(red, 2.0f, 1.0f)); // 2 units above a waterline at -1
    world.water2D.push_back(clearWater(-1.0f, -6.0f));
    const auto px = draw(gpu, world);
    CHECK(at(px, 2.0f, 1.0f).r > 200);   // the sprite
    CHECK(at(px, 2.0f, -3.0f).r > 200);  // its reflection: as far below the waterline
    CHECK(at(px, -2.0f, -3.0f).r < 20);  // nothing beside it
    CHECK(at(px, 2.0f, -1.5f).r < 20);   // nor between it and the waterline

    world.water2D.clear(); // without water: nothing below
    CHECK(at(draw(gpu, world), 2.0f, -3.0f).r < 20);
    d.waitIdle();
    d.destroy(red);
}

TEST_CASE("water 2D: something above the top of the view is reflected too") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle red = solid(d, 255, 0, 0);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    world.sprites.push_back(square(red, 2.0f, 6.5f)); // y 6..7: wholly above the view, which ends at 6
    world.water2D.push_back(clearWater(1.0f, -6.0f)); // a band of 7 reaches up to 8
    const auto px = draw(gpu, world);
    CHECK(at(px, 2.0f, -4.5f).r > 200); // 5.5 below the waterline
    CHECK(at(px, -2.0f, -4.5f).r < 20);
    d.waitIdle();
    d.destroy(red);
}

TEST_CASE("water 2D: strength, tint, fade and order") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle red = solid(d, 255, 0, 0), blue = solid(d, 0, 0, 255);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    world.sprites.push_back(square(red, 2.0f, 1.0f));
    render::Water2DDraw w = clearWater(-1.0f, -6.0f);
    w.tint = {0, 0, 0, 1}; // a black tint hides the reflection
    world.water2D = {w};
    CHECK(at(draw(gpu, world), 2.0f, -3.0f).r < 20);
    w.tint = {1, 1, 1, 1};
    w.fade = 0.5f; // gone two units down: the reflection at 2 below is gone
    world.water2D = {w};
    CHECK(at(draw(gpu, world), 2.0f, -3.0f).r < 20);
    w.fade = 0.0f;
    w.strength = 0.5f; // half-clear: over black, about half as bright (in linear light)
    world.water2D = {w};
    const int half = at(draw(gpu, world), 2.0f, -3.0f).r;
    CHECK(half > 120);
    CHECK(half < 230);
    // Order: under a reflection, a blue sprite drawn before the water (order 0) is covered; one drawn after it
    // (order 1) isn't. Where nothing is reflected, the sprite under the water shows through (D-145).
    w.strength = 1.0f;
    world.water2D = {w};
    world.sprites.push_back(square(red, -6.0f, 1.0f, 0));   // reflected at (-6, -3)
    world.sprites.push_back(square(blue, 2.0f, -3.0f, 0));  // under the red reflection
    world.sprites.push_back(square(blue, -6.0f, -3.0f, 1)); // over the water
    world.sprites.push_back(square(blue, -2.0f, -3.0f, 0)); // under the water, nothing reflected there
    const auto px = draw(gpu, world);
    CHECK(at(px, 2.0f, -3.0f).r > 200);
    CHECK(at(px, 2.0f, -3.0f).b < 20);
    CHECK(at(px, -6.0f, -3.0f).b > 200);
    CHECK(at(px, -2.0f, -3.0f).b > 200);
    d.waitIdle();
    d.destroy(red);
    d.destroy(blue);
}

TEST_CASE("water 2D: an ellipse keeps to its oval, and Reflect From Order leaves out what's under it") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle red = solid(d, 255, 0, 0), green = solid(d, 0, 255, 0);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    // A wide red bar 1 above the waterline, reflected 1 below it, across the whole rectangle.
    render::SpriteDraw bar = square(red, 0.0f, 1.0f);
    bar.size = {20.0f, 0.5f};
    world.sprites.push_back(bar);
    render::Water2DDraw w = clearWater(0.0f, -4.0f); // x -10..10, y -4..0: the oval's middle is (0, -2)
    w.ellipse = true;
    world.water2D = {w};
    auto px = draw(gpu, world);
    CHECK(at(px, 0.0f, -1.0f).r > 200);  // inside the oval
    CHECK(at(px, -9.0f, -1.0f).r < 20);  // in the rectangle's corner, outside the oval
    w.ellipse = false;
    world.water2D = {w};
    CHECK(at(draw(gpu, world), -9.0f, -1.0f).r > 200); // the rectangle covers it

    // A green "ground" (order -20) under the band isn't reflected once Reflect From Order is above it.
    render::SpriteDraw ground = square(green, 0.0f, 3.0f, -20);
    ground.size = {20.0f, 6.0f};
    world.sprites.push_back(ground);
    world.sprites[0].order = 0;
    CHECK(at(draw(gpu, world), 3.0f, -2.0f).g > 200); // reflected green, 2 below
    w.reflectFromOrder = -10;
    world.water2D = {w};
    px = draw(gpu, world);
    CHECK(at(px, 3.0f, -2.0f).g < 20);   // left out
    CHECK(at(px, 3.0f, -1.0f).r > 200);  // the bar still is
    d.waitIdle();
    d.destroy(red);
    d.destroy(green);
}

TEST_CASE("water 2D: thousands of batches and a reflection fit in a frame") {
    // Emberwood (D-146): every texture change is a batch, and a reflection draws them all again. Each batch used
    // to take a 256-byte uniform block, so 2 x 1500 batches ran the 256 KB ring out (an assertion in debug).
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle red = solid(d, 255, 0, 0), green = solid(d, 0, 255, 0);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    for (int i = 0; i < 1500; ++i) { // alternating textures in draw order: 1500 batches
        render::SpriteDraw sd = square(i % 2 ? green : red, -9.5f + static_cast<float>(i % 20), 0.5f + 0.01f * static_cast<float>(i / 20), i);
        sd.size = {0.2f, 0.2f};
        world.sprites.push_back(sd);
    }
    world.sprites.push_back(square(red, 6.0f, 3.0f, 5000)); // drawn last
    render::Water2DDraw w = clearWater(0.0f, -6.0f);
    w.order = 10000;
    world.water2D = {w};
    for (int frame = 0; frame < 2; ++frame) { // and again: the ring is reused
        const auto px = draw(gpu, world);
        CHECK(at(px, 6.0f, 3.0f).r > 200);  // the last sprite
        CHECK(at(px, 6.0f, -3.0f).r > 200); // and its reflection
    }
    d.waitIdle();
    d.destroy(red);
    d.destroy(green);
}

TEST_CASE("water 2D: ripples shift the reflection sideways") {
    render::Water2DDraw w;
    CHECK(render::waterRipple(w, 1.0f, 0.0f) == 0.0f); // no amplitude: still
    w.rippleAmplitude = 0.1f;
    w.rippleWavelength = 1.0f;
    w.rippleSpeed = 1.0f;
    CHECK(render::waterRipple(w, 0.25f, 0.0f) == doctest::Approx(0.1f)); // a quarter wave down: the peak
    CHECK(render::waterRipple(w, 0.25f, 0.5f) == doctest::Approx(-0.1f)); // half a second later: the trough
    CHECK(render::waterRipple(w, 0.0f, 0.0f) == doctest::Approx(0.0f).epsilon(1e-5));

    // On the GPU: a big ripple moves the mirrored square off where a still one would be.
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle red = solid(d, 255, 0, 0);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    world.sprites.push_back(square(red, 2.0f, 1.0f));
    render::Water2DDraw water = clearWater(-1.0f, -6.0f);
    water.rippleAmplitude = 1.5f; // 1.5 units at the peak
    water.rippleWavelength = 8.0f; // 2 below the waterline is a quarter wave: shifted by the full amplitude
    water.rippleSpeed = 0.0f;
    world.water2D = {water};
    const auto px = draw(gpu, world);
    CHECK(at(px, 2.0f, -3.0f).r < 20);  // moved away
    CHECK(at(px, 0.5f, -3.0f).r > 200); // to the left: the sample is taken 1.5 to the right
    d.waitIdle();
    d.destroy(red);
}

TEST_CASE("water 2D: the scene gathers it, scaled with its object, and keeps the tiles its reflection shows") {
    scene::registerReflection();
    scene::Scene s;
    const scene::EntityId pond = s.create("Pond");
    s.transform(pond).position = {0.0f, -3.0f, 0.0f};
    s.transform(pond).scale = {2.0f, 1.0f, 1.0f};
    scene::Water2D w;
    w.size = {4.0f, 2.0f};
    w.fade = 0.0f;
    s.set(pond, w);
    render::RenderWorld out;
    s.buildRenderWorld(out, nullptr);
    REQUIRE(out.water2D.size() == 1);
    CHECK(out.water2D[0].rect.x == doctest::Approx(-4.0f));
    CHECK(out.water2D[0].rect.z == doctest::Approx(4.0f));
    CHECK(out.water2D[0].rect.w == doctest::Approx(-2.0f)); // the waterline
    CHECK(out.water2D[0].band == doctest::Approx(2.0f));
    w.fade = 1.0f; // gone after one unit: the band is only that high
    s.set(pond, w);
    s.buildRenderWorld(out, nullptr);
    CHECK(out.water2D[0].band == doctest::Approx(1.0f));
    s.get<scene::Water2D>(pond)->enabled = false;
    s.buildRenderWorld(out, nullptr);
    CHECK(out.water2D.empty());
}
