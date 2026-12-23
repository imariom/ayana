#include "Mist.h"

#include <ayana/shaders/mist_light.h>

#include <algorithm>
#include <cmath>

namespace ayana::render {

using math::vec4;
using rhi::ResourceState;

Mist::Mist(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    constexpr auto kCompute = rhi::ShaderStage::Compute;
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::UniformBufferDynamic, kCompute}, {1, DescriptorType::SampledTexture, kCompute}, {2, DescriptorType::Sampler, kCompute},
                                               {3, DescriptorType::StorageBuffer, kCompute},        {4, DescriptorType::StorageBuffer, kCompute},  {5, DescriptorType::SampledTexture, kCompute},
                                               {6, DescriptorType::StorageBuffer, kCompute},        {7, DescriptorType::SampledTexture, kCompute}, {8, DescriptorType::Sampler, kCompute},
                                               {9, DescriptorType::StorageTexture, kCompute}};
    m_layout = ctx.device.createDescriptorSetLayout({bindings});
    const auto pipeline = [&](const char* entry) {
        return ctx.computePipeline({.shader = ctx.shader(shaders::mist_light::metalCode(), shaders::mist_light::spirvCode(), kCompute, entry, entry),
                                    .setLayouts = {&m_layout, 1}, .groupX = 8, .groupY = 8, .debugName = entry});
    };
    m_light = pipeline("csLight");
    m_gather = pipeline("csGather");
}

Mist::~Mist() {
    drop();
    m_ctx.device.destroy(m_layout);
}

void Mist::drop() {
    rhi::Device& d = m_ctx.device;
    for (rhi::DescriptorSetHandle* s : {&m_lightSets[0], &m_lightSets[1], &m_gatherSets[0], &m_gatherSets[1]}) {
        if (*s) d.destroy(*s);
        *s = {};
    }
    for (rhi::TextureHandle* t : {&m_lit[0], &m_lit[1], &m_gathered}) {
        if (*t) d.destroy(*t);
        *t = {};
    }
    m_setsFor = {};
    m_frames = 0;
}

void Mist::fill(FrameUniforms& fu, const RenderWorld& world, const Camera& camera, bool wanted) {
    const Environment& e = world.environment;
    m_on = wanted && e.fogLight > 0.0f && e.fogDensity > 0.0f && world.shading == Shading::Lit;
    fu.mist = {};
    if (!m_on) {
        if (m_lit[0] && m_ctx.device.frameNumber() > m_frame + 60) drop(); // not in use any more
        return;
    }
    rhi::Device& d = m_ctx.device;
    if (!m_lit[0]) {
        const auto make = [&](const char* name) {
            return d.createTexture({.width = kWidth * kAcross, .height = kHeight * (kLayers / kAcross), .format = rhi::Format::RGBA16Float,
                                    .usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled, .debugName = name});
        };
        m_lit = {make("MistLight0"), make("MistLight1")};
        m_gathered = make("Mist");
    }
    if (d.frameNumber() > m_frame + 4 || e.fogLightRange != m_range) m_frames = 0;
    // The first frames count as much as all before them; then each a tenth, which follows what moves within some frames.
    const auto halton = [](u32 i, u32 base) {
        float f = 1.0f, r = 0.0f;
        for (; i > 0; i /= base) r += static_cast<float>(i % base) * (f /= static_cast<float>(base));
        return r;
    };
    const u32 n = m_frames % 1024 + 1;
    fu.mist = vec4(e.fogLight, std::max(e.fogLightRange, 1.0f), std::max(1.0f / static_cast<float>(m_frames + 1), 0.1f), std::clamp(e.fogPatches, 0.0f, 1.0f));
    fu.mistNow = vec4(halton(n, 2), halton(n, 3), halton(n, 5), world.sun.inFog);
    const float size = 1.0f / std::max(e.fogPatchSize, 0.01f);
    const math::vec3 drift = e.fogDrift * (world.time * size);
    fu.mistMore = vec4(size, std::fmod(drift.x, 4096.0f), std::fmod(drift.y, 4096.0f), std::fmod(drift.z, 4096.0f));
    fu.mistView = m_viewProj;
    fu.mistAhead = m_ahead;
    m_viewProj = fu.steady;
    const math::vec3 ahead = camera.forward();
    m_ahead = vec4(ahead, -dot(ahead, camera.position));
    m_range = e.fogLightRange;
}

void Mist::add(PassList& passes, const Lit& lit, u32 frame) {
    rhi::Device& d = m_ctx.device;
    if (const std::array<u32, 6> now = {lit.sun.index, lit.lamps.index, lit.lights->buffer.index, lit.cells->buffer.index, lit.views->buffer.index, lit.sun.generation + lit.lamps.generation * 65536 + 1};
        now != m_setsFor) {
        m_setsFor = now;
        const auto bytes = [](const StorageRing& r) { return u64{r.perFrame} * r.stride * rhi::kMaxFramesInFlight; };
        const auto make = [&](rhi::DescriptorSetHandle& set, rhi::TextureHandle from, rhi::TextureHandle into) {
            if (set) d.destroy(set);
            set = d.createDescriptorSet(m_layout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)),
                                                   {.binding = 1, .texture = lit.sun},
                                                   {.binding = 2, .sampler = lit.sampler},
                                                   {.binding = 3, .buffer = lit.lights->buffer, .range = bytes(*lit.lights)},
                                                   {.binding = 4, .buffer = lit.cells->buffer, .range = bytes(*lit.cells)},
                                                   {.binding = 5, .texture = lit.lamps},
                                                   {.binding = 6, .buffer = lit.views->buffer, .range = bytes(*lit.views)},
                                                   {.binding = 7, .texture = from},
                                                   {.binding = 8, .sampler = m_ctx.linearClamp},
                                                   {.binding = 9, .texture = into}};
            d.updateDescriptorSet(set, writes);
        };
        for (usize i = 0; i < 2; ++i) {
            make(m_lightSets[i], m_lit[1 - i], m_lit[i]);
            make(m_gatherSets[i], m_lit[i], m_gathered);
        }
    }
    const u32 to = 1 - m_latest;
    m_latest = to;
    const bool first = m_frames++ == 0;
    m_frame = d.frameNumber();
    std::vector<rhi::TextureHandle> reads{lit.sun};
    if (lit.lamps != lit.sun) reads.push_back(lit.lamps);
    passes.add({.name = "Mist", .reads = std::move(reads), .color = {}, .depth = {}, .compute = true, .record = [this, to, first, frame](rhi::CommandList& cmd) {
        const u32 offsets[] = {frame};
        if (first) { // nothing in it yet: it's bound, though not read
            const rhi::TextureBarrier old[] = {{m_lit[1 - to], ResourceState::Undefined, ResourceState::ShaderRead}};
            cmd.barrier(old);
        }
        const rhi::TextureBarrier start[] = {{m_lit[to], ResourceState::Undefined, ResourceState::ShaderWrite}, {m_gathered, ResourceState::Undefined, ResourceState::ShaderWrite}},
                                  next[] = {{m_lit[to], ResourceState::ShaderWrite, ResourceState::ShaderRead}}, done[] = {{m_gathered, ResourceState::ShaderWrite, ResourceState::ShaderRead}};
        cmd.barrier(start);
        cmd.setPipeline(m_light);
        cmd.bindDescriptorSet(0, m_lightSets[to], offsets);
        cmd.dispatch(kWidth * kAcross / 8, (kHeight * (kLayers / kAcross) + 7) / 8);
        cmd.barrier(next);
        cmd.setPipeline(m_gather);
        cmd.bindDescriptorSet(0, m_gatherSets[to], offsets);
        cmd.dispatch(kWidth / 8, (kHeight + 7) / 8);
        cmd.barrier(done);
    }});
}

} // namespace ayana::render
