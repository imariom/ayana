#include "Particles3D.h"

#include <ayana/shaders/particles3d.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
// Mirrors Emitter in shaders/particles3d.slang.
struct alignas(16) EmitterUniforms {
    mat4 model;
    u32 counts[4]; // max, spawn, head, shape
    u32 seeds[4];  // emitted low, high, seed, flags
    vec4 spawnSize, lifeSpeed, direction, gravity, startColor, endColor, sizes;
    mat4 viewProjBefore, invViewProjBefore;
    vec4 view;
};
static_assert(sizeof(EmitterUniforms) == 352);

struct ParticleData {
    vec4 posAge, velLife, extra;
};
static_assert(sizeof(ParticleData) == 48);

EmitterUniforms uniformsOf(const ParticleDraw3D& e, const mat4& viewProjBefore, vec4 view) {
    EmitterUniforms u{};
    u.model = e.model;
    u.counts[0] = e.maxParticles;
    u.counts[1] = std::min(e.spawn, e.maxParticles);
    u.counts[2] = e.head % e.maxParticles;
    u.counts[3] = e.shape;
    u.seeds[0] = static_cast<u32>(e.emitted);
    u.seeds[1] = static_cast<u32>(e.emitted >> 32);
    u.seeds[2] = e.seed;
    u.seeds[3] = (e.collide ? 1u : 0u) | (e.lit ? 2u : 0u) | (e.texture ? 4u : 0u) | (e.blend == SpriteBlend::Additive ? 8u : 0u);
    u.spawnSize = vec4(e.spawnSize, e.dt);
    u.lifeSpeed = {e.lifetime.x, e.lifetime.y, e.speed.x, e.speed.y};
    u.direction = vec4(e.direction, std::cos(radians(e.spread)));
    u.gravity = vec4(e.gravity, e.drag);
    u.startColor = e.startColor;
    u.endColor = e.endColor;
    u.sizes = {e.startSize, e.endSize, e.brightness, e.bounce};
    u.viewProjBefore = viewProjBefore;
    u.invViewProjBefore = inverse(viewProjBefore);
    u.view = view;
    return u;
}
} // namespace

Particles3D::Particles3D(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    const ShaderStage all = ShaderStage::Compute | ShaderStage::Vertex | ShaderStage::Fragment;
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::UniformBufferDynamic, all}, {1, DescriptorType::UniformBufferDynamic, all},
                                               {2, DescriptorType::StorageBuffer, all, true},  {3, DescriptorType::SampledTexture, all},
                                               {4, DescriptorType::SampledTexture, all},       {5, DescriptorType::Sampler, all}};
    m_layout = ctx.device.createDescriptorSetLayout({bindings});
    const auto shader = [&](ShaderStage stage, const char* entry) {
        return ctx.shader(shaders::particles3d::codes(), stage, entry, entry);
    };
    m_emit = ctx.computePipeline({.shader = shader(ShaderStage::Compute, "csEmit"), .setLayouts = {&m_layout, 1}, .groupX = 64, .debugName = "ParticlesEmit"});
    m_simulate = ctx.computePipeline({.shader = shader(ShaderStage::Compute, "csSimulate"), .setLayouts = {&m_layout, 1}, .groupX = 64, .debugName = "ParticlesSimulate"});
    const rhi::BlendState alpha[] = {{.enable = true}};
    const rhi::BlendState added[] = {{.enable = true, .srcColor = rhi::BlendFactor::SrcAlpha, .dstColor = rhi::BlendFactor::One,
                                      .srcAlpha = rhi::BlendFactor::Zero, .dstAlpha = rhi::BlendFactor::One}};
    const rhi::DescriptorSetLayoutHandle drawn[] = {m_layout, ctx.textureLayout}; // and the fog (D-448)
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(ShaderStage::Vertex, "vsMain"),
                                   .fragmentShader = shader(ShaderStage::Fragment, "fsMain"),
                                   .setLayouts = drawn,
                                   .cullMode = rhi::CullMode::None,
                                   .depth = {true, false, rhi::CompareOp::GreaterEqual}, // hidden by what's in front; they don't hide anything
                                   .colorFormats = kHdrFormats,
                                   .depthFormat = kDepthFormat,
                                   .debugName = "Particles3D"};
    for (u32 samples : {1u, 4u})
        for (u32 blend : {0u, 1u}) {
            desc.blend = blend ? std::span<const rhi::BlendState>(added) : std::span<const rhi::BlendState>(alpha);
            desc.sampleCount = samples;
            m_draw[blend + (samples == 4 ? 2 : 0)] = ctx.pipeline(desc);
        }
}

Particles3D::~Particles3D() {
    for (auto& [id, s] : m_states) drop(s);
    m_ctx.device.destroy(m_layout);
}

void Particles3D::drop(State& s) {
    if (s.set) m_ctx.device.destroy(s.set);
    if (s.buffer) m_ctx.device.destroy(s.buffer);
    s = {};
}

Particles3D::State& Particles3D::stateOf(const ParticleDraw3D& e, rhi::TextureHandle depth) {
    State& s = m_states[e.id];
    rhi::Device& d = m_ctx.device;
    if (!s.buffer || s.max != e.maxParticles || s.generation != e.generation) { // afresh: every particle dead
        drop(s);
        s.max = e.maxParticles;
        s.generation = e.generation;
        const std::vector<ParticleData> none(s.max, ParticleData{});
        s.buffer = d.createBuffer({.size = u64{s.max} * sizeof(ParticleData), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly,
                                   .initialData = none.data(), .debugName = "Particles3D"});
    }
    const rhi::TextureHandle picture = e.texture ? e.texture : m_ctx.white;
    if (!s.set || s.depth != depth || s.picture != picture) {
        if (s.set) d.destroy(s.set); // deferred: draws already recorded keep it
        s.depth = depth;
        s.picture = picture;
        s.set = d.createDescriptorSet(m_layout);
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), m_ctx.uniformWrite(1, sizeof(EmitterUniforms)),
                                               {.binding = 2, .buffer = s.buffer, .range = u64{s.max} * sizeof(ParticleData)},
                                               {.binding = 3, .texture = depth},
                                               {.binding = 4, .texture = picture},
                                               {.binding = 5, .sampler = m_ctx.linearClamp}};
        d.updateDescriptorSet(s.set, writes);
    }
    return s;
}

void Particles3D::simulate(PassList& passes, const RenderWorld& world, rhi::TextureHandle depth, u32 depthWidth, u32 depthHeight,
                           const mat4& viewProjBefore, u32 frame) {
    if (world.particles3D.empty()) return;
    const u64 now = m_ctx.device.frameNumber();
    const rhi::TextureHandle seen = depth ? depth : m_ctx.white;
    const vec4 view{static_cast<float>(depthWidth), static_cast<float>(depthHeight), depth ? 1.0f : 0.0f, 0.0f};
    std::vector<std::pair<State*, const ParticleDraw3D*>> moving;
    for (const ParticleDraw3D& e : world.particles3D) {
        State& s = stateOf(e, seen);
        s.emitterOffset = m_ctx.uniforms(uniformsOf(e, viewProjBefore, view));
        if (s.simulated == now) continue; // another view of this frame moved it on already
        s.simulated = now;
        moving.push_back({&s, &e});
    }
    if (moving.empty()) return;
    std::vector<rhi::TextureHandle> reads;
    if (depth) { // last frame's: Scene3D leaves it read (D-287)
        passes.keep(depth, ResourceState::ShaderRead);
        reads.push_back(depth);
    }
    passes.add({.name = "Particles3D", .reads = std::move(reads), .color = {}, .depth = {}, .compute = true, .record = [this, moving, frame](rhi::CommandList& cmd) {
        for (const auto& [s, e] : moving) {
            const u32 offsets[] = {frame, s->emitterOffset};
            cmd.setPipeline(m_simulate);
            cmd.bindDescriptorSet(0, s->set, offsets);
            cmd.dispatch((s->max + 63) / 64);
            if (e->spawn == 0) continue;
            const rhi::BufferBarrier moved[] = {{s->buffer, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
            cmd.barrier({}, moved);
            cmd.setPipeline(m_emit);
            cmd.bindDescriptorSet(0, s->set, offsets);
            cmd.dispatch((std::min(e->spawn, s->max) + 63) / 64);
        }
    }});
}

void Particles3D::draw(rhi::CommandList& cmd, const ParticleDraw3D& e, u32 frame, rhi::DescriptorSetHandle mist, bool samples) {
    const auto it = m_states.find(e.id);
    if (it == m_states.end() || !it->second.buffer) return;
    const State& s = it->second;
    const u32 offsets[] = {frame, s.emitterOffset};
    cmd.setPipeline(m_draw[(e.blend == SpriteBlend::Additive ? 1u : 0u) + (samples ? 2u : 0u)]);
    cmd.bindDescriptorSet(0, s.set, offsets);
    cmd.bindDescriptorSet(1, mist);
    cmd.draw(6 * s.max);
    ++m_ctx.stats.drawCalls;
}

void Particles3D::forgetOthers(const RenderWorld& world) {
    for (auto it = m_states.begin(); it != m_states.end();) {
        const bool here = std::ranges::any_of(world.particles3D, [&](const ParticleDraw3D& e) { return e.id == it->first; });
        if (here) {
            ++it;
            continue;
        }
        drop(it->second);
        it = m_states.erase(it);
    }
}

} // namespace ayana::render
