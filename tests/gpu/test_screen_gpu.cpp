// Ambient occlusion and temporal smoothing (TODO 3.4, D-271), on every backend.
#include <ayana/render/FontCache.h>
#include <ayana/render/Camera.h>
#include <ayana/render/Mesh.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::mat4;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p;
    int green(u32 x, u32 y) const { return p[usize{y} * w + x][1]; }
};

struct Stage {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    render::Camera camera;
    bool ok = false;

    Stage() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0.02f, 0.02f, 0.02f};
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    void box(vec3 at, vec3 size, vec3 color, vec3 turn = {}) {
        world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::trs(at, math::quat::fromEuler(turn), size), .material = {.baseColor = color, .roughness = 1.0f}, .id = world.draws.size() + 1});
    }
    // `frames` of them, with `each` before each one; the last one's picture.
    template <typename F>
    Picture draw(u32 w, u32 h, int frames, F each) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int i = 0; i < frames; ++i) {
            each(i);
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (i == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        Picture out{w, h, std::vector<std::array<u8, 4>>(usize{w} * h)};
        std::memcpy(out.p.data(), d.mappedPointer(back), out.p.size() * 4);
        d.destroy(back);
        d.destroy(target);
        return out;
    }
    Picture draw(u32 w, u32 h, int frames = 1) { return draw(w, h, frames, [](int) {}); }
};

double apart(const Picture& a, const Picture& b) { // on average
    double sum = 0;
    for (usize i = 0; i < a.p.size(); ++i) sum += std::abs(int{a.p[i][1]} - int{b.p[i][1]});
    return sum / static_cast<double>(a.p.size());
}
// `fine`, which is `more` times as large, at 1 / `more` of its size: mean light, not mean bytes.
Picture smaller(const Picture& fine, u32 more) {
    Picture out{fine.w / more, fine.h / more, {}};
    for (u32 y = 0; y < out.h; ++y)
        for (u32 x = 0; x < out.w; ++x) {
            double sum = 0;
            for (u32 k = 0; k < more * more; ++k) sum += std::pow(fine.green(x * more + k % more, y * more + k / more) / 255.0, 2.2);
            out.p.push_back({0, static_cast<u8>(std::lround(std::pow(sum / (more * more), 1 / 2.2) * 255.0)), 0, 255});
        }
    return out;
}
usize unlike(const Picture& a, const Picture& b, int by) {
    usize n = 0;
    for (usize i = 0; i < a.p.size(); ++i) n += std::abs(int{a.p[i][1]} - int{b.p[i][1]}) > by;
    return n;
}

} // namespace

TEST_CASE("ambient occlusion: darker in corners and under things, not in the open, nor in the sun") {
    Stage s;
    if (!s.ok) return;
    s.world.sun.intensity = 0.0f;
    s.world.skyAmbient = s.world.groundAmbient = {0.5f, 0.5f, 0.5f};
    s.box({0, -0.5f, 0}, {20, 1, 20}, {0.6f, 0.6f, 0.6f}); // a floor, seen from above, with a block on it
    s.box({0, 0.5f, 0}, {1, 1, 1}, {0.6f, 0.6f, 0.6f});
    constexpr u32 kW = 240, kH = 160;
    const auto pixel = [&](vec3 p) {
        const math::vec4 c = s.camera.projection(1.5f) * s.camera.view() * math::vec4(p, 1.0f);
        return std::pair{static_cast<u32>((c.x / c.w * 0.5f + 0.5f) * kW), static_cast<u32>((0.5f - c.y / c.w * 0.5f) * kH)};
    };
    for (const float flat : {0.0f, 5.0f}) {
        CAPTURE(flat);
        s.camera.position = {0, 4, 5};
        s.camera.lookAt({0, 0, 0});
        s.camera.orthoHeight = flat;
        s.world.post = {};
        const Picture off = s.draw(kW, kH);
        s.world.post.occlusion = 1.0f;
        s.world.post.occlusionRadius = 0.6f;
        const Picture on = s.draw(kW, kH);
        const auto [cx, cy] = pixel({0.0f, 0.0f, 0.56f}); // right before the block
        const auto [mx, my] = pixel({0.0f, 0.0f, 0.8f});
        const auto [fx, fy] = pixel({1.9f, 0.0f, 1.2f});  // away from it
        const auto [tx, ty] = pixel({0.0f, 1.0f, 0.0f});  // on top
        CHECK(on.green(cx, cy) < off.green(cx, cy) - 25);
        CHECK(on.green(mx, my) > on.green(cx, cy) + 5); // less further away
        CHECK(std::abs(on.green(fx, fy) - off.green(fx, fy)) <= 2);
        CHECK(std::abs(on.green(tx, ty) - off.green(tx, ty)) <= 2);
        s.world.post.occlusion = 2.0f;
        CHECK(s.draw(kW, kH).green(cx, cy) < on.green(cx, cy) - 10);
        // Without light from around there's nothing to take.
        s.world.skyAmbient = s.world.groundAmbient = {0, 0, 0};
        s.world.sun.intensity = 2.0f;
        const Picture sunny = s.draw(kW, kH);
        s.world.post = {};
        CHECK(unlike(sunny, s.draw(kW, kH), 0) == 0);
        s.world.sun.intensity = 0.0f;
        s.world.skyAmbient = s.world.groundAmbient = {0.5f, 0.5f, 0.5f};
    }
}

TEST_CASE("temporal smoothing: still pictures come close to one drawn with many more pixels") {
    Stage s;
    if (!s.ok) return;
    s.box({0, 0, -1}, {1.5f, 1.5f, 1.5f}, {0.9f, 0.9f, 0.9f}, {0.3f, 0.5f, 0.2f});
    for (int i = 0; i < 12; ++i) s.box({-2.4f + static_cast<float>(i) * 0.4f, 0, -3}, {0.06f, 4, 0.06f}, {0.8f, 0.8f, 0.8f}, {0, 0, 0.15f}); // bars about a pixel wide
    s.camera.position = {0, 0.3f, 3};
    constexpr u32 kW = 160, kH = 100, kMore = 8;
    const Picture truth = smaller(s.draw(kW * kMore, kH * kMore), kMore);
    const double rough = apart(s.draw(kW, kH), truth);
    s.world.post.temporal = true;
    const double first = apart(s.draw(kW, kH), truth), smooth = apart(s.draw(kW, kH, 40), truth);
    INFO("off by ", rough, " without, ", first, " at first, ", smooth, " then");
    CHECK(first < rough * 1.3);
    CHECK(smooth < rough * 0.5);
    s.world.post.temporal = false;
    CHECK(apart(s.draw(kW, kH), truth) == rough); // and it's off again
}

TEST_CASE("upscaling (D-363): from half the size, close to the full picture") {
    Stage s;
    if (!s.ok) return;
    s.box({0, 0, -1}, {1.5f, 1.5f, 1.5f}, {0.9f, 0.9f, 0.9f}, {0.3f, 0.5f, 0.2f});
    for (int i = 0; i < 12; ++i) s.box({-2.4f + static_cast<float>(i) * 0.4f, 0, -3}, {0.06f, 4, 0.06f}, {0.8f, 0.8f, 0.8f}, {0, 0, 0.15f}); // bars about a pixel wide: half of one in the small picture
    s.camera.position = {0, 0.3f, 3};
    constexpr u32 kW = 161, kH = 101, kMore = 8; // odd, so the small one isn't exactly half
    const Picture truth = smaller(s.draw(kW * kMore, kH * kMore), kMore);
    const double rough = apart(s.draw(kW, kH), truth);
    s.world.post.temporal = true;
    const double fullSize = apart(s.draw(kW, kH, 60), truth);
    const float sun = s.world.sun.intensity;
    s.world.sun.intensity = 0.0f;
    const Picture lateFull = s.draw(kW, kH, 12), darkFull = s.draw(kW, kH, 120);
    MESSAGE("at full size, 12 frames after a light went out: ", apart(lateFull, darkFull));
    s.world.sun.intensity = sun;
    s.world.post.temporal = false;
    for (const float scale : {0.5f, 0.67f, 0.85f}) {
        s.world.post = {.scale = scale, .sharpness = 0.0f};
        const double first = apart(s.draw(kW, kH), truth), then = apart(s.draw(kW, kH, 60), truth);
        // From one frame to the next it holds still.
        Picture a = s.draw(kW, kH, 1);
        double flicker = 0;
        for (int i = 0; i < 8; ++i) {
            Picture b = s.draw(kW, kH, 1);
            flicker = std::max(flicker, apart(a, b));
            a = std::move(b);
        }
        // Another size: what was gathered is kept, so nothing is seen of it.
        s.world.post.scale = scale == 0.5f ? 0.75f : 0.5f;
        CHECK(apart(s.draw(kW, kH, 1), a) < 0.6);
        s.world.post.scale = scale;
        s.world.post.sharpness = 1.0f;
        const double sharp = apart(s.draw(kW, kH, 60), truth);
        MESSAGE(scale, ": off by ", first, " at first, ", then, " then, ", sharp, " sharpened; ", flicker, " between frames; at full size ", rough, " without smoothing and ", fullSize, " with it");
        CHECK(then < first * 0.6);
        CHECK(then < rough);
        CHECK(flicker < 0.6);
        // A light that goes out is soon gone from the picture.
        s.world.sun.intensity = 0.0f;
        const Picture late = s.draw(kW, kH, 12), later = s.draw(kW, kH, 12), dark = s.draw(kW, kH, 120);
        MESSAGE("   12 and 24 frames after a light went out: ", apart(late, dark), " and ", apart(later, dark));
        CHECK(apart(late, dark) < 2.5);
        CHECK(apart(later, dark) < 1.3);
        s.world.sun.intensity = sun;
        s.world.post = {};
        CHECK(apart(s.draw(kW, kH), truth) == rough); // and it's off again
    }
}

TEST_CASE("a steady speed: 3D is drawn smaller when the GPU can't keep up, and larger again, and it isn't seen (TODO 9.11, D-459)") {
    Stage s;
    if (!s.ok) return;
    s.box({0, 0, -1}, {1.5f, 1.5f, 1.5f}, {0.9f, 0.9f, 0.9f}, {0.3f, 0.5f, 0.2f});
    s.camera.position = {0, 0.3f, 3};
    constexpr u32 kW = 320, kH = 200;
    s.world.post = {.frameRate = 0.5f, .smallest = 0.6f}; // two seconds for a frame: any GPU can
    const Picture full = s.draw(kW, kH, 60);
    CHECK(s.renderer.stats().size3D == 1.0f);
    s.world.post.frameRate = 100000.0f; // and none can do this
    Picture before = full;
    double most = 0.0;
    float size = 1.0f;
    for (int i = 0; i < 40; ++i) {
        Picture p = s.draw(kW, kH);
        most = std::max(most, apart(p, before));
        before = std::move(p);
        size = s.renderer.stats().size3D;
    }
    if (!s.device->timingsSupported()) {
        CHECK(size == 1.0f); // it can't know
        return;
    }
    MESSAGE("drawn at ", size, ", at most ", most, " between two frames, and ", apart(before, full), " from the full one");
    CHECK(size == doctest::Approx(0.6f));
    CHECK(most < 0.6);
    CHECK(apart(before, full) < 1.0);
    s.world.post.frameRate = 0.5f;
    (void)s.draw(kW, kH, 8 * 50);
    CHECK(s.renderer.stats().size3D == 1.0f);
    s.world.post = {};
    (void)s.draw(kW, kH);
    CHECK(s.renderer.stats().size3D == 1.0f);
}

TEST_CASE("a steady speed: what it holds" * doctest::skip()) { // run in Release: --no-skip
    Stage s;
    REQUIRE(s.ok);
    for (int i = 0; i < 400; ++i) s.box({static_cast<float>(i % 20) * 0.6f - 6, static_cast<float>(i / 20) * 0.5f - 5, -6}, {0.5f, 0.5f, 0.5f}, {0.8f, 0.7f, 0.6f}, {0.3f, 0.5f, 0.2f});
    s.camera.position = {0, 0, 3};
    for (const float fps : {0.01f, 60.0f, 120.0f, 240.0f}) {
        s.world.post = {.occlusion = 1.0f, .reflections = 1.0f, .frameRate = fps};
        (void)s.draw(3840, 2160, 400);
        double sum = 0.0;
        for (int i = 0; i < 30; ++i) (void)s.draw(3840, 2160, 4), sum += s.device->gpuTimes().busyMs;
        MESSAGE(fps, " a second: ", sum / 30.0, " ms, drawn at ", s.renderer.stats().size3D);
    }
}

TEST_CASE("upscaling: what's drawn after it is at full size, and hidden by what's in front") {
    Stage s;
    if (!s.ok) return;
    s.box({0, 0, 0}, {1, 1, 1}, {0.0f, 0.0f, 0.6f});
    s.camera.position = {0, 0, 4};
    s.camera.lookAt({0, 0, 0});
    constexpr u32 kW = 200, kH = 120;
    s.world.lines = {{{-3, 0.1f, -1}, {0, 1, 0}}, {{3, 0.1f, -1}, {0, 1, 0}}}; // behind the box
    const Picture full = s.draw(kW, kH);
    s.world.post.scale = 0.5f;
    const Picture up = s.draw(kW, kH, 30);
    usize fullLine = 0, upLine = 0, inside = 0;
    for (usize i = 0; i < full.p.size(); ++i) {
        fullLine += full.p[i][1] > 150;
        upLine += up.p[i][1] > 150;
    }
    for (u32 y = 45; y < 75; ++y) inside += up.green(kW / 2, y) > 150;
    CHECK(fullLine > 100);
    CHECK(std::abs(static_cast<int>(fullLine) - static_cast<int>(upLine)) < 12);
    CHECK(inside == 0);
    // The grid, on a floor that's as high as it is: whole lines, as at full size.
    s.world.lines.clear();
    s.world.draws.clear();
    s.box({0, -0.5f, 0}, {40, 1, 40}, {0.0f, 0.0f, 0.3f});
    s.camera.position = {1, 1.6f, 4};
    s.camera.lookAt({0, 0, 0});
    s.world.post = {};
    s.world.drawGrid = false;
    const Picture bare = s.draw(kW, kH);
    s.world.drawGrid = true;
    const Picture gridFull = s.draw(kW, kH);
    s.world.post.scale = 0.5f;
    const Picture gridUp = s.draw(kW, kH, 30);
    const usize wanted = unlike(gridFull, bare, 30), got = unlike(gridUp, bare, 30);
    INFO(got, " pixels of the grid, at full size ", wanted);
    CHECK(wanted > 200);
    CHECK(got > wanted * 9 / 10);
}

TEST_CASE("temporal smoothing: what moves leaves no trail, whether it, the camera or its joints move") {
    float scale = 1.0f;
    SUBCASE("at full size") {}
    SUBCASE("upscaled from half") { scale = 0.5f; }
    CAPTURE(scale);
    Stage s;
    if (!s.ok) return;
    // A tall box that its one joint can move, before bars.
    const render::MeshData cube = render::makeCube(0.5f);
    const std::vector<u32> indices(cube.indices.begin(), cube.indices.end());
    const std::vector<assets::SkinVertex> skin(cube.vertices.size(), {{0, 0, 0, 0}, {65535, 0, 0, 0}});
    render::GpuMesh posed = render::uploadMesh(*s.device, cube.vertices, indices, "posed", {}, skin);
    for (int i = 0; i < 9; ++i) s.box({-4.0f + static_cast<float>(i), 0, -4}, {0.3f, 6, 0.3f}, {0.2f, 0.5f, 0.9f});
    constexpr u32 kW = 200, kH = 120;
    constexpr int kFrames = 24;
    s.world.post.temporal = true;
    const usize mover = s.world.draws.size();
    Picture results[3];
    for (const int how : {0, 1, 2}) { // the object's place, its joint, the camera
        CAPTURE(how);
        s.world.draws.resize(mover);
        s.world.draws.push_back({.gpuMesh = &posed, .model = mat4::identity(), .material = {.baseColor = {1, 1, 1}}, .firstJoint = 0, .jointCount = 1, .boxMin = {-9, -9, -9}, .boxMax = {9, 9, 9}, .id = 77});
        const auto place = [&](float x) {
            s.camera.position = {how == 2 ? x : 0.0f, 0, 4};
            s.world.draws.back().model = math::trs({how == 0 ? x : 0.0f, 0, 0}, {}, {1, 2, 1});
            s.world.joints = {math::translation({how == 1 ? x : 0.0f, 0, 0})};
        };
        s.world.post.temporal = false;
        place(0);
        (void)s.draw(kW, kH); // what was before is forgotten
        s.world.post.temporal = true;
        const Picture moved = s.draw(kW, kH, kFrames, [&](int i) { place(-1.5f + 3.0f * static_cast<float>(i) / (kFrames - 1)); }); // about 5 pixels a frame
        results[how] = moved;
        s.world.post.temporal = false;
        const Picture plain = s.draw(kW, kH);
        s.world.post.temporal = true;
        place(1.5f);
        const Picture still = s.draw(kW, kH, 30);
        INFO(unlike(moved, still, 40), " from when it stood still");
        CHECK(unlike(moved, still, 40) < 340); // of some 2400 along edges
        // Behind where it went, the same as if it had never been there.
        const auto [x0, x1] = how == 2 ? std::pair{kW * 5 / 8, kW * 7 / 8} : std::pair{kW / 4, kW / 2};
        usize ghosts = 0;
        for (u32 y = kH / 2 - 10; y < kH / 2 + 10; ++y)
            for (u32 x = x0; x < x1; ++x) ghosts += std::abs(moved.green(x, y) - still.green(x, y)) > 40;
        CHECK(ghosts < 40);
    }
    CHECK(apart(results[0], results[1]) < 0.3); // the same thing in two ways
    s.device->waitIdle();
    render::destroyMesh(*s.device, posed);
}

TEST_CASE("shading (D-336): unlit has one color on every side, a wireframe only the edges") {
    Stage s;
    if (!s.ok) return;
    s.world.skyAmbient = s.world.groundAmbient = {0.1f, 0.1f, 0.1f};
    s.world.sun.direction = {-0.3f, -1.0f, -0.1f};
    s.box({0, 0, 0}, {2, 2, 2}, {0.6f, 0.6f, 0.6f});
    s.camera.position = {0, 3, 3}; // sees its top and its front, which meet across the middle of the picture
    s.camera.lookAt({0, 1, 1});
    constexpr u32 kSize = 160;
    const auto look = [&] {
        const Picture p = s.draw(kSize, kSize);
        return std::pair{p.green(70, 65), p.green(70, 95)}; // the top, the front; neither on a triangle's edge
    };
    const auto [litTop, litFront] = look();
    CHECK(litTop > litFront + 30);
    s.world.shadeAs(render::Shading::Unlit);
    const auto [top, front] = look();
    CHECK(top == front);
    CHECK(top > 100);
    s.world.shadeAs(render::Shading::Wireframe);
    s.world.wireColor = {1.0f, 1.0f, 1.0f};
    const Picture wire = s.draw(kSize, kSize);
    if (s.device->info().wireframe) {
        const Picture empty = [&] {
            s.world.draws.clear();
            return s.draw(kSize, kSize);
        }();
        const usize lines = unlike(wire, empty, 40);
        CHECK(lines > 200);
        CHECK(lines < kSize * kSize / 8);
    }
    s.world.clear();
    CHECK(s.world.shading == render::Shading::Lit);
}

TEST_CASE("color filter: the finished picture and its UI, through a matrix (D-382)") {
    Stage s;
    if (!s.ok) return;
    s.world.clearColor = {0.5f, 0.2f, 0.05f};
    s.world.ui.push_back({.texture = {}, .rect = {}, .color = {}}); // without a texture: not drawn
    const Picture plain = s.draw(64, 64);
    s.world.colorFilter = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    const Picture same = s.draw(64, 64);
    CHECK(apart(plain, same) <= 1.0);
    s.world.colorFilter = {{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}}; // red goes to green, green to blue, blue to red
    const Picture turned = s.draw(64, 64);
    const auto& p = plain.p[2080];
    const auto& q = turned.p[2080]; // BGRA
    CHECK(std::abs(int{q[1]} - int{p[2]}) <= 2);
    CHECK(std::abs(int{q[0]} - int{p[1]}) <= 2);
    CHECK(std::abs(int{q[2]} - int{p[0]}) <= 2);
    CHECK(p[2] > p[1] + 20);
    s.draw(32, 48); // another size, then without it again
    s.world.colorFilter.reset();
    CHECK(apart(plain, s.draw(64, 64)) == 0.0);
}

TEST_CASE("game UI: a turned quad with smooth edges, and one clipped by a turned rectangle (D-440)") {
    Stage s;
    if (!s.ok) return;
    const u8 white[4] = {255, 255, 255, 255};
    const auto texture = s.device->createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled, .initialData = white});
    s.world.clearColor = {0, 0, 0};
    const auto lit = [](const Picture& p, int from) {
        usize n = 0;
        for (const auto& q : p.p) n += q[1] >= from;
        return n;
    };
    constexpr u32 kSize = 100;
    render::UiQuad quad{.texture = texture, .rect = {20, 40, 60, 20}, .color = {1, 1, 1, 1}, .edges = 15};
    s.world.ui = {quad};
    const Picture level = s.draw(kSize, kSize);
    CHECK(lit(level, 1) == 60 * 20);
    CHECK(lit(level, 250) == 60 * 20); // not turned: exactly its pixels, whatever its edges
    s.world.ui[0].rotation = 3.14159265f / 2;
    const Picture upright = s.draw(kSize, kSize);
    CHECK(upright.green(50, 25) > 250);
    CHECK(upright.green(25, 50) < 5);
    // Clockwise by 30 degrees: down on the right. As much light as before, with some pixels in between on its edges.
    s.world.ui[0].rotation = 3.14159265f / 6;
    const Picture leaning = s.draw(kSize, kSize);
    CHECK(leaning.green(71, 62) > 250);
    CHECK(leaning.green(71, 38) < 5);
    CHECK(lit(leaning, 128) > 1100);
    CHECK(lit(leaning, 128) < 1300);
    CHECK(lit(leaning, 10) - lit(leaning, 245) > 80);
    // The whole screen, seen through that rectangle: the same picture.
    const float k = std::cos(3.14159265f / 6), n = std::sin(3.14159265f / 6);
    s.world.ui[0] = {.texture = texture, .rect = {0, 0, kSize, kSize}, .color = {1, 1, 1, 1}, .turnedClip = {20, 40, 60, 20}, .clipTurn = {k, n, 50 - 50 * k + 50 * n, 50 - 50 * n - 50 * k}};
    const Picture through = s.draw(kSize, kSize);
    CHECK(unlike(leaning, through, 40) < 12);
    CHECK(apart(leaning, through) < 1.0);
    s.world.ui.clear();
    s.device->waitIdle();
    s.device->destroy(texture);
}

TEST_CASE("game UI: an emoji on the screen has its font's own colors (D-442)") {
    Stage s;
    if (!s.ok) return;
    render::FontCache fonts;
    fonts.init(s.device.get(), nullptr);
    render::FontCache::Entry* e = fonts.getFile(std::string(AYANA_SOURCE_DIR) + "/tests/fonts/NotoColorEmoji-Few.ttf");
    REQUIRE(e);
    const u32 apple = e->font->glyphIndex(U'\U0001F34E');
    const render::Font::Bitmap want = e->font->rasterize(apple, 64);
    const render::AtlasGlyph& a = e->atlas.glyph(*e->font, apple, 64);
    REQUIRE(a.color);
    s.world.clearColor = {0, 0, 0};
    s.world.ui = {render::UiQuad{.texture = fonts.page(*e, a.page), .rect = {10, 10, a.size.x, a.size.y}, .uv = a.uv, .color = {1, 1, 1, 1}, .filter = render::SpriteFilter::Nearest}};
    const Picture seen = s.draw(100, 100);
    usize compared = 0, wrong = 0;
    for (i32 y = 0; y < want.height; ++y)
        for (i32 x = 0; x < want.width; ++x) {
            const u8* p = &want.rgba[static_cast<usize>(y * want.width + x) * 4];
            if (p[3] != 255) continue;
            const auto& q = seen.p[static_cast<usize>((y + 10) * 100 + x + 10)];
            ++compared;
            for (usize c = 0; c < 3; ++c) wrong += std::abs(static_cast<int>(q[2 - c]) - static_cast<int>(p[c])) > 3 ? 1 : 0;
        }
    CHECK(compared > 1500);
    CHECK(wrong == 0);
    s.world.ui.clear();
    s.device->waitIdle();
    fonts.shutdown();
}

TEST_CASE("motion blur: what moves leaves a trail as long as the shutter was open, and what stands still stays sharp (D-450)") {
    float scale = 1.0f;
    SUBCASE("at full size") {}
    SUBCASE("drawn at half the size") { scale = 0.5f; }
    CAPTURE(scale);
    Stage s;
    if (!s.ok) return;
    s.world.post.scale = scale;
    s.camera.orthoHeight = 6.0f; // 60 pixels a unit
    s.camera.position = {0, 0, 5};
    s.camera.rotation = {};
    for (int i = 0; i < 9; ++i) s.box({-4.0f + static_cast<float>(i), -1.5f, -1}, {0.3f, 2.0f, 0.3f}, {0.9f, 0.9f, 0.9f}); // bars, below where it passes
    const usize mover = s.world.draws.size();
    s.box({0, 1.2f, 0}, {1, 1, 1}, {1, 1, 1});
    constexpr u32 kW = 600, kH = 360;
    float clock = 1.0f;
    // `perSecond`: units; drawn at `rate` pictures a second.
    const auto moving = [&](float blur, float perSecond, float rate, bool camera = false) {
        constexpr int kFrames = 12;
        s.world.post.motionBlur = blur;
        return s.draw(kW, kH, kFrames, [&](int i) {
            s.world.time = clock += 1.0f / rate;
            const float x = perSecond * static_cast<float>(i - kFrames + 1) / rate;
            s.world.draws[mover].model = math::translation({camera ? 0.0f : x, 1.2f, 0});
            s.camera.position.x = camera ? x : 0.0f;
        });
    };
    const auto between = [](const Picture& p, u32 y) { // pixels that are neither the ground's dark nor the box's white
        int dark = 255, light = 0, n = 0;
        for (u32 x = 0; x < p.w; ++x) dark = std::min(dark, p.green(x, y)), light = std::max(light, p.green(x, y));
        for (u32 x = 0; x < p.w; ++x) n += p.green(x, y) > dark + 25 && p.green(x, y) < light - 25;
        return n;
    };
    const u32 row = 108, bars = 270; // through the box, and through the bars
    const Picture still = moving(0.0f, 0.0f, 60), stillBlurred = moving(1.0f, 0.0f, 60);
    CHECK(apart(still, stillBlurred) < (scale < 1.0f ? 0.5 : 0.05)); // nothing moves: nothing changes, but for where in the pixels upscaling is
    const Picture plain = moving(0.0f, 10.0f, 60), blurred = moving(1.0f, 10.0f, 60);
    CHECK(between(plain, row) <= 6);
    // 10 units in a second are 600 pixels, and a 48th of them 12.5 on each side of the box: half of it inside, half outside. Nearly all is between dark and white.
    CHECK(between(blurred, row) >= 14);
    CHECK(between(blurred, row) <= 30);
    // It fades evenly, on both sides of where the box's edge is: no step is a large part of the way.
    int step = 0, ghosts = 0;
    for (u32 x = 200; x < 400; ++x) step = std::max(step, std::abs(blurred.green(x, row) - blurred.green(x - 1, row)));
    CHECK(step < 95); // of 171, and the darkest ones take the most in sRGB
    u32 edge = 200;
    while (edge < 400 && plain.green(edge, row) < 100) ++edge;
    const int middle = (blurred.green(edge - 1, row) + blurred.green(edge, row)) / 2;
    CHECK(middle > 110); // half of the light
    CHECK(middle < 175);
    for (u32 x = 150; x < 262; ++x) ghosts += plain.green(x, row) > 45; // nor does upscaling leave anything where it has been
    CHECK(ghosts == 0);
    int worst = 0;
    for (u32 x = 0; x < kW; ++x) worst = std::max(worst, std::abs(blurred.green(x, bars) - plain.green(x, bars)));
    CHECK(worst <= (scale < 1.0f ? 12 : 3)); // the bars stand still
    // As long a trail at 120 pictures a second, and a longer one from a longer time.
    CHECK(std::abs(between(moving(1.0f, 10.0f, 120), row) - between(blurred, row)) <= 4);
    CHECK(between(moving(0.5f, 10.0f, 60), row) < between(blurred, row) - 3);
    // The camera moves: the bars too.
    CHECK(between(moving(1.0f, 10.0f, 60, true), bars) > between(plain, bars) + 20);
    // A cut to another place has no trail.
    s.world.post.motionBlur = 1.0f;
    const auto cut = [&](int i) {
        s.world.time = clock += 1.0f / 60.0f;
        s.camera.position.x = i == 0 ? -40.0f : 0.0f;
        s.world.draws[mover].model = math::translation({0, 1.2f, 0});
    };
    s.world.post.scale = 1.0f; // one picture can't be brought to full size well
    const Picture after = s.draw(kW, kH, 2, cut);
    s.world.post.motionBlur = 0.0f;
    CHECK(apart(after, s.draw(kW, kH, 2, cut)) < 0.05);
}

TEST_CASE("motion blur: what it costs" * doctest::skip()) { // run in Release: --no-skip
    Stage s;
    REQUIRE(s.ok);
    for (int y = -10; y < 10; ++y)
        for (int x = -16; x < 16; ++x) s.box({static_cast<float>(x), static_cast<float>(y), -static_cast<float>((x * 7 + y * 13) & 7)}, {0.7f, 0.7f, 0.7f}, {0.5f, 0.6f, 0.7f});
    s.camera.position = {0, 0, 14};
    s.camera.rotation = {};
    const auto cost = [&](bool moves) {
        double tiles = 0, blur = 0, early = 0;
        int n = 0;
        s.device->setTimings(true);
        s.world.post.motionBlur = 1.0f;
        for (int part = 0; part < 4; ++part)
            (void)s.draw(1920, 1080, 30, [&](int i) {
                s.world.time += 1.0f / 60.0f;
                s.camera.position.x = moves ? static_cast<float>(i) * 0.3f : 0.0f;
                if (part == 0) return;
                for (const rhi::GpuPassTime& p : s.device->gpuTimes().passes) {
                    if (p.name == "MotionTiles") tiles += p.ms, ++n;
                    if (p.name == "MotionBlur" || p.name == "MotionBlurCopy") blur += p.ms;
                    if (p.name == "Early") early += p.ms;
                }
            });
        const std::string what = moves ? "all of it moves: " : "nothing moves: ";
        MESSAGE(what << early / n << " ms early pass, " << tiles / n << " ms tiles, " << blur / n << " ms blur");
    };
    cost(false);
    cost(true);
}
