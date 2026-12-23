#include "Screen.h"

#include "Post.h"

#include <ayana/shaders/ambient_occlusion.h>
#include <ayana/shaders/depth_of_field.h>
#include <ayana/shaders/temporal.h>

#include <algorithm>

namespace ayana::render {

using rhi::ResourceState;

Screen::Screen(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    constexpr auto kCompute = ShaderStage::Compute;
    const rhi::DescriptorBinding open[] = {{0, DescriptorType::UniformBufferDynamic, kCompute}, {1, DescriptorType::SampledTexture, kCompute}, {2, DescriptorType::SampledTexture, kCompute}, {3, DescriptorType::StorageTexture, kCompute}};
    m_openLayout = ctx.device.createDescriptorSetLayout({open});
    const auto compute = [&](const char* entry) {
        return ctx.computePipeline({.shader = ctx.shader(shaders::ambient_occlusion::metalCode(), shaders::ambient_occlusion::spirvCode(), kCompute, entry, entry),
                                    .setLayouts = {&m_openLayout, 1}, .groupX = 8, .groupY = 8, .debugName = entry});
    };
    m_roughPipeline = compute("csRough");
    m_smoothPipeline = compute("csSmooth");
    const rhi::DescriptorBinding temporal[] = {{0, DescriptorType::UniformBufferDynamic, ShaderStage::Fragment}, {1, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                               {2, DescriptorType::SampledTexture, ShaderStage::Fragment},       {3, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                               {4, DescriptorType::SampledTexture, ShaderStage::Fragment},       {5, DescriptorType::Sampler, ShaderStage::Fragment}};
    m_temporalLayout = ctx.device.createDescriptorSetLayout({temporal});
    const auto shader = [&](ShaderStage stage, const char* entry) { return ctx.shader(shaders::temporal::metalCode(), shaders::temporal::spirvCode(), stage, entry, entry); };
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(ShaderStage::Fragment, "fsMain"), .setLayouts = {&m_temporalLayout, 1},
                                   .cullMode = rhi::CullMode::None, .colorFormats = kHdrFormats, .debugName = "Temporal"};
    m_temporal = ctx.pipeline(desc);
    desc.fragmentShader = shader(ShaderStage::Fragment, "fsCopy");
    desc.debugName = "TemporalCopy";
    m_copy = ctx.pipeline(desc);
    desc.fragmentShader = ctx.shader(shaders::depth_of_field::metalCode(), shaders::depth_of_field::spirvCode(), ShaderStage::Fragment, "fsMain", "depth_of_field.fs");
    desc.debugName = "DepthOfField";
    m_focus = ctx.pipeline(desc);
}

void Screen::drop(rhi::TextureHandle& t) {
    if (t) m_ctx.device.destroy(t);
    t = {};
}
void Screen::drop(rhi::DescriptorSetHandle& s) {
    if (s) m_ctx.device.destroy(s);
    s = {};
}

Screen::~Screen() {
    for (rhi::TextureHandle* t : {&m_depth, &m_motion, &m_rough, &m_smooth, &m_history[0], &m_history[1], &m_focused, &m_before}) drop(*t);
    for (rhi::DescriptorSetHandle* s : {&m_roughSet, &m_smoothSet, &m_temporalSets[0], &m_temporalSets[1], &m_copySets[0], &m_copySets[1], &m_focusSet, &m_focusCopySet, &m_beforeSet}) drop(*s);
    m_ctx.device.destroy(m_openLayout);
    m_ctx.device.destroy(m_temporalLayout);
}

void Screen::prepare(u32 width, u32 height, bool occlusion, bool temporal, bool focus) {
    rhi::Device& d = m_ctx.device;
    using Usage = rhi::TextureUsage;
    const bool fresh = width != m_width || height != m_height;
    if (fresh || !m_depth) {
        for (rhi::TextureHandle* t : {&m_depth, &m_motion}) drop(*t);
        m_width = width;
        m_height = height;
        m_depth = d.createTexture({.width = width, .height = height, .format = kDepthFormat, .usage = Usage::DepthStencil | Usage::Sampled, .debugName = "EarlyDepth"});
        m_motion = d.createTexture({.width = width, .height = height, .format = kMotionFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "Motion"});
    }
    // Those that aren't asked for any more go, so switching an effect off gives its memory back.
    if (fresh || occlusion != m_smooth.valid()) {
        drop(m_rough);
        drop(m_smooth);
        drop(m_roughSet);
        drop(m_smoothSet);
        if (occlusion) {
            m_rough = d.createTexture({.width = std::max(1u, width / 2), .height = std::max(1u, height / 2), .format = rhi::Format::R32Float, .usage = Usage::Storage | Usage::Sampled, .debugName = "RoughOcclusion"});
            m_smooth = d.createTexture({.width = width, .height = height, .format = rhi::Format::R32Float, .usage = Usage::Storage | Usage::Sampled, .debugName = "AmbientOcclusion"});
            const auto set = [&](rhi::TextureHandle from, rhi::TextureHandle to) {
                const rhi::DescriptorSetHandle s = d.createDescriptorSet(m_openLayout);
                const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = m_depth}, {.binding = 2, .texture = from}, {.binding = 3, .texture = to}};
                d.updateDescriptorSet(s, writes);
                return s;
            };
            m_roughSet = set(m_ctx.white, m_rough);
            m_smoothSet = set(m_rough, m_smooth);
        }
    }
    if (fresh || temporal != m_history[0].valid()) {
        for (rhi::TextureHandle& t : m_history) {
            drop(t);
            if (temporal) t = d.createTexture({.width = width, .height = height, .format = kHdrFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "History"});
        }
        m_historyFrame = 0;
        m_temporalFor = {};
    }
    if (fresh || focus != m_focused.valid()) {
        drop(m_focused);
        drop(m_focusSet);
        drop(m_focusCopySet);
        m_focusFor = {};
        if (focus) m_focused = d.createTexture({.width = width, .height = height, .format = kHdrFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "DepthOfField"});
    }
}

void Screen::addDepthOfField(PassList& passes, const SceneTarget& scene, u32 frame) {
    rhi::Device& d = m_ctx.device;
    if (m_focusFor != scene.hdr) { // the temporal layout: the picture, (unused), the motion, the depth, a sampler
        m_focusFor = scene.hdr;
        drop(m_focusSet);
        drop(m_focusCopySet);
        const auto set = [&](rhi::TextureHandle from) {
            const rhi::DescriptorSetHandle s = d.createDescriptorSet(m_temporalLayout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = from}, {.binding = 2, .texture = m_ctx.white},
                                                   {.binding = 3, .texture = m_motion}, {.binding = 4, .texture = m_depth}, {.binding = 5, .sampler = m_ctx.linearClamp}};
            d.updateDescriptorSet(s, writes);
            return s;
        };
        m_focusSet = set(scene.hdr);
        m_focusCopySet = set(m_focused);
    }
    const auto pass = [&](const char* name, rhi::PipelineHandle pipeline, rhi::DescriptorSetHandle set, std::vector<rhi::TextureHandle> reads, rhi::TextureHandle target) {
        passes.add({.name = name, .reads = std::move(reads), .color = {target, rhi::LoadOp::DontCare}, .width = scene.width, .height = scene.height, .record = [this, pipeline, set, frame](rhi::CommandList& cmd) {
            const u32 offsets[] = {frame};
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }});
    };
    pass("DepthOfField", m_focus, m_focusSet, {scene.hdr, m_depth, m_motion}, m_focused);
    pass("DepthOfFieldCopy", m_copy, m_focusCopySet, {m_focused}, scene.hdr);
}

void Screen::prepareBefore(u32 width, u32 height, bool wanted) {
    if (wanted == m_before.valid() && (!wanted || (width == m_beforeWidth && height == m_beforeHeight))) return;
    drop(m_before);
    drop(m_beforeSet);
    m_beforeFor = {};
    m_beforeFrame = 0;
    m_beforeWidth = width;
    m_beforeHeight = height;
    if (wanted) m_before = m_ctx.device.createTexture({.width = width, .height = height, .format = kHdrFormat, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "SceneBefore"});
}

void Screen::keepBefore(PassList& passes, const SceneTarget& scene, u32 frame) {
    if (m_beforeFor != scene.hdr) {
        m_beforeFor = scene.hdr;
        drop(m_beforeSet);
        m_beforeSet = m_ctx.device.createDescriptorSet(m_temporalLayout);
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = scene.hdr}, {.binding = 2, .texture = m_ctx.white},
                                               {.binding = 3, .texture = m_motion}, {.binding = 4, .texture = m_depth}, {.binding = 5, .sampler = m_ctx.linearClamp}};
        m_ctx.device.updateDescriptorSet(m_beforeSet, writes);
    }
    passes.add({.name = "SceneBefore", .reads = {scene.hdr}, .color = {m_before, rhi::LoadOp::DontCare}, .width = scene.width, .height = scene.height, .record = [this, frame](rhi::CommandList& cmd) {
        const u32 offsets[] = {frame};
        cmd.setPipeline(m_copy);
        cmd.bindDescriptorSet(0, m_beforeSet, offsets);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
    passes.add({.name = "SceneBeforeKeep", .reads = {m_before}, .color = {}, .depth = {}, .compute = true, .record = [](rhi::CommandList&) {}}); // left as the next frame says it is
    m_beforeFrame = m_ctx.device.frameNumber();
}

void Screen::addOcclusion(PassList& passes, u32 frame) {
    passes.add({.name = "AmbientOcclusion", .reads = {m_depth}, .color = {}, .depth = {}, .compute = true, .record = [this, frame](rhi::CommandList& cmd) {
        const u32 offsets[] = {frame};
        const rhi::TextureBarrier start[] = {{m_rough, ResourceState::Undefined, ResourceState::ShaderWrite}, {m_smooth, ResourceState::Undefined, ResourceState::ShaderWrite}},
                                  next[] = {{m_rough, ResourceState::ShaderWrite, ResourceState::ShaderRead}}, done[] = {{m_smooth, ResourceState::ShaderWrite, ResourceState::ShaderRead}};
        cmd.barrier(start);
        cmd.setPipeline(m_roughPipeline);
        cmd.bindDescriptorSet(0, m_roughSet, offsets);
        cmd.dispatch((std::max(1u, m_width / 2) + 7) / 8, (std::max(1u, m_height / 2) + 7) / 8);
        cmd.barrier(next);
        cmd.setPipeline(m_smoothPipeline);
        cmd.bindDescriptorSet(0, m_smoothSet, offsets);
        cmd.dispatch((m_width + 7) / 8, (m_height + 7) / 8);
        cmd.barrier(done);
    }});
}

void Screen::addTemporal(PassList& passes, const SceneTarget& scene, u32 frame) {
    rhi::Device& d = m_ctx.device;
    if (m_temporalFor != scene.hdr) {
        m_temporalFor = scene.hdr;
        for (usize i = 0; i < 2; ++i) {
            drop(m_temporalSets[i]);
            drop(m_copySets[i]);
            const auto set = [&](rhi::TextureHandle now, rhi::TextureHandle history) {
                const rhi::DescriptorSetHandle s = d.createDescriptorSet(m_temporalLayout);
                const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = now}, {.binding = 2, .texture = history},
                                                       {.binding = 3, .texture = m_motion}, {.binding = 4, .texture = m_depth}, {.binding = 5, .sampler = m_ctx.linearClamp}};
                d.updateDescriptorSet(s, writes);
                return s;
            };
            m_temporalSets[i] = set(scene.hdr, m_history[1 - i]);
            m_copySets[i] = set(m_history[i], m_history[1 - i]);
        }
    }
    const u32 to = 1 - m_latest;
    const auto pass = [&](const char* name, rhi::PipelineHandle pipeline, rhi::DescriptorSetHandle set, std::vector<rhi::TextureHandle> reads, rhi::TextureHandle target) {
        passes.add({.name = name, .reads = std::move(reads), .color = {target, rhi::LoadOp::DontCare}, .width = scene.width, .height = scene.height, .record = [this, pipeline, set, frame](rhi::CommandList& cmd) {
            const u32 offsets[] = {frame};
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }});
    };
    if (m_historyFrame == 0) { // nothing has been drawn into the other one: it's bound, though not read
        passes.add({.name = "NoHistory", .color = {m_history[m_latest]}, .depth = {}, .width = scene.width, .height = scene.height, .record = [](rhi::CommandList&) {}});
    } else {
        passes.keep(m_history[m_latest], ResourceState::ShaderRead);
    }
    pass("Temporal", m_temporal, m_temporalSets[to], {scene.hdr, m_history[m_latest], m_motion, m_depth}, m_history[to]);
    pass("TemporalCopy", m_copy, m_copySets[to], {m_history[to]}, scene.hdr);
    m_latest = to;
    m_historyFrame = d.frameNumber();
}

} // namespace ayana::render
