#include <ayana/render/Renderer.h>
#include <ayana/render/Screenshot.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cmath>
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

TEST_CASE("2D: tiles have a normal map, and one fits a picture that shares its texture (TODO 9.10, D-458)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle white = solidTexture(d, 255, 255, 255);
    // Two tiles side by side: the first faces right, the second left.
    const std::array<u8, 8> px2 = {255, 128, 128, 255, 0, 128, 128, 255};
    const rhi::TextureHandle normals = d.createTexture({.width = 2, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled, .initialData = px2.data()});
    const math::vec4 whole{0, 0, 1, 1}, page{0.5f, 0.25f, 0.75f, 0.5f}; // on its own, and a part of a shared texture
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f;
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 0.0f};
    world.ambient2D = {0.25f, 0.25f, 0.25f};
    world.lights2D.push_back({.center = {0, 0}, .radius = 6.0f, .falloff = 1.0f, .color = {1, 0, 0}, .height = 1.0f});
    // Lit left of the light where it faces right, and right of it where it faces left.
    const auto faces = [&](const std::vector<u8>& px, u32 y) {
        const int l = rgbAt(px, 160, 60, y)[0], r = rgbAt(px, 160, 100, y)[0];
        return l > 200 && r <= 138 ? 'R' : r > 200 && l <= 138 ? 'L' : '?';
    };
    const auto tile = [](const math::vec4& in, int which) {
        const float half = (in.z - in.x) * 0.5f, u = in.x + half * static_cast<float>(which);
        return math::vec4{u, in.y, u + half, in.w};
    };
    for (const math::vec4& region : {whole, page}) {
        CAPTURE(region.x);
        // As sprites: both tiles in one picture, which makes two batches with the whole texture's and a plain one beside them.
        world.sprites.clear();
        world.chunks.clear();
        world.sprites.push_back({.texture = white, .center = {0, 2}, .size = {16, 1}, .uvRect = tile(region, 0), .normalMap = normals, .normalRegion = region});
        world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {16, 1}, .uvRect = tile(region, 1), .normalMap = normals, .normalRegion = region});
        std::vector<u8> px = render2D(gpu, world, cam, 160, 80);
        CHECK(faces(px, 20) == 'R');
        CHECK(faces(px, 40) == 'L');
        // As tiles: the first, the second, the first one flipped and the first one turned half around.
        auto chunk = std::make_shared<render::SpriteChunk>();
        chunk->id = render::newSpriteChunkId();
        chunk->quads = {{{0, 3}, {16, 1}, tile(region, 0)}, {{0, 1}, {16, 1}, tile(region, 1)}, {{0, -1}, {-16, 1}, tile(region, 0)}, {{0, -3}, {16, 1}, tile(region, 0), 3.14159265f}};
        world.sprites.clear();
        world.chunks.push_back(chunk);
        world.sprites.push_back({.texture = white, .size = {1, 1}, .normalMap = normals, .normalRegion = region, .chunk = 0, .count = 4});
        CHECK(world.normalMaps2D());
        px = render2D(gpu, world, cam, 160, 80);
        CHECK(faces(px, 10) == 'R');
        CHECK(faces(px, 30) == 'L');
        CHECK(faces(px, 50) == 'L');
        CHECK(faces(px, 70) == 'L');
        // The same tiles without one, beside tiles that have one: lit from both sides alike.
        world.sprites.back().count = 1;
        world.sprites.push_back({.texture = white, .size = {1, 1}, .chunk = 0, .first = 1, .count = 3});
        px = render2D(gpu, world, cam, 160, 80);
        CHECK(faces(px, 10) == 'R');
        CHECK(std::abs(rgbAt(px, 160, 60, 30)[0] - rgbAt(px, 160, 99, 30)[0]) <= 3);
    }
    for (const rhi::TextureHandle t : {white, normals}) d.destroy(t);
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

TEST_CASE("the finish of a 2D picture: nothing without it; curves, a look, a vignette, grain and fringes (D-353)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f;
    constexpr u32 w = 160, h = 90;
    using C = std::array<int, 3>;
    const auto encode = [](float c) { return static_cast<int>(std::lround((c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f) * 255.0f)); };
    const auto shot = [&](math::vec3 clear, const render::PostProcess& look) {
        render::RenderWorld world;
        world.drawGrid = false;
        world.clearColor = clear;
        world.post = look;
        return render2D(gpu, world, cam, w, h);
    };
    const auto at = [](const std::vector<u8>& px, u32 x, u32 y) { const usize i = (usize{y} * w + x) * 4; return C{px[i + 2], px[i + 1], px[i]}; };
    const auto near = [](C a, C b, int by) { return std::abs(a[0] - b[0]) <= by && std::abs(a[1] - b[1]) <= by && std::abs(a[2] - b[2]) <= by; };
    const math::vec3 plain{0.2f, 0.4f, 0.05f};
    const C asItIs{encode(0.2f), encode(0.4f), encode(0.05f)};
    CHECK(near(at(shot(plain, {}), 80, 45), asItIs, 1));

    // Curves: Soft leaves colors as they are, and keeps the hue of what's brighter than white, where None cuts it off.
    CHECK(near(at(shot(plain, {.curve = render::ToneCurve::Soft}), 80, 45), asItIs, 1));
    const C cut = at(shot({4.0f, 2.0f, 0.5f}, {}), 80, 45), soft = at(shot({4.0f, 2.0f, 0.5f}, {.curve = render::ToneCurve::Soft}), 80, 45);
    CHECK(cut[1] == 255); // orange has become yellow
    CHECK(soft[0] > soft[1] + 20);
    CHECK(soft[1] > soft[2] + 20);
    // The color settings reach 2D: one stop is twice the light.
    CHECK(near(at(shot(plain, {.exposure = 1.0f}), 80, 45), {encode(0.4f), encode(0.8f), encode(0.1f)}, 1));

    // A look: the neutral strip changes nothing; one with red and blue swapped does that; half of it is halfway.
    const auto strip = [&](bool swapped) {
        assets::ImageData image = render::neutralLook(16);
        if (swapped)
            for (usize i = 0; i < image.rgba.size(); i += 4) std::swap(image.rgba[i], image.rgba[i + 2]);
        return d.createTexture({.width = image.width, .height = image.height, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = image.rgba.data()});
    };
    const rhi::TextureHandle same = strip(false), swapped = strip(true);
    for (const math::vec3 c : {plain, math::vec3{0.9f, 0.01f, 0.3f}, math::vec3{0.003f, 0.02f, 0.6f}}) {
        const C want{encode(c.x), encode(c.y), encode(c.z)};
        CHECK(near(at(shot(c, {.look = same, .lookSize = 16}), 80, 45), want, 1));
        CHECK(near(at(shot(c, {.look = swapped, .lookSize = 16}), 80, 45), {want[2], want[1], want[0]}, 1));
        CHECK(near(at(shot(c, {.look = swapped, .lookSize = 16, .lookAmount = 0.5f}), 80, 45), {(want[0] + want[2]) / 2, want[1], (want[0] + want[2]) / 2}, 2));
        // Fading (D-449): each look changes the picture by its share.
        CHECK(near(at(shot(c, {.look = same, .lookSize = 16, .lookAmount = 0.75f, .fading = {render::PostProcess::FadingLook{swapped, {}, 16, 0.25f}}}), 80, 45), {(want[0] * 3 + want[2]) / 4, want[1], (want[0] + want[2] * 3) / 4}, 2));
        CHECK(near(at(shot(c, {.fading = {render::PostProcess::FadingLook{}, render::PostProcess::FadingLook{}, render::PostProcess::FadingLook{swapped, {}, 16, 1.0f}}}), 80, 45), {want[2], want[1], want[0]}, 1));
    }
    d.destroy(same);
    d.destroy(swapped);

    // A vignette: nothing in the middle, darker outwards, its color in the corners.
    const std::vector<u8> v = shot({0.5f, 0.5f, 0.5f}, {.vignette = 1.0f, .vignetteSoftness = 0.8f, .vignetteColor = {0.2f, 0, 0}});
    CHECK(near(at(v, 80, 45), {encode(0.5f), encode(0.5f), encode(0.5f)}, 1));
    CHECK(at(v, 120, 45)[1] < at(v, 100, 45)[1]);
    CHECK(at(v, 159, 0)[1] < 90);
    CHECK(at(v, 159, 0)[0] > at(v, 159, 0)[1]);
    CHECK(near(at(v, 0, 0), at(v, 159, 89), 1));

    // Grain: around the color, not all alike, and gone in black and white.
    const std::vector<u8> g = shot({0.2f, 0.2f, 0.2f}, {.grain = 1.0f});
    double sum = 0, square = 0;
    for (u32 i = 0; i < w * h; ++i) sum += g[usize{i} * 4], square += double(g[usize{i} * 4]) * g[usize{i} * 4];
    const double mean = sum / (w * h), spread = std::sqrt(square / (w * h) - mean * mean);
    CHECK(mean == doctest::Approx(encode(0.2f)).epsilon(0.02));
    CHECK(spread > 8.0);
    CHECK(at(shot({0, 0, 0}, {.grain = 1.0f}), 33, 21) == C{0, 0, 0});
    CHECK(at(shot({1, 1, 1}, {.grain = 1.0f}), 33, 21) == C{255, 255, 255});

    // Fringes: a white bar's sides turn red and blue away from the middle, and stay white in it.
    render::RenderWorld bars;
    bars.drawGrid = false;
    bars.clearColor = {0, 0, 0};
    const std::array<u8, 4> white{255, 255, 255, 255};
    const rhi::TextureHandle tex = d.createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled, .initialData = white.data()});
    render::SpriteDraw bar;
    bar.texture = tex;
    bar.center = {7.0f, 0.0f};
    bar.size = {0.6f, 9.0f};
    bars.sprites = {bar};
    bars.post.fringes = 2.0f;
    const std::vector<u8> f = render2D(gpu, bars, cam, w, h);
    int colored = 0;
    for (u32 x = 140; x < 160; ++x) colored += std::abs(at(f, x, 45)[0] - at(f, x, 45)[2]) > 60;
    CHECK(colored >= 2);
    CHECK(near(at(f, 80, 45), {0, 0, 0}, 0));
    d.destroy(tex);
}

TEST_CASE("the finish of a 2D picture: what it costs" * doctest::skip()) { // run in Release: --no-skip
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::Camera2D cam;
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.3f, 0.2f, 0.4f};
    const auto cost = [&](const render::PostProcess& look) {
        world.post = look;
        double sum = 0.0;
        int frames = 0;
        gpu.device->setTimings(true);
        for (int i = 0; i < 160; ++i) {
            world.time = static_cast<float>(i) / 60.0f;
            (void)render2D(gpu, world, cam, 3840, 2160); // enough to do for the GPU not to slow its clock
            if (i < 60) continue;
            for (const rhi::GpuPassTime& p : gpu.device->gpuTimes().passes)
                if (p.name == "Resolve") sum += p.ms, ++frames;
        }
        return frames ? sum / frames : 0.0;
    };
    const double none = cost({}), all = cost({.exposure = 0.5f, .contrast = 1.1f, .curve = render::ToneCurve::Soft, .vignette = 0.5f, .grain = 0.3f, .fringes = 0.5f});
    MESSAGE("the last pass at 3840 x 2160: " << none << " ms plain, " << all << " ms with everything but a look");
    const assets::ImageData image = render::neutralLook(33);
    const rhi::TextureHandle look = gpu.device->createTexture({.width = image.width, .height = image.height, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = image.rgba.data()});
    const double one = cost({.look = look, .lookSize = 33});
    const double two = cost({.look = look, .lookSize = 33, .lookAmount = 0.5f, .fading = {render::PostProcess::FadingLook{look, {}, 33, 0.5f}}});
    MESSAGE("a look alone: " << one << " ms; two while they fade: " << two << " ms");
    gpu.device->destroy(look);
}

TEST_CASE("2D tiles: what a normal map costs, and drawing small (D-458)" * doctest::skip()) { // run in Release: --no-skip
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle white = solidTexture(d, 255, 255, 255), normals = solidTexture(d, 200, 128, 220);
    render::Camera2D cam;
    render::RenderWorld world;
    world.drawGrid = false;
    world.ambient2D = {0.2f, 0.2f, 0.2f};
    for (int i = 0; i < 8; ++i) world.lights2D.push_back({.center = {static_cast<float>(i) * 2.5f - 9.0f, 0}, .radius = 6.0f, .falloff = 1.0f, .color = {1, 0.8f, 0.5f}, .height = 1.0f});
    auto chunk = std::make_shared<render::SpriteChunk>();
    chunk->id = render::newSpriteChunkId();
    for (int i = 0; i < 1024; ++i) chunk->quads.push_back({{static_cast<float>(i % 32) - 16, static_cast<float>(i / 32) - 16}, {1, 1}, {0, 0, 1, 1}});
    world.chunks.push_back(chunk);
    world.sprites.push_back({.texture = white, .size = {1, 1}, .chunk = 0, .count = 1024});
    const auto measure = [&](u32 w, u32 h) {
        cam.zoom = static_cast<float>(h) / 11.25f;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget});
        const auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) {
                d.beginFrame();
                rhi::CommandList* cmd = d.beginCommandList();
                gpu.renderer.render2D(*cmd, world, cam, target, w, h, 1.0f);
                d.submit(cmd);
                d.endFrame();
            }
            d.waitIdle();
        };
        frames(60);
        const auto start = std::chrono::steady_clock::now();
        frames(600);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 600.0;
        d.destroy(target);
        return ms;
    };
    const double plain = measure(1920, 1080);
    world.sprites.back().normalMap = normals;
    const double mapped = measure(1920, 1080);
    MESSAGE("8 lights at 1080p: plain " << plain << " ms, with a normal map " << mapped << "; drawn at 320 x 180 " << measure(320, 180));
    for (const rhi::TextureHandle t : {white, normals}) d.destroy(t);
}
