// GPU pass timings and memory (D-208), with a real device.
#include <ayana/core/Log.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <chrono>

using namespace ayana;

namespace {

// Frames with one pass over each target.
void frames(rhi::Device& device, int count, rhi::TextureHandle a, rhi::TextureHandle b) {
    for (int i = 0; i < count; ++i) {
        device.beginFrame();
        rhi::CommandList* cmd = device.beginCommandList();
        for (const auto& [target, name] : {std::pair{a, "Large"}, std::pair{b, "Small"}}) {
            const rhi::ColorAttachment color{target, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0.1f, 0.2f, 0.3f, 1.0f}};
            cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = name});
            cmd->endRenderPass();
        }
        device.submit(cmd);
        device.endFrame();
    }
}

} // namespace

TEST_CASE("gpu: each pass is timed by name, once asked for") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    if (!backend) return;
    const auto device = rhi::createDevice(*backend);
    REQUIRE(device);
    const auto target = [&](u32 size) {
        return device->createTexture({.width = size, .height = size, .format = rhi::Format::BGRA8Unorm,
                                      .usage = rhi::TextureUsage::RenderTarget, .debugName = "Target"});
    };
    const rhi::TextureHandle large = target(2048), small = target(64);
    frames(*device, 5, large, small);
    CHECK(device->gpuTimes().frame == 0);
    if (!device->timingsSupported()) {
        log::info("gpu timings: not on {}", device->info().adapterName);
        device->setTimings(true); // and asking changes nothing
        frames(*device, 5, large, small);
        CHECK(device->gpuTimes().frame == 0);
        device->waitIdle();
        return;
    }
    device->setTimings(true);
    const auto start = std::chrono::steady_clock::now();
    frames(*device, 20, large, small);
    device->waitIdle();
    const f64 wall = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - start).count();
    const rhi::GpuFrameTimes t = device->gpuTimes();
    CHECK(t.frame == device->frameNumber() - rhi::kMaxFramesInFlight);
    REQUIRE(t.passes.size() == 2);
    CHECK(t.passes[0].name == "Large");
    CHECK(t.passes[1].name == "Small");
    CHECK(t.totalMs > 0.0);
    CHECK(t.totalMs < wall); // the right unit: one frame of the twenty
    CHECK(t.busyMs > 0.0);
    CHECK(t.busyMs <= t.totalMs * 1.0001);
    for (const rhi::GpuPassTime& p : t.passes) {
        CHECK(p.ms >= 0.0);
        CHECK(p.ms <= t.totalMs * 1.001);
    }
    log::info("gpu timings on {}: {} ms, large {} ms, small {} ms, {} ms for 20 frames", device->info().adapterName, t.totalMs,
              t.passes[0].ms, t.passes[1].ms, wall);

    device->setTimings(false);
    frames(*device, 10, large, small);
    const u64 last = device->gpuTimes().frame;
    frames(*device, 5, large, small);
    CHECK(device->gpuTimes().frame == last);
    device->waitIdle();
}

TEST_CASE("gpu: memory counts what textures and buffers take") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    if (!backend) return;
    const auto device = rhi::createDevice(*backend);
    REQUIRE(device);
    const rhi::GpuMemory before = device->memory();
    const rhi::TextureHandle texture = device->createTexture({.width = 1024, .height = 1024, .format = rhi::Format::RGBA8Unorm,
                                                              .usage = rhi::TextureUsage::Sampled, .debugName = "Texture"});
    const rhi::BufferHandle buffer = device->createBuffer({.size = 1 << 20, .usage = rhi::BufferUsage::Vertex,
                                                           .memory = rhi::MemoryType::Upload, .debugName = "Buffer"});
    const rhi::GpuMemory with = device->memory();
    CHECK(with.textures == before.textures + 1);
    CHECK(with.buffers == before.buffers + 1);
    CHECK(with.textureBytes - before.textureBytes >= 4u << 20);
    CHECK(with.textureBytes - before.textureBytes < 8u << 20);
    CHECK(with.bufferBytes - before.bufferBytes >= 1u << 20);
    CHECK(with.heapBytes >= with.textureBytes + with.bufferBytes);
    device->destroy(texture);
    device->destroy(buffer);
    const rhi::GpuMemory after = device->memory();
    CHECK(after.textureBytes == before.textureBytes);
    CHECK(after.bufferBytes == before.bufferBytes);
    device->waitIdle();
}

TEST_CASE("gpu: frames are timed for who asks in each one, and no longer (D-459)") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    if (!backend) return;
    const auto device = rhi::createDevice(*backend);
    REQUIRE(device);
    if (!device->timingsSupported()) return;
    const auto target = [&](u32 size) { return device->createTexture({.width = size, .height = size, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget, .debugName = "Target"}); };
    const rhi::TextureHandle large = target(1024), small = target(64);
    for (int i = 0; i < 12; ++i) {
        device->setTimings(false); // as the editor says while its Profiler is closed
        device->timeNextFrames();
        frames(*device, 1, large, small);
    }
    CHECK(device->gpuTimes().frame == device->frameNumber() - rhi::kMaxFramesInFlight);
    CHECK(device->gpuTimes().busyMs > 0.0);
    frames(*device, 30, large, small);
    CHECK(device->gpuTimes().frame < device->frameNumber() - 15);
    device->waitIdle();
}
