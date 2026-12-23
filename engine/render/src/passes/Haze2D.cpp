#include "Haze2D.h"

#include <ayana/shaders/haze2d.h>

#include <algorithm>

namespace ayana::render {

using namespace math;

namespace {
struct alignas(16) HazeUniforms { // haze2d.slang
    mat4 invViewProj;
    vec4 color, shape, drift, light;
};
} // namespace

Haze2D::Haze2D(Context& ctx) : m_ctx(ctx) {
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) { return ctx.shader(shaders::haze2d::metalCode(), shaders::haze2d::spirvCode(), stage, entry, "haze2d"); };
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout, ctx.textureLayout};
    const rhi::BlendState alpha[] = {{.enable = true}};
    m_pipeline = ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"),
                               .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain"),
                               .setLayouts = layouts,
                               .cullMode = rhi::CullMode::None,
                               .depth = {false, false, rhi::CompareOp::Always},
                               .colorFormats = kHdrFormats,
                               .blend = alpha,
                               .depthFormat = kDepthFormat,
                               .debugName = "Haze2D"});
    m_set = ctx.uniformSet(sizeof(HazeUniforms));
}

Haze2D::~Haze2D() { m_ctx.device.destroy(m_set); }

void Haze2D::draw(rhi::CommandList& cmd, const Haze2DDraw& h, const mat4& viewProj, rhi::DescriptorSetHandle light, u32 width, u32 height) {
    const u32 offsets[1] = {m_ctx.uniforms(HazeUniforms{inverse(viewProj), h.color, {h.bottom, h.thins, h.patches, 1.0f / std::max(h.patchSize, 0.01f)},
                                                        {-h.moved.x - h.drift.x * m_ctx.time, -h.moved.y - h.drift.y * m_ctx.time, 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height)}, {h.lit, 0, 0, 0}})};
    cmd.setPipeline(m_pipeline);
    cmd.bindDescriptorSet(0, m_set, offsets);
    cmd.bindDescriptorSet(1, light);
    cmd.draw(3);
    ++m_ctx.stats.drawCalls;
}

} // namespace ayana::render
