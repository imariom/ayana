#include "Post.h"

#include <ayana/shaders/bloom.h>

#include <algorithm>
#include <cmath>

namespace ayana::render {

namespace {
struct alignas(16) BloomUniforms {
    math::vec4 params; // x = the pass's output weight
};
} // namespace

Bloom::Bloom(Context& ctx) : m_ctx(ctx) {
    const auto fragment = [&](std::string_view entry, std::string_view name) {
        return ctx.shader(shaders::bloom::metalCode(), shaders::bloom::spirvCode(), rhi::ShaderStage::Fragment, entry, name);
    };
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.textureLayout, ctx.uniformLayout};
    rhi::GraphicsPipelineDesc desc{
        .vertexShader = ctx.shader(shaders::bloom::metalCode(), shaders::bloom::spirvCode(), rhi::ShaderStage::Vertex, "vsMain", "bloom.vs"),
        .fragmentShader = fragment("fsBright", "bloom.bright"),
        .setLayouts = layouts,
        .cullMode = rhi::CullMode::None,
        .colorFormats = kHdrFormats,
        .debugName = "BloomBright"};
    m_bright = ctx.pipeline(desc);
    desc.fragmentShader = fragment("fsDown", "bloom.down");
    desc.debugName = "BloomDown";
    m_down = ctx.pipeline(desc);
    const rhi::BlendState sum[] = {{.enable = true,
                                    .srcColor = rhi::BlendFactor::One,
                                    .dstColor = rhi::BlendFactor::One,
                                    .srcAlpha = rhi::BlendFactor::Zero,
                                    .dstAlpha = rhi::BlendFactor::One}};
    desc.fragmentShader = fragment("fsUp", "bloom.up");
    desc.blend = sum;
    desc.debugName = "BloomUp";
    m_up = ctx.pipeline(desc);
    m_params = ctx.uniformSet(sizeof(BloomUniforms));
}

Bloom::~Bloom() {
    destroyLevels();
    m_ctx.device.destroy(m_params);
}

void Bloom::destroyLevels() {
    for (Level& level : m_chain) {
        if (level.set) m_ctx.device.destroy(level.set);
        if (level.texture) m_ctx.device.destroy(level.texture);
        level = {};
    }
    m_levels = 0;
}

void Bloom::ensureLevels(u32 width, u32 height) {
    if (width == m_width && height == m_height && m_levels > 0) return;
    destroyLevels();
    m_width = width;
    m_height = height;
    u32 w = width, h = height;
    const u32 wanted = Renderer::bloomLevelsFor(height);
    while (m_levels < wanted) {
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
        Level& level = m_chain[m_levels++];
        level.width = w;
        level.height = h;
        level.texture = m_ctx.device.createTexture({.width = w,
                                                    .height = h,
                                                    .format = kHdrFormat,
                                                    .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                                    .debugName = "Bloom"});
        level.set = m_ctx.textureSet(level.texture, m_ctx.linearClamp);
        if (w <= 2 || h <= 2) break;
    }
}

void Bloom::add(PassList& passes, const SceneTarget& scene, float strength, float spread) {
    ensureLevels(scene.width, scene.height);
    spread = std::clamp(spread, 0.0f, 1.0f);
    // One fullscreen pass from `source` into `target`.
    const auto step = [&](rhi::PipelineHandle pipeline, rhi::TextureHandle source, rhi::DescriptorSetHandle set,
                          rhi::TextureHandle target, u32 width, u32 height, rhi::LoadOp load, float weight) {
        passes.add({.name = "Bloom",
                    .reads = {source},
                    .color = {target, load},
                    .width = width,
                    .height = height,
                    .record = [this, pipeline, set, weight](rhi::CommandList& cmd) {
            const u32 offsets[1] = {m_ctx.uniforms(BloomUniforms{{weight, 0.0f, 0.0f, 0.0f}})};
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set);
            cmd.bindDescriptorSet(1, m_params, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }});
    };
    // Down: the bright parts, then smaller and smaller.
    step(m_bright, scene.hdr, scene.set, m_chain[0].texture, m_chain[0].width, m_chain[0].height, rhi::LoadOp::DontCare, 1.0f);
    for (u32 i = 1; i < m_levels; ++i)
        step(m_down, m_chain[i - 1].texture, m_chain[i - 1].set, m_chain[i].texture, m_chain[i].width, m_chain[i].height,
             rhi::LoadOp::DontCare, 1.0f);
    // Up: each level adds the one below, scaled by the spread.
    for (u32 i = m_levels - 1; i > 0; --i)
        step(m_up, m_chain[i].texture, m_chain[i].set, m_chain[i - 1].texture, m_chain[i - 1].width, m_chain[i - 1].height,
             rhi::LoadOp::Load, spread);
    // Onto the scene. The levels' weights are normalized, so the spread changes the reach, not the amount.
    float total = 0.0f, weight = 1.0f;
    for (u32 i = 0; i < m_levels; ++i, weight *= spread) total += weight;
    step(m_up, m_chain[0].texture, m_chain[0].set, scene.hdr, scene.width, scene.height, rhi::LoadOp::Load, strength / total);
}

} // namespace ayana::render
