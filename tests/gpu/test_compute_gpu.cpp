// Compute shaders, storage textures, and draws that the GPU wrote (TODO 3.11, D-268), on every backend.
#include <ayana/rhi/Device.h>
#include <ayana/shaders/compute.h>
#include <ayana/shaders/compute_draws.h>
#include <ayana/shaders/compute_textures.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace ayana;
using rhi::BufferUsage;
using rhi::DescriptorType;
using rhi::MemoryType;
using rhi::ResourceState;
using rhi::ShaderStage;

namespace {

struct Gpu {
    std::unique_ptr<rhi::Device> device;
    Gpu() {
        if (const rhi::BackendInfo* backend = rhi::findBackend()) device = rhi::createDevice(*backend);
    }
    ~Gpu() {
        if (device) device->waitIdle();
    }
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    rhi::DescriptorSetLayoutHandle layout(std::initializer_list<DescriptorType> types, ShaderStage stages = ShaderStage::Compute) {
        std::vector<rhi::DescriptorBinding> b;
        for (const DescriptorType t : types) b.push_back({static_cast<u32>(b.size()), t, stages});
        return device->createDescriptorSetLayout({b});
    }
    template <typename T>
    rhi::PipelineHandle compute(const char* entry, rhi::DescriptorSetLayoutHandle set, u32 x, u32 y, T metal, T spirv) {
        const rhi::ShaderHandle s = device->createShader(rhi::shaderDesc(*device, metal, spirv, ShaderStage::Compute, entry, entry));
        return device->createComputePipeline({.shader = s, .setLayouts = {&set, 1}, .groupX = x, .groupY = y, .debugName = entry});
    }
    rhi::BufferHandle buffer(u64 size, BufferUsage usage, MemoryType memory = MemoryType::GpuOnly, const void* data = nullptr) {
        return device->createBuffer({.size = size, .usage = usage, .memory = memory, .initialData = data});
    }
    template <typename Record>
    void frame(Record record) {
        device->beginFrame();
        rhi::CommandList* cmd = device->beginCommandList();
        record(*cmd);
        device->submit(cmd);
        device->endFrame();
    }
    template <typename T>
    std::vector<T> read(rhi::BufferHandle b, usize count) {
        const rhi::BufferHandle back = buffer(count * sizeof(T), BufferUsage::CopyDst, MemoryType::Readback);
        frame([&](rhi::CommandList& cmd) { cmd.copyBuffer(b, 0, back, 0, count * sizeof(T)); });
        return take<T>(back, count);
    }
    template <typename T>
    std::vector<T> take(rhi::BufferHandle back, usize count) {
        device->waitIdle();
        std::vector<T> out(count);
        std::memcpy(out.data(), device->mappedPointer(back), count * sizeof(T));
        device->destroy(back);
        return out;
    }
};

} // namespace

TEST_CASE("compute: shaders write buffers, and the next one reads what the last one wrote") {
    Gpu gpu;
    if (!gpu.device) return;
    rhi::Device& d = *gpu.device;
    constexpr u32 kCount = 1000;
    const auto set = gpu.layout({DescriptorType::UniformBufferDynamic, DescriptorType::StorageBuffer, DescriptorType::StorageBuffer});
    const auto squares = gpu.compute("csSquares", set, 16, 1, shaders::compute::metalCode(), shaders::compute::spirvCode());
    const auto sums = gpu.compute("csSums", set, 16, 1, shaders::compute::metalCode(), shaders::compute::spirvCode());
    REQUIRE(squares);
    REQUIRE(sums);
    std::vector<u32> ring(128, 0); // two of them, 256 bytes apart
    ring[0] = kCount;
    ring[64] = kCount;
    ring[65] = 7;
    const auto settings = gpu.buffer(512, BufferUsage::Uniform, MemoryType::Upload, ring.data());
    const auto numbers = gpu.buffer(kCount * 4, BufferUsage::Storage), out = gpu.buffer(kCount * 4, BufferUsage::Storage);
    const auto bound = d.createDescriptorSet(set);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = settings, .range = 16}, {.binding = 1, .buffer = numbers}, {.binding = 2, .buffer = out}};
    d.updateDescriptorSet(bound, writes);
    for (const u32 offset : {0u, 256u}) {
        CAPTURE(offset);
        gpu.frame([&](rhi::CommandList& cmd) {
            cmd.beginComputePass("Numbers");
            cmd.setPipeline(squares);
            cmd.bindDescriptorSet(0, bound, {&offset, 1});
            cmd.dispatch((kCount + 15) / 16);
            const rhi::BufferBarrier wait[] = {{numbers, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
            cmd.barrier({}, wait);
            cmd.setPipeline(sums);
            cmd.dispatch((kCount + 15) / 16);
            cmd.dispatch(0); // nothing to do is fine
            cmd.endComputePass();
        });
        const std::vector<u32> got = gpu.read<u32>(out, kCount);
        const u32 add = offset ? 7 : 0;
        usize wrong = 0;
        for (u32 i = 0; i < kCount; ++i) wrong += got[i] != i * i + add + (i ? (i - 1) * (i - 1) + add : 0);
        CHECK(wrong == 0);
    }
}

TEST_CASE("compute: a texture's mip levels, each made from the one above") {
    Gpu gpu;
    if (!gpu.device) return;
    rhi::Device& d = *gpu.device;
    const auto set = gpu.layout({DescriptorType::StorageTexture, DescriptorType::StorageTexture});
    const auto place = gpu.compute("csPlace", set, 4, 4, shaders::compute_textures::metalCode(), shaders::compute_textures::spirvCode());
    const auto largest = gpu.compute("csLargest", set, 4, 4, shaders::compute_textures::metalCode(), shaders::compute_textures::spirvCode());
    REQUIRE(place);
    REQUIRE(largest);
    constexpr u32 kW = 24, kH = 16, kMips = 5;
    const auto texture = d.createTexture({.width = kW, .height = kH, .mipLevels = kMips, .format = rhi::Format::R32Float,
                                          .usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySrc});
    REQUIRE(texture);
    std::vector<rhi::DescriptorSetHandle> sets;
    for (u32 mip = 0; mip < kMips; ++mip) {
        sets.push_back(d.createDescriptorSet(set));
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = texture, .mip = mip ? mip - 1 : 1}, {.binding = 1, .texture = texture, .mip = mip}};
        d.updateDescriptorSet(sets.back(), writes);
    }
    std::array<rhi::BufferHandle, kMips> back;
    for (u32 mip = 0; mip < kMips; ++mip) back[mip] = gpu.buffer(u64{rhi::mipSize(kW, mip)} * rhi::mipSize(kH, mip) * 4, BufferUsage::CopyDst, MemoryType::Readback);
    gpu.frame([&](rhi::CommandList& cmd) {
        const rhi::TextureBarrier start[] = {{texture, ResourceState::Undefined, ResourceState::ShaderWrite}}, wait[] = {{texture, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
        cmd.barrier(start);
        cmd.beginComputePass("Levels");
        for (u32 mip = 0; mip < kMips; ++mip) {
            if (mip) cmd.barrier(wait);
            cmd.setPipeline(mip ? largest : place);
            cmd.bindDescriptorSet(0, sets[mip]);
            cmd.dispatch((rhi::mipSize(kW, mip) + 3) / 4, (rhi::mipSize(kH, mip) + 3) / 4);
        }
        cmd.endComputePass();
        for (u32 mip = 0; mip < kMips; ++mip) cmd.copyTextureToBuffer(texture, back[mip], 0, mip);
    });
    for (u32 mip = 0; mip < kMips; ++mip) {
        CAPTURE(mip);
        const u32 w = rhi::mipSize(kW, mip), h = rhi::mipSize(kH, mip);
        const std::vector<float> got = gpu.take<float>(back[mip], usize{w} * h);
        usize wrong = 0;
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) { // the last of the pixels it stands for is the largest
                const u32 fx = ((x + 1) << mip) - 1, fy = ((y + 1) << mip) - 1;
                wrong += got[usize{y} * w + x] != static_cast<float>(fy * 100 + fx);
            }
        CHECK(wrong == 0);
    }
}

TEST_CASE("compute: draws that a shader wrote, with some left out") {
    Gpu gpu;
    if (!gpu.device) return;
    rhi::Device& d = *gpu.device;
    const auto set = gpu.layout({DescriptorType::StorageBuffer});
    const auto write = gpu.compute("csDraws", set, 4, 1, shaders::compute_draws::metalCode(), shaders::compute_draws::spirvCode());
    const auto shader = [&](ShaderStage stage, const char* entry) {
        return d.createShader(rhi::shaderDesc(d, shaders::compute_draws::metalCode(), shaders::compute_draws::spirvCode(), stage, entry, entry));
    };
    const rhi::Format format[] = {rhi::Format::RGBA8Unorm};
    const auto cells = d.createGraphicsPipeline({.vertexShader = shader(ShaderStage::Vertex, "vsCell"), .fragmentShader = shader(ShaderStage::Fragment, "fsCell"),
                                                 .cullMode = rhi::CullMode::None, .colorFormats = format, .debugName = "Cells"});
    REQUIRE(write);
    REQUIRE(cells);
    const auto draws = gpu.buffer(4 * sizeof(rhi::DrawIndexedArguments), BufferUsage::Storage | BufferUsage::Indirect);
    const u16 corners[] = {0, 1, 4, 4, 1, 5, 0, 1, 2, 2, 1, 3}; // all of a cell's height, then half
    const auto indices = gpu.buffer(sizeof(corners), BufferUsage::Index, MemoryType::GpuOnly, corners);
    const auto bound = d.createDescriptorSet(set);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = draws}};
    d.updateDescriptorSet(bound, writes);
    constexpr u32 kW = 32, kH = 8;
    const auto target = d.createTexture({.width = kW, .height = kH, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const auto back = gpu.buffer(kW * kH * 4, BufferUsage::CopyDst, MemoryType::Readback);
    gpu.frame([&](rhi::CommandList& cmd) {
        cmd.beginComputePass("Write draws");
        cmd.setPipeline(write);
        cmd.bindDescriptorSet(0, bound);
        cmd.dispatch(1);
        cmd.endComputePass();
        const rhi::BufferBarrier ready[] = {{draws, ResourceState::ShaderWrite, ResourceState::IndirectRead}};
        cmd.barrier({}, ready);
        const rhi::ColorAttachment color[] = {{.texture = target, .clear = {0, 0, 0, 0}}};
        cmd.beginRenderPass({.colors = color, .debugName = "Cells"});
        cmd.setPipeline(cells);
        cmd.setIndexBuffer(indices, rhi::IndexType::U16);
        cmd.drawIndexedIndirect(draws, 0, 2);
        cmd.drawIndexedIndirect(draws, 2 * sizeof(rhi::DrawIndexedArguments), 2);
        cmd.endRenderPass();
        cmd.copyTextureToBuffer(target, back, 0);
    });
    const auto pixels = gpu.take<std::array<u8, 4>>(back, kW * kH);
    usize wrong = 0;
    for (u32 y = 0; y < kH; ++y)
        for (u32 x = 0; x < kW; ++x) {
            const u32 cell = x / 4;
            const bool there = cell / 2 != 1 && (cell / 2 != 3 || y >= kH / 2);
            const std::array<u8, 4>& p = pixels[y * kW + x];
            wrong += there ? std::abs(int{p[0]} - static_cast<int>(cell * 30)) > 1 || p[1] != 255 : p[1] != 0;
        }
    CHECK(wrong == 0);
}
