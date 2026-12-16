// What a shadow map needs from the RHI (TODO 0.6): depth alone rendered with a bias, then sampled with a comparison.
#include <ayana/rhi/Device.h>
#include <ayana/shaders/shadow_map.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

using namespace ayana;
using rhi::CompareOp;
using rhi::TextureHandle;
using rhi::TextureType;
using rhi::TextureUsage;

namespace {

constexpr u32 kSize = 16;

struct Probe {
    float x = 0, y = 0, layer = -1, unused = 0;
    float depth = 0, depth2 = 0, pad[2]{};
};

struct Gpu {
    std::unique_ptr<rhi::Device> device;
    rhi::DescriptorSetLayoutHandle layout;
    TextureHandle noneFlat, noneArray;

    Gpu() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend))) return;
        using enum rhi::DescriptorType;
        const rhi::DescriptorBinding bindings[] = {
            {0, StorageBuffer, rhi::ShaderStage::AllGraphics}, {1, SampledTexture, rhi::ShaderStage::Fragment},
            {2, SampledTexture, rhi::ShaderStage::Fragment}, {3, Sampler, rhi::ShaderStage::Fragment}};
        layout = device->createDescriptorSetLayout({bindings});
        noneFlat = depthTexture(0);
        noneArray = depthTexture(1);
        for (const TextureHandle t : {noneFlat, noneArray}) depthPass(t, 0, 0.0f, 0.0f, 0.0f);
    }
    ~Gpu() {
        if (device) device->waitIdle();
    }
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    TextureHandle depthTexture(u32 layers) { // 0: not an array
        return device->createTexture({.type = layers ? TextureType::Array2D : TextureType::Tex2D, .width = kSize, .height = kSize,
                                      .layers = layers ? layers : 1u, .format = rhi::Format::D32Float,
                                      .usage = TextureUsage::Sampled | TextureUsage::DepthStencil | TextureUsage::CopySrc});
    }

    rhi::ShaderHandle shader(rhi::ShaderStage stage, const char* entry) {
        return device->createShader(rhi::shaderDesc(*device, shaders::shadow_map::metalCode(), shaders::shadow_map::spirvCode(),
                                                    stage, entry, entry));
    }

    rhi::DescriptorSetHandle set(std::span<const Probe> probes, TextureHandle texture, rhi::SamplerHandle sampler) {
        const rhi::BufferHandle buffer = device->createBuffer({.size = probes.size_bytes(), .usage = rhi::BufferUsage::Storage,
                                                               .memory = rhi::MemoryType::Upload, .initialData = probes.data()});
        const bool array = texture && device->textureDesc(texture)->type == TextureType::Array2D;
        const rhi::DescriptorSetHandle s = device->createDescriptorSet(layout);
        std::vector<rhi::DescriptorWrite> writes{{.binding = 0, .buffer = buffer, .range = probes.size_bytes()}};
        if (texture) {
            writes.push_back({.binding = 1, .texture = array ? noneFlat : texture});
            writes.push_back({.binding = 2, .texture = array ? texture : noneArray});
            writes.push_back({.binding = 3, .sampler = sampler});
        }
        device->updateDescriptorSet(s, writes);
        return s;
    }

    // Cleared to far away (0), then the left half is drawn from depth `left` to depth `right`. No barrier after it.
    void depthPass(TextureHandle t, u32 layer, float left, float right, float biasConstant, float biasSlope = 0.0f) {
        const rhi::PipelineHandle pipeline = device->createGraphicsPipeline(
            {.vertexShader = shader(rhi::ShaderStage::Vertex, "vsHalf"), .setLayouts = {&layout, 1}, .cullMode = rhi::CullMode::None,
             .depth = {.testEnable = true, .writeEnable = true, .biasConstant = biasConstant, .biasSlope = biasSlope},
             .depthFormat = rhi::Format::D32Float, .debugName = "Depth"});
        REQUIRE(pipeline.valid());
        const Probe corners[1]{{.depth = left, .depth2 = right}};
        const rhi::DescriptorSetHandle s = set(corners, {}, {}); // the vertex shader reads nothing but the corners
        device->beginFrame();
        rhi::CommandList* cmd = device->beginCommandList();
        cmd->beginRenderPass({.colors = {}, .depth = {.texture = t, .store = rhi::StoreOp::Store, .layer = layer}, .debugName = "Shadow"});
        if (left > 0.0f) {
            cmd->setPipeline(pipeline);
            cmd->bindDescriptorSet(0, s);
            cmd->draw(6);
        }
        cmd->endRenderPass();
        device->submit(cmd);
        device->endFrame();
    }

    // What the comparison gives at each probe, 0 to 1.
    std::vector<float> compare(TextureHandle t, std::span<const Probe> probes, CompareOp op, rhi::Filter filter) {
        const rhi::Format format[] = {rhi::Format::R32Float};
        const rhi::PipelineHandle pipeline = device->createGraphicsPipeline(
            {.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsCompare"),
             .setLayouts = {&layout, 1}, .cullMode = rhi::CullMode::None, .colorFormats = format, .debugName = "Compare"});
        REQUIRE(pipeline.valid());
        const auto clamp = rhi::AddressMode::ClampToEdge;
        const rhi::SamplerHandle sampler = device->createSampler({.minFilter = filter, .magFilter = filter, .addressU = clamp,
                                                                  .addressV = clamp, .compareEnable = true, .compare = op});
        const rhi::DescriptorSetHandle s = set(probes, t, sampler);
        const u32 count = static_cast<u32>(probes.size());
        const TextureHandle target = device->createTexture({.width = count, .format = format[0],
                                                            .usage = TextureUsage::RenderTarget | TextureUsage::CopySrc});
        device->beginFrame();
        rhi::CommandList* cmd = device->beginCommandList();
        const rhi::ColorAttachment color{.texture = target};
        cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Compare"});
        cmd->setPipeline(pipeline);
        cmd->bindDescriptorSet(0, s);
        cmd->draw(3);
        cmd->endRenderPass();
        device->submit(cmd);
        device->endFrame();
        return read(target, 0, count);
    }

    std::vector<float> read(TextureHandle t, u32 layer, usize count) {
        const rhi::BufferHandle back = device->createBuffer(
            {.size = count * sizeof(float), .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        device->beginFrame();
        rhi::CommandList* cmd = device->beginCommandList();
        cmd->copyTextureToBuffer(t, back, 0, 0, layer);
        device->submit(cmd);
        device->endFrame();
        device->waitIdle();
        std::vector<float> out(count);
        std::memcpy(out.data(), device->mappedPointer(back), count * sizeof(float));
        return out;
    }
    std::vector<float> depths(TextureHandle t, u32 layer = 0) { return read(t, layer, usize{kSize} * kSize); }
};

} // namespace

TEST_CASE("shadow maps: depth is rendered, then compared") {
    Gpu gpu;
    if (!gpu.device) return;
    const TextureHandle flat = gpu.depthTexture(0), cascades = gpu.depthTexture(3);
    gpu.depthPass(flat, 0, 0.6f, 0.6f, 0.0f);
    for (u32 layer = 0; layer < 3; ++layer) {
        const float depth = 0.3f + 0.2f * static_cast<float>(layer); // 0.3, 0.5, 0.7
        gpu.depthPass(cascades, layer, depth, depth, 0.0f);
    }
    // Something at 0.6 (nearer is more) covers the left half. A point behind it is in shadow, one before it isn't, and
    // on the right nothing is in the way.
    const Probe probes[] = {
        {.x = 0.25f, .y = 0.5f, .depth = 0.55f}, {.x = 0.25f, .y = 0.5f, .depth = 0.65f}, {.x = 0.75f, .y = 0.5f, .depth = 0.1f},
        {.x = 0.25f, .y = 0.5f, .layer = 0, .depth = 0.4f}, {.x = 0.25f, .y = 0.5f, .layer = 1, .depth = 0.4f},
        {.x = 0.25f, .y = 0.5f, .layer = 1, .depth = 0.6f}, {.x = 0.25f, .y = 0.5f, .layer = 2, .depth = 0.6f},
        {.x = 0.75f, .y = 0.5f, .layer = 2, .depth = 0.1f}};
    CHECK(gpu.compare(flat, std::span(probes, 3), CompareOp::GreaterEqual, rhi::Filter::Nearest) == std::vector<float>{0, 1, 1});
    CHECK(gpu.compare(cascades, std::span(probes + 3, 5), CompareOp::GreaterEqual, rhi::Filter::Nearest) ==
          std::vector<float>{1, 0, 1, 0, 1});
    // The other way round: the shader's depth is on the left of the comparison on every backend.
    CHECK(gpu.compare(flat, std::span(probes, 3), CompareOp::Less, rhi::Filter::Nearest) == std::vector<float>{1, 0, 0});

    // A linear filter blends the results of the four texels around, not their depths: a soft edge.
    const float edge = 0.5f, texel = 1.0f / static_cast<float>(kSize);
    const Probe across[] = {{.x = edge - texel / 2, .y = 0.5f, .depth = 0.55f}, {.x = edge - texel / 4, .y = 0.5f, .depth = 0.55f},
                            {.x = edge, .y = 0.5f, .depth = 0.55f}, {.x = edge + texel / 2, .y = 0.5f, .depth = 0.55f}};
    const std::vector<float> soft = gpu.compare(flat, across, CompareOp::GreaterEqual, rhi::Filter::Linear);
    const float expected[] = {0.0f, 0.25f, 0.5f, 1.0f};
    for (usize i = 0; i < 4; ++i) {
        CAPTURE(i);
        CHECK(std::fabs(soft[i] - expected[i]) < 0.02f);
    }
}

TEST_CASE("shadow maps: a depth bias moves what's drawn away, more where it's steep") {
    Gpu gpu;
    if (!gpu.device) return;
    const TextureHandle t = gpu.depthTexture(0);
    const usize left = kSize * 4 + 3, right = kSize * 4 + 12;
    gpu.depthPass(t, 0, 0.6f, 0.6f, 0.0f);
    CHECK(gpu.depths(t)[left] == doctest::Approx(0.6f).epsilon(1e-5));
    gpu.depthPass(t, 0, 0.6f, 0.6f, -100000.0f); // steps of 2^-24 between 0.5 and 1
    CHECK(0.6f - gpu.depths(t)[left] == doctest::Approx(100000.0 / 16777216.0).epsilon(0.02));
    CHECK(gpu.depths(t)[right] == 0.0f); // the cleared part isn't moved
    gpu.depthPass(t, 0, 0.6f, 0.6f, 0.0f, -2.0f);
    CHECK(gpu.depths(t)[left] == doctest::Approx(0.6f).epsilon(1e-5)); // flat: no slope

    gpu.depthPass(t, 0, 0.5f, 0.9f, 0.0f);
    const std::vector<float> plain = gpu.depths(t);
    const float step = plain[left + 1] - plain[left];
    CHECK(step == doctest::Approx(0.4f / 8.0f).epsilon(0.001)); // over the 8 pixels of the left half
    gpu.depthPass(t, 0, 0.5f, 0.9f, 0.0f, -2.0f);
    CHECK(plain[left] - gpu.depths(t)[left] == doctest::Approx(2.0f * step).epsilon(0.02));
}
