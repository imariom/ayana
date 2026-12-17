#include "Context.h"

#include "ayana/core/Assert.h"
#include "ayana/core/Log.h"
#include "ayana/core/Memory.h"

#include <algorithm>
#include <array>

namespace ayana::render {

Context::Context(rhi::Device& d, rhi::Format format) : device(d), outputFormat(format) {
    m_uniformRing = d.createBuffer({.size = u64{kRingBytesPerFrame} * rhi::kMaxFramesInFlight,
                                    .usage = rhi::BufferUsage::Uniform,
                                    .memory = rhi::MemoryType::Upload,
                                    .debugName = "UniformRing"});
    m_ringCpu = static_cast<u8*>(d.mappedPointer(m_uniformRing));

    using rhi::DescriptorType;
    using rhi::ShaderStage;
    const rhi::DescriptorBinding uniform[] = {{0, DescriptorType::UniformBufferDynamic, ShaderStage::AllGraphics}};
    uniformLayout = d.createDescriptorSetLayout({uniform});
    const rhi::DescriptorBinding ring[] = {{0, DescriptorType::UniformBufferDynamic, ShaderStage::AllGraphics},
                                           {1, DescriptorType::StorageBuffer, ShaderStage::Vertex}};
    ringLayout = d.createDescriptorSetLayout({ring});
    const rhi::DescriptorBinding texture[] = {{0, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                              {1, DescriptorType::Sampler, ShaderStage::Fragment}};
    textureLayout = d.createDescriptorSetLayout({texture});

    linearClamp = d.createSampler({.addressU = rhi::AddressMode::ClampToEdge,
                                   .addressV = rhi::AddressMode::ClampToEdge,
                                   .addressW = rhi::AddressMode::ClampToEdge});
    nearestClamp = d.createSampler({.minFilter = rhi::Filter::Nearest,
                                    .magFilter = rhi::Filter::Nearest,
                                    .mipFilter = rhi::Filter::Nearest,
                                    .addressU = rhi::AddressMode::ClampToEdge,
                                    .addressV = rhi::AddressMode::ClampToEdge,
                                    .addressW = rhi::AddressMode::ClampToEdge});
    const std::array<u8, 4> pixel = {255, 255, 255, 255};
    white = d.createTexture({.width = 1,
                               .height = 1,
                               .format = rhi::Format::RGBA8Unorm,
                               .usage = rhi::TextureUsage::Sampled,
                               .initialData = pixel.data(),
                               .debugName = "White"});
    whiteSet = textureSet(white, linearClamp);
}

Context::~Context() {
    device.destroy(whiteSet);
    device.destroy(white);
    for (const rhi::PipelineHandle p : m_pipelines) device.destroy(p);
    for (const rhi::ShaderHandle s : m_shaders) device.destroy(s);
    for (const auto layout : {uniformLayout, ringLayout, textureLayout}) device.destroy(layout);
    device.destroy(nearestClamp);
    device.destroy(linearClamp);
    device.destroy(m_uniformRing);
}

rhi::ShaderHandle Context::shader(std::span<const u8> msl, std::span<const u8> spirv, rhi::ShaderStage stage,
                                  std::string_view entry, std::string_view name) {
    const rhi::ShaderHandle h = device.createShader(rhi::shaderDesc(device, msl, spirv, stage, entry, name));
    if (h) m_shaders.push_back(h);
    return h;
}

rhi::PipelineHandle Context::pipeline(const rhi::GraphicsPipelineDesc& desc) {
    return counted(device.createGraphicsPipeline(desc));
}

rhi::PipelineHandle Context::computePipeline(const rhi::ComputePipelineDesc& desc) { return counted(device.createComputePipeline(desc)); }

rhi::PipelineHandle Context::counted(rhi::PipelineHandle p) {
    if (p) {
        m_pipelines.push_back(p);
        ++m_ready;
    } else {
        ++m_failed;
    }
    return p;
}

rhi::DescriptorSetHandle Context::textureSet(rhi::TextureHandle texture, rhi::SamplerHandle sampler) {
    const rhi::DescriptorSetHandle set = device.createDescriptorSet(textureLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = texture}, {.binding = 1, .sampler = sampler}};
    device.updateDescriptorSet(set, writes);
    return set;
}

rhi::DescriptorSetHandle Context::uniformSet(u64 range) {
    const rhi::DescriptorSetHandle set = device.createDescriptorSet(uniformLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = range}};
    device.updateDescriptorSet(set, writes);
    return set;
}

rhi::DescriptorSetHandle Context::ringSet(u64 uniformRange, rhi::BufferHandle storage, u64 bytes) {
    const rhi::DescriptorSetHandle set = device.createDescriptorSet(ringLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = uniformRange},
                                           {.binding = 1, .buffer = storage, .offset = 0, .range = bytes}};
    device.updateDescriptorSet(set, writes);
    return set;
}

u32 Context::allocUniform(usize size, u8*& cpu) {
    if (const u64 frame = device.frameNumber(); frame != m_ringFrame) {
        m_ringFrame = frame;
        m_ringHead = 0;
    }
    const u32 aligned = static_cast<u32>(alignUp(size, kUniformAlign));
    AYANA_VERIFY(m_ringHead + aligned <= kRingBytesPerFrame, "uniform ring overflow");
    const u32 offset = device.frameIndex() * kRingBytesPerFrame + m_ringHead;
    m_ringHead += aligned;
    cpu = m_ringCpu + offset;
    return offset;
}

void Context::createRing(StorageRing& ring, u32 perFrame) {
    // The old buffer and its set stay alive until the GPU is done with them (the device defers destruction), so
    // draws already recorded this frame still read them.
    if (ring.buffer) device.destroy(ring.buffer);
    if (ring.set) device.destroy(ring.set);
    ring.perFrame = perFrame;
    const u64 bytes = u64{perFrame} * ring.stride * rhi::kMaxFramesInFlight;
    ring.buffer = device.createBuffer(
        {.size = bytes, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Upload, .debugName = ring.what});
    if (ring.uniformRange > 0) ring.set = ringSet(ring.uniformRange, ring.buffer, bytes);
    ring.cpu = static_cast<u8*>(device.mappedPointer(ring.buffer));
}

void Context::destroyRing(StorageRing& ring) {
    if (ring.set) device.destroy(ring.set);
    device.destroy(ring.buffer);
    ring = {};
}

u32 Context::allocFrom(StorageRing& ring, u32& count, void*& cpu) {
    if (const u64 frame = device.frameNumber(); frame != ring.frame) {
        ring.frame = frame;
        ring.head = 0;
    }
    if (u64{ring.head} + count > ring.perFrame && ring.perFrame < ring.maxPerFrame) {
        u32 grown = ring.perFrame;
        while (grown < ring.maxPerFrame && u64{ring.head} + count > grown) grown *= 2;
        log::info("Renderer: room for {} {} a frame (was {})", grown, ring.what, ring.perFrame);
        createRing(ring, grown); // the head carries on: this frame's earlier draws used the old buffer
    }
    count = std::min(count, ring.perFrame - ring.head);
    const u32 first = device.frameIndex() * ring.perFrame + ring.head;
    cpu = ring.cpu + u64{first} * ring.stride;
    ring.head += count;
    return first;
}

} // namespace ayana::render
