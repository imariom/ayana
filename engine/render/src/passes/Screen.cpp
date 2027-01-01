#include "Screen.h"

#include "Post.h"

#include <ayana/shaders/ambient_occlusion.h>
#include <ayana/shaders/depth_of_field.h>
#include <ayana/shaders/motion_blur.h>
#include <ayana/shaders/motion_tiles.h>
#include <ayana/shaders/temporal.h>
#include <ayana/shaders/upscale.h>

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
        return ctx.computePipeline({.shader = ctx.shader(shaders::ambient_occlusion::codes(), kCompute, entry, entry),
                                    .setLayouts = {&m_openLayout, 1}, .groupX = 8, .groupY = 8, .debugName = entry});
    };
    m_roughPipeline = compute("csRough");
    m_smoothPipeline = compute("csSmooth");
    const rhi::DescriptorBinding temporal[] = {{0, DescriptorType::UniformBufferDynamic, ShaderStage::Fragment}, {1, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                               {2, DescriptorType::SampledTexture, ShaderStage::Fragment},       {3, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                               {4, DescriptorType::SampledTexture, ShaderStage::Fragment},       {5, DescriptorType::Sampler, ShaderStage::Fragment}};
    m_temporalLayout = ctx.device.createDescriptorSetLayout({temporal});
    const auto shader = [&](ShaderStage stage, const char* entry) { return ctx.shader(shaders::temporal::codes(), stage, entry, entry); };
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(ShaderStage::Fragment, "fsMain"), .setLayouts = {&m_temporalLayout, 1},
                                   .cullMode = rhi::CullMode::None, .colorFormats = kHdrFormats, .debugName = "Temporal"};
    m_temporal = ctx.pipeline(desc);
    desc.fragmentShader = shader(ShaderStage::Fragment, "fsCopy");
    desc.debugName = "TemporalCopy";
    m_copy = ctx.pipeline(desc);
    desc.fragmentShader = ctx.shader(shaders::depth_of_field::codes(), ShaderStage::Fragment, "fsMain", "depth_of_field.fs");
    desc.debugName = "DepthOfField";
    m_focus = ctx.pipeline(desc);

    // Upscaling (D-363).
    const rhi::DescriptorBinding upscale[] = {{0, DescriptorType::UniformBufferDynamic, kCompute}, {1, DescriptorType::SampledTexture, kCompute}, {2, DescriptorType::SampledTexture, kCompute},
                                              {3, DescriptorType::SampledTexture, kCompute},       {4, DescriptorType::SampledTexture, kCompute}, {5, DescriptorType::Sampler, kCompute},
                                              {6, DescriptorType::SampledTexture, kCompute},       {7, DescriptorType::StorageTexture, kCompute}, {8, DescriptorType::StorageTexture, kCompute}};
    m_upscaleLayout = ctx.device.createDescriptorSetLayout({upscale});
    const auto up = [&](ShaderStage stage, const char* entry) { return ctx.shader(shaders::upscale::codes(), stage, entry, entry); };
    m_upscale = ctx.computePipeline({.shader = up(kCompute, "csMain"), .setLayouts = {&m_upscaleLayout, 1}, .groupX = 8, .groupY = 8, .debugName = "Upscale"});
    desc.vertexShader = up(ShaderStage::Vertex, "vsMain");
    desc.fragmentShader = up(ShaderStage::Fragment, "fsSharpen");
    desc.debugName = "Sharpen";
    m_sharpen = ctx.pipeline(desc);
    desc.fragmentShader = up(ShaderStage::Fragment, "fsDepth");
    desc.colorFormats = {};
    desc.depthFormat = kDepthFormat;
    desc.depth = {.testEnable = true, .writeEnable = true, .compare = rhi::CompareOp::Always};
    desc.debugName = "UpscaleDepth";
    m_depthUp = ctx.pipeline(desc);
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
    for (rhi::TextureHandle* t : {&m_depth, &m_motion, &m_rough, &m_smooth, &m_history[0], &m_history[1], &m_focused, &m_tiles, &m_around, &m_before, &m_ages[0], &m_ages[1]}) drop(*t);
    for (rhi::DescriptorSetHandle* s : {&m_roughSet, &m_smoothSet, &m_temporalSets[0], &m_temporalSets[1], &m_copySets[0], &m_copySets[1], &m_focusSet, &m_focusCopySet, &m_tilesSet, &m_aroundSet, &m_blurSet, &m_beforeSet, &m_upscaleSets[0], &m_upscaleSets[1], &m_sharpenSets[0], &m_sharpenSets[1], &m_depthUpSet}) drop(*s);
    m_ctx.device.destroy(m_openLayout);
    m_ctx.device.destroy(m_temporalLayout);
    m_ctx.device.destroy(m_upscaleLayout);
}

void Screen::prepare(u32 width, u32 height, u32 fullWidth, u32 fullHeight, bool occlusion, bool temporal, bool focus, bool blurs) {
    rhi::Device& d = m_ctx.device;
    using Usage = rhi::TextureUsage;
    const bool fresh = width != m_width || height != m_height;
    const bool upscaling = temporal && (width != fullWidth || height != fullHeight);
    const bool freshFull = fullWidth != m_fullWidth || fullHeight != m_fullHeight || upscaling != m_upscaling;
    m_fullWidth = fullWidth;
    m_fullHeight = fullHeight;
    m_upscaling = upscaling;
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
    if (fresh || freshFull) { // the sets that read the depth and the motion
        m_temporalFor = {};
        m_upscaleFor = {};
    }
    if (freshFull || temporal != m_history[0].valid()) { // it stays when only the small picture's size changes
        for (rhi::TextureHandle& t : m_history) {
            drop(t);
            if (temporal) t = d.createTexture({.width = fullWidth, .height = fullHeight, .format = kHdrFormat, .usage = upscaling ? Usage::Storage | Usage::Sampled : Usage::RenderTarget | Usage::Sampled, .debugName = "History"});
        }
        for (rhi::TextureHandle& t : m_ages) {
            drop(t);
            if (upscaling) t = d.createTexture({.width = fullWidth, .height = fullHeight, .format = rhi::Format::RG32Float, .usage = Usage::Storage | Usage::Sampled, .debugName = "HistoryAges"});
        }
        m_historyFrame = 0;
        m_temporalFor = {};
        m_upscaleFor = {};
    }
    if (fresh || freshFull || blurs != m_tiles.valid()) {
        drop(m_tiles);
        drop(m_around);
        drop(m_tilesSet);
        drop(m_aroundSet);
        drop(m_blurSet);
        m_blurFor = {};
        if (blurs) {
            const u32 tile = blurTile(fullHeight);
            for (rhi::TextureHandle* t : {&m_tiles, &m_around})
                *t = d.createTexture({.width = (fullWidth + tile - 1) / tile, .height = (fullHeight + tile - 1) / tile, .format = kMotionFormat, .usage = Usage::Storage | Usage::Sampled, .debugName = "MotionTiles"});
            const auto set = [&](rhi::TextureHandle from, rhi::TextureHandle to) {
                const rhi::DescriptorSetHandle s = d.createDescriptorSet(m_openLayout);
                const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = from}, {.binding = 2, .texture = m_depth}, {.binding = 3, .texture = to}};
                d.updateDescriptorSet(s, writes);
                return s;
            };
            m_tilesSet = set(m_motion, m_tiles);
            m_aroundSet = set(m_tiles, m_around);
        }
    }
    focus = focus || blurs; // they share the picture they're drawn into
    if (fresh || freshFull || focus != m_focused.valid()) {
        drop(m_focused);
        drop(m_focusSet);
        drop(m_focusCopySet);
        m_focusFor = {};
        if (focus) m_focused = d.createTexture({.width = fullWidth, .height = fullHeight, .format = kHdrFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "DepthOfField"});
    }
}

void Screen::addUpscale(PassList& passes, const SceneTarget& small, const SceneTarget& full, u32 frame, bool depth) {
    rhi::Device& d = m_ctx.device;
    if (m_upscaleFor != small.hdr) {
        m_upscaleFor = small.hdr;
        const auto set = [&](rhi::TextureHandle now, rhi::TextureHandle depths) {
            const rhi::DescriptorSetHandle s = d.createDescriptorSet(m_temporalLayout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = now}, {.binding = 2, .texture = m_ctx.white},
                                                   {.binding = 3, .texture = m_motion}, {.binding = 4, .texture = depths}, {.binding = 5, .sampler = m_ctx.linearClamp}};
            d.updateDescriptorSet(s, writes);
            return s;
        };
        for (usize i = 0; i < 2; ++i) {
            drop(m_upscaleSets[i]);
            drop(m_sharpenSets[i]);
            m_upscaleSets[i] = d.createDescriptorSet(m_upscaleLayout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = small.hdr}, {.binding = 2, .texture = m_history[1 - i]},
                                                   {.binding = 3, .texture = m_motion}, {.binding = 4, .texture = m_depth}, {.binding = 5, .sampler = m_ctx.linearClamp},
                                                   {.binding = 6, .texture = m_ages[1 - i]}, {.binding = 7, .texture = m_history[i]}, {.binding = 8, .texture = m_ages[i]}};
            d.updateDescriptorSet(m_upscaleSets[i], writes);
            m_sharpenSets[i] = set(m_history[i], m_depth);
        }
        drop(m_depthUpSet);
        m_depthUpSet = set(m_ctx.white, small.depth);
    }
    const u32 from = m_latest, to = 1 - from;
    const bool first = m_historyFrame == 0; // nothing has been written into the other one: it's bound, though not read
    passes.add({.name = "Upscale", .reads = {small.hdr, m_motion, m_depth}, .color = {}, .depth = {}, .compute = true, .record = [this, from, to, first, frame](rhi::CommandList& cmd) {
        const u32 offsets[] = {frame};
        const rhi::TextureBarrier start[] = {{m_history[to], ResourceState::Undefined, ResourceState::ShaderWrite}, {m_ages[to], ResourceState::Undefined, ResourceState::ShaderWrite},
                                             {m_history[from], ResourceState::Undefined, ResourceState::ShaderRead}, {m_ages[from], ResourceState::Undefined, ResourceState::ShaderRead}},
                                  done[] = {{m_history[to], ResourceState::ShaderWrite, ResourceState::ShaderRead}, {m_ages[to], ResourceState::ShaderWrite, ResourceState::ShaderRead}};
        cmd.barrier(std::span(start).first(first ? 4 : 2));
        cmd.setPipeline(m_upscale);
        cmd.bindDescriptorSet(0, m_upscaleSets[to], offsets);
        cmd.dispatch((m_fullWidth + 7) / 8, (m_fullHeight + 7) / 8);
        cmd.barrier(done);
    }});
    const auto fullscreen = [this, frame](rhi::PipelineHandle pipeline, rhi::DescriptorSetHandle set) {
        return [this, pipeline, set, frame](rhi::CommandList& cmd) {
            const u32 offsets[] = {frame};
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        };
    };
    passes.add({.name = "Sharpen", .color = {full.hdr, rhi::LoadOp::DontCare}, .depth = {}, .width = full.width, .height = full.height, .record = fullscreen(m_sharpen, m_sharpenSets[to])});
    if (depth)
        passes.add({.name = "UpscaleDepth", .reads = {small.depth}, .color = {}, .depth = {.texture = full.depth, .store = rhi::StoreOp::Store}, .width = full.width, .height = full.height,
                    .record = fullscreen(m_depthUp, m_depthUpSet)});
    m_latest = to;
    m_historyFrame = d.frameNumber();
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

rhi::DescriptorSetHandle Screen::screenSet(rhi::TextureHandle from, rhi::TextureHandle second) {
    const rhi::DescriptorSetHandle s = m_ctx.device.createDescriptorSet(m_temporalLayout);
    const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = from}, {.binding = 2, .texture = second},
                                           {.binding = 3, .texture = m_motion}, {.binding = 4, .texture = m_depth}, {.binding = 5, .sampler = m_ctx.linearClamp}};
    m_ctx.device.updateDescriptorSet(s, writes);
    return s;
}

// Motion blur's pipelines are made when a game first has it on: most games never do, and each one takes time at the start.
void Screen::makeMotionBlur() {
    if (m_motionBlur) return;
    m_motionBlur = m_ctx.pipeline({.vertexShader = m_ctx.shader(shaders::temporal::codes(), rhi::ShaderStage::Vertex, "vsMain", "vsMain"),
                                   .fragmentShader = m_ctx.shader(shaders::motion_blur::codes(), rhi::ShaderStage::Fragment, "fsMain", "motion_blur.fs"),
                                   .setLayouts = {&m_temporalLayout, 1}, .cullMode = rhi::CullMode::None, .colorFormats = kHdrFormats, .debugName = "MotionBlur"});
    const auto tiles = [&](const char* entry) {
        return m_ctx.computePipeline({.shader = m_ctx.shader(shaders::motion_tiles::codes(), rhi::ShaderStage::Compute, entry, entry), .setLayouts = {&m_openLayout, 1}, .groupX = 8, .groupY = 8, .debugName = entry});
    };
    m_tilesPipeline = tiles("csTiles");
    m_aroundPipeline = tiles("csAround");
}

void Screen::addMotionBlur(PassList& passes, const SceneTarget& scene, u32 frame) {
    makeMotionBlur();
    if (m_blurFor != scene.hdr) {
        m_blurFor = scene.hdr;
        drop(m_blurSet);
        m_blurSet = screenSet(scene.hdr, m_around);
    }
    if (m_focusFor != scene.hdr) { // depth of field's sets, of which the second is needed here too
        m_focusFor = scene.hdr;
        drop(m_focusSet);
        drop(m_focusCopySet);
        m_focusSet = screenSet(scene.hdr, m_ctx.white);
        m_focusCopySet = screenSet(m_focused, m_ctx.white);
    }
    passes.add({.name = "MotionTiles", .reads = {m_motion, m_depth}, .color = {}, .depth = {}, .compute = true, .record = [this, frame](rhi::CommandList& cmd) {
        const u32 offsets[] = {frame}, tile = blurTile(m_fullHeight), x = ((m_fullWidth + tile - 1) / tile + 7) / 8, y = ((m_fullHeight + tile - 1) / tile + 7) / 8;
        const rhi::TextureBarrier start[] = {{m_tiles, ResourceState::Undefined, ResourceState::ShaderWrite}, {m_around, ResourceState::Undefined, ResourceState::ShaderWrite}},
                                  next[] = {{m_tiles, ResourceState::ShaderWrite, ResourceState::ShaderRead}}, done[] = {{m_around, ResourceState::ShaderWrite, ResourceState::ShaderRead}};
        cmd.barrier(start);
        cmd.setPipeline(m_tilesPipeline);
        cmd.bindDescriptorSet(0, m_tilesSet, offsets);
        cmd.dispatch(x, y);
        cmd.barrier(next);
        cmd.setPipeline(m_aroundPipeline);
        cmd.bindDescriptorSet(0, m_aroundSet, offsets);
        cmd.dispatch(x, y);
        cmd.barrier(done);
    }});
    const auto pass = [&](const char* name, rhi::PipelineHandle pipeline, rhi::DescriptorSetHandle set, std::vector<rhi::TextureHandle> reads, rhi::TextureHandle target) {
        passes.add({.name = name, .reads = std::move(reads), .color = {target, rhi::LoadOp::DontCare}, .width = scene.width, .height = scene.height, .record = [this, pipeline, set, frame](rhi::CommandList& cmd) {
            const u32 offsets[] = {frame};
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }});
    };
    pass("MotionBlur", m_motionBlur, m_blurSet, {scene.hdr, m_depth, m_motion}, m_focused);
    pass("MotionBlurCopy", m_copy, m_focusCopySet, {m_focused}, scene.hdr);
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
