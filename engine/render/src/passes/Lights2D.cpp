#include "Lights2D.h"

#include <ayana/shaders/light2d.h>

#include <algorithm>

namespace ayana::render {

using namespace math;

Lights2D::Lights2D(Context& ctx, Sprites& sprites) : m_ctx(ctx), m_sprites(sprites) {
    const auto vs = ctx.shader(shaders::light2d::metalCode(), shaders::light2d::spirvCode(), rhi::ShaderStage::Vertex, "vsMain", "light2d.vs");
    const auto fs = ctx.shader(shaders::light2d::metalCode(), shaders::light2d::spirvCode(), rhi::ShaderStage::Fragment, "fsMain", "light2d.fs");
    const rhi::BlendState sum[] = {{.enable = true,
                                    .srcColor = rhi::BlendFactor::One,
                                    .dstColor = rhi::BlendFactor::One,
                                    .srcAlpha = rhi::BlendFactor::Zero,
                                    .dstAlpha = rhi::BlendFactor::One}};
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.ringLayout, ctx.textureLayout, ctx.textureLayout};
    m_pipeline = ctx.pipeline({.vertexShader = vs,
                               .fragmentShader = fs,
                               .setLayouts = layouts,
                               .cullMode = rhi::CullMode::None,
                               .colorFormats = kHdrFormats,
                               .blend = sum,
                               .debugName = "Lights2D"});
    ensureShadowMap(1);
}

Lights2D::~Lights2D() {
    rhi::Device& d = m_ctx.device;
    d.destroy(m_shadowSet);
    d.destroy(m_shadowMap);
    if (m_staging) d.destroy(m_staging);
}

void Lights2D::destroyTarget(Target& t) {
    if (t.set) m_ctx.device.destroy(t.set);
    if (t.texture) m_ctx.device.destroy(t.texture);
    t = {};
}

void Lights2D::add(PassList& passes, const RenderWorld& world, const mat4& viewProj, Target& target, u32 width, u32 height,
                   const Target* normals) {
    const u32 w = normals ? width : std::max(1u, width / 2), h = normals ? height : std::max(1u, height / 2);
    if (w != target.width || h != target.height || !target.texture) {
        destroyTarget(target);
        target.width = w;
        target.height = h;
        target.texture = m_ctx.device.createTexture({.width = w,
                                                     .height = h,
                                                     .format = kHdrFormat,
                                                     // Storage: 2D global illumination adds its light in compute (D-297)
                                                     .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled | rhi::TextureUsage::Storage,
                                                     .debugName = "Light2D"});
        target.set = m_ctx.textureSet(target.texture, m_ctx.linearClamp);
    }
    const vec3 a = world.ambient2D;
    std::vector<rhi::TextureHandle> reads{m_shadowMap};
    if (normals) reads.push_back(normals->texture);
    const rhi::DescriptorSetHandle normalSet = normals ? normals->set : m_ctx.whiteSet;
    passes.add({.name = "Lights2D",
                .reads = std::move(reads),
                .color = {target.texture, rhi::LoadOp::Clear, rhi::StoreOp::Store, {a.x, a.y, a.z, 1}},
                .width = w,
                .height = h,
                .record = [this, &world, viewProj, normalSet, useNormals = normals != nullptr](rhi::CommandList& cmd) {
        auto count = static_cast<u32>(world.lights2D.size());
        if (count == 0) return;
        void* cpu = nullptr;
        const u32 first = m_ctx.allocFrom(m_sprites.ring, count, cpu);
        if (count == 0) return;
        auto* out = static_cast<SpriteInstance*>(cpu);
        for (u32 i = 0; i < count; ++i) {
            const Light2DDraw& l = world.lights2D[i];
            out[i] = {{l.center.x, l.center.y},
                      {l.radius * 2.0f, l.radius * 2.0f},
                      {static_cast<float>(l.shadowRow), l.softness, l.shadowStrength, 0.0f}, // D-141
                      {l.color.x, l.color.y, l.color.z, 1.0f},
                      {l.falloff, 0.0f},
                      0.0f,
                      l.height}; // D-278
        }
        const u32 offsets[1] = {m_ctx.uniforms(SpriteFrameUniforms{viewProj, {useNormals ? 1.0f : 0.0f, static_cast<float>(first), 0.0f, 0.0f}})};
        cmd.setPipeline(m_pipeline);
        cmd.bindDescriptorSet(0, m_sprites.ring.set, offsets);
        cmd.bindDescriptorSet(1, m_shadowSet);
        cmd.bindDescriptorSet(2, normalSet);
        cmd.draw(6, count, 0, 0);
        ++m_ctx.stats.drawCalls;
        m_ctx.stats.triangles += 2 * count;
    }});
}

void Lights2D::addShadows(PassList& passes, const RenderWorld& world) {
    const auto rows = static_cast<u32>(world.shadowMap2D.size() / kShadowDirections);
    ensureShadowMap(rows);
    passes.keep(m_shadowMap, rhi::ResourceState::ShaderRead); // "nothing in the way" until rows are copied
    if (rows == 0) return;
    passes.add({.name = "Shadows2D", .copyTo = m_shadowMap, .record = [this, &world, rows](rhi::CommandList& cmd) {
        uploadShadows(cmd, world, rows);
    }});
}

void Lights2D::ensureShadowMap(u32 rows) {
    if (rows <= m_shadowRows && m_shadowMap) return;
    rhi::Device& d = m_ctx.device;
    u32 grown = std::max(1u, m_shadowRows);
    while (grown < rows) grown *= 2;
    // Destroyed after the GPU is done with them, so draws already recorded this frame keep the old map.
    if (m_shadowSet) d.destroy(m_shadowSet);
    if (m_shadowMap) d.destroy(m_shadowMap);
    m_shadowRows = grown;
    const std::vector<float> open(usize{kShadowDirections} * grown, 1.0f); // nothing in the way
    m_shadowMap = d.createTexture({.width = kShadowDirections,
                                   .height = grown,
                                   .format = rhi::Format::R32Float,
                                   .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst,
                                   .initialData = open.data(),
                                   .debugName = "ShadowMap2D"});
    m_shadowSet = m_ctx.textureSet(m_shadowMap, m_ctx.nearestClamp);
}

void Lights2D::uploadShadows(rhi::CommandList& cmd, const RenderWorld& world, u32 rows) {
    rhi::Device& d = m_ctx.device;
    if (const u64 frame = d.frameNumber(); frame != m_stagingFrame) {
        m_stagingFrame = frame;
        m_stagingHead = 0;
    }
    const u64 bytes = u64{rows} * kShadowDirections * sizeof(float);
    if (m_stagingHead + bytes > m_stagingBytes) {
        u64 grown = std::max<u64>(m_stagingBytes, u64{16} * kShadowDirections * sizeof(float));
        while (grown < m_stagingHead + bytes) grown *= 2;
        if (m_staging) d.destroy(m_staging); // deferred: this frame's earlier copies still read it
        m_stagingBytes = grown;
        m_staging = d.createBuffer({.size = grown * rhi::kMaxFramesInFlight,
                                    .usage = rhi::BufferUsage::CopySrc,
                                    .memory = rhi::MemoryType::Upload,
                                    .debugName = "ShadowStaging"});
        m_stagingCpu = static_cast<u8*>(d.mappedPointer(m_staging));
    }
    const u64 offset = d.frameIndex() * m_stagingBytes + m_stagingHead;
    std::memcpy(m_stagingCpu + offset, world.shadowMap2D.data(), bytes);
    m_stagingHead += bytes;
    cmd.copyBufferToTexture(m_staging, offset, kShadowDirections * sizeof(float), m_shadowMap, {0, 0, kShadowDirections, rows});
}

} // namespace ayana::render
