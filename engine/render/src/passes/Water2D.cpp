#include "Water2D.h"

#include <ayana/shaders/water2d.h>

#include <algorithm>
#include <cmath>

namespace ayana::render {

using namespace math;

namespace {
struct alignas(16) WaterUniforms { // water2d.slang
    mat4 viewProj;
    vec4 rect, tint, ripple, params;
};
} // namespace

Water2D::Water2D(Context& ctx, Sprites& sprites, Lights2D& lights) : m_ctx(ctx), m_sprites(sprites), m_lights(lights) {
    const auto vs = ctx.shader(shaders::water2d::metalCode(), shaders::water2d::spirvCode(), rhi::ShaderStage::Vertex, "vsMain", "water2d.vs");
    const auto fs = ctx.shader(shaders::water2d::metalCode(), shaders::water2d::spirvCode(), rhi::ShaderStage::Fragment, "fsMain", "water2d.fs");
    // The reflection is premultiplied (D-145): covered pixels replace the water by their coverage, and additive glows add
    // their light.
    const rhi::BlendState premultiplied[] = {{.enable = true, .srcColor = rhi::BlendFactor::One}};
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout, ctx.textureLayout};
    m_pipeline = ctx.pipeline({.vertexShader = vs,
                               .fragmentShader = fs,
                               .setLayouts = layouts,
                               .cullMode = rhi::CullMode::None,
                               .depth = {false, false, rhi::CompareOp::Always},
                               .colorFormats = kHdrFormats,
                               .blend = premultiplied,
                               .depthFormat = kDepthFormat,
                               .debugName = "Water2D"});
    m_set = ctx.uniformSet(sizeof(WaterUniforms));
}

Water2D::~Water2D() {
    for (Target& t : m_targets) {
        destroy(t);
        m_lights.destroyTarget(t.light);
    }
    m_ctx.device.destroy(m_set);
}

void Water2D::ensure(Target& t, u32 width, u32 height) {
    if (t.color && t.width == width && t.height == height) return;
    destroy(t);
    rhi::Device& d = m_ctx.device;
    t.width = width;
    t.height = height;
    t.color = d.createTexture({.width = width,
                               .height = height,
                               .format = kHdrFormat,
                               .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                               .debugName = "Reflection2D"});
    t.depth = d.createTexture({.width = width,
                               .height = height,
                               .format = kDepthFormat,
                               .usage = rhi::TextureUsage::DepthStencil,
                               .debugName = "Reflection2DDepth"});
    t.set = m_ctx.textureSet(t.color, m_ctx.linearClamp);
}

void Water2D::destroy(Target& t) {
    rhi::Device& d = m_ctx.device;
    if (t.set) d.destroy(t.set);
    if (t.color) d.destroy(t.color);
    if (t.depth) d.destroy(t.depth);
    t.set = {};
    t.color = t.depth = {};
}

void Water2D::addReflections(PassList& passes, const RenderWorld& world, std::span<const Water2DDraw* const> waters,
                             float pixelsPerUnit, bool lit) {
    if (m_targets.size() < waters.size()) m_targets.resize(waters.size());
    // Half resolution, at most 2048 a side: the cost follows the reflection's area.
    const auto side = [&](float units) {
        return std::clamp(static_cast<u32>(std::ceil(units * pixelsPerUnit * 0.5f)), 1u, 2048u);
    };
    for (usize i = 0; i < waters.size(); ++i) {
        const Water2DDraw& water = *waters[i];
        Target& t = m_targets[i];
        ensure(t, side(water.rect.z - water.rect.x), side(water.band));
        // The band above the waterline, flipped: the waterline is the target's top row (D-143).
        const float top = water.rect.w;
        const mat4 viewProj = orthographicReverseZ(water.rect.x, water.rect.z, top + water.band, top, -100.0f, 100.0f);
        if (lit) m_lights.add(passes, world, viewProj, t.light, t.width, t.height);
        // Cleared to nothing: the alpha it ends with is how much is reflected, so the water shows where nothing is.
        passes.add({.name = "Reflection2D",
                    .reads = lit ? std::vector{t.light.texture} : std::vector<rhi::TextureHandle>{},
                    .color = {t.color, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}},
                    .depth = {t.depth},
                    .width = t.width,
                    .height = t.height,
                    .record = [this, &world, &water, &t, viewProj, lit](rhi::CommandList& cmd) {
            drawReflected(cmd, world, water, t, viewProj, lit);
        }});
    }
}

void Water2D::drawReflected(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& water, const Target& t,
                            const mat4& viewProj, bool lit) {
    // Sprites only: other water surfaces aren't drawn here, so reflections never recurse. Those below Reflect From
    // Order are left out (the ground under a top-down pond).
    const Sprites::View view{viewProj, m_sprites.in2D, lit ? t.light.set : m_ctx.whiteSet, t.width, t.height};
    if (std::ranges::all_of(world.sprites, [&](const SpriteDraw& s) { return s.order >= water.reflectFromOrder; })) {
        m_sprites.draw(cmd, world.sprites, world.chunks, view);
        return;
    }
    std::vector<SpriteDraw> shown;
    for (const SpriteDraw& s : world.sprites)
        if (s.order >= water.reflectFromOrder) shown.push_back(s);
    if (!shown.empty()) m_sprites.draw(cmd, shown, world.chunks, view);
}

void Water2D::draw(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& w, usize index, const mat4& viewProj) {
    const u32 offsets[1] = {m_ctx.uniforms(WaterUniforms{viewProj,
                                                         w.rect,
                                                         w.tint,
                                                         {w.rippleAmplitude, w.rippleWavelength, w.rippleSpeed, world.time},
                                                         {w.strength, w.fade, w.band, w.ellipse ? 1.0f : 0.0f}})};
    cmd.setPipeline(m_pipeline);
    cmd.bindDescriptorSet(0, m_set, offsets);
    cmd.bindDescriptorSet(1, m_targets[index].set);
    cmd.draw(6);
    ++m_ctx.stats.drawCalls;
    m_ctx.stats.triangles += 2;
}

} // namespace ayana::render
