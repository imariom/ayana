#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstdlib>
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

rhi::TextureHandle solidTexture(rhi::Device& device, u8 r, u8 g, u8 b) {
    const std::array<u8, 4> px = {r, g, b, 255};
    return device.createTexture({.width = 1,
                                 .height = 1,
                                 .format = rhi::Format::RGBA8UnormSrgb,
                                 .usage = rhi::TextureUsage::Sampled,
                                 .initialData = px.data()});
}

// Renders `world` with `camera` into a w x h BGRA8 texture and returns its pixels (BGRA).
std::vector<u8> render2D(Gpu& gpu, const render::RenderWorld& world, const render::Camera2D& camera, u32 w, u32 h) {
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle target =
        d.createTexture({.width = w,
                         .height = h,
                         .format = rhi::Format::BGRA8Unorm,
                         .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const rhi::BufferHandle readback = d.createBuffer(
        {.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    gpu.renderer.render2D(*cmd, world, camera, target, w, h, 1.0f);
    cmd->copyTextureToBuffer(target, readback, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    const auto* src = static_cast<const u8*>(d.mappedPointer(readback));
    std::vector<u8> pixels(src, src + usize{w} * h * 4);
    d.destroy(readback);
    d.destroy(target);
    return pixels;
}

std::array<u8, 3> rgbAt(const std::vector<u8>& bgra, u32 w, u32 x, u32 y) {
    const usize i = (usize{y} * w + x) * 4;
    return {bgra[i + 2], bgra[i + 1], bgra[i + 0]};
}

using RGB = std::array<u8, 3>;

} // namespace

TEST_CASE("render2D draws sprites with their own texture, position and size") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const rhi::TextureHandle red = solidTexture(*gpu.device, 255, 0, 0);
    const rhi::TextureHandle green = solidTexture(*gpu.device, 0, 255, 0);

    // 160 x 80 pixels, 10 px per world unit (pixel-perfect off), camera at the
    // origin: the view spans x -8..8, y -4..4.
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f;
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 1.0f}; // blue
    // Two batches with different textures, followed by the resolve pass: a
    // binding left from one batch or pass must never leak into another
    // (regression test for the Metal backend's descriptor set flush).
    world.sprites.push_back({.texture = red, .center = {-4.0f, 0.0f}, .size = {2.0f, 2.0f}});
    world.sprites.push_back({.texture = green, .center = {4.0f, 0.0f}, .size = {2.0f, 2.0f}});

    const u32 w = 160, h = 80;
    const auto px = render2D(gpu, world, cam, w, h);
    // World (-4, 0) -> pixel (40, 40); (4, 0) -> (120, 40); (0, 0) is background.
    CHECK(rgbAt(px, w, 40, 40) == RGB{255, 0, 0});
    CHECK(rgbAt(px, w, 120, 40) == RGB{0, 255, 0});
    CHECK(rgbAt(px, w, 80, 40) == RGB{0, 0, 255});
    // 2 units = 20 px: the red sprite covers x 30..49 and y 30..49.
    CHECK(rgbAt(px, w, 31, 40) == RGB{255, 0, 0});
    CHECK(rgbAt(px, w, 28, 40) == RGB{0, 0, 255});
    CHECK(rgbAt(px, w, 40, 25) == RGB{0, 0, 255});

    gpu.device->destroy(red);
    gpu.device->destroy(green);
}

TEST_CASE("render2D sorts sprites by order") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const rhi::TextureHandle red = solidTexture(*gpu.device, 255, 0, 0);
    const rhi::TextureHandle green = solidTexture(*gpu.device, 0, 255, 0);
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f;
    render::RenderWorld world;
    world.drawGrid = false;
    // Red is submitted first but has the higher order, so it must end up on top.
    world.sprites.push_back({.texture = red, .center = {0, 0}, .size = {4, 4}, .order = 5});
    world.sprites.push_back({.texture = green, .center = {0, 0}, .size = {4, 4}, .order = 1});
    const auto px = render2D(gpu, world, cam, 80, 80);
    CHECK(rgbAt(px, 80, 40, 40) == RGB{255, 0, 0});
    gpu.device->destroy(red);
    gpu.device->destroy(green);
}

TEST_CASE("additive sprites add their color; alpha sprites cover") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const rhi::TextureHandle red = solidTexture(*gpu.device, 255, 0, 0);
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f; // 160 x 80 pixels: x -8..8
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 1.0f};
    world.sprites.push_back({.texture = red, .center = {-4, 0}, .size = {2, 2}});
    world.sprites.push_back(
        {.texture = red, .center = {4, 0}, .size = {2, 2}, .blend = render::SpriteBlend::Additive});
    // Half-strength: linear 0.5 encodes to sRGB 188.
    world.sprites.push_back({.texture = red, .center = {0, 0}, .size = {2, 2}, .color = {0.5f, 0.5f, 0.5f, 1.0f}});
    const auto px = render2D(gpu, world, cam, 160, 80);
    CHECK(rgbAt(px, 160, 40, 40) == RGB{255, 0, 0});    // covers the blue
    CHECK(rgbAt(px, 160, 120, 40) == RGB{255, 0, 255}); // adds to the blue
    const RGB half = rgbAt(px, 160, 80, 40);
    CHECK(half[0] >= 187);
    CHECK(half[0] <= 189);
    CHECK(half[2] == 0);
    gpu.device->destroy(red);
}

TEST_CASE("2D lighting: ambient darkens, lights add, emissive ignores it") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const rhi::TextureHandle white = solidTexture(*gpu.device, 255, 255, 255);
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f; // 160 x 80 pixels: x -8..8
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 0.0f};
    // A white strip across the view, and an emissive square above its dark end.
    world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {16, 2}});
    world.sprites.push_back({.texture = white, .center = {6, 2.5f}, .size = {2, 2}, .emissive = 1.0f});

    // Unlit: white ambient and no lights are exactly the old output.
    CHECK_FALSE(world.lit2D());
    auto px = render2D(gpu, world, cam, 160, 80);
    CHECK(rgbAt(px, 160, 40, 40) == RGB{255, 255, 255});

    // Dim ambient (linear 0.25 encodes to sRGB 137) and a red light of radius 3 at x = -4.
    world.ambient2D = {0.25f, 0.25f, 0.25f};
    world.lights2D.push_back({.center = {-4, 0}, .radius = 3.0f, .falloff = 1.0f, .color = {1, 0, 0}});
    px = render2D(gpu, world, cam, 160, 80);
    const RGB center = rgbAt(px, 160, 40, 40), outside = rgbAt(px, 160, 120, 40);
    CHECK(center[0] == 255);
    CHECK(center[1] >= 136);
    CHECK(center[1] <= 138);
    for (const u8 channel : outside) {
        CHECK(channel >= 136);
        CHECK(channel <= 138);
    }
    // Part-way to the edge the red is between the two.
    CHECK(rgbAt(px, 160, 60, 40)[0] > outside[0]);
    CHECK(rgbAt(px, 160, 60, 40)[0] < 255);
    CHECK(rgbAt(px, 160, 140, 15) == RGB{255, 255, 255}); // emissive

    // The light sits at the same place after a resize (a new light buffer).
    px = render2D(gpu, world, cam, 320, 160); // x -16..16 now
    CHECK(rgbAt(px, 320, 120, 80)[0] == 255);
    CHECK(rgbAt(px, 320, 220, 80)[0] <= 138);

    // The editor's toggle shows full brightness.
    world.lighting2D = false;
    px = render2D(gpu, world, cam, 160, 80);
    CHECK(rgbAt(px, 160, 120, 40) == RGB{255, 255, 255});
    gpu.device->destroy(white);
}

TEST_CASE("2D normal maps turn the light; sprites without one are lit as before (TODO 4.7, D-278)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle white = solidTexture(d, 255, 255, 255);
    // One pixel each, read as they are (a normal map's import setting): facing right (+x), and left.
    const auto normal = [&](u8 x) {
        const std::array<u8, 4> px = {x, 128, 128, 255};
        return d.createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled, .initialData = px.data()});
    };
    const rhi::TextureHandle right = normal(255), left = normal(0);
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f; // 160 x 80 pixels: x -8..8, a pixel is 0.1
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 0.0f};
    world.ambient2D = {0.25f, 0.25f, 0.25f}; // 137 in sRGB
    // A red light at x = -4, one unit in front; a strip through it (y 0), and a plain one above (y 2.5).
    world.lights2D.push_back({.center = {-4, 0}, .radius = 6.0f, .falloff = 1.0f, .color = {1, 0, 0}, .height = 1.0f});
    world.sprites.push_back({.texture = white, .center = {0, 2.5f}, .size = {16, 1}});
    const auto plainAt = [](const std::vector<u8>& px, u32 x) { return rgbAt(px, 160, x, 15)[0]; }; // y = 2.5

    const std::vector<u8> plain = render2D(gpu, world, cam, 160, 80); // no normal maps: as before
    world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {16, 1}, .normalMap = right});
    CHECK(world.normalMaps2D());
    std::vector<u8> px = render2D(gpu, world, cam, 160, 80);
    // Facing right: lit from the left of the light (x = -6), not from its right (x = -2).
    CHECK(rgbAt(px, 160, 20, 40)[0] > 200);
    CHECK(rgbAt(px, 160, 60, 40)[0] <= 138);
    // The plain strip: the same light as without normal maps, though the light buffer is full size now.
    for (const u32 x : {20u, 40u, 60u, 100u}) {
        CHECK(plainAt(px, x) + 2 >= plainAt(plain, x));
        CHECK(plainAt(px, x) <= plainAt(plain, x) + 2);
    }

    world.sprites.back().normalMap = left; // facing left: the other way round
    px = render2D(gpu, world, cam, 160, 80);
    CHECK(rgbAt(px, 160, 20, 40)[0] <= 138);
    CHECK(rgbAt(px, 160, 60, 40)[0] > 200);

    world.sprites.back().normalMap = right; // facing right, flipped: left, as above
    world.sprites.back().size.x = -16;
    px = render2D(gpu, world, cam, 160, 80);
    CHECK(rgbAt(px, 160, 20, 40)[0] <= 138);
    CHECK(rgbAt(px, 160, 60, 40)[0] > 200);

    for (const rhi::TextureHandle t : {white, right, left}) d.destroy(t);
}

TEST_CASE("2D bloom: only what's brighter than white glows") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const rhi::TextureHandle white = solidTexture(*gpu.device, 255, 255, 255);
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f; // 160 x 160 pixels
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 0.0f};
    world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {2, 2}}); // pixels 70..90
    const auto plain = render2D(gpu, world, cam, 160, 160);

    // White doesn't bloom, at any strength.
    world.bloomStrength = 4.0f;
    CHECK(render2D(gpu, world, cam, 160, 160) == plain);

    // Brighter than white does: light appears around the square, fading with distance.
    world.sprites[0].color = {8.0f, 8.0f, 8.0f, 1.0f};
    const auto glow = render2D(gpu, world, cam, 160, 160);
    const u8 near = rgbAt(glow, 160, 94, 80)[0], far = rgbAt(glow, 160, 130, 80)[0];
    CHECK(near > 20);
    CHECK(far < near);
    CHECK(rgbAt(glow, 160, 80, 80) == RGB{255, 255, 255});
    // Symmetric: the chain doesn't shift the image.
    CHECK(std::abs(int{rgbAt(glow, 160, 65, 80)[0]} - int{rgbAt(glow, 160, 94, 80)[0]}) <= 6);
    CHECK(std::abs(int{rgbAt(glow, 160, 80, 65)[0]} - int{rgbAt(glow, 160, 80, 94)[0]}) <= 6);

    // Strength 0 is the same as no bloom.
    world.bloomStrength = 0.0f;
    CHECK(render2D(gpu, world, cam, 160, 160) == plain);

    // A different size makes a new chain.
    world.bloomStrength = 1.0f;
    CHECK(rgbAt(render2D(gpu, world, cam, 96, 64), 96, 61, 32)[0] > 0);
    gpu.device->destroy(white);
}

TEST_CASE("copyBufferToTexture updates a region of a texture") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const std::array<u8, 4 * 4 * 4> zeros{};
    const rhi::TextureHandle tex = d.createTexture({.width = 4,
                                                   .height = 4,
                                                   .format = rhi::Format::RGBA8Unorm,
                                                   .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst |
                                                            rhi::TextureUsage::CopySrc,
                                                   .initialData = zeros.data()});
    // A 2 x 2 block of opaque red at (1, 2), uploaded from offset 16 with 16-byte rows.
    std::array<u8, 64> staging{};
    for (int row = 0; row < 2; ++row)
        for (int px = 0; px < 2; ++px) {
            u8* p = staging.data() + 16 + row * 16 + px * 4;
            p[0] = 255;
            p[3] = 255;
        }
    const rhi::BufferHandle upload = d.createBuffer(
        {.size = staging.size(), .usage = rhi::BufferUsage::CopySrc, .memory = rhi::MemoryType::Upload});
    std::memcpy(d.mappedPointer(upload), staging.data(), staging.size());
    const rhi::BufferHandle readback = d.createBuffer(
        {.size = 64, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    cmd->copyBufferToTexture(upload, 16, 16, tex, {.x = 1, .y = 2, .width = 2, .height = 2});
    cmd->copyTextureToBuffer(tex, readback, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    const auto* px = static_cast<const u8*>(d.mappedPointer(readback));
    auto red = [&](int x, int y) { return px[(y * 4 + x) * 4] == 255 && px[(y * 4 + x) * 4 + 3] == 255; };
    CHECK(red(1, 2));
    CHECK(red(2, 3));
    CHECK_FALSE(red(0, 2));
    CHECK_FALSE(red(1, 1));
    d.destroy(upload);
    d.destroy(readback);
    d.destroy(tex);
}
