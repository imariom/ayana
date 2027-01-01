#include "Occlusion.h"

#include <ayana/shaders/depth_pyramid.h>
#include <ayana/shaders/occlusion.h>

#include <algorithm>
#include <bit>
#include <cstring>

namespace ayana::render {

namespace {
// Mirrors Cull in shaders/occlusion.slang.
struct alignas(16) CullUniforms {
    math::mat4 viewProj;
    u32 firstObject = 0, firstBox = 0, firstBatch = 0, batches = 0;
    u32 count = 0, slot = 0, width = 0, height = 0;
    u32 levels = 0, sums = 0, pad[2]{};
};
static_assert(sizeof(CullUniforms) == 112);
} // namespace

Occlusion::Occlusion(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    constexpr auto kCompute = rhi::ShaderStage::Compute;
    const rhi::DescriptorBinding pyramid[] = {{0, DescriptorType::SampledTexture, kCompute}, {1, DescriptorType::StorageTexture, kCompute}, {2, DescriptorType::StorageTexture, kCompute}};
    m_pyramidLayout = ctx.device.createDescriptorSetLayout({pyramid});
    const rhi::DescriptorBinding cull[] = {{0, DescriptorType::UniformBufferDynamic, kCompute}, {1, DescriptorType::StorageBuffer, kCompute}, {2, DescriptorType::StorageBuffer, kCompute},
                                           {3, DescriptorType::StorageBuffer, kCompute},        {4, DescriptorType::StorageBuffer, kCompute, true}, {5, DescriptorType::StorageBuffer, kCompute, true},
                                           {6, DescriptorType::StorageBuffer, kCompute, true},        {7, DescriptorType::StorageBuffer, kCompute, true}, {8, DescriptorType::SampledTexture, kCompute}};
    m_cullLayout = ctx.device.createDescriptorSetLayout({cull});
    const auto pipeline = [&](const shaders::ShaderCodes& codes, const char* entry, const rhi::DescriptorSetLayoutHandle& layout, u32 x, u32 y) {
        return ctx.computePipeline({.shader = ctx.shader(codes, kCompute, entry, entry), .setLayouts = {&layout, 1}, .groupX = x, .groupY = y, .debugName = entry});
    };
    m_first = pipeline(shaders::depth_pyramid::codes(), "csFirst", m_pyramidLayout, 8, 8);
    m_next = pipeline(shaders::depth_pyramid::codes(), "csNext", m_pyramidLayout, 8, 8);
    m_test = pipeline(shaders::occlusion::codes(), "csTest", m_cullLayout, 64, 1);
    m_sum = pipeline(shaders::occlusion::codes(), "csSums", m_cullLayout, 1, 1);
    m_copy = pipeline(shaders::occlusion::codes(), "csCopy", m_cullLayout, 64, 1);
    m_write = pipeline(shaders::occlusion::codes(), "csDraws", m_cullLayout, 32, 1);
    m_boxes = {.what = "boxes", .stride = sizeof(Box), .perFrame = 1024, .maxPerFrame = 1u << 18};
    m_batches = {.what = "kinds of meshes", .stride = sizeof(Batch), .perFrame = 1024, .maxPerFrame = 1u << 18};
    ctx.createRing(m_boxes, m_boxes.perFrame);
    ctx.createRing(m_batches, m_batches.perFrame);
    const std::vector<u32> none(usize{rhi::kMaxFramesInFlight} * kViews * 2, 0);
    m_hidden = ctx.device.createBuffer({.size = none.size() * sizeof(u32), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Readback, .initialData = none.data(), .debugName = "Hidden"});
}

Occlusion::~Occlusion() {
    rhi::Device& d = m_ctx.device;
    for (const rhi::DescriptorSetHandle s : m_levelSets) d.destroy(s);
    for (const rhi::DescriptorSetHandle s : {m_visibleSet, m_cullSet})
        if (s) d.destroy(s);
    for (const rhi::TextureHandle t : {m_depth, m_samples, m_pyramid})
        if (t) d.destroy(t);
    for (const rhi::BufferHandle b : {m_visible, m_draws, m_seen, m_hidden})
        if (b) d.destroy(b);
    m_ctx.destroyRing(m_boxes);
    m_ctx.destroyRing(m_batches);
    d.destroy(m_pyramidLayout);
    d.destroy(m_cullLayout);
}

void Occlusion::prepare(u32 width, u32 height, bool samples) {
    rhi::Device& d = m_ctx.device;
    if (width == m_width && height == m_height) {
        if (samples == m_samples.valid()) return;
        if (!samples) {
            d.destroy(m_samples);
            m_samples = {};
            return;
        }
    }
    for (const rhi::DescriptorSetHandle s : m_levelSets) d.destroy(s);
    m_levelSets.clear();
    for (const rhi::TextureHandle t : {m_depth, m_samples, m_pyramid})
        if (t) d.destroy(t);
    m_samples = {};
    m_width = width;
    m_height = height;
    m_wide = std::bit_floor(std::max(width / 2, 1u));
    m_high = std::bit_floor(std::max(height / 2, 1u));
    m_levels = rhi::maxMipLevels(m_wide, m_high);
    if (samples) m_samples = d.createTexture({.width = width, .height = height, .sampleCount = 4, .format = rhi::Format::D32Float, .usage = rhi::TextureUsage::DepthStencil, .debugName = "OccluderSamples"});
    m_depth = d.createTexture({.width = width, .height = height, .format = rhi::Format::D32Float, .usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled, .debugName = "Occluders"});
    m_pyramid = d.createTexture({.width = m_wide, .height = m_high, .mipLevels = m_levels, .format = rhi::Format::R32Float, .usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled, .debugName = "DepthPyramid"});
    for (u32 i = 0; i < m_levels; ++i) {
        m_levelSets.push_back(d.createDescriptorSet(m_pyramidLayout));
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = m_depth}, {.binding = 1, .texture = m_pyramid, .mip = i ? i - 1 : 0}, {.binding = 2, .texture = m_pyramid, .mip = i}};
        d.updateDescriptorSet(m_levelSets.back(), writes);
    }
}

void Occlusion::grow(u32 objects, u32 batches, u32 stride) {
    rhi::Device& d = m_ctx.device;
    const auto make = [&](rhi::BufferHandle& b, u64 size, rhi::BufferUsage usage, const char* name) {
        if (b) d.destroy(b); // once the frames that use it are done
        b = d.createBuffer({.size = size, .usage = usage, .debugName = name});
    };
    if (objects > m_objectRoom) {
        m_objectRoom = std::bit_ceil(std::max(objects, 1024u));
        make(m_visible, u64{m_objectRoom} * stride, rhi::BufferUsage::Storage, "VisibleObjects");
        make(m_seen, (u64{m_objectRoom} + m_objectRoom / 64 + 1) * sizeof(u32), rhi::BufferUsage::Storage, "Seen");
        if (m_visibleSet) d.destroy(m_visibleSet);
        m_visibleSet = m_ctx.ringSet(sizeof(FrameUniforms), m_visible, u64{m_objectRoom} * stride);
        m_cullSetFor = {};
    }
    if (batches > m_batchRoom) {
        m_batchRoom = std::bit_ceil(std::max(batches, 256u));
        make(m_draws, u64{m_batchRoom} * sizeof(rhi::DrawIndexedArguments), rhi::BufferUsage::Storage | rhi::BufferUsage::Indirect, "VisibleDraws");
        m_cullSetFor = {};
    }
}

void Occlusion::cull(rhi::CommandList& cmd, const math::mat4& viewProj, const StorageRing& objects, u32 firstObject, std::span<const Box> boxes, std::span<const Batch> batches, u32 view) {
    auto count = static_cast<u32>(boxes.size()), kinds = static_cast<u32>(batches.size());
    grow(count, kinds, objects.stride);
    void *boxData = nullptr, *batchData = nullptr;
    const u32 firstBox = m_ctx.allocFrom(m_boxes, count, boxData), firstBatch = m_ctx.allocFrom(m_batches, kinds, batchData);
    std::memcpy(boxData, boxes.data(), usize{count} * sizeof(Box));
    std::memcpy(batchData, batches.data(), usize{kinds} * sizeof(Batch));

    rhi::Device& d = m_ctx.device;
    const auto bytes = [](const StorageRing& r) { return u64{r.perFrame} * r.stride * rhi::kMaxFramesInFlight; };
    if (const std::array<rhi::BufferHandle, 3> now = {objects.buffer, m_boxes.buffer, m_batches.buffer}; now != m_cullSetFor || m_cullSetPyramid != m_pyramid) {
        if (m_cullSet) d.destroy(m_cullSet);
        m_cullSet = d.createDescriptorSet(m_cullLayout);
        m_cullSetFor = now;
        m_cullSetPyramid = m_pyramid;
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(CullUniforms)),
                                               {.binding = 1, .buffer = objects.buffer, .range = bytes(objects)},
                                               {.binding = 2, .buffer = m_boxes.buffer, .range = bytes(m_boxes)},
                                               {.binding = 3, .buffer = m_batches.buffer, .range = bytes(m_batches)},
                                               {.binding = 4, .buffer = m_visible},
                                               {.binding = 5, .buffer = m_draws},
                                               {.binding = 6, .buffer = m_seen},
                                               {.binding = 7, .buffer = m_hidden},
                                               {.binding = 8, .texture = m_pyramid}};
        d.updateDescriptorSet(m_cullSet, writes);
    }

    using rhi::ResourceState;
    const rhi::TextureBarrier start[] = {{m_pyramid, ResourceState::Undefined, ResourceState::ShaderWrite}}, next[] = {{m_pyramid, ResourceState::ShaderWrite, ResourceState::ShaderWrite}},
                              done[] = {{m_pyramid, ResourceState::ShaderWrite, ResourceState::ShaderRead}};
    cmd.barrier(start);
    for (u32 i = 0; i < m_levels; ++i) {
        if (i) cmd.barrier(next);
        cmd.setPipeline(i ? m_next : m_first);
        cmd.bindDescriptorSet(0, m_levelSets[i]);
        cmd.dispatch((rhi::mipSize(m_wide, i) + 7) / 8, (rhi::mipSize(m_high, i) + 7) / 8);
    }
    cmd.barrier(done);

    CullUniforms u;
    u.viewProj = viewProj;
    u.firstObject = firstObject;
    u.firstBox = firstBox;
    u.firstBatch = firstBatch;
    u.batches = kinds;
    u.count = count;
    u.slot = (d.frameIndex() * kViews + std::min(view, kViews - 1)) * 2;
    u.width = m_wide;
    u.height = m_high;
    u.levels = m_levels;
    u.sums = m_objectRoom;
    const u32 offset[] = {m_ctx.uniforms(u)};
    cmd.setPipeline(m_test);
    cmd.bindDescriptorSet(0, m_cullSet, offset);
    cmd.dispatch((count + 63) / 64);
    const rhi::BufferBarrier tested[] = {{m_seen, ResourceState::ShaderWrite, ResourceState::ShaderWrite}}, summed[] = {{m_seen, ResourceState::ShaderWrite, ResourceState::ShaderRead}};
    cmd.barrier({}, tested);
    cmd.setPipeline(m_sum);
    cmd.dispatch(1);
    cmd.barrier({}, summed);
    cmd.setPipeline(m_copy);
    cmd.dispatch((count + 63) / 64);
    cmd.setPipeline(m_write);
    cmd.dispatch((kinds + 31) / 32);
}

Occlusion::Hidden Occlusion::hidden(u32 view) {
    if (view >= kViews) return {};
    auto* slot = static_cast<u32*>(m_ctx.device.mappedPointer(m_hidden));
    if (!slot) return {};
    slot += (m_ctx.device.frameIndex() * kViews + view) * 2;
    const Hidden h{slot[0], slot[1]}; // this frame's place was last written kMaxFramesInFlight frames ago, which are done
    slot[0] = slot[1] = 0;
    return h;
}

} // namespace ayana::render
