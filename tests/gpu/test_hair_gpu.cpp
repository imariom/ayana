// Hair (TODO 4.20, D-295), on every backend: strands that grow from a scalp, follow it when it moves, blow in the wind,
// and are drawn lit along their length; 20,000 of them timed.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    // Hair's own colors: brown, against the blue background and the grey head.
    bool hair(u32 x, u32 y) const {
        const auto& c = p[usize{y} * w + x];
        return c[2] > c[0] + 12 && c[1] > c[0];
    }
    // How many hair pixels there are in rows [from, to), and their middle across.
    std::pair<int, float> where(u32 from, u32 to) const {
        int n = 0;
        double sum = 0.0;
        for (u32 y = from; y < to; ++y)
            for (u32 x = 0; x < w; ++x)
                if (hair(x, y)) {
                    ++n;
                    sum += x;
                }
        return {n, n ? static_cast<float>(sum / n) : 0.0f};
    }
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
        world.clearColor = {0.05f, 0.1f, 0.3f};
        world.sun.direction = math::normalize(vec3{0.3f, -1.0f, -0.5f});
        world.sun.intensity = 3.0f;
        camera.position = {0, -0.05f, 1.1f};
        camera.lookAt({0, -0.05f, 0});
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    render::HairDraw& head(vec3 at, u32 strands = 4000) {
        render::DrawItem d;
        d.mesh = render::MeshId::Sphere;
        d.model = math::translation(at) * math::scaling(vec3(0.22f));
        d.material.baseColor = {0.5f, 0.5f, 0.5f};
        world.draws.push_back(d);
        render::HairDraw h;
        h.id = 7;
        h.model = math::translation(at);
        h.strands = strands;
        h.rootColor = {0.3f, 0.12f, 0.03f};
        h.tipColor = {0.6f, 0.3f, 0.08f};
        h.width = 0.004f;
        h.dt = 1.0f / 60.0f;
        world.hair.push_back(h);
        return world.hair.back();
    }
    void move(vec3 at) {
        world.draws.back().model = math::translation(at) * math::scaling(vec3(0.22f));
        world.hair.back().model = math::translation(at);
    }

    Picture run(int frames, u32 w = 128, u32 h = 128) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f) {
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        Picture out{w, h, std::vector<std::array<u8, 4>>(usize{w} * h)};
        std::memcpy(out.p.data(), d.mappedPointer(back), out.p.size() * 4);
        d.destroy(back);
        d.destroy(target);
        if (const char* dir = std::getenv("AYANA_HAIR_DUMP")) { // a picture to look at
            static int n = 0;
            std::FILE* f = std::fopen((std::string(dir) + "/hair" + std::to_string(n++) + ".ppm").c_str(), "wb");
            std::fprintf(f, "P6 %u %u 255\n", w, h);
            for (const auto& c : out.p) std::fputc(c[2], f), std::fputc(c[1], f), std::fputc(c[0], f);
            std::fclose(f);
        }
        return out;
    }
};

} // namespace

TEST_CASE("hair: strands on the scalp, drawn in their colors, that follow it when it moves") {
    Stage s;
    REQUIRE(s.ok);
    s.head({0, 0, 0});
    const Picture still = s.run(60);
    const auto [count, middle] = still.where(0, 128);
    CHECK(count > 600); // a head of hair, not a few lines
    CHECK(middle > 54.0f);
    CHECK(middle < 74.0f); // about the middle, as the head is
    s.move({0.25f, 0, 0}); // the head moves right: the hair goes with it
    const auto [after, moved] = s.run(90).where(0, 128);
    CHECK(after > 600);
    CHECK(moved > middle + 15.0f);
}

TEST_CASE("hair: the wind blows the strands' tips downwind") {
    Stage calm;
    REQUIRE(calm.ok);
    calm.head({0, 0, 0});
    const auto [n0, still] = calm.run(120).where(64, 128); // below the head's middle: the ends of the strands
    Stage windy;
    REQUIRE(windy.ok);
    windy.head({0, 0, 0}).wind = {4.0f, 0.0f, 0.0f};
    const auto [n1, blown] = windy.run(120).where(64, 128);
    CAPTURE(still);
    CAPTURE(blown);
    CHECK(n0 > 100);
    CHECK(n1 > 50);
    CHECK(blown > still + 4.0f);
}

TEST_CASE("hair: 20,000 strands within 2 ms a frame (TODO 4.20)" * doctest::skip()) {
    // Timing means something only on the reference Mac: run with -tc="*20,000 strands*" --no-skip.
    Stage s;
    REQUIRE(s.ok);
    s.head({0, 0, 0}, 20000).wind = {1.0f, 0.0f, 0.5f};
    s.device->setTimings(true);
    const auto gpu = [&](int frames) {
        double sum = 0.0;
        for (int f = 0; f < frames; ++f) {
            s.run(1, 1280, 720);
            sum += s.device->gpuTimes().totalMs;
        }
        return sum / frames;
    };
    s.run(30, 1280, 720);
    const double with = gpu(60);
    s.world.hair.clear();
    s.run(10, 1280, 720);
    const double without = gpu(60);
    MESSAGE("20,000 strands of 16 points: " << with - without << " ms a frame on the GPU (" << with << " with, " << without << " without)");
    CHECK(with - without < 2.0);
}
