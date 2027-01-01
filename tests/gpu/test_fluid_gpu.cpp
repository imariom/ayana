// Fluids (TODO 4.19, D-294), on every backend: particles poured into a basin, moved on the GPU, drawn as a surface.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {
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
        world.clearColor = {0.0f, 0.0f, 0.0f};
        world.sun.direction = math::normalize(vec3{0.3f, -1.0f, -0.4f});
        camera.position = {0, 1.5f, 4};
        camera.lookAt({0, 0.4f, 0});
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;
    render::FluidDraw fluid(u32 max, float rate, u32& active, float dt) {
        render::FluidDraw f;
        f.id = 9;
        f.generation = 1;
        f.low = {-1, 0, -1};
        f.high = {1, 2.2f, 1};
        f.spout = {-0.3f, 1.9f, 0.2f};
        f.velocity = {0.8f, -3.0f, 0};
        f.spoutRadius = 0.18f;
        f.maxParticles = max;
        f.rim = 1.2f;
        f.radius = 0.018f;
        f.dt = dt;
        f.emit = std::min(static_cast<u32>(rate * dt), max - active);
        active += f.emit;
        f.active = active;
        return f;
    }
    // BGRA of a pixel.
    std::vector<std::array<u8, 4>> run(int frames, const std::function<void()>& each, u32 w = 96, u32 h = 96) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f) {
            each();
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        std::vector<std::array<u8, 4>> out(usize{w} * h);
        std::memcpy(out.data(), d.mappedPointer(back), out.size() * 4);
        d.destroy(back);
        d.destroy(target);
        return out;
    }
};
} // namespace

namespace {
// A box that a fluid meets, turned round z.
render::FluidSolid box(u64 id, vec3 at, vec3 size, float degrees = 0.0f) {
    render::FluidSolid s;
    s.id = id;
    s.half = size * 0.5f;
    const float c = std::cos(math::radians(degrees)), n = std::sin(math::radians(degrees));
    const vec3 axes[] = {{c, n, 0}, {-n, c, 0}, {0, 0, 1}};
    for (int a = 0; a < 3; ++a) s.toLocal[a] = math::vec4(axes[a], -math::dot(axes[a], at));
    return s;
}
// A cup open at the top, 0.8 across and 0.7 deep inside, its walls thinner than a particle falls in a frame; turned round its middle.
std::vector<render::FluidSolid> cup(vec3 middle, float degrees = 0.0f) {
    const float c = std::cos(math::radians(degrees)), n = std::sin(math::radians(degrees));
    const auto at = [&](vec3 p) { return middle + vec3{p.x * c - p.y * n, p.x * n + p.y * c, p.z}; };
    return {box(1, at({0, -0.36f, 0}), {0.86f, 0.02f, 0.86f}, degrees), box(2, at({-0.41f, 0, 0}), {0.02f, 0.74f, 0.86f}, degrees), box(3, at({0.41f, 0, 0}), {0.02f, 0.74f, 0.86f}, degrees),
            box(4, at({0, 0, -0.41f}), {0.86f, 0.74f, 0.02f}, degrees), box(5, at({0, 0, 0.41f}), {0.86f, 0.74f, 0.02f}, degrees)};
}
} // namespace

TEST_CASE("fluid: timing (TODO 4.19)" * doctest::skip()) {
    Stage s;
    REQUIRE(s.ok);
    s.device->setTimings(true);
    u32 active = 0;
    std::map<std::string, double> passes;
    int frames = 0;
    std::vector<render::FluidSolid> solids; // AYANA_FLUID_SOLIDS of them, spread over the basin's floor (D-444)
    const char* many = std::getenv("AYANA_FLUID_SOLIDS");
    for (int k = 0; k < (many ? std::atoi(many) : 0); ++k) solids.push_back(box(u64(k) + 1, {-0.9f + 0.25f * static_cast<float>(k % 8), 0.05f, -0.9f + 0.25f * static_cast<float>(k / 8)}, {0.1f, 0.1f, 0.1f}));
    const char* frameCount = std::getenv("AYANA_FRAMES");
    s.run(frameCount ? std::atoi(frameCount) : 700, [&] {
        s.world.fluids = {s.fluid(50000, 8000, active, 1.0f / 60.0f)};
        s.world.fluids[0].solids = solids;
        for (const rhi::GpuPassTime& p : s.device->gpuTimes().passes) passes[p.name] += p.ms;
        ++frames;
    }, 1280, 720);
    std::string each;
    for (const auto& [name, ms] : passes) each += name + " " + std::to_string(ms / frames).substr(0, 6) + ", ";
    const render::RenderStats& st = s.renderer.stats();
    MESSAGE(active << " particles; on average " << each << "; inside " << st.fluidInside << ", top " << st.fluidTop << ", bottom " << st.fluidBottom << ", middle " << st.fluidMiddle);
}

TEST_CASE("fluid: poured particles fill the basin, stay in it and lie below its rim, drawn as a surface") {
    Stage s;
    REQUIRE(s.ok);
    u32 active = 0;
    const auto pixels = s.run(360, [&] { s.world.fluids = {s.fluid(6000, 3000, active, 1.0f / 60.0f)}; });
    const render::RenderStats& st = s.renderer.stats();
    CAPTURE(st.fluidParticles);
    CAPTURE(st.fluidInside);
    CAPTURE(st.fluidTop);
    CAPTURE(st.fluidBottom);
    CHECK(st.fluidParticles == 6000);
    CHECK(st.fluidBottom > -0.01f);              // on the floor, not through it
    CHECK(st.fluidInside >= st.fluidParticles * 9 / 10); // in the basin, below its rim
    // 6000 particles 0.036 apart are 0.28 cubic units: in a basin 2 x 2, about 7 cm deep. Settled: no higher than a few times that.
    CHECK(st.fluidTop < 0.5f);
    // And it shows, the water's color, where the basin is in the picture.
    usize blue = 0;
    for (const auto& p : pixels) blue += p[0] > 60 && p[0] > p[2] + 20;
    CHECK(blue > pixels.size() / 20);
}

TEST_CASE("fluid: a deep basin fills as high as what's in it takes, and stays so (D-444)") {
    Stage s;
    REQUIRE(s.ok);
    // 12,000 particles 0.036 apart are 0.56 cubic units: in a basin 1 x 1, 0.56 deep.
    u32 active = 0;
    const auto frame = [&] {
        render::FluidDraw f = s.fluid(12000, 6000, active, 1.0f / 60.0f);
        f.low = {-0.5f, 0, -0.5f};
        f.high = {0.5f, 2.2f, 0.5f};
        f.spout = {0, 1.9f, 0};
        f.velocity = {0, -3, 0};
        s.world.fluids = {f};
    };
    s.run(320, frame);
    const render::RenderStats& st = s.renderer.stats();
    CAPTURE(st.fluidTop);
    CHECK(st.fluidMiddle > 0.22f); // 0.28 if exactly
    CHECK(st.fluidMiddle < 0.33f);
    const float before = st.fluidMiddle;
    s.run(200, frame);
    CHECK(st.fluidMiddle == doctest::Approx(before).epsilon(0.05));
}

TEST_CASE("fluid: what's poured into a cup of colliders stays in it, leaves when it's tipped, and rests on a ball no more than on nothing (D-444)") {
    Stage s;
    REQUIRE(s.ok);
    u32 active = 0;
    const auto pour = [&](u32 most, std::vector<render::FluidSolid> solids) {
        render::FluidDraw f = s.fluid(most, 3000, active, 1.0f / 60.0f);
        f.spout = {0, 0.95f, 0}; // from below the rim: what falls from higher splashes over it
        f.velocity = {0, -0.8f, 0};
        f.spoutRadius = 0.3f;
        f.solids = std::move(solids);
        s.world.fluids = {f};
    };
    // 5000 particles are 0.23 cubic units: they half fill the cup, whose floor is 0.45 above the basin's.
    s.run(300, [&] { pour(5000, cup({0, 0.8f, 0})); });
    const render::RenderStats& st = s.renderer.stats();
    CHECK(st.fluidParticles == 5000);
    CHECK(st.fluidBottom > 0.44f); // not one went through
    CHECK(st.fluidTop < 1.1f);
    CHECK(st.fluidMiddle > 0.45f + 0.15f); // 0.36 deep, if exactly full: 0.18 above its floor on average
    // Carried up and down, not too fast, it stays in.
    float t = 0;
    s.run(120, [&] {
        t += 1.0f / 60.0f;
        pour(5000, cup({0, 0.8f + 0.2f * std::sin(t * 3.14159f), 0}));
    });
    CHECK(st.fluidBottom > 0.3f);
    // Tipped over, it runs out, onto the basin's floor.
    float turned = 0;
    s.run(240, [&] {
        turned = std::min(turned + 1.5f, 170.0f);
        pour(5000, cup({0, 0.8f, 0}, turned));
    });
    CHECK(st.fluidParticles == 5000);
    CHECK(st.fluidBottom < 0.05f);
    CHECK(st.fluidBottom > -0.01f);
    CHECK(st.fluidTop < 0.45f);
}

TEST_CASE("fluid: a ball and a capsule part what's poured on them, and none of it is inside them (D-444)") {
    Stage s;
    REQUIRE(s.ok);
    for (const float line : {0.0f, 0.3f}) {
        CAPTURE(line);
        u32 active = 0;
        render::FluidSolid round = box(1, {0, 0.5f, 0}, {0, 0, 0});
        round.half.y = line;
        round.radius = 0.4f;
        s.camera.position = {0, 0.5f, 4};
        s.camera.lookAt({0, 0.5f, 0});
        const auto pixels = s.run(300, [&] {
            render::FluidDraw f = s.fluid(4000, 3000, active, 1.0f / 60.0f);
            f.generation = line > 0 ? 3u : 2u;
            f.spout = {0.06f, 1.9f, 0.04f}; // not on the very top, where a drop can stand for seconds
            f.velocity = {0, -4.0f, 0};
            f.solids = {round};
            s.world.fluids = {f};
        });
        const render::RenderStats& st = s.renderer.stats();
        CHECK(st.fluidParticles == 4000);
        CHECK(st.fluidBottom > -0.01f);
        CHECK(st.fluidTop < 0.5f); // all of it ran off
        const auto& middle = pixels[48 * 96 + 48];
        CHECK(middle[0] < 40); // the ball isn't drawn here: where it is there's nothing
    }
}
