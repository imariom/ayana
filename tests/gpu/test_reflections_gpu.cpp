// Reflections (TODO 5.7, D-358), on every backend: a mirror shows what's on the screen, and by a probe what isn't, where it belongs.
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    vec3 at(float x, float y) const { // from 0 to 1, from the top left
        const auto& c = p[static_cast<usize>(y * static_cast<float>(h)) * w + static_cast<usize>(x * static_cast<float>(w))];
        return {static_cast<float>(c[2]), static_cast<float>(c[1]), static_cast<float>(c[0])};
    }
};

struct Room {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    render::Camera camera;
    std::vector<std::unique_ptr<render::GpuMaterial>> glows;
    std::string parts; // what the quickest frame's time went to
    bool ok = false;
    Room() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0, 0, 0};
        world.sun.intensity = 0.0f;
        world.skyAmbient = world.groundAmbient = {0, 0, 0};
        world.environment.fogDensity = 0.0f;
    }
    ~Room() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;

    render::DrawItem& box(vec3 at, vec3 size) {
        render::DrawItem d;
        d.mesh = render::MeshId::Cube;
        d.model = math::translation(at) * math::scaling(size);
        d.material.baseColor = {0, 0, 0};
        d.material.roughness = 1.0f;
        return world.draws.emplace_back(d);
    }
    void lamp(vec3 at, vec3 size, vec3 color) {
        render::GpuMaterial& m = *glows.emplace_back(std::make_unique<render::GpuMaterial>());
        m.asset.baseColor = {0, 0, 0};
        m.asset.roughness = 1.0f;
        m.asset.emissive = color;
        box(at, size).gpuMaterial = &m;
    }
    render::DrawItem& mirror(vec3 at, vec3 size, float roughness = 0.0f) {
        render::DrawItem& d = box(at, size);
        d.material.baseColor = {1, 1, 1};
        d.material.metallic = 1.0f;
        d.material.roughness = roughness;
        return d;
    }
    Picture run(int frames, u32 w = 128, u32 h = 128, double* cost = nullptr) {
        rhi::Device& d = *device;
        d.setTimings(cost != nullptr);
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        if (cost) *cost = 1e9;
        for (int f = 0; f < frames; ++f) {
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
            if (cost && f >= 8) { // they come some frames late
                double sum = 0.0;
                for (const auto& p : d.gpuTimes().passes) sum += p.ms;
                if (sum > 0.0 && sum < *cost) {
                    *cost = sum;
                    parts.clear();
                    for (const auto& p : d.gpuTimes().passes)
                        if (p.ms > 0.05) parts += " " + std::string(p.name) + " " + std::to_string(p.ms).substr(0, 4);
                }
            }
        }
        d.waitIdle();
        Picture out{w, h, std::vector<std::array<u8, 4>>(usize{w} * h)};
        std::memcpy(out.p.data(), d.mappedPointer(back), out.p.size() * 4);
        d.destroy(back);
        d.destroy(target);
        if (const char* dir = std::getenv("AYANA_REFLECT_DUMP")) { // a picture to look at
            static int n = 0;
            std::FILE* f = std::fopen((std::string(dir) + "/r" + std::to_string(n++) + ".ppm").c_str(), "wb");
            std::fprintf(f, "P6 %u %u 255\n", w, h);
            for (const auto& c : out.p) std::fputc(c[2], f), std::fputc(c[1], f), std::fputc(c[0], f);
            std::fclose(f);
        }
        return out;
    }
};

// A mirror for a floor, a red lamp standing on it to the left of the middle and a green one to the right, further back.
void hall(Room& r, float roughness = 0.0f) {
    r.mirror({0, -0.1f, 0}, {20, 0.2f, 20}, roughness);
    r.lamp({-1, 1, -4}, {1, 2, 0.2f}, {1, 0, 0});
    r.lamp({1, 1, -4}, {1, 2, 0.2f}, {0, 1, 0});
    r.camera.position = {0, 1.5f, 3};
    r.camera.lookAt({0, 0, -2});
}

} // namespace

TEST_CASE("reflections: a smooth floor mirrors what's on the screen") {
    Room r;
    REQUIRE(r.ok);
    hall(r);
    const Picture plain = r.run(3);
    r.world.post.reflections = 1.0f;
    const Picture first = r.run(1); // no last picture yet: as before
    const Picture on = r.run(3);
    // The lamps stand on the floor at z -4: their feet are where the pictures of them begin.
    const auto place = [&](vec3 p) {
        const math::vec4 c = r.camera.projection(1.0f) * r.camera.view() * math::vec4(p, 1.0f);
        return math::vec2{c.x / c.w * 0.5f + 0.5f, 0.5f - c.y / c.w * 0.5f};
    };
    const math::vec2 red = place({-1, -1, -3.9f}), green = place({1, -1, -3.9f}); // as if they went on under the floor
    CHECK(plain.at(red.x, red.y).x < 5);
    CHECK(first.at(red.x, red.y).x < 5);
    CHECK(on.at(red.x, red.y).x > 100);
    CHECK(on.at(red.x, red.y).y < 40);
    CHECK(on.at(green.x, green.y).y > 100);
    CHECK(on.at(green.x, green.y).x < 40);
    CHECK(on.at(0.5f, red.y).x < 40); // between them, nothing
    CHECK(on.at(0.5f, red.y).y < 40);
    r.world.draws[0].material.roughness = 0.9f; // a rough one doesn't
    CHECK(r.run(3).at(red.x, red.y).x < 5);
}

TEST_CASE("reflections: a flat camera sees the same in a floor") {
    Room r;
    REQUIRE(r.ok);
    hall(r);
    r.camera.orthoHeight = 6.0f;
    r.camera.position = {0, 3, 4};
    r.camera.lookAt({0, 0, -2});
    const auto place = [&](vec3 p) {
        const math::vec4 c = r.camera.projection(1.0f) * r.camera.view() * math::vec4(p, 1.0f);
        return math::vec2{c.x / c.w * 0.5f + 0.5f, 0.5f - c.y / c.w * 0.5f};
    };
    const math::vec2 red = place({-1, -0.8f, -3.9f});
    CHECK(r.run(3).at(red.x, red.y).x < 5);
    r.world.post.reflections = 1.0f;
    const Picture on = r.run(3);
    CHECK(on.at(red.x, red.y).x > 100);
    CHECK(on.at(red.x, red.y).y < 40);
}

TEST_CASE("reflections: a ball on a table mirrors all of the table, without holes") {
    Room r;
    REQUIRE(r.ok);
    r.lamp({0, -0.5f, 0}, {4, 1, 4}, {0, 0, 1}); // the table, blue
    r.lamp({0, -1.5f, 0}, {40, 0.1f, 40}, {1, 0, 0}); // far below it, a red floor
    r.mirror({0, 0.55f, 0}, {1.1f, 1.1f, 1.1f}).mesh = render::MeshId::Sphere;
    r.camera.position = {-0.5f, 1.2f, 3.0f};
    r.camera.lookAt({0, 0.55f, 0});
    r.world.post.reflections = 1.0f;
    const Picture on = r.run(3, 512, 512);
    const math::vec4 c = r.camera.projection(1.0f) * r.camera.view() * math::vec4(0, 0.55f, 0, 1);
    const math::vec4 top = r.camera.projection(1.0f) * r.camera.view() * math::vec4(0, 1.1f, 0, 1);
    const float x = c.x / c.w * 0.5f + 0.5f, y = 0.5f - c.y / c.w * 0.5f, radius = y - (0.5f - top.y / top.w * 0.5f);
    int blue = 0, all = 0;
    for (float dy = 0.45f; dy < 0.75f; dy += 0.01f) // its lower part, around the middle
        for (float dx = -0.3f; dx < 0.3f; dx += 0.01f, ++all) {
            const vec3 p = on.at(x + dx * radius, y + dy * radius);
            blue += p.z > 100 && p.x < 40;
        }
    CHECK(blue == all);
}

TEST_CASE("reflections: a probe shows a mirror what's behind the camera") {
    Room r;
    REQUIRE(r.ok);
    // A room 8 wide and long and 4 high. The mirror is its wall at z -4; at the other end, behind the camera, a blue lamp left and a red one right.
    r.mirror({0, 0, -4.05f}, {8, 4, 0.1f});
    r.lamp({-2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {0, 0, 1});
    r.lamp({2, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {1, 0, 0});
    r.camera.position = {0, 0, 2};
    r.camera.lookAt({0, 0, -4});
    // They seem to stand 8 behind the mirror's wall, at z -12: 14 from the camera, 2 to the side.
    const auto across = [&](float x) { return 0.5f + x / 14.0f / std::tan(r.camera.fovY * 0.5f) * 0.5f; };
    CHECK(r.run(2).at(across(-2), 0.5f).z < 5);
    r.world.reflectionProbes.push_back({.id = 7, .center = {0, 0, 0}, .half = {4, 2, 4}, .blend = 0.1f});
    const Picture on = r.run(2);
    CHECK(on.at(across(-2), 0.5f).z > 100);
    CHECK(on.at(across(-2), 0.5f).x < 40);
    CHECK(on.at(across(2), 0.5f).x > 100);
    CHECK(on.at(across(0), 0.5f).x < 20);
    CHECK(on.at(across(-2), 0.3f).z < 20); // above it
    // The room turned around, and all in it: the same picture.
    const math::quat turn = math::quat::fromAxisAngle({0, 1, 0}, 0.6f);
    for (render::DrawItem& d : r.world.draws) d.model = math::rotation(turn) * d.model;
    r.camera.position = math::rotate(turn, r.camera.position);
    r.camera.rotation = turn;
    r.world.reflectionProbes[0].rotation = turn;
    const Picture turned = r.run(400); // it was taken before: again within a few seconds
    CHECK(turned.at(across(-2), 0.5f).z > 100);
    CHECK(turned.at(across(2), 0.5f).x > 100);
    // Outside its box there's nothing.
    r.world.reflectionProbes[0].center = {0, 0, 30};
    CHECK(r.run(2).at(across(-2), 0.5f).z < 5);
    r.world.reflectionProbes.clear();
    CHECK(r.run(2).at(across(-2), 0.5f).z < 5);
}

TEST_CASE("reflections: rougher surfaces mirror a probe less sharply, and it follows what moves when asked") {
    Room r;
    REQUIRE(r.ok);
    r.mirror({0, 0, -4.05f}, {8, 4, 0.1f});
    r.lamp({0, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {1, 1, 1});
    r.camera.position = {0, 0, 2};
    r.camera.lookAt({0, 0, -4});
    r.world.reflectionProbes.push_back({.id = 1, .center = {0, 0, 0}, .half = {4, 2, 4}, .blend = 0.1f});
    const Picture sharp = r.run(2);
    r.world.draws[0].material.roughness = 0.5f;
    const Picture soft = r.run(2);
    CHECK(sharp.at(0.5f, 0.5f).x > 200);
    CHECK(soft.at(0.5f, 0.5f).x > 30);
    CHECK(soft.at(0.5f, 0.5f).x < sharp.at(0.5f, 0.5f).x - 20);
    CHECK(sharp.at(0.62f, 0.5f).x < 10);
    CHECK(soft.at(0.62f, 0.5f).x > 15);
    // The lamp goes out: a probe that's kept up to date knows within seven frames.
    r.world.draws[0].material.roughness = 0.0f;
    r.world.reflectionProbes[0].always = true;
    r.run(8);
    r.glows[0]->asset.emissive = {0, 0, 0};
    CHECK(r.run(16).at(0.5f, 0.5f).x < 5);
}

TEST_CASE("reflections: where rooms meet or overlap, a mirror shows the right one") {
    Room r;
    REQUIRE(r.ok);
    // Two rooms with a wall between them, 0.2 thick, a mirror on both its sides: red light in the one at +z, green in the other.
    r.mirror({0, 0, 0}, {8, 4, 0.2f});
    r.lamp({0, 0, 8.05f}, {8, 4, 0.1f}, {1, 0, 0});
    r.lamp({0, 0, -8.05f}, {8, 4, 0.1f}, {0, 1, 0});
    r.world.reflectionProbes = {{.id = 1, .center = {0, 0, -4.05f}, .half = {4, 2, 3.95f}, .blend = 0.5f}, {.id = 2, .center = {0, 0, 4.05f}, .half = {4, 2, 3.95f}, .blend = 0.5f}};
    r.camera.position = {0, 0, 5};
    r.camera.lookAt({0, 0, 0});
    const vec3 front = r.run(2).at(0.5f, 0.5f);
    CHECK(front.x > 200); // as bright as the light itself
    CHECK(front.y < 5);
    r.camera.position = {0, 0, -5};
    r.camera.lookAt({0, 0, 0});
    const vec3 back = r.run(2).at(0.5f, 0.5f);
    CHECK(back.y > 200);
    CHECK(back.x < 5);
    // One probe alone says nothing about the other side of its wall.
    r.world.reflectionProbes.pop_back();
    r.world.reflectionProbes[0].center.z = -4.0f;
    CHECK(r.run(2).at(0.5f, 0.5f).y > 200);
    r.camera.position = {0, 0, 5};
    r.camera.lookAt({0, 0, 0});
    CHECK(r.run(2).at(0.5f, 0.5f).y < 5);
}

TEST_CASE("reflections: more probes than there's room for, coming and going") {
    Room r;
    REQUIRE(r.ok);
    r.mirror({0, 0, -4.05f}, {8, 4, 0.1f});
    r.lamp({0, 0, 3.95f}, {1.5f, 1.5f, 0.1f}, {1, 1, 1});
    r.camera.position = {0, 0, 2};
    r.camera.lookAt({0, 0, -4});
    for (u64 i = 0; i < 12; ++i) r.world.reflectionProbes.push_back({.id = i + 1, .center = {0, 0, 100.0f + static_cast<float>(i) * 10.0f}, .half = {4, 2, 4}, .blend = 0.1f});
    r.run(10);
    r.world.reflectionProbes.push_back({.id = 50, .center = {0, 0, 0}, .half = {4, 2, 4}, .blend = 0.1f});
    CHECK(r.run(10).at(0.5f, 0.5f).x > 200); // the nearest gets a place
    std::erase_if(r.world.reflectionProbes, [](const auto& p) { return p.id < 6; });
    CHECK(r.run(3).at(0.5f, 0.5f).x > 200);
}

TEST_CASE("reflections: cost" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    hall(r, 0.1f);
    for (int i = 0; i < 40; ++i) r.box({static_cast<float>(i % 8) * 2.0f - 7.0f, 0.4f, -static_cast<float>(i / 8) * 2.0f}, {0.8f, 0.8f, 0.8f}).material.baseColor = {0.5f, 0.5f, 0.6f};
    r.world.skyAmbient = {0.5f, 0.5f, 0.6f};
    const auto took = [&](const char* what) {
        double ms = 0.0;
        r.run(40, 1920, 1080, &ms);
        std::printf("%s: %.2f ms:%s\n", what, ms, r.parts.c_str());
    };
    took("none");
    r.world.reflectionProbes.push_back({.id = 1, .center = {0, 2, 0}, .half = {10, 3, 10}});
    r.run(400);
    took("a probe, taken");
    r.world.reflectionProbes[0].always = true;
    took("a probe, up to date (the quickest frame)");
    r.world.reflectionProbes.clear();
    r.world.post.reflections = 1.0f;
    took("the screen");
}
