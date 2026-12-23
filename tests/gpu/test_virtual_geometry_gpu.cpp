// Virtualized geometry (TODO 4.14, D-289), on every backend: the rock's clusters chosen on the GPU for each view, with
// no holes between levels, fewer triangles further away, nothing outside the view, and a billion triangles timed.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    bool red(u32 x, u32 y) const {
        const auto& c = p[usize{y} * w + x];
        return c[2] > 150 && c[1] < 60 && c[0] < 60;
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
        world.clearColor = {1.0f, 0.0f, 0.0f}; // red shows through any hole
        world.sun.shadows = false;
        world.skyAmbient = world.groundAmbient = {0.4f, 0.4f, 0.4f};
        camera.position = {0, 0, 4};
        camera.lookAt({0, 0, 0});
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    void rock(vec3 at, float size = 1.0f) {
        render::DrawItem d;
        d.mesh = render::MeshId::Rock;
        d.model = math::translation(at) * math::scaling(vec3(size));
        d.material.baseColor = {0.2f, 0.7f, 0.3f};
        world.draws.push_back(d);
    }

    // Before each frame, `move` (if any) is told its number; `times`, if given, gets the time from each frame's start to
    // the next's (the GPU keeps up to kMaxFramesInFlight frames going, so it's the GPU's pace once that's the slower).
    Picture run(int frames, u32 w = 128, u32 h = 128, const std::function<void(int)>& move = {}, std::vector<double>* times = nullptr) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        auto last = std::chrono::steady_clock::now();
        for (int f = 0; f < frames; ++f) {
            if (move) move(f);
            d.beginFrame();
            if (const auto now = std::chrono::steady_clock::now(); times && f > 0) times->push_back(std::chrono::duration<double, std::milli>(now - last).count());
            last = std::chrono::steady_clock::now();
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
        return out;
    }

    // Until the rock is made (on a worker thread) and drawn.
    bool ready() {
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - start < std::chrono::minutes(5)) {
            run(1);
            if (!renderer.stats().virtualBuilding && renderer.stats().virtualTriangles > 0) return true;
        }
        return false;
    }
};

// Red pixels within a disc about the middle of the picture: holes in what should be solid rock.
int holes(const Picture& p, float radius) {
    int n = 0;
    for (u32 y = 0; y < p.h; ++y)
        for (u32 x = 0; x < p.w; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) / static_cast<float>(p.w) - 0.5f, dy = (static_cast<float>(y) + 0.5f) / static_cast<float>(p.h) - 0.5f;
            if (dx * dx + dy * dy < radius * radius && p.red(x, y)) ++n;
        }
    return n;
}

} // namespace

TEST_CASE("virtual geometry: the rock drawn without holes, near and far, with fewer triangles further away") {
    Stage s;
    REQUIRE(s.ok);
    s.rock({0, 0, 0});
    REQUIRE(s.ready());
    u32 previous = ~0u;
    for (const float away : {1.6f, 3.0f, 6.0f, 20.0f}) {
        s.camera.position = {0, 0, away};
        s.camera.lookAt({0, 0, 0});
        // A rock of radius ~0.7 to 1.3: everything within 0.6 of it is solid, whatever the noise did.
        const float radius = 0.6f / (away * std::tan(s.camera.fovY * 0.5f)) * 0.5f;
        const Picture p = s.run(40); // the finer levels written in, and the statistics come back
        CAPTURE(away);
        if (const char* dir = std::getenv("AYANA_VG_DUMP")) { // a picture to look at
            std::FILE* f = std::fopen((std::string(dir) + "/vg" + std::to_string(static_cast<int>(away * 10)) + ".ppm").c_str(), "wb");
            std::fprintf(f, "P6 %u %u 255\n", p.w, p.h);
            for (const auto& c : p.p) std::fputc(c[2], f), std::fputc(c[1], f), std::fputc(c[0], f);
            std::fclose(f);
        }
        CHECK(holes(p, std::min(radius, 0.48f)) == 0);
        const u32 triangles = s.renderer.stats().virtualTriangles;
        CHECK(triangles > 0);
        CHECK(triangles < previous);
        previous = triangles;
        MESSAGE("at " << away << ": " << triangles << " triangles in " << s.renderer.stats().virtualClusters << " clusters");
    }
    CHECK(previous < 20000); // far: a few clusters of its 1.3 million triangles
    // A decal lands on it (D-360): blue over its green.
    s.camera.position = {0, 0, 3};
    s.camera.lookAt({0, 0, 0});
    s.world.decals.push_back({.box = math::translation({0, 0, 0.8f}) * math::scaling({1, 1, 2}), .color = {0, 0, 1}, .roughness = 1.0f, .minCosine = -1.0f});
    const Picture decal = s.run(10);
    const auto& c = decal.p[usize{64} * decal.w + 64];
    CHECK(c[0] > c[1] + 60);
}

TEST_CASE("virtual geometry: rocks out of view aren't drawn, those in it all are") {
    Stage s;
    REQUIRE(s.ok);
    s.rock({0, 0, 0});
    REQUIRE(s.ready());
    s.camera.position = {0, 0, 8};
    s.camera.lookAt({0, 0, 0});
    s.run(10);
    const u32 one = s.renderer.stats().virtualTriangles;
    REQUIRE(one > 0);
    s.world.draws.clear();
    s.rock({0, 0, 20});   // behind the camera
    s.rock({40, 0, 0});   // far to its side
    s.run(10);
    CHECK(s.renderer.stats().virtualTriangles == 0);
    s.world.draws.clear();
    s.rock({-1.5f, 0, 0});
    s.rock({1.5f, 0, 0});
    s.run(10);
    const u32 two = s.renderer.stats().virtualTriangles;
    CHECK(two > one);
    CHECK(two < one * 3);
}

TEST_CASE("virtual geometry: a billion triangles within a 60 fps frame (TODO 4.14)" * doctest::skip()) {
    // Timing means something only on the reference Mac: run with -tc="*a billion triangles*" --no-skip.
    Stage s;
    REQUIRE(s.ok);
    s.world.clearColor = {0.5f, 0.6f, 0.7f};
    s.world.sun.shadows = true;
    for (int z = 0; z < 32; ++z)
        for (int x = 0; x < 25; ++x) s.rock({static_cast<float>(x - 12) * 6.0f, 0.0f, static_cast<float>(-z) * 6.0f}, 2.0f);
    s.camera.position = {0, 6, 10};
    s.camera.lookAt({0, 0, -40});
    REQUIRE(s.ready());
    s.run(30, 1280, 720); // warm up, and every level written in
    const auto start = std::chrono::steady_clock::now();
    s.run(120, 1280, 720);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 120.0;
    const render::RenderStats& st = s.renderer.stats();
    MESSAGE(s.world.draws.size() << " rocks, " << s.world.draws.size() * 1310720ull << " source triangles: " << ms << " ms a frame; " << st.virtualTriangles
                                 << " triangles in " << st.virtualClusters << " clusters drawn, " << st.triangles << " in all");
    CHECK(ms < 16.6);
}

TEST_CASE("virtual geometry: gliding through a billion triangles at 60 fps (TODO 4.14)" * doctest::skip()) {
    // The finer levels are written in as rocks come near. Run with -tc="*gliding*" --no-skip. The GPU's own times, pass
    // by pass, say where a slow frame went: on the reference Mac a few frames are slow in every pass at once, the plainest
    // too, as in scenes without virtual geometry (D-289).
    Stage s;
    REQUIRE(s.ok);
    s.world.clearColor = {0.5f, 0.6f, 0.7f};
    s.world.sun.shadows = true;
    for (int z = 0; z < 32; ++z)
        for (int x = 0; x < 25; ++x) s.rock({static_cast<float>(x - 12) * 6.0f, 0.0f, static_cast<float>(-z) * 6.0f}, 2.0f);
    s.camera.position = {0, 3, 10};
    s.camera.lookAt({0, 2, -40});
    REQUIRE(s.ready());
    s.run(5, 1280, 720);
    std::vector<double> times, gpu;
    std::map<std::string, double> passes, worst; // the GPU's time in each, over the glide, and its worst
    s.device->setTimings(true);
    u64 seen = 0;
    s.run(900, 1280, 720, [&](int f) {
        if (const rhi::GpuFrameTimes& g = s.device->gpuTimes(); g.frame != seen && g.frame != 0) {
            seen = g.frame;
            gpu.push_back(g.totalMs);
            for (const rhi::GpuPassTime& p : g.passes) {
                passes[p.name] += p.ms;
                worst[p.name] = std::max(worst[p.name], p.ms);
            }
        }
        const float t = static_cast<float>(f) / 900.0f;
        s.camera.position = {std::sin(t * 6.0f) * 20.0f, 3.0f, 10.0f - t * 170.0f};
        s.camera.lookAt(s.camera.position + vec3(std::sin(t * 6.0f + 0.5f), -0.05f, -1.0f));
    }, &times);
    const auto slow = std::ranges::count_if(times, [](double ms) { return ms > 16.6; });
    std::string list; // frame: ms
    for (usize i = 0; i < times.size(); ++i)
        if (times[i] > 16.6) list += std::to_string(i) + ": " + std::to_string(static_cast<int>(times[i])) + ", ";
    MESSAGE("over 16.6 ms: " << list);
    std::ranges::sort(gpu);
    if (!gpu.empty()) {
        std::string each;
        for (const auto& [name, ms] : passes)
            each += name + " " + std::to_string(ms / static_cast<double>(gpu.size())).substr(0, 5) + " (worst " + std::to_string(worst[name]).substr(0, 5) + "), ";
        MESSAGE("GPU: p50 " << gpu[gpu.size() / 2] << " ms, p99 " << gpu[gpu.size() * 99 / 100] << " ms, worst " << gpu.back() << " ms; on average " << each);
    }
    std::ranges::sort(times);
    const render::RenderStats& st = s.renderer.stats();
    MESSAGE(st.virtualTriangles << " virtual triangles, " << st.triangles << " in all, at the end; " << slow << " frames over 16.6 ms");
    MESSAGE("p50 " << times[times.size() / 2] << " ms, p99 " << times[times.size() * 99 / 100] << " ms, worst " << times.back() << " ms");
    CHECK(times[times.size() / 2] < 16.6);
    CHECK(slow * 10 <= static_cast<long>(times.size())); // nine in ten within it at least
}
