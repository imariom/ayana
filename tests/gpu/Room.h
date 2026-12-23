#pragma once
// A dark room for GPU tests to put things in, and a look at what's drawn of it.
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace ayana::test {

using math::vec3;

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
        if (const char* dir = std::getenv("AYANA_ROOM_DUMP")) { // a picture to look at
            static int n = 0;
            std::FILE* f = std::fopen((std::string(dir) + "/r" + std::to_string(n++) + ".ppm").c_str(), "wb");
            std::fprintf(f, "P6 %u %u 255\n", w, h);
            for (const auto& c : out.p) std::fputc(c[2], f), std::fputc(c[1], f), std::fputc(c[0], f);
            std::fclose(f);
        }
        return out;
    }
};

} // namespace ayana::test
