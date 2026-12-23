// Ambient occlusion and temporal smoothing (TODO 3.4, D-271), on every backend.
#include <ayana/render/Camera.h>
#include <ayana/render/Mesh.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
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
    const Picture fine = s.draw(kW * kMore, kH * kMore);
    Picture truth{kW, kH, std::vector<std::array<u8, 4>>(kW * kH)};
    for (u32 y = 0; y < kH; ++y)
        for (u32 x = 0; x < kW; ++x) { // mean light, not mean bytes
            double sum = 0;
            for (u32 k = 0; k < kMore * kMore; ++k) sum += std::pow(fine.green(x * kMore + k % kMore, y * kMore + k / kMore) / 255.0, 2.2);
            truth.p[y * kW + x] = {0, static_cast<u8>(std::lround(std::pow(sum / (kMore * kMore), 1 / 2.2) * 255.0)), 0, 255};
        }
    const double rough = apart(s.draw(kW, kH), truth);
    s.world.post.temporal = true;
    const double first = apart(s.draw(kW, kH), truth), smooth = apart(s.draw(kW, kH, 40), truth);
    INFO("off by ", rough, " without, ", first, " at first, ", smooth, " then");
    CHECK(first < rough * 1.3);
    CHECK(smooth < rough * 0.5);
    s.world.post.temporal = false;
    CHECK(apart(s.draw(kW, kH), truth) == rough); // and it's off again
}

TEST_CASE("temporal smoothing: what moves leaves no trail, whether it, the camera or its joints move") {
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
