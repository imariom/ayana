#include "Hair.h"

#include <ayana/shaders/hair.h>

#include <algorithm>
#include <cmath>

namespace ayana::render {

using namespace math;

namespace {
// Mirrors Hair in shaders/hair.slang.
struct alignas(16) HairUniforms {
    mat4 model, before;
    vec4 shape, wind, step, root, tip;
    u32 counts[4];
};
static_assert(sizeof(HairUniforms) == 224);
} // namespace

HairPass::HairPass(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    const auto all = ShaderStage::Compute | ShaderStage::Vertex | ShaderStage::Fragment;
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::UniformBufferDynamic, all}, {1, DescriptorType::UniformBufferDynamic, all},
                                               {2, DescriptorType::StorageBuffer, ShaderStage::Compute | ShaderStage::Vertex, true},
                                               {3, DescriptorType::StorageBuffer, ShaderStage::Compute, true}};
    m_layout = ctx.device.createDescriptorSetLayout({bindings});
    const auto shader = [&](ShaderStage stage, const char* entry) { return ctx.shader(shaders::hair::codes(), stage, entry, entry); };
    m_simulate = ctx.computePipeline({.shader = shader(ShaderStage::Compute, "csSimulate"), .setLayouts = {&m_layout, 1}, .groupX = 64, .debugName = "HairSimulate"});
    const rhi::DescriptorSetLayoutHandle drawn[] = {m_layout, ctx.textureLayout}; // and the fog (D-448)
    for (u32 samples : {1u, 4u})
        m_draw[samples == 4 ? 1 : 0] = ctx.pipeline({.vertexShader = shader(ShaderStage::Vertex, "vsStrand"),
                                                     .fragmentShader = shader(ShaderStage::Fragment, "fsStrand"),
                                                     .setLayouts = drawn,
                                                     .cullMode = rhi::CullMode::None,
                                                     .depth = {true, true, rhi::CompareOp::Greater},
                                                     .colorFormats = kHdrFormats,
                                                     .depthFormat = kDepthFormat,
                                                     .sampleCount = samples,
                                                     .debugName = "HairStrands"});
}

HairPass::~HairPass() {
    for (auto& [id, s] : m_states) drop(s);
    m_ctx.device.destroy(m_layout);
}

void HairPass::drop(State& s) {
    rhi::Device& d = m_ctx.device;
    for (const rhi::BufferHandle b : {s.strandPoints, s.earlier})
        if (b) d.destroy(b);
    if (s.set) d.destroy(s.set);
    s = {};
}

void HairPass::simulate(PassList& passes, const RenderWorld& world) {
    for (auto it = m_states.begin(); it != m_states.end();) { // hair that's gone lets go of its strands
        if (std::ranges::any_of(world.hair, [&](const HairDraw& h) { return h.id == it->first; })) {
            ++it;
            continue;
        }
        drop(it->second);
        it = m_states.erase(it);
    }
    if (world.hair.empty()) return;
    const u64 now = m_ctx.device.frameNumber();
    struct Work {
        rhi::DescriptorSetHandle set;
        u32 offset, strands;
    };
    std::vector<Work> work;
    rhi::Device& d = m_ctx.device;
    for (const HairDraw& h : world.hair) {
        State& s = m_states[h.id];
        if (!s.strandPoints || s.strands != h.strands || s.points != h.points || s.generation != h.generation) { // afresh
            drop(s);
            s.strands = h.strands;
            s.points = h.points;
            s.generation = h.generation;
            const u64 bytes = u64{s.strands} * s.points * 16;
            s.strandPoints = d.createBuffer({.size = bytes, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .debugName = "HairPoints"});
            s.earlier = d.createBuffer({.size = bytes, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .debugName = "HairEarlier"});
            s.set = d.createDescriptorSet(m_layout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), m_ctx.uniformWrite(1, sizeof(HairUniforms)),
                                                   {.binding = 2, .buffer = s.strandPoints}, {.binding = 3, .buffer = s.earlier}};
            d.updateDescriptorSet(s.set, writes);
            s.fresh = true;
            s.before = h.model;
        }
        if (s.simulated == now) continue; // another view of this frame moved it on
        s.simulated = now;
        const float dt = std::clamp(h.dt, 0.0f, 1.0f / 30.0f);
        s.time += dt;
        HairUniforms u{};
        u.model = h.model;
        u.before = s.before;
        u.shape = {h.length, h.scalpRadius, h.reach, std::clamp(h.stiffness, 0.0f, 1.0f)};
        u.wind = vec4(h.wind, std::clamp(h.gusts, 0.0f, 1.0f));
        u.step = {dt, s.time, -9.81f, 0.06f};
        u.root = vec4(h.rootColor, h.width);
        u.tip = vec4(h.tipColor, h.curl);
        u.counts[0] = s.strands;
        u.counts[1] = s.points;
        u.counts[2] = s.fresh ? 1u : 0u;
        u.counts[3] = h.seed;
        s.offset = m_ctx.uniforms(u);
        s.before = h.model;
        if (dt <= 0.0f && !s.fresh) continue; // stopped: as they are
        s.fresh = false;
        work.push_back({s.set, s.offset, s.strands});
    }
    if (work.empty()) return;
    passes.add({.name = "Hair", .color = {}, .depth = {}, .compute = true, .record = [this, work](rhi::CommandList& cmd) {
        cmd.setPipeline(m_simulate);
        // The frame's uniforms are needed by the layout, not by the simulation: any offset will do.
        for (const Work& w : work) {
            const u32 offsets[] = {0, w.offset};
            cmd.bindDescriptorSet(0, w.set, offsets);
            cmd.dispatch((w.strands + 63) / 64);
        }
    }});
}

void HairPass::draw(rhi::CommandList& cmd, const RenderWorld& world, u32 frame, rhi::DescriptorSetHandle mist, bool samples) {
    for (const HairDraw& h : world.hair) {
        const auto it = m_states.find(h.id);
        if (it == m_states.end() || !it->second.set || it->second.fresh) continue;
        const State& s = it->second;
        const u32 offsets[] = {frame, s.offset};
        cmd.setPipeline(m_draw[samples ? 1 : 0]);
        cmd.bindDescriptorSet(0, s.set, offsets);
        cmd.bindDescriptorSet(1, mist);
        cmd.draw(6 * s.strands * (s.points - 1)); // a ribbon for each segment, by its corners' numbers
        ++m_ctx.stats.drawCalls;
        m_ctx.stats.triangles += 2 * s.strands * (s.points - 1);
    }
}

} // namespace ayana::render
